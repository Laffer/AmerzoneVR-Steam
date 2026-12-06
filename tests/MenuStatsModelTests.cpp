#include "MenuStatsModel.h"
#include <cassert>
#include <cstdio>
#include <limits>
bool Near(double a,double b){return std::abs(a-b)<.00001;}
int main(){
    using namespace menustats;Model model;assert(!model.Value().cpuValid&&!model.Value().gpuValid&&!model.Value().fpsValid);
    model.State(true,false,1000);const auto epoch=model.Epoch();
    model.Cpu(4);model.Cpu(6);model.Gpu(3,epoch);model.Gpu(5,epoch);
    model.Present(1000,true);for(int i=1;i<=25;++i)model.Present(1000+i*10,true);
    auto value=model.Value();assert(value.fpsValid&&Near(value.fps,100)&&Near(value.frameMs,10));
    assert(value.cpuValid&&Near(value.cpuMs,5)&&value.gpuValid&&Near(value.gpuMs,4));
    auto revision=value.revision;model.Present(1260,true);assert(model.Value().revision==revision);
    model.State(false,false,1270);assert(!model.Value().fpsValid&&!model.Value().cpuValid&&!model.Value().gpuValid);
    model.Cpu(100);model.Gpu(100,epoch);model.Present(1600,true);assert(!model.Value().fpsValid);
    model.State(true,false,2000);auto newer=model.Epoch();assert(newer!=epoch);
    model.Gpu(99,epoch);model.Cpu(std::numeric_limits<double>::quiet_NaN());model.Cpu(-1);model.Cpu(3000);
    model.Present(2000,true);model.Present(2250,true);value=model.Value();
    assert(value.fpsValid&&Near(value.fps,4)&&!value.cpuValid&&!value.gpuValid);
    // A missed app submission lengthens the next successful interval; it must
    // not silently report the headset refresh rate across the miss.
    model.State(true,true,3000);assert(model.Epoch()!=newer);
    model.Present(3000,true);model.Present(3125,false);model.Present(3250,true);
    assert(Near(model.Value().fps,4)&&Near(model.Value().frameMs,250));
    // Zero-data windows and GPU query failures show '--', never invented 0ms.
    model.State(false,true,3300);model.State(true,true,4000);model.Present(4300,false);
    assert(!model.Value().fpsValid&&!model.Value().gpuValid&&!model.Value().cpuValid);
    double ms{};assert(TimestampMilliseconds(100,5100,1000000,false,ms)&&Near(ms,5));
    assert(!TimestampMilliseconds(100,5100,1000000,true,ms));assert(!TimestampMilliseconds(100,5100,0,false,ms));
    assert(!TimestampMilliseconds(5100,100,1000000,false,ms));
    puts("PASS actual submitted FPS/window means, missed-frame cadence, CPU/GPU separation, missing-data flags, menu/F3 epoch resets, stale GPU/invalid sample rejection and disjoint timestamp conversion.");
}
