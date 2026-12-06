#include "GcPacing.h"
#include "GcPacingPolicy.h"
#include "GcBindings.h"
#include "Log.h"
#include <MinHook.h>
#include <atomic>
#include <array>
#include <cstring>

namespace gcpacing {namespace {
uintptr_t base{};
uint64_t frequency{},lastStarted=UINT64_MAX,cooldownUntil{};
std::atomic<bool> available{},enabled{};
bool allowed{};Forecast forecast;
thread_local bool scheduled{},renderingEyes{};
SliceApi api;bool(*disabled)(){};void(*startCollection)(){};void(*originalCollect)(int){};
std::atomic<uint64_t> naturalCollections{},renderCollections{},scheduledCollections{},naturalMax{},scheduledMax{},attempts{},completed{},overruns{},lastBudget{},lastCost{},declinedBudget{},declinedPressure{};
template<class T>T Read(uintptr_t rva){return *reinterpret_cast<const volatile T*>(base+rva);}
uint64_t Tick(){LARGE_INTEGER value{};QueryPerformanceCounter(&value);return value.QuadPart;}
uint64_t Ns(uint64_t ticks){return ticks/frequency*1'000'000'000+(ticks%frequency)*1'000'000'000/frequency;}
void Maximum(std::atomic<uint64_t>& value,uint64_t sample){auto prior=value.load();while(sample>prior&&!value.compare_exchange_weak(prior,sample)){};}
Pressure Snapshot(){
    using namespace binding;
    const auto generation=Read<uint64_t>(Generation),thresholdGen=Read<uint64_t>(ThresholdGeneration);
    const auto mark=Read<uint32_t>(MarkState),requested=Read<uint32_t>(StartRequested),manual=Read<uint32_t>(ManualMode);
    const auto threshold=Read<uint64_t>(Threshold),heap=Read<uint64_t>(HeapSize),trigger=Read<uint64_t>(HeapTrigger);
    Pressure value{generation,threshold,AdjustedAllocation(Read<uint64_t>(Allocated),Read<uint64_t>(Dropped),Read<uint64_t>(Freed),Read<uint64_t>(FinalizerFreed),Read<uint64_t>(Finalized),Read<uint64_t>(Unmanaged),Read<uint64_t>(PriorUnmanaged)),
        thresholdGen==generation&&trigger!=0,mark!=0||requested!=0,manual!=0,heap>=trigger};
    if(generation!=Read<uint64_t>(Generation)||mark!=Read<uint32_t>(MarkState)||requested!=Read<uint32_t>(StartRequested))return {};
    return value;
}
void Collect(int blocks){
    if(!available){originalCollect(blocks);return;}
    const auto generation=Read<uint64_t>(binding::Generation),begin=Tick();
    originalCollect(blocks);
    const auto cost=Ns(Tick()-begin);
    if(generation!=Read<uint64_t>(binding::Generation)){
        if(scheduled){++scheduledCollections;Maximum(scheduledMax,cost);}
        else{++naturalCollections;Maximum(naturalMax,cost);if(renderingEyes)++renderCollections;}
    }
}
bool Data(uintptr_t rva,size_t size,HMODULE assembly){
    MEMORY_BASIC_INFORMATION memory{};
    return VirtualQuery(reinterpret_cast<void*>(base+rva),&memory,sizeof(memory))&&memory.AllocationBase==assembly&&memory.State==MEM_COMMIT&&!(memory.Protect&PAGE_GUARD)&&(memory.Protect&(PAGE_READWRITE|PAGE_WRITECOPY))&&base+rva+size<=reinterpret_cast<uintptr_t>(memory.BaseAddress)+memory.RegionSize;
}
void* Bind(HMODULE assembly,const char* name,uintptr_t rva,const unsigned char* prefix){
    auto address=GetProcAddress(assembly,name);return reinterpret_cast<uintptr_t>(address)==base+rva&&!memcmp(address,prefix,16)?address:nullptr;
}
}
bool Install(){
    using namespace binding;
    auto assembly=GetModuleHandleW(L"GameAssembly.dll");if(!assembly)return false;base=reinterpret_cast<uintptr_t>(assembly);
    auto dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(assembly);if(dos->e_magic!=IMAGE_DOS_SIGNATURE||dos->e_lfanew<0||dos->e_lfanew>4096)return false;
    auto pe=reinterpret_cast<const IMAGE_NT_HEADERS64*>(base+dos->e_lfanew);
    if(pe->Signature!=IMAGE_NT_SIGNATURE||pe->FileHeader.TimeDateStamp!=Timestamp||pe->OptionalHeader.SizeOfImage!=ImageSize)return false;
    api={reinterpret_cast<decltype(api.incremental)>(Bind(assembly,"il2cpp_gc_is_incremental",IncrementalRva,IncrementalPrefix)),reinterpret_cast<decltype(api.read)>(Bind(assembly,"il2cpp_gc_get_max_time_slice_ns",ReadSliceRva,ReadSlicePrefix)),reinterpret_cast<decltype(api.write)>(Bind(assembly,"il2cpp_gc_set_max_time_slice_ns",WriteSliceRva,WriteSlicePrefix))};
    disabled=reinterpret_cast<decltype(disabled)>(Bind(assembly,"il2cpp_gc_is_disabled",DisabledRva,DisabledPrefix));
    startCollection=reinterpret_cast<decltype(startCollection)>(Bind(assembly,"il2cpp_gc_start_incremental_collection",StartRva,StartPrefix));
    const uintptr_t words[]{Generation,ThresholdGeneration,Threshold,Allocated,Dropped,Freed,Unmanaged,FinalizerFreed,PriorUnmanaged,Finalized,HeapTrigger,HeapSize};
    for(auto offset:words)if(!Data(offset,8,assembly))return false;
    for(auto offset:{StartRequested,ManualMode,MarkState})if(!Data(offset,4,assembly))return false;
    auto collect=reinterpret_cast<void*>(base+CollectInnerRva);auto should=reinterpret_cast<void*>(base+ShouldCollectRva);
    if(!api.incremental||!api.read||!api.write||!disabled||!startCollection||memcmp(collect,CollectInnerPrefix,16)||memcmp(should,ShouldCollectPrefix,16)){Log("Pre-wait GC unavailable: exact-build export/code guards failed");return false;}
    LARGE_INTEGER clock{};QueryPerformanceFrequency(&clock);if(clock.QuadPart<=0||clock.QuadPart>1'000'000'000)return false;frequency=clock.QuadPart;
    const auto created=MH_CreateHook(collect,&Collect,reinterpret_cast<void**>(&originalCollect));
    const auto hooked=created==MH_OK?MH_EnableHook(collect):MH_ERROR_NOT_CREATED;
    available=created==MH_OK&&hooked==MH_OK;
    enabled=GetPrivateProfileIntW(L"Performance",L"PrewaitGC",0,(modulePath.parent_path()/L"AmerzoneVR.ini").c_str())!=0;
    Log("Pre-wait GC requested=%d available=%d hooks=%d/%d incremental=%d nativeSliceNs=%llu (Alt+F12 compares; native automatic collection retained)",enabled.load(),available.load(),created,hooked,api.incremental(),api.read());
    return available;
}
void Context(bool next){if(next!=allowed)forecast.Reset();allowed=next;}
void BeforeWait(bool focused){
    if(!available||!enabled||!allowed||!focused||!api.incremental()||disabled())return;
    const auto now=Ns(Tick());if(now<cooldownUntil)return;
    const auto budget=forecast.Budget(now);if(!budget){++declinedBudget;return;}
    const auto pressure=Snapshot();if(!pressure.NearDue(lastStarted)){++declinedPressure;return;}
    const auto nativeSlice=api.read();if(!nativeSlice||nativeSlice>10'000'000)return;
    const auto markBudget=std::min(nativeSlice,budget-PreparationNs);
    SliceScope slice(api,markBudget);
    if(api.read()>markBudget)return;
    const auto latest=Snapshot();if(disabled()||!api.incremental()||latest.generation!=pressure.generation||!latest.NearDue(lastStarted))return;
    lastStarted=latest.generation;++attempts;lastBudget=budget;
    const auto begin=Tick();
    struct Restore{bool prior=scheduled;~Restore(){scheduled=prior;}}restore;scheduled=true;
    startCollection();
    const auto end=Tick(),cost=Ns(end-begin);lastCost=cost;
    if(latest.generation!=Read<uint64_t>(binding::Generation)&&!Read<uint32_t>(binding::MarkState))++completed;
    if(cost>budget+250'000){++overruns;cooldownUntil=Ns(end)+250'000'000;}
}
void ObserveWait(uint64_t startTicks,uint64_t endTicks,int64_t displayTime,int64_t period,bool renderable){if(!available||displayTime<0||period<=0)return;forecast.Observe(Ns(startTicks),Ns(endTicks),static_cast<uint64_t>(displayTime),static_cast<uint64_t>(period),renderable);}
void EyeRendering(bool active){renderingEyes=active;}
void Toggle(){if(!available){Log("Pre-wait GC comparison unavailable: exact-build guards did not pass");return;}enabled=!enabled.load();forecast.Reset();Log("Alt+F12 pre-wait GC=%d (near-due cycles in predicted XR wait)",enabled.load());}
void Report(){Log("Pre-wait GC enabled=%d available=%d attempts=%llu completed=%llu natural=%llu inEyeRender=%llu scheduled=%llu maxNaturalNs=%llu maxScheduledNs=%llu lastBudgetNs=%llu lastCostNs=%llu overruns=%llu budgetDeclines=%llu pressureDeclines=%llu",enabled.load(),available.load(),attempts.load(),completed.load(),naturalCollections.load(),renderCollections.load(),scheduledCollections.load(),naturalMax.load(),scheduledMax.load(),lastBudget.load(),lastCost.load(),overruns.load(),declinedBudget.load(),declinedPressure.load());}
}
