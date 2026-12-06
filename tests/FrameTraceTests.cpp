#include "../src/FrameTrace.cpp"
#include <cassert>
#include <iterator>
#include <thread>
int main() {
    using namespace frametrace;
    Reset();collecting=false;Mark(7,Stage::MainBegin);assert(slots[7].pair==0);
    collecting=true;
    {
        MainScope frame(7,101,true);Metadata(7,0,11111111,Focused);
        std::thread graphics([]{Mark(7,Stage::QueueMarker);Mark(7,Stage::DeliveryBegin);Metadata(7,0,0,ShouldRender|StereoSubmitted);Mark(7,Stage::EndFrameDone);});
        Mark(7,Stage::HdrpDone);Shadow(7,ShadowDecision::Identity);graphics.join();
    }
    collecting=false;assert(!producers&&slots[7].pair==7&&slots[7].frame==101&&slots[7].period==11111111);
    assert(slots[7].flags==(Focused|ShouldRender|StereoSubmitted|Dlss));
    assert(slots[7].shadow==static_cast<unsigned>(ShadowDecision::Identity));
    assert(slots[7].ticks[static_cast<unsigned>(Stage::MainDone)]>slots[7].ticks[static_cast<unsigned>(Stage::MainBegin)]);
    assert(slots[7].ticks[static_cast<unsigned>(Stage::QueueMarker)]);
    collecting=true;Mark(7+capacity,Stage::MainBegin);collecting=false;assert(overflow==1&&slots[7].pair==7);
    const auto folder=std::filesystem::current_path()/(L"FrameTraceFixture-"+std::to_wstring(GetCurrentProcessId()));
    std::filesystem::create_directory(folder);modulePath=folder/L"Fixture.dll";captureMs=150;
    assert(Initialize());Request();auto deadline=GetTickCount64()+2000;
    while(!collecting&&GetTickCount64()<deadline)Sleep(1);assert(collecting&&busy);
    {MainScope frame(41,201,false);Mark(41,Stage::SetupDone);Mark(41,Stage::HdrpDone);Metadata(41,0,11111111,Focused|ShouldRender|StereoSubmitted);}
    Request(); // Active capture must not restart or overwrite its buffer.
    deadline=GetTickCount64()+2000;while(busy&&GetTickCount64()<deadline)Sleep(1);assert(!busy&&!collecting&&captureNumber==1);
    auto output=OutputPath();std::ifstream input(output);std::string contents((std::istreambuf_iterator<char>(input)),{});input.close();
    assert(contents.find("overflow=0")!=std::string::npos&&contents.find("41,201,11111111,7,")!=std::string::npos);
    assert(contents.find("pair,unity_frame")!=std::string::npos&&contents.find("40,201,")==std::string::npos);
    Mark(43,Stage::MainBegin);assert(slots[43].pair==0);
    std::filesystem::remove(output);std::filesystem::remove(folder/L"AmerzoneVR.log");std::filesystem::remove(folder);
    puts("PASS: concurrent pair/thread timestamps and flags, bounded overflow, inactive zero recording, automatic timeout/save and repeat-request exclusion.");return 0;
}
