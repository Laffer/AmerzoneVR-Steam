#include "FrameTrace.h"
#include "Log.h"
#include <array>
#include <atomic>
#include <fstream>
#include <string>

namespace frametrace {namespace {
constexpr size_t capacity=8192;
struct Slot {
    std::atomic<uint64_t> pair{},frame{};
    std::atomic<int64_t> period{};
    std::atomic<unsigned> flags{},shadow{};
    std::array<std::atomic<int64_t>,static_cast<unsigned>(Stage::Count)> ticks{};
};
std::array<Slot,capacity> slots;
std::atomic<bool> collecting{},busy{};
std::atomic<unsigned> producers{},overflow{};
HANDLE wake{};unsigned captureMs=20000; // Shorter only inside the offline fixture.
uint64_t captureNumber{};
int64_t Tick(){LARGE_INTEGER value{};QueryPerformanceCounter(&value);return value.QuadPart;}
struct Guard {
    bool accepted{};
    Guard(){if(collecting.load(std::memory_order_acquire)){++producers;accepted=collecting.load(std::memory_order_acquire);if(!accepted)--producers;}}
    ~Guard(){if(accepted)--producers;}
};
Slot* Find(uint64_t pair) {
    if(!pair)return nullptr;auto& slot=slots[pair%capacity];uint64_t empty{};
    if(!slot.pair.compare_exchange_strong(empty,pair,std::memory_order_relaxed)&&empty!=pair){++overflow;return nullptr;}
    return &slot;
}
void Reset() {
    overflow=0;
    for(auto& slot:slots){slot.pair=0;slot.frame=0;slot.period=0;slot.flags=0;slot.shadow=0;for(auto& tick:slot.ticks)tick=0;}
}
std::filesystem::path OutputPath() {return modulePath.parent_path()/(L"frame-trace-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(captureNumber)+L".csv");}
void Save() {
    LARGE_INTEGER frequency{};QueryPerformanceFrequency(&frequency);
    auto path=OutputPath();std::ofstream file(path);
    file<<"# CPU QPC timestamps only; not GPU/ODT times. qpc_frequency="<<frequency.QuadPart<<",overflow="<<overflow.load()<<"\n";
    file<<"pair,unity_frame,display_period_ns,flags,shadow_decision,main_begin,barrier_done,wait_done,begin_done,setup_done,hdrp_done,ui_done,main_done,queue_marker,delivery_begin,end_frame_begin,end_frame_done,present_begin,present_done,prewait_gc_done\n";
    unsigned count{};
    for(auto& slot:slots){auto pair=slot.pair.load();if(!pair)continue;++count;
        file<<pair<<','<<slot.frame.load()<<','<<slot.period.load()<<','<<slot.flags.load()<<','<<slot.shadow.load();for(auto& tick:slot.ticks)file<<','<<tick.load();file<<'\n';
    }
    const bool okay=file.good();file.close();Log("Frame trace saved=%d rows=%u overflow=%u file=%ls; recorder OFF",okay,count,overflow.load(),path.c_str());
}
DWORD WINAPI Worker(void*) {
    SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
    while(WaitForSingleObject(wake,INFINITE)==WAIT_OBJECT_0) {
        Reset();++captureNumber;Log("Frame trace recording %u ms in memory; no per-frame file I/O or GPU queries",captureMs);
        collecting.store(true,std::memory_order_release);const auto until=GetTickCount64()+captureMs;
        while(GetTickCount64()<until)Sleep(20);
        collecting.store(false,std::memory_order_release);
        while(producers.load(std::memory_order_acquire))Sleep(1);
        Save();busy.store(false,std::memory_order_release);
    }
    return 0;
}
}
bool Initialize() {
    if(wake)return true;
    wake=CreateEventW(nullptr,FALSE,FALSE,nullptr);auto thread=wake?CreateThread(nullptr,0,Worker,nullptr,0,nullptr):nullptr;
    if(!thread){if(wake)CloseHandle(wake);wake=nullptr;return false;}CloseHandle(thread);return true;
}
void Request() {
    bool idle{};if(!wake||!busy.compare_exchange_strong(idle,true)){Log("Frame trace unavailable or previous capture still running");return;}
    SetEvent(wake);
}
void Mark(uint64_t pair,Stage stage) {
    Guard guard;if(!guard.accepted)return;
    if(auto slot=Find(pair))slot->ticks[static_cast<unsigned>(stage)].store(Tick(),std::memory_order_relaxed);
}
void Metadata(uint64_t pair,uint64_t frame,int64_t period,unsigned flags) {
    Guard guard;if(!guard.accepted)return;
    if(auto slot=Find(pair)){if(frame)slot->frame.store(frame,std::memory_order_relaxed);if(period)slot->period.store(period,std::memory_order_relaxed);slot->flags.fetch_or(flags,std::memory_order_relaxed);}
}
void Shadow(uint64_t pair,ShadowDecision decision) {
    Guard guard;if(!guard.accepted)return;
    if(auto slot=Find(pair))slot->shadow.store(static_cast<unsigned>(decision),std::memory_order_relaxed);
}
}
