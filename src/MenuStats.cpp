#include "MenuStats.h"
#include "MenuGpuTimer.h"
#include "VRSettings.h"
#include "Performance.h"
#include <mutex>
#include <atomic>
namespace menustats {namespace {
Model model;std::mutex mutex;GpuTimer gpu;
std::atomic<uint64_t> epoch{};bool wasOpen{};
void __stdcall BeginGpu(int pair){gpu.Begin(uint32_t(pair),epoch.load());}
}
void Graphics(ID3D11Device* device,ID3D11DeviceContext* context){gpu.Graphics(device,context);}
bool BeginMain(uint64_t pair,bool render,bool screen,void(*issueEvent)(void*,int)){
    const bool open=vrsettings::Open();if(!open&&!wasOpen)return false;
    {std::lock_guard lock(mutex);model.State(open,screen,performance::Now());epoch=model.Epoch();}
    wasOpen=open;
    if(open&&render&&issueEvent&&pair%4==0)issueEvent(reinterpret_cast<void*>(&BeginGpu),int(uint32_t(pair)));
    return open;
}
void CpuRender(double milliseconds){std::lock_guard lock(mutex);model.Cpu(milliseconds);}
void EndGpu(uint64_t pair,bool valid){
    gpu.End(uint32_t(pair),valid);
    gpu.Poll([](uint32_t,uint64_t generation,double ms){std::lock_guard lock(mutex);model.Gpu(ms,generation);});
}
void Presented(bool submitted){if(!vrsettings::Open())return;std::lock_guard lock(mutex);model.Present(performance::Now(),submitted);}
Snapshot Read(){std::lock_guard lock(mutex);return model.Value();}
}
