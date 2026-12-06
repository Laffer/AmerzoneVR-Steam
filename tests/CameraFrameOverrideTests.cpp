#include "CameraFrameOverrides.h"
#include <cassert>
#include <cstring>
#include <cstdio>
int main(){
    using namespace cameraframes;
    Settings source{};source.bits[0]=0x123456789abcdef0;source.bits[1]=0xfedcba9876543210;
    for(int i=0;i<48;++i)source.values[i]=static_cast<uint8_t>(i*3);
    const auto original=source;
    Mask inactive{{UINT64_MAX,UINT64_MAX}};
    bool custom=false;auto eye=source;DisableDecals(eye,inactive,custom);
    // Activating a native camera's disabled custom settings must not enable
    // serialized overrides for unrelated lighting, LOD, MSAA or motion fields.
    assert(custom&&inactive.bits[0]==(uint64_t(1)<<12)&&inactive.bits[1]==(uint64_t(1)<<32));
    assert(!std::memcmp(eye.values,source.values,48));
    assert(((eye.bits[0]^source.bits[0])&~(uint64_t(1)<<12))==0);
    assert(((eye.bits[1]^source.bits[1])&~(uint64_t(1)<<32))==0);
    Mask enabledMask{{0x8000000000000001,0x20}};const auto originalMask=enabledMask;
    custom=true;eye=source;DisableDecals(eye,enabledMask,custom);
    assert((enabledMask.bits[0]&originalMask.bits[0])==originalMask.bits[0]);
    assert((enabledMask.bits[1]&originalMask.bits[1])==originalMask.bits[1]);
    // The source remains authoritative for OFF and for new camera nodes.
    assert(!std::memcmp(&source,&original,sizeof(source)));
    eye=source;enabledMask=originalMask;custom=false;
    assert(!std::memcmp(&eye,&original,sizeof(eye))&&!custom);
    puts("Camera override isolation and inactive serialized mask regression passed.");
}
