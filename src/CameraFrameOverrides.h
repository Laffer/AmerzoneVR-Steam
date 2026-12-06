#pragma once
#include <cstdint>

namespace cameraframes {
// Unboxed HDRP14 FrameSettings, validated against IL2CPP before use.
struct Settings { uint64_t bits[2]; uint8_t values[48]; };
struct Mask { uint64_t bits[2]; };
static_assert(sizeof(Settings)==64 && sizeof(Mask)==16);
inline void DisableDecals(Settings& settings,Mask& mask,bool& custom) {
    // A camera without custom settings may retain inactive serialized override
    // bits. Do not activate those when adding our one feature override.
    if(!custom) mask={};
    settings.bits[0] &= ~(uint64_t(1)<<12); // FrameSettingsField.Decals
    settings.bits[1] &= ~(uint64_t(1)<<(96-64)); // DecalLayers, dependent on Decals
    mask.bits[0] |= uint64_t(1)<<12;
    mask.bits[1] |= uint64_t(1)<<(96-64);
    custom=true;
}
}
