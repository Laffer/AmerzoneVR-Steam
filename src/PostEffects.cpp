#include "PostEffects.h"
#include "Il2Cpp.h"
#include <MinHook.h>
#include <atomic>
#include <array>

namespace postfx { namespace {
using TextureHandle = uint64_t;
using DepthOfFieldPass = TextureHandle(*)(void*, void*, void*, TextureHandle,
    TextureHandle, TextureHandle, TextureHandle, TextureHandle, TextureHandle, void*);
DepthOfFieldPass originalDoF{};
void* frameSetting{};
std::atomic<bool> disabled{true};
bool installed{};
std::atomic<uint64_t> calls{}, suppressed{};

using BeginPostProcessFrame = void(*)(void*, void*, void*, void*, void*);
BeginPostProcessFrame originalBegin{};
struct ExtraEffect {
    const char* fieldName;
    const wchar_t* iniKey;
    size_t offset;
    void* field{};
    bool requested{true};
};
std::array<ExtraEffect,7> extraEffects{{
    {"m_MotionBlurFS", L"DisableMotionBlur", 0x36aa},
    {"m_BloomFS", L"DisableBloom", 0x36ac},
    {"m_LensFlareDataDataDrivenFS", L"DisableLensFlare", 0x36ad},
    {"m_ChromaticAberrationFS", L"DisableChromaticAberration", 0x36ae},
    {"m_LensDistortionFS", L"DisableLensDistortion", 0x36af},
    {"m_VignetteFS", L"DisableVignette", 0x36b0},
    {"m_FilmGrainFS", L"DisableFilmGrain", 0x36b3},
}};
std::atomic<bool> disableExtra{true};
bool extraInstalled{};
std::atomic<uint64_t> refreshCalls{};
std::array<std::atomic<uint64_t>,7> extraSuppressed{};
std::atomic<unsigned> lastNativeMask{}, lastEffectiveMask{};

void BeginPostProcess(void* pipeline, void* cmd, void* camera, void* instance, void* info) {
    originalBegin(pipeline, cmd, camera, instance, info);
    // HDRP has just refreshed these flags from this camera's frame settings.
    // Keep its exposure/resource/DLSS setup, then select the native disabled
    // branches before graph construction. The next camera refreshes them again.
    const bool remove = disableExtra.load(std::memory_order_relaxed);
    unsigned native{}, effective{};
    for (size_t i=0; i<extraEffects.size(); ++i) {
        bool value{};
        il::field_get_value(pipeline, extraEffects[i].field, &value);
        if (value) native |= 1u << i;
        if (remove && extraEffects[i].requested && value) {
            bool no=false;
            il::field_set_value(pipeline, extraEffects[i].field, &no);
            ++extraSuppressed[i];
        } else if (value) effective |= 1u << i;
    }
    lastNativeMask = native;
    lastEffectiveMask = effective;
    ++refreshCalls;
}

bool InstallExtraEffects(void* pipeline, const std::filesystem::path& ini) {
    bool fieldsValid = pipeline != nullptr;
    for (auto& effect : extraEffects) {
        effect.requested = GetPrivateProfileIntW(L"Effects", effect.iniKey, 1, ini.c_str()) != 0;
        effect.field = pipeline ? il::class_get_field_from_name(pipeline, effect.fieldName) : nullptr;
        fieldsValid &= effect.field && il::Type(il::field_get_type(effect.field)) == "System.Boolean"
            && il::field_get_offset(effect.field) == effect.offset;
    }
    auto method = il::Exact(pipeline, "BeginPostProcessFrame", {
        "UnityEngine.Rendering.CommandBuffer",
        "UnityEngine.Rendering.HighDefinition.HDCamera",
        "UnityEngine.Rendering.HighDefinition.HDRenderPipeline"});
    auto address = il::Pointer(method);
    constexpr std::array<uint8_t,16> prologue{
        0x48,0x8b,0xc4,0x4c,0x89,0x40,0x18,0x48,
        0x89,0x50,0x10,0x48,0x89,0x48,0x08,0x53};
    const bool valid = fieldsValid && address
        && (uintptr_t)address == (uintptr_t)GetModuleHandleW(L"GameAssembly.dll") + 0x27bfa10
        && il::Type(il::method_get_return_type(method)) == "System.Void"
        && !(il::method_get_flags(method, nullptr) & 0x10)
        && !std::memcmp(address, prologue.data(), prologue.size());
    if (!valid) {
        Log("Extra post effects removal unavailable: exact-build refresh/field ABI check failed");
        return false;
    }
    auto created = MH_CreateHook(address, &BeginPostProcess, (void**)&originalBegin);
    auto enabled = created == MH_OK ? MH_EnableHook(address) : MH_ERROR_NOT_CREATED;
    extraInstalled = created == MH_OK && enabled == MH_OK;
    unsigned requested{};
    for (size_t i=0; i<extraEffects.size(); ++i) if (extraEffects[i].requested) requested |= 1u << i;
    Log("Extra post effects removal available=%d hook=%d/%d refresh=%p requestedMask=0x%x (bits: motionBlur,bloom,lensFlare,chromaticAberration,lensDistortion,vignette,filmGrain; Ctrl+PageDown compares)",
        extraInstalled, created, enabled, address, requested);
    return extraInstalled;
}

TextureHandle DepthOfField(void* pipeline, void* graph, void* camera,
    TextureHandle depth, TextureHandle motion, TextureHandle depthMips,
    TextureHandle source, TextureHandle depthMsaa, TextureHandle stencil, void* info) {
    ++calls;
    if (!disabled.load(std::memory_order_relaxed))
        return originalDoF(pipeline, graph, camera, depth, motion, depthMips,
            source, depthMsaa, stencil, info);

    // Use HDRP's disabled branch before it allocates CoC/blur render-graph work.
    // Calling the original preserves its native post-DoF TAA history cleanup.
    // Restore the camera's frame flag afterwards; volume settings stay native.
    bool previous{}, no=false;
    il::field_get_value(pipeline, frameSetting, &previous);
    il::field_set_value(pipeline, frameSetting, &no);
    auto result = originalDoF(pipeline, graph, camera, depth, motion, depthMips,
        source, depthMsaa, stencil, info);
    il::field_set_value(pipeline, frameSetting, &previous);
    if (previous) ++suppressed;
    return result;
}
} // namespace

bool Install() {
    auto ini = modulePath.parent_path()/L"AmerzoneVR.ini";
    disabled = GetPrivateProfileIntW(L"Effects", L"DisableDepthOfField", 1, ini.c_str()) != 0;
    auto pipeline = il::Class("UnityEngine.Rendering.HighDefinition", "HDRenderPipeline");
    InstallExtraEffects(pipeline, ini);
    auto handle = il::Class("UnityEngine.Experimental.Rendering.RenderGraphModule", "TextureHandle");
    frameSetting = pipeline ? il::class_get_field_from_name(pipeline, "m_DepthOfFieldFS") : nullptr;
    auto method = il::Exact(pipeline, "DepthOfFieldPass", {
        "UnityEngine.Experimental.Rendering.RenderGraphModule.RenderGraph",
        "UnityEngine.Rendering.HighDefinition.HDCamera",
        "UnityEngine.Experimental.Rendering.RenderGraphModule.TextureHandle",
        "UnityEngine.Experimental.Rendering.RenderGraphModule.TextureHandle",
        "UnityEngine.Experimental.Rendering.RenderGraphModule.TextureHandle",
        "UnityEngine.Experimental.Rendering.RenderGraphModule.TextureHandle",
        "UnityEngine.Experimental.Rendering.RenderGraphModule.TextureHandle",
        "UnityEngine.Experimental.Rendering.RenderGraphModule.TextureHandle"});
    auto address = il::Pointer(method);
    uint32_t alignment{};
    constexpr std::array<uint8_t,16> prologue{
        0x48,0x8b,0xc4,0x4c,0x89,0x48,0x20,0x4c,
        0x89,0x40,0x18,0x48,0x89,0x50,0x10,0x48};
    bool valid = handle && il::class_value_size(handle, &alignment) == sizeof(TextureHandle)
        && frameSetting && il::Type(il::field_get_type(frameSetting)) == "System.Boolean"
        && il::field_get_offset(frameSetting) == 0x36a9
        && address && (uintptr_t)address == (uintptr_t)GetModuleHandleW(L"GameAssembly.dll") + 0x27d8bd0
        && il::Type(il::method_get_return_type(method)) == "UnityEngine.Experimental.Rendering.RenderGraphModule.TextureHandle"
        && !(il::method_get_flags(method, nullptr) & 0x10)
        && !std::memcmp(address, prologue.data(), prologue.size());
    if (!valid) {
        Log("Depth of field removal unavailable: exact-build method/field ABI check failed requested=%d", disabled.load());
        return extraInstalled;
    }
    auto created = MH_CreateHook(address, &DepthOfField, (void**)&originalDoF);
    auto enabled = created == MH_OK ? MH_EnableHook(address) : MH_ERROR_NOT_CREATED;
    installed = created == MH_OK && enabled == MH_OK;
    Log("Depth of field removal requested=%d available=%d hook=%d/%d pass=%p flagOffset=0x36a9 (Ctrl+F8 compares; applies with DLSS ON/OFF and F3)",
        disabled.load(), installed, created, enabled, address);
    return installed || extraInstalled;
}

void ToggleDepthOfField() {
    if (!installed) { Log("Depth of field comparison unavailable: hook not installed"); return; }
    disabled = !disabled.load(std::memory_order_relaxed);
    Log("Ctrl+F8 depth of field disabled=%d (1=removed, 0=native effect)", disabled.load());
}
bool EffectDisabled(int index){return index==0?disabled.load():index>0&&index<=7&&disableExtra.load()&&extraEffects[index-1].requested;}
void SetEffectDisabled(int index,bool value){
    if(index==0){disabled=value;return;}
    if(index>0&&index<=7){extraEffects[index-1].requested=value;disableExtra=true;}
}

void ToggleExtraEffects() {
    if (!extraInstalled) { Log("Extra post effects comparison unavailable: hook not installed"); return; }
    disableExtra = !disableExtra.load(std::memory_order_relaxed);
    Log("Ctrl+PageDown extra post effects removal=%d (1=INI-selected effects removed, 0=native effects; DoF remains independently controlled)", disableExtra.load());
}

void Report() {
    Log("Depth of field disabled=%d available=%d nativeCalls=%llu suppressed=%llu",
        disabled.load(), installed, calls.load(), suppressed.load());
    Log("Extra post effects removal=%d available=%d cameraRefreshes=%llu lastNativeMask=0x%x lastEffectiveMask=0x%x suppressed=(motionBlur:%llu bloom:%llu lensFlare:%llu chromaticAberration:%llu lensDistortion:%llu vignette:%llu filmGrain:%llu)",
        disableExtra.load(), extraInstalled, refreshCalls.load(), lastNativeMask.load(), lastEffectiveMask.load(),
        extraSuppressed[0].load(), extraSuppressed[1].load(), extraSuppressed[2].load(),
        extraSuppressed[3].load(), extraSuppressed[4].load(), extraSuppressed[5].load(), extraSuppressed[6].load());
}
} // namespace postfx
