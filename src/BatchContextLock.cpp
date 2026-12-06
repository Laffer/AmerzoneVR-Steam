#include "BatchContextLock.h"
#include "ContextBatchScope.h"
#include "Log.h"
#include <MinHook.h>
#include <wrl/client.h>
#include <atomic>
#include <cstring>

namespace batchlocks {
namespace {
Microsoft::WRL::ComPtr<ID3D11Multithread> protection;
std::atomic<bool> enabled{},available{};
std::atomic<bool> stateEnabled{},stateAvailable{};
DWORD owner{};
uint64_t lockedBatches{},nativeBatches{};
uint64_t lockedTargets{},nativeTargets{},lockedShaders{},nativeShaders{},lockedTextures{},nativeTextures{};
std::atomic<uint64_t> otherThread{};
std::atomic<uint64_t> stateOtherThread{};
// Exact Unity PDB symbol:
// ?DrawBuffersBatchMode@GfxDeviceD3D11Base@@UEAAXAEBUGfxBatchHeader@@@Z
// virtual void (this, const GfxBatchHeader&). Header remains opaque and intact.
void (*originalBatch)(void*,const void*);
void (*originalTargets)(void*,const void*);
void (*originalShaders)(void*,const void*,const void*,const void*);
void (*originalTextures)(void*,int,int,const void*);
void DrawBatch(void* self,const void* header) {
    if(GetCurrentThreadId()!=owner) { ++otherThread; originalBatch(self,header); return; }
    if(!enabled.load(std::memory_order_relaxed)) { ++nativeBatches; originalBatch(self,header); return; }
    ++lockedBatches;
    contextbatch::Scope lock(protection.Get());
    originalBatch(self,header);
}
// Exact PDB types: void(this,const GfxRenderTargetSetup&);
// void(this,GpuProgram*const*,const GpuProgramParameters*const*,const uint8_t*const*);
// void(this,ShaderType,int,const GfxTextureParam*). Opaque native inputs are
// forwarded untouched; all arguments are pointer or 32-bit integer ABI values.
void Targets(void* self,const void* setup) {
    if(GetCurrentThreadId()!=owner){++stateOtherThread;originalTargets(self,setup);return;}
    if(!stateEnabled.load(std::memory_order_relaxed)){++nativeTargets;originalTargets(self,setup);return;}
    ++lockedTargets;contextbatch::Scope lock(protection.Get());originalTargets(self,setup);
}
void Shaders(void* self,const void* programs,const void* parameters,const void* masks) {
    if(GetCurrentThreadId()!=owner){++stateOtherThread;originalShaders(self,programs,parameters,masks);return;}
    if(!stateEnabled.load(std::memory_order_relaxed)){++nativeShaders;originalShaders(self,programs,parameters,masks);return;}
    ++lockedShaders;contextbatch::Scope lock(protection.Get());originalShaders(self,programs,parameters,masks);
}
void Textures(void* self,int shader,int count,const void* parameters) {
    if(GetCurrentThreadId()!=owner){++stateOtherThread;originalTextures(self,shader,count,parameters);return;}
    if(!stateEnabled.load(std::memory_order_relaxed)){++nativeTextures;originalTextures(self,shader,count,parameters);return;}
    ++lockedTextures;contextbatch::Scope lock(protection.Get());originalTextures(self,shader,count,parameters);
}
bool InstallStateGroups(unsigned char* unity) {
    // PDB-derived exact Unity2022.3.49f1 D3D11 entries. These native state
    // groups do not include the worker dispatcher, queue waits or Present.
    constexpr unsigned char targetPrefix[]{0x48,0x8b,0xc4,0x48,0x89,0x58,0x10,0x48,0x89,0x68,0x18,0x48,0x89,0x70,0x20,0x57};
    constexpr unsigned char shaderPrefix[]{0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57};
    // The texture prologue has a separate unwind entry; signature and full
    // 0x1a3-byte routine were checked, including the native fast-return branch.
    constexpr unsigned char texturePrefix[]{0x45,0x85,0xc0,0x0f,0x8e,0x99,0x01,0x00,0x00,0x4c,0x8b,0xdc,0x41,0x54,0x41,0x55};
    void* targets[]{unity+0x900940,unity+0x8ff7f0,unity+0x8ff230};
    const unsigned char* prefixes[]{targetPrefix,shaderPrefix,texturePrefix};
    void* detours[]{reinterpret_cast<void*>(&Targets),reinterpret_cast<void*>(&Shaders),reinterpret_cast<void*>(&Textures)};
    void** originals[]{reinterpret_cast<void**>(&originalTargets),reinterpret_cast<void**>(&originalShaders),reinterpret_cast<void**>(&originalTextures)};
    for(unsigned i=0;i<3;++i)if(memcmp(targets[i],prefixes[i],16)){Log("State-group locks refused prefix mismatch index=%u",i);return false;}
    unsigned created{};
    for(;created<3;++created)if(MH_CreateHook(targets[created],detours[created],originals[created])!=MH_OK)break;
    if(created!=3){for(unsigned i=0;i<created;++i)MH_RemoveHook(targets[i]);Log("State-group locks refused create index=%u",created);return false;}
    bool queued=true;for(auto target:targets)queued=(MH_QueueEnableHook(target)==MH_OK)&&queued;
    const bool installed=queued&&MH_ApplyQueued()==MH_OK;
    if(!installed){for(auto target:targets){MH_QueueDisableHook(target);MH_DisableHook(target);}MH_ApplyQueued();Log("State-group locks unavailable; native state setup retained");return false;}
    stateEnabled=true;stateAvailable.store(true,std::memory_order_release);return true;
}
}
bool Install(ID3D11DeviceContext* context) {
    if(available) return true;
    auto ini=modulePath.parent_path()/L"AmerzoneVR.ini";
    // Opt-in installs the hook. Disabled default never adds an engine detour.
    const bool requested=GetPrivateProfileIntW(L"Performance",L"BatchContextLocks",0,ini.c_str())!=0;
    Log("Draw-batch context locks requested=%d",requested);
    if(!requested || !context || context->GetType()!=D3D11_DEVICE_CONTEXT_IMMEDIATE) return false;
    if(FAILED(context->QueryInterface(IID_PPV_ARGS(&protection))) || !protection->GetMultithreadProtected()) {
        Log("Draw-batch locks unavailable: native multithread protection must stay enabled"); protection.Reset(); return false;
    }
    auto unity=reinterpret_cast<unsigned char*>(GetModuleHandleW(L"UnityPlayer.dll"));
    // Exact-build launcher hash plus PDB-derived address and native prefix.
    // Complete 0xa07-byte function inspected offline: consumes a batch header,
    // submits its state/draw loop, returns. No Unity worker-queue wait enclosed.
    constexpr unsigned char prefix[]{0x48,0x89,0x54,0x24,0x10,0x48,0x89,0x4c,0x24,0x08,0x53,0x55,0x56,0x57,0x41,0x54};
    auto target=unity?unity+0x8f9040:nullptr;
    if(!target || memcmp(target,prefix,sizeof(prefix))) { Log("Draw-batch locks refused Unity function prefix mismatch"); protection.Reset(); return false; }
    owner=GetCurrentThreadId();
    auto created=MH_CreateHook(target,reinterpret_cast<void*>(&DrawBatch),reinterpret_cast<void**>(&originalBatch));
    auto installed=created==MH_OK?MH_EnableHook(target):MH_ERROR_NOT_CREATED;
    if(installed!=MH_OK) { if(created==MH_OK) MH_RemoveHook(target); protection.Reset(); Log("Draw-batch locks hook failed=%d/%d",created,installed); return false; }
    enabled=true; available.store(true,std::memory_order_release);
    Log("Draw-batch locks ready=1 enabled=1 protection=1 owner=%lu (Ctrl+Home compares; original draw packets preserved)",owner);
    const bool stateRequested=GetPrivateProfileIntW(L"Performance",L"StateContextLocks",0,ini.c_str())!=0;
    const bool stateReady=stateRequested&&InstallStateGroups(unity);
    Log("State-group context locks requested=%d available=%d enabled=%d protection=%d owner=%lu (Alt+Home compares)",stateRequested,stateReady,stateEnabled.load(),protection->GetMultithreadProtected(),owner);
    return true;
}
void Toggle() {
    if(!available.load(std::memory_order_acquire)) { Log("Draw-batch context lock comparison unavailable"); return; }
    const bool next=!enabled.load(); enabled=next;
    Log("Ctrl+Home draw-batch context locks=%d; D3D11 multithread protection remains enabled",next);
}
void Report() {
    if(!available || GetCurrentThreadId()!=owner) return;
    Log("Draw-batch locks enabled=%d locked=%llu native=%llu otherThread=%llu protection=%d",enabled.load(),lockedBatches,nativeBatches,otherThread.load(),protection->GetMultithreadProtected());
    if(stateAvailable)Log("State-group locks enabled=%d targets=%llu/%llu shaders=%llu/%llu textures=%llu/%llu otherThread=%llu protection=%d",stateEnabled.load(),lockedTargets,nativeTargets,lockedShaders,nativeShaders,lockedTextures,nativeTextures,stateOtherThread.load(),protection->GetMultithreadProtected());
}
void ToggleStateGroups() {
    if(!stateAvailable.load(std::memory_order_acquire)){Log("State-group lock comparison unavailable");return;}
    const bool next=!stateEnabled.load();stateEnabled=next;Log("Alt+Home state-group context locks=%d; D3D11 multithread protection remains enabled",next);
}
}
