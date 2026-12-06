#include "Log.h"
#include <array>
#include <atomic>
#include <cstring>
#include <new>
#include <string_view>
#include <utility>
#include <algorithm>

namespace {
class LogQueue {
    struct Batch {std::array<char,64*1024> bytes;size_t used{};};
    Batch batches[2]{};unsigned pending{};SRWLOCK lock=SRWLOCK_INIT;
    std::atomic<unsigned> dropped{};
public:
    bool Push(std::string_view entry) {
        if(!TryAcquireSRWLockExclusive(&lock)){dropped.fetch_add(1,std::memory_order_relaxed);return false;}
        auto& batch=batches[pending];bool wake{};
        if(entry.size()<=batch.bytes.size()-batch.used){wake=batch.used==0;memcpy(batch.bytes.data()+batch.used,entry.data(),entry.size());batch.used+=entry.size();}
        else dropped.fetch_add(1,std::memory_order_relaxed);
        ReleaseSRWLockExclusive(&lock);return wake;
    }
    std::string_view Take() {
        AcquireSRWLockExclusive(&lock);auto& batch=batches[pending];pending^=1;batches[pending].used=0;ReleaseSRWLockExclusive(&lock);
        return {batch.bytes.data(),batch.used};
    }
    unsigned TakeDropped(){return dropped.exchange(0,std::memory_order_relaxed);}
};
struct LogWriter {HANDLE wake{};std::filesystem::path path;LogQueue queue;};
std::atomic<LogWriter*> writer{};
std::atomic<bool> asyncEnabled{true};
std::mutex diskMutex;
void WriteBatch(LogWriter& log) {
    const auto batch=log.queue.Take();const auto dropped=log.queue.TakeDropped();if(batch.empty()&&!dropped)return;
    // Only the worker takes this mutex during normal asynchronous logging.
    std::lock_guard lock(diskMutex);FILE* file{};if(_wfopen_s(&file,log.path.c_str(),L"ab"))return;
    fwrite(batch.data(),1,batch.size(),file);
    if(dropped)fprintf(file,"[%llu tid=%lu] Log queue dropped %u records\n",GetTickCount64(),GetCurrentThreadId(),dropped);
    fclose(file);
}
DWORD WINAPI WriteLogs(void* context) {
    auto& log=*static_cast<LogWriter*>(context);SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
    while(WaitForSingleObject(log.wake,INFINITE)==WAIT_OBJECT_0){Sleep(20);WriteBatch(log);}return 0;
}
}
bool StartLogWriter() {
    if(writer.load(std::memory_order_acquire))return true;
    auto path=modulePath.parent_path()/L"AmerzoneVR.log";
    auto log=new(std::nothrow) LogWriter{nullptr,std::move(path),{}};if(!log)return false;
    log->wake=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    auto thread=log->wake?CreateThread(nullptr,0,WriteLogs,log,0,nullptr):nullptr;
    if(!thread){if(log->wake)CloseHandle(log->wake);delete log;return false;}
    CloseHandle(thread);writer.store(log,std::memory_order_release);
    asyncEnabled=GetPrivateProfileIntW(L"Performance",L"AsyncLogging",1,(modulePath.parent_path()/L"AmerzoneVR.ini").c_str())!=0;
    return true;
}
void ToggleAsyncLogging(){const bool next=!asyncEnabled.load();asyncEnabled=next;Log("Ctrl+Delete asynchronous logging=%d (1=worker writes, 0=synchronous comparison)",next);}
void Log(const char* format,...) {
    char entry[2048];const auto prefix=snprintf(entry,sizeof(entry),"[%llu tid=%lu] ",GetTickCount64(),GetCurrentThreadId());
    if(prefix<0||static_cast<size_t>(prefix)>=sizeof(entry)-1)return;
    const auto capacity=sizeof(entry)-static_cast<size_t>(prefix)-1;
    va_list args;va_start(args,format);const auto count=vsnprintf(entry+prefix,capacity,format,args);va_end(args);if(count<0)return;
    const auto end=static_cast<size_t>(prefix)+std::min(static_cast<size_t>(count),capacity-1);entry[end]='\n';
    auto log=writer.load(std::memory_order_acquire);
    if(log&&asyncEnabled.load(std::memory_order_relaxed)){if(log->queue.Push({entry,end+1}))SetEvent(log->wake);return;}
    // Startup failure and the explicit OFF comparison preserve the old logger.
    std::lock_guard lock(diskMutex);FILE* file{};auto path=log?log->path:modulePath.parent_path()/L"AmerzoneVR.log";
    if(!_wfopen_s(&file,path.c_str(),L"ab")){fwrite(entry,1,end+1,file);fclose(file);}
}
