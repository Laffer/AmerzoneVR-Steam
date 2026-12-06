#pragma once
#include "Log.h"
#include <array>
#include <algorithm>
namespace performance {
inline double Now(){LARGE_INTEGER value{};QueryPerformanceCounter(&value);static double frequency=[](){LARGE_INTEGER f{};QueryPerformanceFrequency(&f);return (double)f.QuadPart;}();return value.QuadPart*1000.0/frequency;}
struct Frame {
    double start=Now(),mark=start;std::array<double,4> elapsed{};
    void End(unsigned stage){auto now=Now();elapsed[stage]=now-mark;mark=now;}
};
struct Report {
    bool enabled=true;int mode=-1;unsigned samples{};double total{},maximum{};std::array<double,4> sum{};uint64_t until{};
    void Add(const Frame& frame,bool mirror,int desktopCount){
        if(!enabled)return;int next=mirror?1:0;if(mode!=next){*this={};mode=next;until=GetTickCount64()+5000;}
        ++samples;for(unsigned i=0;i<4;++i)sum[i]+=frame.elapsed[i];double duration=frame.mark-frame.start;total+=duration;maximum=std::max(maximum,duration);
        if(GetTickCount64()<until)return;
        Log("Performance mode=%s samples=%u desktopWorldCameras=%d xrWaitWall_ms=%.4f setupWall_ms=%.4f hdrpWall_ms=%.4f uiWall_ms=%.4f callbackWall_ms=%.4f maxCallbackWall_ms=%.4f",mirror?"eye-mirror":"original-desktop",samples,desktopCount,sum[0]/samples,sum[1]/samples,sum[2]/samples,sum[3]/samples,total/samples,maximum);
        samples=0;total=maximum=0;sum={};until=GetTickCount64()+5000;
    }
};
}
