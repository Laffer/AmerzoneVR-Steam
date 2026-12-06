#include "../src/Log.cpp"
#include <cassert>
#include <chrono>
#include <fstream>
#include <iterator>
#include <semaphore>
#include <string>
#include <thread>
int main() {
    LogWriter log;log.path=std::filesystem::current_path()/(L"AsyncLogFixture-"+std::to_wstring(GetCurrentProcessId())+L".log");
    log.wake=CreateEventW(nullptr,FALSE,FALSE,nullptr);assert(log.wake);writer.store(&log);asyncEnabled=true;
    std::binary_semaphore stalled{0},resume{0},done{0};
    Log("before slow write");
    std::thread consumer([&] {
        assert(WaitForSingleObject(log.wake,1000)==WAIT_OBJECT_0);
        const auto first=log.queue.Take();
        {
            std::lock_guard disk(diskMutex);stalled.release();resume.acquire();
            assert(first.find("] before slow write\n")!=std::string_view::npos);
        }
        WriteBatch(log);
    });
    assert(stalled.try_acquire_for(std::chrono::seconds(1)));
    std::thread producer([&] {
        Log("frame %u with %ls",72u,L"two eyes");const std::string longMessage(3000,'x');
        for(int i=0;i<65;++i)Log("%s",longMessage.c_str());done.release();
    });
    const bool noDiskWait=done.try_acquire_for(std::chrono::seconds(1));resume.release();producer.join();consumer.join();assert(noDiskWait);
    Log("queue recovered");WriteBatch(log);
    {
        std::ifstream f(log.path,std::ios::binary);std::string contents((std::istreambuf_iterator<char>(f)),{});
        assert(contents.find("] frame 72 with two eyes\n")!=std::string::npos);
        assert(contents.find("] Log queue dropped ")!=std::string::npos);
        assert(contents.find("] queue recovered\n")!=std::string::npos);
        assert(contents.find(std::string(3000,'x'))==std::string::npos&&contents.back()=='\n');
    }
    ToggleAsyncLogging();assert(!asyncEnabled);ToggleAsyncLogging();assert(asyncEnabled);WriteBatch(log);
    writer.store(nullptr);CloseHandle(log.wake);std::filesystem::remove(log.path);
    const auto folder=log.path.parent_path()/log.path.stem();std::filesystem::create_directory(folder);modulePath=folder/L"Fixture.dll";
    assert(StartLogWriter());Log("production worker startup");
    bool written{};const auto deadline=GetTickCount64()+2000;
    while(!written&&GetTickCount64()<deadline){std::ifstream input(folder/L"AmerzoneVR.log");std::string line;while(std::getline(input,line))if(line.ends_with("] production worker startup"))written=true;Sleep(5);}
    assert(written);std::filesystem::remove(folder/L"AmerzoneVR.log");std::filesystem::remove(folder);
    puts("PASS: blocked disk worker cannot block async producers; bounded overflow/truncation/recovery, ON/OFF and production worker output.");return 0;
}
