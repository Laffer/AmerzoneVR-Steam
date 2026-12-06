#pragma once
#include <cmath>
#include <cstdint>
namespace menustats {
struct Snapshot {
    uint64_t revision{};double fps{},frameMs{},cpuMs{},gpuMs{};bool fpsValid{},cpuValid{},gpuValid{};
};
class Model {
    struct Average {double sum{};unsigned count{};void Add(double x){if(std::isfinite(x)&&x>=0&&x<2000){sum+=x;++count;}}};
    bool active{},screen{};uint64_t epoch{};double publishAt{},lastPresent{},intervalSum{};unsigned intervals{};
    Average cpu,gpu;Snapshot value;
public:
    uint64_t Epoch()const{return epoch;}
    const Snapshot& Value()const{return value;}
    void State(bool open,bool virtualScreen,double now){
        if(active==open&&(!open||screen==virtualScreen))return;
        active=open;screen=virtualScreen;++epoch;publishAt=now;lastPresent=0;intervalSum=0;intervals=0;cpu={};gpu={};
        const auto revision=value.revision+1;value={};value.revision=revision;
    }
    void Cpu(double ms){if(active)cpu.Add(ms);}
    void Gpu(double ms,uint64_t sampleEpoch){if(active&&sampleEpoch==epoch)gpu.Add(ms);}
    void Present(double now,bool submitted){
        if(!active||!std::isfinite(now))return;
        if(submitted){
            if(lastPresent>0&&now>lastPresent&&now-lastPresent<2000){intervalSum+=now-lastPresent;++intervals;}
            lastPresent=now;
        }
        if(now-publishAt<250)return;
        value.fpsValid=intervals>0&&intervalSum>0;value.frameMs=value.fpsValid?intervalSum/intervals:0;
        value.fps=value.fpsValid?1000/value.frameMs:0;
        value.cpuValid=cpu.count!=0;value.cpuMs=cpu.count?cpu.sum/cpu.count:0;
        value.gpuValid=gpu.count!=0;value.gpuMs=gpu.count?gpu.sum/gpu.count:0;
        ++value.revision;publishAt=now;intervalSum=0;intervals=0;cpu={};gpu={};
    }
};
inline bool TimestampMilliseconds(uint64_t begin,uint64_t end,uint64_t frequency,bool disjoint,double& ms){
    if(disjoint||!frequency||end<begin)return false;
    ms=double(end-begin)*1000/double(frequency);return std::isfinite(ms)&&ms>=0&&ms<2000;
}
}
