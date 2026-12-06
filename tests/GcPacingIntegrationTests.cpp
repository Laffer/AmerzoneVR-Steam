#include <windows.h>
#include <cassert>
#include <cstdint>
#include <vector>
static uint64_t fixtureTicks=1'000'000'000;
static BOOL WINAPI FixtureCounter(LARGE_INTEGER* value){value->QuadPart=fixtureTicks;return TRUE;}
#define QueryPerformanceCounter FixtureCounter
#include "../src/GcPacing.cpp"
#undef QueryPerformanceCounter

namespace {
uint64_t sliceNs=5'000'000;bool incremental=true,blocked{},finish=true;
unsigned starts{},writes{};int forwardedBlocks{};
bool Incremental(){return incremental;}bool Disabled(){return blocked;}
uint64_t ReadSlice(){return sliceNs;}void WriteSlice(uint64_t value){sliceNs=value;++writes;}
template<class T>void Store(uintptr_t offset,T value){memcpy(reinterpret_cast<void*>(gcpacing::base+offset),&value,sizeof(value));}
void NativeCollect(int blocks){
    forwardedBlocks=blocks;fixtureTicks+=3'434'000;
    if(finish){Store<uint64_t>(gcpacing::binding::Generation,gcpacing::Read<uint64_t>(gcpacing::binding::Generation)+1);Store<uint32_t>(gcpacing::binding::MarkState,0);}
    else Store<uint32_t>(gcpacing::binding::MarkState,1);
}
void Start(){assert(gcpacing::scheduled&&!gcpacing::renderingEyes&&sliceNs<=3'200'000);++starts;gcpacing::Collect(-7);}
void Prepare(uint64_t generation){
    using namespace gcpacing;
    Store<uint64_t>(binding::Generation,generation);Store<uint64_t>(binding::ThresholdGeneration,generation);
    Store<uint64_t>(binding::Threshold,45'396'614);Store<uint64_t>(binding::Allocated,45'396'614-3*1024*1024);
    Store<uint64_t>(binding::HeapSize,366'665'728);Store<uint64_t>(binding::HeapTrigger,438'241'466);
    Store<uint32_t>(binding::MarkState,0);Store<uint32_t>(binding::ManualMode,0);Store<uint32_t>(binding::StartRequested,0);
    forecast.wake=fixtureTicks-3'000'000;forecast.wait=6'000'000;forecast.period=11'111'111;forecast.stable=2;
}
}
int main(){
    using namespace gcpacing;
    std::vector<uint8_t> nativeImage(binding::ImageSize);
    base=reinterpret_cast<uintptr_t>(nativeImage.data());frequency=1'000'000'000;
    available=true;enabled=true;allowed=true;api={&Incremental,&ReadSlice,&WriteSlice};disabled=&Disabled;
    startCollection=&Start;originalCollect=&NativeCollect;
    Prepare(182);BeforeWait(true);
    assert(starts==1&&forwardedBlocks==-7&&attempts==1&&completed==1&&scheduledCollections==1&&naturalCollections==0);
    assert(lastBudget==4'000'000&&lastCost==3'434'000&&scheduledMax==3'434'000&&overruns==0);
    assert(!scheduled&&sliceNs==5'000'000&&writes==2); // Native limit restored after the early call.
    Prepare(182);BeforeWait(true);assert(starts==1); // One attempt per generation.
    for(unsigned reason=0;reason<7;++reason){
        Prepare(183);available=true;enabled=true;allowed=true;incremental=true;blocked=false;
        if(reason==0)available=false;if(reason==1)enabled=false;if(reason==2)allowed=false;
        if(reason==3)incremental=false;if(reason==4)blocked=true;if(reason==5)forecast.stable=0;
        BeforeWait(reason!=6);assert(starts==1);
    }
    available=true;enabled=true;allowed=true;incremental=true;blocked=false;
    Prepare(183);finish=false;BeforeWait(true);
    assert(starts==2&&attempts==2&&completed==1&&Read<uint32_t>(binding::MarkState)==1);
    Prepare(183);BeforeWait(true);assert(starts==2); // Unfinished early start cannot be repeatedly forced.
    Prepare(184);finish=true;EyeRendering(true);Collect(23);EyeRendering(false);
    assert(forwardedBlocks==23&&naturalCollections==1&&renderCollections==1&&naturalMax==3'434'000);
    const auto cycles=Read<uint64_t>(binding::Generation);
    available=false;Collect(-19);assert(forwardedBlocks==-19&&Read<uint64_t>(binding::Generation)==cycles+1);
    assert(naturalCollections==1); // Unavailable observer is an exact passthrough.
    puts("PASS: native pressure reads and signed collector forwarding; 3.434ms cycle placed in a 4ms wait slot; time limit restored; once-per-generation and all skip gates; unfinished starts not repeated; natural eye-render collection still executes.");
}
