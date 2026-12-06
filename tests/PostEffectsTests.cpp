#include "../src/PostEffects.cpp"
#include <cassert>
#include <vector>

namespace {
constexpr std::array<size_t,7> offsets{0x36aa,0x36ac,0x36ad,0x36ae,0x36af,0x36b0,0x36b3};
std::array<void*,5> expectedArgs{};
unsigned nativeMask{};
bool refreshed{};
unsigned nativeRefreshes{}, nativeDoFCalls{}, disabledDoFCalls{};
std::vector<uint8_t> nativeSnapshot;

void GetField(void* object, void* field, void* value) {
    assert(refreshed); // No cached flag is read until the native camera refresh completes.
    std::memcpy(value, static_cast<uint8_t*>(object) + (uintptr_t)field - 1, sizeof(bool));
}
void SetField(void* object, void* field, void* value) {
    assert(refreshed);
    std::memcpy(static_cast<uint8_t*>(object) + (uintptr_t)field - 1, value, sizeof(bool));
}
__declspec(noinline) void NativeBegin(void* pipeline, void* cmd, void* camera, void* instance, void* info) {
    const std::array<void*,5> actual{pipeline,cmd,camera,instance,info};
    assert(actual == expectedArgs); // Includes the fifth, stack-passed MethodInfo argument.
    auto bytes = static_cast<uint8_t*>(pipeline);
    for (size_t i=0; i<offsets.size(); ++i) bytes[offsets[i]] = (nativeMask >> i) & 1;
    nativeSnapshot.assign(bytes, bytes + 0x3700);
    refreshed=true;
    ++nativeRefreshes;
}
__declspec(noinline) uint64_t NativeDoF(void* pipeline, void* graph, void* camera,
    uint64_t depth, uint64_t motion, uint64_t depthMips, uint64_t source,
    uint64_t depthMsaa, uint64_t stencil, void* info) {
    assert(pipeline==expectedArgs[0] && graph==expectedArgs[1] && camera==expectedArgs[2] && info==expectedArgs[4]);
    assert(depth==11 && motion==22 && depthMips==33 && source==44 && depthMsaa==55 && stencil==66);
    ++nativeDoFCalls; // Native history/TAA housekeeping must still execute.
    if (!static_cast<uint8_t*>(pipeline)[0x36a9]) ++disabledDoFCalls;
    return 0xfedcba9876543210ull;
}
}

int main() {
    using namespace postfx;
    il::field_get_value=&GetField;
    il::field_set_value=&SetField;
    originalBegin=&NativeBegin;
    originalDoF=&NativeDoF;
    frameSetting=reinterpret_cast<void*>(0x36a9+1);
    for (size_t i=0; i<offsets.size(); ++i) {
        assert(extraEffects[i].offset==offsets[i]);
        extraEffects[i].field=reinterpret_cast<void*>(offsets[i]+1);
    }
    std::array<std::vector<uint8_t>,2> pipelines{std::vector<uint8_t>(0x3700,0x5a),std::vector<uint8_t>(0x3700,0xa5)};
    uintptr_t cmd{}, camera{}, instance{}, method{};
    unsigned sequence{};
    for (unsigned requested=0; requested<128; ++requested) {
        for (auto mask : {0u, 0x7fu, 0x55u}) {
            for (bool remove : {true,false}) {
                auto& bytes=pipelines[sequence++%2];
                expectedArgs={bytes.data(),&cmd,&camera,&instance,&method};
                nativeMask=mask;
                refreshed=false;
                disableExtra=remove;
                for (size_t i=0; i<offsets.size(); ++i) extraEffects[i].requested=(requested & (1u<<i))!=0;
                BeginPostProcess(expectedArgs[0],expectedArgs[1],expectedArgs[2],expectedArgs[3],expectedArgs[4]);
                auto expected=nativeSnapshot;
                if (remove) for (size_t i=0; i<offsets.size(); ++i) if (requested & (1u<<i)) expected[offsets[i]]=0;
                assert(bytes==expected); // Exposure, grading, AA, DLSS and every adjacent byte are untouched.
                assert(lastNativeMask==mask && lastEffectiveMask==(remove ? (mask & ~requested) : mask));
            }
        }
    }
    assert(nativeRefreshes==768 && refreshCalls==nativeRefreshes);
    // The existing DoF wrapper must still call the native disabled branch, restore
    // the camera's flag and pass its original output through without narrowing.
    for (bool native : {false,true}) for (bool remove : {false,true}) {
        auto bytes=static_cast<uint8_t*>(expectedArgs[0]);
        bytes[0x36a9]=native;
        disabled=remove;
        auto result=DepthOfField(expectedArgs[0],expectedArgs[1],expectedArgs[2],11,22,33,44,55,66,expectedArgs[4]);
        assert(result==0xfedcba9876543210ull && bytes[0x36a9]==static_cast<uint8_t>(native));
    }
    assert(nativeDoFCalls==4 && disabledDoFCalls==3);
    puts("PASS: native refresh and full argument forwarding; every effect selection; per-camera refresh/toggle restoration; all neighboring pipeline bytes preserved; existing DoF native cleanup/output preserved.");
}
