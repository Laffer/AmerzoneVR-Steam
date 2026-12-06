#include "ShadowCulling.h"
#include "ShadowProperties.h"
#include "SharedVisibility.h"
#include "CommonLayerDistances.h"
#include "Il2Cpp.h"
#include "VRMath.h"
#include <MinHook.h>
#include <array>
#include <algorithm>
namespace shadowcull {namespace {
using GetParameters=bool(*)(void*,bool,void*,int);
using NativeCull=void(*)(void*,void*,void*);
using Directional=bool(*)(void*,int,int,int,const Vec3*,int,float,Matrix*,Matrix*,void*);
GetParameters original{};NativeCull nativeCull{};Directional directional{};
std::array<uint8_t,ParameterSize> common{};
void* eyes[2]{};int cameraIDs[2]{};void* cullingPointers[2]{};
bool installed{},active{},observing{};DWORD owner{};unsigned patched[2]{},computed[2]{};uint64_t reportAt{};
bool sharedVisibility{},visibilityReady{},visibilityActive{},nativeCullHookReady{},reuseVisibilityPasses=true,ignoreCullingPadding{},paddingLayoutReady{};visibility::PairCache visibilityCache;unsigned visibilityNative{},visibilityReused{},visibilityDeclined{};
bool commonLayerDistances{},layerDistanceLayoutReady{};uint64_t layerApplied{},layerAlready{},layerDeclined{};
struct Cascade {bool valid{};int light{},cascade{},resolution{};Matrix view{},projection{};float sphere[4]{};};
Cascade cascades[2][4];float maximumViewDelta{},maximumProjectionDelta{},maximumSphereDelta{};unsigned compared{};
bool Get(void* camera,bool stereo,void* parameters,int bytes){
    bool result=original(camera,stereo,parameters,bytes);
    if(result&&active&&!stereo&&GetCurrentThreadId()==owner)for(int eye=0;eye<2;++eye)if(camera==eyes[eye]){
        bool copied=visibilityActive?visibility::CommonGeometry(parameters,bytes,common.data(),common.size()):CopyGeometry(parameters,bytes,common.data(),common.size());
        if(copied&&visibilityActive&&commonLayerDistances&&layerDistanceLayoutReady){
            switch(visibility::CommonLayerDistances(parameters,bytes,common.data(),common.size())){
                case visibility::LayerDistances::Applied:++layerApplied;break;
                case visibility::LayerDistances::AlreadyCommon:++layerAlready;break;
                default:++layerDeclined;break;
            }
        }
        if(copied)++patched[eye];break;
    }return result;
}
void Cull(void* parameters,void* context,void* results){
    int eye=-1;if(observing&&GetCurrentThreadId()==owner&&parameters&&results){int id{};memcpy(&id,(char*)parameters+PropertyOffset+968+8,4);for(int i=0;i<2;++i)if(cameraIDs[i]&&id==cameraIDs[i])eye=i;}
    uintptr_t contextID=(uintptr_t)context;
    if(visibilityActive&&eye>=0&&visibilityCache.Try(parameters,contextID,eye,results)){++visibilityReused;cullingPointers[eye]=*(void**)results;return;}
    std::array<uint8_t,ParameterSize> input{};bool retain=visibilityActive&&eye>=0&&visibilityCache.CanStore();bool declined=visibilityActive&&eye>=0&&visibilityCache.HasOtherEye(eye);if(retain)memcpy(input.data(),parameters,ParameterSize);
    nativeCull(parameters,context,results);if(eye>=0){cullingPointers[eye]=*(void**)results;if(visibilityActive){++visibilityNative;if(declined)++visibilityDeclined;if(retain)visibilityCache.Store(input.data(),contextID,eye,results);}}
}
bool Compute(void* culling,int light,int cascade,int count,const Vec3* ratios,int resolution,float nearOffset,Matrix* view,Matrix* projection,void* split){
    bool result=directional(culling,light,cascade,count,ratios,resolution,nearOffset,view,projection,split);
    if(!result||!observing||visibilityActive||GetCurrentThreadId()!=owner||cascade<0||cascade>=4||!view||!projection||!split)return result;
    int eye=-1;for(int i=0;i<2;++i)if(cullingPointers[i]==culling)eye=i;if(eye<0)return result;
    auto& sample=cascades[eye][cascade];sample={true,light,cascade,resolution,*view,*projection,{}};memcpy(sample.sphere,(char*)split+164,16);++computed[eye];
    auto& other=cascades[1-eye][cascade];if(other.valid&&other.light==light&&other.resolution==resolution){
        for(int i=0;i<16;++i){maximumViewDelta=std::max(maximumViewDelta,std::abs(view->m[i]-other.view.m[i]));maximumProjectionDelta=std::max(maximumProjectionDelta,std::abs(projection->m[i]-other.projection.m[i]));}
        for(int i=0;i<4;++i)maximumSphereDelta=std::max(maximumSphereDelta,std::abs(sample.sphere[i]-other.sphere[i]));++compared;
    }return result;
}
bool Offset(void* cls,const char* name,size_t expected,const char* type=nullptr){auto f=cls?il::class_get_field_from_name(cls,name):nullptr;return f&&il::field_get_offset(f)==expected+sizeof(il::Object)&&(!type||il::Type(il::field_get_type(f))==type);}
bool Native(void* target){MEMORY_BASIC_INFORMATION m{};return target&&VirtualQuery(target,&m,sizeof(m))&&m.AllocationBase==GetModuleHandleW(L"UnityPlayer.dll");}
}
bool Install(){
    auto parameters=il::Class("UnityEngine.Rendering","ScriptableCullingParameters"),properties=il::Class("UnityEngine.Rendering","CameraProperties"),core=il::Class("UnityEngine.Rendering","CoreCameraValues"),split=il::Class("UnityEngine.Rendering","ShadowSplitData"),results=il::Class("UnityEngine.Rendering","CullingResults");uint32_t align{};
    if(!parameters||!properties||!core||!split||!results||il::class_value_size(parameters,&align)!=ParameterSize||il::class_value_size(properties,&align)!=PropertySize||il::class_value_size(core,&align)!=12||il::class_value_size(split,&align)!=252||il::class_value_size(results,&align)!=16||
       !Offset(parameters,"m_CameraProperties",PropertyOffset,"UnityEngine.Rendering.CameraProperties")||!Offset(properties,"rendererCount",624,"System.UInt32")||!Offset(properties,"coreCameraValues",968,"UnityEngine.Rendering.CoreCameraValues")||!Offset(properties,"cameraType",980,"System.UInt32")||!Offset(core,"instanceID",8,"System.Int32")||!Offset(split,"m_CullingSphere",164,"UnityEngine.Vector4")||!Offset(results,"ptr",0,"System.IntPtr")){
        Log("Shared shadow setup rejected: exact-build value layout differs");return false;
    }
    auto method=il::Exact("UnityEngine","Camera","GetCullingParameters_Internal",{"UnityEngine.Camera","System.Boolean","UnityEngine.Rendering.ScriptableCullingParameters&","System.Int32"});
    auto get=il::resolve_icall("UnityEngine.Camera::GetCullingParameters_Internal");if(!method||!Native(get))return false;
    auto create=MH_CreateHook(get,&Get,(void**)&original);auto enable=create==MH_OK?MH_EnableHook(get):MH_ERROR_NOT_CREATED;installed=create==MH_OK&&enable==MH_OK;
    Log("Shared shadow camera hook=%d/%d parameters=%zu cameraProperties=%zu",create,enable,ParameterSize,PropertySize);if(!installed)return false;
    auto cull=il::resolve_icall("UnityEngine.Rendering.ScriptableRenderContext::Internal_Cull_Injected");auto compute=il::resolve_icall("UnityEngine.Rendering.CullingResults::ComputeDirectionalShadowMatricesAndCullingPrimitives_Injected");
    auto computeMethod=il::Exact(results,"ComputeDirectionalShadowMatricesAndCullingPrimitives_Injected",{"System.IntPtr","System.Int32","System.Int32","System.Int32","UnityEngine.Vector3&","System.Int32","System.Single","UnityEngine.Matrix4x4&","UnityEngine.Matrix4x4&","UnityEngine.Rendering.ShadowSplitData&"});
    if(Native(cull)&&Native(compute)&&computeMethod){auto a=MH_CreateHook(cull,&Cull,(void**)&nativeCull),b=MH_CreateHook(compute,&Compute,(void**)&directional);auto c=a==MH_OK?MH_EnableHook(cull):a;auto d=b==MH_OK?MH_EnableHook(compute):b;nativeCullHookReady=a==MH_OK&&c==MH_OK;Log("Read-only shadow cascade comparison hooks=%d/%d %d/%d",a,c,b,d);}
    visibilityReady=nativeCullHookReady&&Offset(parameters,"m_LODParameters",4)&&Offset(parameters,"m_CullingPlanes",32)&&Offset(parameters,"m_CullingPlaneCount",192)&&Offset(parameters,"m_CullingMask",196)&&Offset(parameters,"m_SceneMask",200)&&Offset(parameters,"m_ViewID",208)&&Offset(parameters,"m_LayerFarCullDistances",216)&&Offset(parameters,"m_CullingMatrix",348)&&Offset(parameters,"m_Origin",412)&&Offset(parameters,"m_StereoViewMatrix",1440)&&Offset(parameters,"m_StereoProjectionMatrix",1504);
    paddingLayoutReady=visibilityReady&&Offset(parameters,"m_StereoSeparationDistance",1568,"System.Single")&&Offset(parameters,"m_maximumVisibleLights",1572,"System.Int32")&&Offset(parameters,"m_ConservativeEnclosingSphere",1576,"System.Boolean")&&Offset(parameters,"m_NumIterationsEnclosingSphere",1580,"System.Int32");
    layerDistanceLayoutReady=visibilityReady&&Offset(parameters,"m_IsOrthographic",0,"System.Int32")&&Offset(properties,"layerCullDistances",836)&&Offset(properties,"layerCullSpherical",964,"System.Int32");
    auto ini=modulePath.parent_path()/L"AmerzoneVR.ini";sharedVisibility=GetPrivateProfileIntW(L"Performance",L"SharedVisibility",1,ini.c_str())!=0;reuseVisibilityPasses=GetPrivateProfileIntW(L"Performance",L"ReuseVisibilityPasses",1,ini.c_str())!=0;ignoreCullingPadding=paddingLayoutReady&&GetPrivateProfileIntW(L"Performance",L"IgnoreCullingPadding",0,ini.c_str())!=0;Log("Shared CPU visibility requested=%d available=%d reusePasses=%d (F12/Ctrl+F11 compare)",sharedVisibility,visibilityReady,reuseVisibilityPasses);Log("Culling padding normalization requested=%d layout=%d bytes=1577..1579 (Ctrl+PageUp compares)",ignoreCullingPadding,paddingLayoutReady);
    commonLayerDistances=layerDistanceLayoutReady&&GetPrivateProfileIntW(L"Performance",L"CommonLayerCullDistances",0,ini.c_str())!=0;
    Log("Common layer cull distances requested=%d layout=%d (Alt+End compares; default planar layers only)",commonLayerDistances,layerDistanceLayoutReady);return true;
}
bool Prepare(void* commonCamera,void* leftCamera,void* rightCamera,bool enabled){
    visibilityCache.Reset(reuseVisibilityPasses?8:1,ignoreCullingPadding);visibilityActive=false;
    active=false;observing=installed&&leftCamera&&rightCamera;owner=GetCurrentThreadId();void* next[]={leftCamera,rightCamera};for(int i=0;i<2;++i){if(eyes[i]!=next[i])cameraIDs[i]=next[i]?il::Value<int>(il::Call(next[i],"GetInstanceID")):0;eyes[i]=next[i];cullingPointers[i]=nullptr;for(auto& s:cascades[i])s.valid=false;}
    if(installed&&enabled&&commonCamera&&leftCamera&&rightCamera)active=original(commonCamera,false,common.data(),(int)common.size());
    visibilityActive=active&&visibilityReady&&sharedVisibility;
    return active;
}
void End(){
    if(GetTickCount64()>=reportAt)Log("Common layer cull distances enabled=%d layout=%d applied=%llu already=%llu declined=%llu",commonLayerDistances,layerDistanceLayoutReady,layerApplied,layerAlready,layerDeclined);
    if(GetTickCount64()>=reportAt){Log("Culling comparison paddingIgnored=%d paddingReused=%llu paddingDeclined=%llu fieldDeclined=%llu lastField=%u",ignoreCullingPadding,visibilityCache.paddingReused,visibilityCache.paddingDeclined,visibilityCache.fieldDeclined,visibilityCache.lastField);visibilityCache.ClearStats();}
    bool prepared=active;bool reused=visibilityActive;active=observing=visibilityActive=false;visibilityCache.Reset();if(GetTickCount64()>=reportAt){Log("Shared shadow camera prepared=%d appliedLeft=%u appliedRight=%u nativeCascadeSamples=%u/%u compared=%u maxViewDelta=%.8g maxProjectionDelta=%.8g maxSphereDelta=%.8g",prepared,patched[0],patched[1],computed[0],computed[1],compared,maximumViewDelta,maximumProjectionDelta,maximumSphereDelta);Log("CPU visibility active=%d native=%u reused=%u declines=%u",reused,visibilityNative,visibilityReused,visibilityDeclined);visibilityNative=visibilityReused=visibilityDeclined=0;patched[0]=patched[1]=computed[0]=computed[1]=compared=0;maximumViewDelta=maximumProjectionDelta=maximumSphereDelta=0;reportAt=GetTickCount64()+5000;}
}
bool ToggleSharedVisibility(){sharedVisibility=!sharedVisibility;visibilityCache.Reset();Log("F12 shared CPU visibility=%d available=%d",sharedVisibility,visibilityReady);return sharedVisibility;}
bool ToggleVisibilityPasses(){reuseVisibilityPasses=!reuseVisibilityPasses;visibilityCache.Reset(reuseVisibilityPasses?8:1);Log("Ctrl+F11 reuse matching visibility passes=%d",reuseVisibilityPasses);return reuseVisibilityPasses;}
bool ToggleCullingPadding(){if(paddingLayoutReady){ignoreCullingPadding=!ignoreCullingPadding;visibilityCache.Reset(reuseVisibilityPasses?8:1,ignoreCullingPadding);Log("Ctrl+PageUp ignore culling padding=%d (actual culling/shadow fields unchanged)",ignoreCullingPadding);}else Log("Culling padding comparison unavailable: layout guard failed");return ignoreCullingPadding;}
bool ToggleCommonLayerDistances(){if(layerDistanceLayoutReady){commonLayerDistances=!commonLayerDistances;visibilityCache.Reset(reuseVisibilityPasses?8:1,ignoreCullingPadding);Log("Alt+End common layer cull distances=%d (default planar layers only)",commonLayerDistances);}else Log("Common layer cull distances unavailable: layout guard failed");return commonLayerDistances;}
}
