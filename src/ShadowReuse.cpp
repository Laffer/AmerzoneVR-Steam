#include "ShadowReuse.h"
#include "ShadowReusePolicy.h"
#include "Il2Cpp.h"
#include "FrameTrace.h"
#include <MinHook.h>
#include <atomic>

namespace shadowreuse {namespace {
using Manager=void(*)(void*,void*,const void*,void*,const void*,void*,void*);
using Maps=uint64_t(*)(void*,void*,const void*,const void*,const void*,void*,void*);
Manager managerOriginal{};Maps mapsOriginal{};
bool installed{},enabled{},stored{},firstComplete{};
std::atomic<bool> active{};
std::atomic<DWORD> owner{};void* owned[2]{};uint64_t pair{},frame{};
thread_local int currentEye=-1;thread_local void* currentCascade{};
AtlasKey cached{};
uint64_t nativeCalls{},reused{},firstStored{},ineligible{},invalidations{},completed{},notComplete{};
std::array<uint64_t,6> declined{};
template<class T>T Read(const void* p,size_t offset) {T value{};memcpy(&value,static_cast<const char*>(p)+offset,sizeof(value));return value;}
bool Field(void* cls,const char* name,const char* type,size_t offset) {
    auto f=cls?il::class_get_field_from_name(cls,name):nullptr;
    return f&&il::field_get_offset(f)==offset&&(!type||il::Type(il::field_get_type(f))==type);
}
bool Capture(void* atlas,void* graph,const void* culling,const void* globals,const void* settings,AtlasKey& key) {
    if(!atlas||atlas!=currentCascade||!graph||!culling||!globals||!settings||!Read<bool>(atlas,0x89)||Read<bool>(atlas,0x88)||Read<int>(atlas,0x78)!=0)return false;
    auto debug=Read<void*>(atlas,0x28);if(!debug||Read<bool>(debug,0x48))return false;
    auto list=Read<void*>(atlas,0x10);if(!list)return false;
    static void* verifiedList{};auto cls=static_cast<il::Object*>(list)->klass;
    if(cls!=verifiedList) {
        if(!Field(cls,"_items","UnityEngine.Rendering.HighDefinition.HDShadowRequest[]",0x10)||!Field(cls,"_size","System.Int32",0x18))return false;
        verifiedList=cls;
    }
    key.count=Read<int>(list,0x18);auto array=Read<il::Array*>(list,0x10);
    if(key.count<1||key.count>4||!array||array->length<static_cast<uintptr_t>(key.count))return false;
    key.atlas=reinterpret_cast<uintptr_t>(atlas);key.graph=reinterpret_cast<uintptr_t>(graph);key.pair=pair;key.frame=frame;
    key.output=Read<uint64_t>(atlas,0x8c);key.width=Read<int>(atlas,0x18);key.height=Read<int>(atlas,0x1c);
    if(!key.output||key.width<=0||key.height<=0||key.width>16384||key.height>16384)return false;
    key.culling=Read<decltype(key.culling)>(culling,0);key.settings=Read<decltype(key.settings)>(settings,0);
    key.position=Read<decltype(key.position)>(globals,0x2c0);key.lightLayers=Read<uint32_t>(globals,0x61c);
    memcpy(key.timeAndTaa.data(),static_cast<const char*>(globals)+0x450,key.timeAndTaa.size());
    for(int i=0;i<key.count;++i) {
        auto request=array->items[i];if(!request||Read<int>(request,0x1a4)!=0||Read<bool>(request,0x2e0)||Read<bool>(request,0x3b5))return false;
        auto planes=Read<il::Array*>(request,0x198);if(!planes||planes->length!=6)return false;
        auto& r=key.cascades[i];
        r.view=Read<decltype(r.view)>(request,0x10);r.projection=Read<decltype(r.projection)>(request,0x50);
        r.viewport=Read<decltype(r.viewport)>(request,0x170);r.split=Read<decltype(r.split)>(request,0x1ac);r.planes=Read<decltype(r.planes)>(planes->items,0);
        r.light=Read<int>(request,0x1a8);r.index=Read<int>(request,0x1a0);r.projectionType=Read<int>(request,0x110);r.slope=Read<float>(request,0x2b0);r.zClip=Read<bool>(request,0x190);
    }
    return true;
}
void ManagerPass(void* manager,void* graph,const void* globals,void* camera,const void* culling,void* result,void* method) {
    struct Restore {int eye=currentEye;void* atlas=currentCascade;~Restore(){currentEye=eye;currentCascade=atlas;}} restore;
    currentEye=-1;currentCascade=nullptr;
    if(active&&GetCurrentThreadId()==owner&&camera) {
        auto nativeCamera=Read<void*>(camera,0x38);
        for(int i=0;i<2;++i)if(nativeCamera==owned[i]) {currentEye=i;currentCascade=Read<void*>(manager,0xa0);}
    }
    if(active&&GetCurrentThreadId()==owner&&currentEye<0&&stored){stored=false;++invalidations;}
    managerOriginal(manager,graph,globals,camera,culling,result,method);
}
uint64_t MapsPass(void* atlas,void* graph,const void* culling,const void* globals,const void* settings,void* name,void* method) {
    if(!active||GetCurrentThreadId()!=owner)return mapsOriginal(atlas,graph,culling,globals,settings,name,method);
    // Any intervening native write to the retained atlas invalidates the pair.
    if(stored&&atlas==reinterpret_cast<void*>(cached.atlas)&&currentEye<0) {stored=false;++invalidations;}
    AtlasKey next{};bool eligible=Capture(atlas,graph,culling,globals,settings,next);
    if(eligible&&currentEye==1&&stored) {
        if(!firstComplete)++notComplete;
        auto match=Compare(cached,next,firstComplete);
        if(match==Match::Yes&&Read<uint64_t>(atlas,0x94)==cached.output) {frametrace::Shadow(pair,frametrace::ShadowDecision::Reused);++reused;return cached.output;}
        frametrace::Shadow(pair,static_cast<frametrace::ShadowDecision>(match==Match::Yes?2:static_cast<unsigned>(match)+1));
        ++declined[match==Match::Yes?static_cast<unsigned>(Match::Identity):static_cast<unsigned>(match)];
    } else if(!eligible&&atlas==currentCascade){++ineligible;if(currentEye==1)frametrace::Shadow(pair,frametrace::ShadowDecision::Ineligible);}
    else if(eligible&&currentEye==1&&!stored)frametrace::Shadow(pair,frametrace::ShadowDecision::NoFirstEye);
    ++nativeCalls;
    auto output=mapsOriginal(atlas,graph,culling,globals,settings,name,method);
    if(eligible&&currentEye==0&&output==next.output&&Read<uint64_t>(atlas,0x94)==output) {cached=next;stored=true;firstComplete=false;++firstStored;}
    // A mismatched right-eye request renders natively; it cannot become a
    // first-eye producer and is never carried into a subsequent Unity frame.
    return output;
}
bool Guard(void*& managerPointer,void*& mapsPointer) {
    constexpr auto ns="UnityEngine.Rendering.HighDefinition";
    auto manager=il::Class(ns,"HDShadowManager"),atlas=il::Class(ns,"HDShadowAtlas"),request=il::Class(ns,"HDShadowRequest"),camera=il::Class(ns,"HDCamera"),debug=il::Class(ns,"LightingDebugSettings"),global=il::Class(ns,"ShaderVariablesGlobal");
    auto culling=il::Class("UnityEngine.Rendering","CullingResults"),split=il::Class("UnityEngine.Rendering","ShadowSplitData"),settings=il::Class(ns,"FrameSettings"),texture=il::Class("UnityEngine.Experimental.Rendering.RenderGraphModule","TextureHandle");uint32_t align{};
    bool good=culling&&split&&settings&&texture&&global&&il::class_value_size(culling,&align)==16&&il::class_value_size(split,&align)==252&&il::class_value_size(settings,&align)==64&&il::class_value_size(texture,&align)==8&&il::class_value_size(global,&align)==0xb70;
    struct F {void* cls;const char* name;const char* type;size_t offset;};
    const F fields[]={
        {camera,"camera","UnityEngine.Camera",0x38},{manager,"m_CascadeAtlas","UnityEngine.Rendering.HighDefinition.HDDynamicShadowAtlas",0xa0},
        {atlas,"m_ShadowRequests",nullptr,0x10},{atlas,"<width>k__BackingField","System.Int32",0x18},{atlas,"<height>k__BackingField","System.Int32",0x1c},{atlas,"m_LightingDebugSettings","UnityEngine.Rendering.HighDefinition.LightingDebugSettings",0x28},{debug,"clearShadowAtlas","System.Boolean",0x48},
        {atlas,"m_BlurAlgorithm","UnityEngine.Rendering.HighDefinition.HDShadowAtlas.BlurAlgorithm",0x78},{atlas,"m_IsACacheForShadows","System.Boolean",0x88},{atlas,"m_UseSharedTexture","System.Boolean",0x89},{atlas,"m_Output","UnityEngine.Experimental.Rendering.RenderGraphModule.TextureHandle",0x8c},{atlas,"m_ShadowMapOutput","UnityEngine.Experimental.Rendering.RenderGraphModule.TextureHandle",0x94},
        {request,"view","UnityEngine.Matrix4x4",0x10},{request,"deviceProjectionYFlip","UnityEngine.Matrix4x4",0x50},{request,"projectionType","UnityEngine.Rendering.BatchCullingProjectionType",0x110},{request,"dynamicAtlasViewport","UnityEngine.Rect",0x170},{request,"zClip","System.Boolean",0x190},{request,"frustumPlanes","UnityEngine.Vector4[]",0x198},
        {request,"shadowIndex","System.Int32",0x1a0},{request,"shadowMapType","UnityEngine.Rendering.HighDefinition.ShadowMapType",0x1a4},{request,"lightIndex","System.Int32",0x1a8},{request,"splitData","UnityEngine.Rendering.ShadowSplitData",0x1ac},{request,"slopeBias","System.Single",0x2b0},{request,"shouldUseCachedShadowData","System.Boolean",0x2e0},{request,"isMixedCached","System.Boolean",0x3b5},
        {global,"_WorldSpaceCameraPos_Internal","UnityEngine.Vector4",0x2d0},{global,"_TaaFrameInfo","UnityEngine.Vector4",0x460},{global,"_Time","UnityEngine.Vector4",0x480},{global,"_EnableLightLayers","System.UInt32",0x62c}};
    for(auto& f:fields)good=Field(f.cls,f.name,f.type,f.offset)&&good;
    auto mm=il::Exact(manager,"RenderShadows",{"UnityEngine.Experimental.Rendering.RenderGraphModule.RenderGraph","UnityEngine.Rendering.HighDefinition.ShaderVariablesGlobal&","UnityEngine.Rendering.HighDefinition.HDCamera","UnityEngine.Rendering.CullingResults","UnityEngine.Rendering.HighDefinition.ShadowResult&"});
    auto sm=il::Exact(atlas,"RenderShadowMaps",{"UnityEngine.Experimental.Rendering.RenderGraphModule.RenderGraph","UnityEngine.Rendering.CullingResults","UnityEngine.Rendering.HighDefinition.ShaderVariablesGlobal&","UnityEngine.Rendering.HighDefinition.FrameSettings","System.String"});
    managerPointer=il::Pointer(mm);mapsPointer=il::Pointer(sm);
    const auto assembly=reinterpret_cast<uintptr_t>(GetModuleHandleW(L"GameAssembly.dll"));
    constexpr uint8_t managerPrefix[]{0x48,0x89,0x74,0x24,0x18,0x55,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x48,0x8d,0xac};
    // Generated from the exact GameAssembly image, not a neighboring Unity build.
    constexpr uint8_t mapsPrefix[]{0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x18,0x48,0x89,0x7c,0x24,0x20,0x41};
    return good&&reinterpret_cast<uintptr_t>(managerPointer)==assembly+0x29545e0&&reinterpret_cast<uintptr_t>(mapsPointer)==assembly+0x294a790&&il::Type(il::method_get_return_type(mm))=="System.Void"&&il::Type(il::method_get_return_type(sm))=="UnityEngine.Experimental.Rendering.RenderGraphModule.TextureHandle"&&!(il::method_get_flags(mm,nullptr)&0x10)&&!(il::method_get_flags(sm,nullptr)&0x10)&&!memcmp(managerPointer,managerPrefix,sizeof(managerPrefix))&&!memcmp(mapsPointer,mapsPrefix,sizeof(mapsPrefix));
}
}
bool Install() {
    auto ini=modulePath.parent_path()/L"AmerzoneVR.ini";enabled=GetPrivateProfileIntW(L"Performance",L"ReuseDirectionalShadows",0,ini.c_str())!=0;
    Log("Directional same-frame shadow reuse requested=%d",enabled);if(!enabled)return false;
    void *m{},*s{};if(!Guard(m,s)) {enabled=false;Log("Directional shadow reuse refused metadata/native ABI guard");return false;}
    auto a=MH_CreateHook(m,reinterpret_cast<void*>(&ManagerPass),reinterpret_cast<void**>(&managerOriginal));auto b=MH_CreateHook(s,reinterpret_cast<void*>(&MapsPass),reinterpret_cast<void**>(&mapsOriginal));
    auto c=a==MH_OK&&b==MH_OK?MH_EnableHook(s):MH_UNKNOWN;auto d=c==MH_OK?MH_EnableHook(m):MH_UNKNOWN;
    installed=a==MH_OK&&b==MH_OK&&c==MH_OK&&d==MH_OK;
    // Keep disabled trampolines resident if installation was only partial:
    // another thread may already have fetched an original forwarding target.
    if(!installed) {if(a==MH_OK)MH_DisableHook(m);if(b==MH_OK)MH_DisableHook(s);enabled=false;}
    Log("Directional shadow reuse installed=%d hooks=%d/%d/%d/%d (Ctrl+End compares; fallback on mismatch)",installed,a,b,c,d);return installed;
}
void Begin(void* left,void* right,uint64_t nextPair,uint64_t nextFrame,bool commonShadows) {
    stored=firstComplete=false;currentEye=-1;currentCascade=nullptr;owner=GetCurrentThreadId();owned[0]=left;owned[1]=right;pair=nextPair;frame=nextFrame;active=installed&&enabled&&commonShadows;
}
void CompleteEye(void* camera) {if(active&&GetCurrentThreadId()==owner&&camera==owned[0]&&stored){firstComplete=true;++completed;}}
void End() {active=stored=firstComplete=false;currentEye=-1;currentCascade=nullptr;}
void Toggle() {if(installed){enabled=!enabled;stored=firstComplete=false;Log("Ctrl+End directional same-frame shadow reuse=%d",enabled);}else Log("Directional shadow reuse unavailable");}
void Report() {if(installed)Log("Directional shadow reuse enabled=%d native=%llu first=%llu completed=%llu reused=%llu ineligible=%llu invalidated=%llu notComplete=%llu declines=(identity:%llu settings:%llu requests:%llu matrix:%llu planes:%llu)",enabled,nativeCalls,firstStored,completed,reused,ineligible,invalidations,notComplete,declined[1],declined[2],declined[3],declined[4],declined[5]);}
}
