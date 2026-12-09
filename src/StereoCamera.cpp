#include "StereoCamera.h"
#include "Il2Cpp.h"
#include "OpenXRBridge.h"
#include "UIOverlay.h"
#include "VRMath.h"
#include "UnityTexture.h"
#include "StereoCulling.h"
#include "ShadowCulling.h"
#include "Gameplay.h"
#include "GameplayMath.h"
#include "Performance.h"
#include "NativeEnvironment.h"
#include "DlssBridge.h"
#include "PostEffects.h"
#include "GcPacing.h"
#include "CameraFrameOverrides.h"
#include "DecalPrepass.h"
#include "BatchContextLock.h"
#include "ShadowReuse.h"
#include "FrameTrace.h"
#include "VRSettings.h"
#include "PlayerOptions.h"
#include "FlatFog.h"
#include "MenuStats.h"
#include <MinHook.h>
#include <algorithm>
namespace {
struct Eye {void* camera{};void* transform{};void* hd{};void* texture{};ID3D11Texture2D* native{};uint32_t historyFrames{};void* historyInstance{};bool effectiveDecals{};};
Eye eyes[2];void* eyeList{};void* hdType{};std::vector<uint32_t> roots;
void* shadowCamera{};void* shadowTransform{};bool sharedShadows=true,shadowAvailable{};
void (*originalRender)(void*,void*,void*,void*);void (*originalEnd)(void*,void*,void*);void (*issueEvent)(void*,int);
void (*originalEndRequest)(void*,void*,void*,void*);size_t requestCameraOffset{};void* hdCameraField{};
void* getMain{};void* getFrame{};size_t cachedPointerOffset{};uint32_t eyeMask{};
bool enabled=true,centered{},menu{},force{},captureFirst{},objectsReady{};Vec3 origin{};Quat originYaw{};float worldScale=1;
uint64_t serial{},lastUnityFrame=UINT64_MAX,lastReport{};bool keys[256]{};
bool skipDesktopWorld=true;performance::Report perf;
bool disableDecals{},decalOverrideAvailable{},decalOverrideUsed{};
void* customFrameField{};void* frameSettingsField{};void* frameMaskField{};void* effectiveSettingsField{};
bool persistentEyeHistory{},historyAvailable{},resetEyeHistory=true,sourcePersistentHistory{};
bool freshEyeHistory=true,freshHistoryAvailable{};thread_local bool eyeHistoryRenderActive{};
bool seedEyeAOHistory=true,seedAOAvailable{};thread_local bool eyeAOInProgress{};
using AOHandle=uint64_t;
using NativeAO=AOHandle(*)(void*,void*,void*,AOHandle,AOHandle,AOHandle,AOHandle,AOHandle,void*,void*,AOHandle,void*);
using NativeTemporalAO=AOHandle(*)(void*,void*,void*,AOHandle,AOHandle,AOHandle,AOHandle,AOHandle,void*);
NativeAO originalAO{};NativeTemporalAO originalTemporalAO{};void* aoReadyField{};
unsigned historyResets{},aoRenderCalls{},aoTemporalCalls{},aoHistorySeeds{};
struct FreshField {const char* name;const char* type;bool one;void* field{};};
FreshField freshFields[]={{"<isFirstFrame>k__BackingField","System.Boolean",true},{"cameraFrameCount","System.UInt32",false},{"resetPostProcessingHistory","System.Boolean",true},{"colorPyramidHistoryIsValid","System.Boolean",false},{"volumetricHistoryIsValid","System.Boolean",false},{"volumetricValidFrames","System.Int32",false},{"colorPyramidHistoryValidFrames","System.Int32",false},{"dofHistoryIsValid","System.Boolean",false}};
void* historyField{};void* hdGetOrCreate{};void* hdReset{};void* hdFrameCountField{};
environment::Warmup environmentWarmup;void* activeSceneMethod{};void* nativeSourceInFlight{};bool nativeSourceRendered{};
int32_t ActiveScene(){if(!activeSceneMethod)return 0;bool prior=il::failed,okay{};auto result=il::Invoke(activeSceneMethod,nullptr,nullptr,&okay);int32_t scene=okay?il::Value<int32_t>(result):0;if(!okay){activeSceneMethod=nullptr;Log("Optional active scene query unavailable; native camera/node warmup remains active");}il::failed=prior;return scene;}
void* Root(void* object){if(object)roots.push_back(il::gchandle_new(object,false));return object;}
void SetValue(void* obj,const char* method,const char* type,void* value){void* args[]={value};il::Call(obj,method,{type},args);}
void SetRef(void* obj,const char* method,const char* type,void* value){void* args[]={value};il::Call(obj,method,{type},args);}
void* ListMethod(void* list,const char* name,uint32_t count){
    // These List<T> operations have exactly one public non-explicit overload.
    thread_local std::unordered_map<std::string,void*> cache;auto cls=((il::Object*)list)->klass;auto key=std::to_string((uintptr_t)cls)+name+std::to_string(count);if(auto found=cache.find(key);found!=cache.end())return found->second;
    void* found{};void* it{};while(auto m=il::class_get_methods(cls,&it))if(!strcmp(il::method_get_name(m),name)&&il::method_get_param_count(m)==count){if(found){Log("Ambiguous List operation %s",name);return nullptr;}found=m;}cache[key]=found;return found;
}
void* ListCall(void* list,const char* name,uint32_t count=0,void** args=nullptr){return il::Invoke(ListMethod(list,name,count),list,args);}
void* AddComponent(void* go,void* cls){void* type=il::type_get_object(il::class_get_type(cls));void* args[]={type};return il::Call(go,"AddComponent",{"System.Type"},args);}
void* GetHD(void* camera){void* args[]={hdType};return il::Call(camera,"GetComponent",{"System.Type"},args);}
void ConfigureDecals(void* destination,void* source){
    if(!decalOverrideAvailable||!source||(!disableDecals&&!decalOverrideUsed&&!vrsettings::HasCameraOverrides()))return;
    bool custom{};cameraframes::Settings settings{};cameraframes::Mask mask{};
    // Read the source afresh so OFF restores native settings, including during
    // camera-node changes. Never edit the canonical gameplay camera or asset.
    il::field_get_value(source,customFrameField,&custom);
    il::field_get_value(source,frameSettingsField,&settings);
    il::field_get_value(source,frameMaskField,&mask);
    if(disableDecals){cameraframes::DisableDecals(settings,mask,custom);decalOverrideUsed=true;}
    vrsettings::CameraSettings(settings,mask,custom);
    il::field_set_value(destination,frameSettingsField,&settings);
    il::field_set_value(destination,frameMaskField,&mask);
    il::field_set_value(destination,customFrameField,&custom);
}
bool Alive(void* object){if(!object)return false;static auto method=il::Exact("UnityEngine","Object","IsNativeObjectAlive",{"UnityEngine.Object"});void* args[]={object};return il::Value<bool>(il::Invoke(method,nullptr,args));}
bool Pressed(int key){DWORD pid{};GetWindowThreadProcessId(GetForegroundWindow(),&pid);bool down=pid==GetCurrentProcessId()&&(GetAsyncKeyState(key)&0x8000);bool pressed=down&&!keys[key];keys[key]=down;return pressed;}
void __stdcall PairRendered(int pair){frametrace::Mark(static_cast<uint32_t>(pair),frametrace::Stage::QueueMarker);if(dlss::PairSucceeded((uint32_t)pair))xr::MarkRendered((uint32_t)pair);}
void EndCamera(void* ctx,void* camera,void* info){if(camera==eyes[0].camera)eyeMask|=1;if(camera==eyes[1].camera)eyeMask|=2;originalEnd(ctx,camera,info);}
void EndRequest(void* pipeline,void* request,void* commands,void* info){
    void* hd=*(void**)((char*)request+requestCameraOffset);void* camera{};if(hd)il::field_get_value(hd,hdCameraField,&camera);
    originalEndRequest(pipeline,request,commands,info);shadowreuse::CompleteEye(camera);for(int i=0;i<2;++i)if(camera&&camera==eyes[i].camera){eyeMask|=1u<<i;eyes[i].historyInstance=hd;if(hd&&hdFrameCountField)il::field_get_value(hd,hdFrameCountField,&eyes[i].historyFrames);if(hd&&effectiveSettingsField){cameraframes::Settings settings{};il::field_get_value(hd,effectiveSettingsField,&settings);eyes[i].effectiveDecals=(settings.bits[0]&(uint64_t(1)<<12))!=0;}}if(nativeSourceInFlight&&camera==nativeSourceInFlight)nativeSourceRendered=true;
}
bool FreshHistory(){return historyAvailable&&persistentEyeHistory&&freshEyeHistory&&freshHistoryAvailable&&!dlss::Active();}
bool SeedAO(){return historyAvailable&&persistentEyeHistory&&seedEyeAOHistory&&seedAOAvailable;}
AOHandle AmbientAO(void* pipeline,void* graph,void* hd,AOHandle depth,AOHandle pyramid,AOHandle normal,AOHandle motion,AOHandle validity,void* depthInfo,void* rayVariables,AOHandle rayCount,void* info){
    bool prior=eyeAOInProgress;eyeAOInProgress=false;
    if(eyeHistoryRenderActive&&hd){void* camera{};il::field_get_value(hd,hdCameraField,&camera);eyeAOInProgress=camera&&(camera==eyes[0].camera||camera==eyes[1].camera);}
    if(eyeAOInProgress)++aoRenderCalls;
    auto result=originalAO(pipeline,graph,hd,depth,pyramid,normal,motion,validity,depthInfo,rayVariables,rayCount,info);
    eyeAOInProgress=prior;return result;
}
AOHandle TemporalAO(void* pipeline,void* graph,void* parameters,AOHandle depth,AOHandle motion,AOHandle packed,AOHandle history,AOHandle output,void* info){
    if(eyeAOInProgress)++aoTemporalCalls;
    bool seed=eyeAOInProgress&&SeedAO(),priorReady{};
    // The allocator is inlined in this game. Change readiness at its actual
    // consumer, after native allocation decisions and before pass-data capture.
    if(seed){bool no=false;il::field_get_value(pipeline,aoReadyField,&priorReady);il::field_set_value(pipeline,aoReadyField,&no);++aoHistorySeeds;}
    auto result=originalTemporalAO(pipeline,graph,parameters,depth,motion,packed,history,output,info);
    if(seed)il::field_set_value(pipeline,aoReadyField,&priorReady);
    return result;
}
void ResetEyeHistories(){
    bool transition=resetEyeHistory;if(!transition&&!FreshHistory())return;
    if(transition)dlss::Invalidate();
    resetEyeHistory=false;
    if(!historyAvailable||(!persistentEyeHistory&&!sourcePersistentHistory))return;
    // At cuts use the native Reset. Between cuts refresh the same temporal
    // metadata without Reset's sky-timer side effects or any RT disposal.
    // Resolve the current HDCamera through HDRP, never retain a disposed instance.
    bool prior=il::failed,okay=true;int multipass=0;
    for(auto& eye:eyes){bool got{},reset{};void* args[]={eye.camera,&multipass};auto hd=il::Invoke(hdGetOrCreate,nullptr,args,&got);if(got&&hd){if(transition)il::Invoke(hdReset,hd,nullptr,&reset);else{uint32_t zero=0;bool yes=true;for(auto& field:freshFields)il::field_set_value(hd,field.field,field.one?(void*)&yes:(void*)&zero);reset=true;}}if(reset)++historyResets;okay=okay&&got&&hd&&reset;}
    il::failed=prior;
    if(okay){if(transition)Log("Eye temporal history reset at transition; retained buffers freshEachFrame=%d",FreshHistory());return;}
    historyAvailable=false;persistentEyeHistory=false;
    for(auto& eye:eyes)il::field_set_value(eye.hd,historyField,&sourcePersistentHistory);
    Log("Optional eye history reset failed; inherited native history policy restored");
}
bool CreateEyes(void* list){
    if(objectsReady)return true;
    auto goClass=il::Class("UnityEngine","GameObject"),camClass=il::Class("UnityEngine","Camera"),hdClass=il::Class("UnityEngine.Rendering.HighDefinition","HDAdditionalCameraData"),rtClass=il::Class("UnityEngine","RenderTexture");
    hdType=il::type_get_object(il::class_get_type(hdClass));auto ctor=il::Exact(rtClass,".ctor",{"System.Int32","System.Int32","System.Int32","UnityEngine.RenderTextureFormat","UnityEngine.RenderTextureReadWrite"});
    if(!goClass||!camClass||!hdClass||!rtClass||!ctor||!NativeTextureAPI()){Log("Eye creation APIs missing ctor=%p textureAPI=%d",ctor,NativeTextureAPI());return false;}
    int w=xr::Width()?xr::Width():1280,h=xr::Height()?xr::Height():1280,depth=24,format=0,readWrite=2,hide=61;bool no=false;
    for(int i=0;i<2;++i){
        auto go=Root(il::object_new(goClass));auto name=il::string_new(i?"AmerzoneVR_RightEye":"AmerzoneVR_LeftEye");void* names[]={name};il::Invoke(il::Exact(goClass,".ctor",{"System.String"}),go,names);
        SetValue(go,"set_hideFlags","UnityEngine.HideFlags",&hide);void* keep[]={go};il::Invoke(il::Exact("UnityEngine","Object","DontDestroyOnLoad",{"UnityEngine.Object"}),nullptr,keep);
        eyes[i].camera=Root(AddComponent(go,camClass));eyes[i].hd=Root(AddComponent(go,hdClass));eyes[i].transform=il::Call(eyes[i].camera,"get_transform");
        SetValue(eyes[i].camera,"set_enabled","System.Boolean",&no);
        eyes[i].texture=Root(il::object_new(rtClass));void* args[]={&w,&h,&depth,&format,&readWrite};il::Invoke(ctor,eyes[i].texture,args);
        SetValue(eyes[i].texture,"set_hideFlags","UnityEngine.HideFlags",&hide);SetRef(eyes[i].texture,"set_name","System.String",name);
        if(!il::Value<bool>(il::Call(eyes[i].texture,"Create")))return false;
        eyes[i].native=NativeTexture(eyes[i].texture);
        D3D11_TEXTURE2D_DESC desc{};if(!eyes[i].native)return false;eyes[i].native->GetDesc(&desc);
        Log("Eye=%d camera=%p target=%p native=%p size=%ux%u format=%d",i,eyes[i].camera,eyes[i].texture,eyes[i].native,desc.Width,desc.Height,desc.Format);
        if(desc.Width!=w||desc.Height!=h||desc.SampleDesc.Count!=1)return false;
    }
    eyeList=Root(il::object_new(((il::Object*)list)->klass));ListCall(eyeList,".ctor");objectsReady=!il::failed&&eyeList;
    if(objectsReady&&shadowAvailable){auto go=Root(il::object_new(goClass));void* names[]={il::string_new("AmerzoneVR_SharedShadowCamera")};il::Invoke(il::Exact(goClass,".ctor",{"System.String"}),go,names);SetValue(go,"set_hideFlags","UnityEngine.HideFlags",&hide);void* keep[]={go};il::Invoke(il::Exact("UnityEngine","Object","DontDestroyOnLoad",{"UnityEngine.Object"}),nullptr,keep);shadowCamera=Root(AddComponent(go,camClass));shadowTransform=il::Call(shadowCamera,"get_transform");SetValue(shadowCamera,"set_enabled","System.Boolean",&no);}
    return objectsReady;
}
void Render(void* pipeline,void* context,void* cameras,void* info){
    shadowreuse::End();
    if(vrsettings::ConsumeRenderReset()){resetEyeHistory=true;environmentWarmup.Invalidate();}
    if(!vrsettings::InputBlocked()){
    if(Pressed(VK_DELETE)&&(GetAsyncKeyState(VK_CONTROL)&0x8000))ToggleAsyncLogging();
    if(Pressed(VK_BACK)&&(GetAsyncKeyState(VK_CONTROL)&0x8000))frametrace::Request();
    if(Pressed(VK_HOME)){if(GetAsyncKeyState(VK_CONTROL)&0x8000)batchlocks::Toggle();else if(GetAsyncKeyState(VK_MENU)&0x8000)batchlocks::ToggleStateGroups();}
    if(Pressed(VK_END)){if(GetAsyncKeyState(VK_CONTROL)&0x8000)shadowreuse::Toggle();else if(GetAsyncKeyState(VK_MENU)&0x8000)shadowcull::ToggleCommonLayerDistances();}
    if(Pressed(VK_PRIOR)){if(GetAsyncKeyState(VK_CONTROL)&0x8000)shadowcull::ToggleCullingPadding();else if(GetAsyncKeyState(VK_MENU)&0x8000)decalprepass::ToggleEarlyRendererLists();}
    if(Pressed(VK_NEXT)){if(GetAsyncKeyState(VK_CONTROL)&0x8000){postfx::ToggleExtraEffects();resetEyeHistory=true;}else if(GetAsyncKeyState(VK_MENU)&0x8000)ui::ToggleInteractionDepth();}
    if(Pressed(VK_F1)){enabled=!enabled;resetEyeHistory=true;Log("Stereo enabled=%d",enabled);}if(Pressed(VK_F2)){centered=false;resetEyeHistory=true;xr::Recenter();Log("Yaw/position recenter requested");}if(Pressed(VK_F3)){menu=!menu;resetEyeHistory=true;xr::Recenter();Log("Full desktop menu=%d",menu);}if(Pressed(VK_F4)){if(GetAsyncKeyState(VK_CONTROL)&0x8000){decalprepass::Toggle();resetEyeHistory=true;}else xr::RequestCapture();}
    if(Pressed(VK_F6)){dlss::CycleMode();resetEyeHistory=true;}
    if(Pressed(VK_INSERT))dlss::ToggleStateGuard();
    if(Pressed(VK_F7)){if(GetAsyncKeyState(VK_CONTROL)&0x8000)dlss::ToggleNativeCache();else{ui::ToggleViewportCorrection();xr::RequestCapture();}}
    if(Pressed(VK_F5)){if(GetAsyncKeyState(VK_CONTROL)&0x8000){if(seedAOAvailable){seedEyeAOHistory=!seedEyeAOHistory;Log("Ctrl+F5 seed eye AO history=%d (retention=%d)",seedEyeAOHistory,persistentEyeHistory);}else Log("Eye AO seeding comparison unavailable");}else if(freshHistoryAvailable){freshEyeHistory=!freshEyeHistory;resetEyeHistory=true;Log("F5 refresh retained eye history contents=%d (retention=%d)",freshEyeHistory,persistentEyeHistory);}else Log("Fresh eye history comparison unavailable");}
    if(Pressed(VK_F8)&&(GetAsyncKeyState(VK_CONTROL)&0x8000)){postfx::ToggleDepthOfField();resetEyeHistory=true;}if(Pressed(VK_F9)){if(GetAsyncKeyState(VK_CONTROL)&0x8000){if(decalOverrideAvailable){disableDecals=!disableDecals;Log("Ctrl+F9 disable decals=%d (native alpha-test depth prepass retained)",disableDecals);resetEyeHistory=true;}else Log("Decal comparison unavailable: frame-settings ABI differs");}else{gameplay::ResetLocomotion();resetEyeHistory=true;}}if(Pressed(VK_F10)){resetEyeHistory=true;if(GetAsyncKeyState(VK_CONTROL)&0x8000){if(historyAvailable){persistentEyeHistory=!persistentEyeHistory;Log("Ctrl+F10 persistent eye history=%d (OFF inherits native policy)",persistentEyeHistory);}else Log("Persistent eye history comparison unavailable");}else gameplay::ToggleZoom();}
    if(Pressed(VK_F11)){if(GetAsyncKeyState(VK_CONTROL)&0x8000)shadowcull::ToggleVisibilityPasses();else{skipDesktopWorld=!skipDesktopWorld;Log("F11 skip redundant desktop world=%d (same-frame eye pair retained)",skipDesktopWorld);}}
    if(Pressed(VK_F12)){if(GetAsyncKeyState(VK_MENU)&0x8000)gcpacing::Toggle();else if(GetAsyncKeyState(VK_CONTROL)&0x8000)xr::ToggleBatchTransfers();else shadowcull::ToggleSharedVisibility();}
    }
    playeroptions::Context(enabled&&!menu);
    gameplay::Context(enabled,menu||vrsettings::InputBlocked());
    gcpacing::Context(enabled&&!menu);
    auto unityFrame=(uint64_t)(uint32_t)il::Value<int>(il::Invoke(getFrame));
    if(!xr::GraphicsReady()){originalRender(pipeline,context,cameras,info);return;}
    if(unityFrame==lastUnityFrame){originalRender(pipeline,context,cameras,info);return;}lastUnityFrame=unityFrame;
    flatfog::Frame(enabled&&!menu);
    static bool first=true;if(first){first=false;int vsync=0,rate=-1;void* a[]={&vsync};il::Invoke(il::Exact("UnityEngine","QualitySettings","set_vSyncCount",{"System.Int32"}),nullptr,a);void* b[]={&rate};il::Invoke(il::Exact("UnityEngine","Application","set_targetFrameRate",{"System.Int32"}),nullptr,b);auto background=(void(*)(bool))il::resolve_icall("UnityEngine.Application::set_runInBackground");if(background)background(true);Log("HDRP Render reached; desktop vsync disabled, native background updates=%d",background!=nullptr);}
    performance::Frame timing;xr::SetMenu(menu);xr::Frame frame{};frame.id=++serial;frame.unityFrame=unityFrame;frametrace::MainScope trace(frame.id,unityFrame,dlss::Active());bool xrFrame=xr::Begin(frame);timing.End(0);
    const bool menuStats=menustats::BeginMain(frame.id,xrFrame&&frame.render,menu,issueEvent);
    if(!enabled||menu||(!frame.render&&!force)){resetEyeHistory=true;const double cpuStart=menuStats?performance::Now():0;originalRender(pipeline,context,cameras,info);if(menuStats)menustats::CpuRender(performance::Now()-cpuStart);return;}
    if(!frame.render){
        if(!xrFrame&&!xr::BeginDiagnostic(frame)){originalRender(pipeline,context,cameras,info);return;}
        for(int i=0;i<2;++i){frame.views[i].pose.orientation.w=1;frame.views[i].pose.position={i?.032f:-.032f,0,0};frame.views[i].fov={-.75f,.75f,.75f,-.75f};}
    }
    il::failed=false;int count=il::Value<int>(ListCall(cameras,"get_Count"));void* camera=il::Invoke(getMain);bool found=false;
    for(int i=0;i<count;++i){void* args[]={&i};if(ListCall(cameras,"get_Item",1,args)==camera)found=true;}
    if(!found){camera=nullptr;for(int i=0;i<count;++i){void* args[]={&i};auto candidate=ListCall(cameras,"get_Item",1,args);if(candidate&&!il::Call(candidate,"get_targetTexture"))camera=candidate;}}
    if(!Alive(camera)){resetEyeHistory=true;originalRender(pipeline,context,cameras,info);return;}
    if(!CreateEyes(cameras)){enabled=false;Log("Stereo disabled after eye creation failure");originalRender(pipeline,context,cameras,info);return;}
    playeroptions::BodyScope playerBody;
    dlss::QueueInitialize(eyes[0].native,xr::Width(),xr::Height());dlss::Scope dlssScope(pipeline,eyes[0].camera,eyes[1].camera,(uint32_t)frame.id);
    frametrace::Metadata(frame.id,unityFrame,0,dlss::Active()?frametrace::Dlss:0);
    auto transform=il::Call(camera,"get_transform"),sourceHD=GetHD(camera);auto basePos=il::Value<Vec3>(il::Call(transform,"get_position"));auto baseRot=il::Value<Quat>(il::Call(transform,"get_rotation"));
    Vec3 positions[2];Quat rotations[2];for(int i=0;i<2;++i){auto p=frame.views[i].pose.position;auto q=frame.views[i].pose.orientation;positions[i]={p.x,p.y,-p.z};rotations[i]={-q.x,-q.y,q.z,q.w};}
    if(!centered){origin=(positions[0]+positions[1])*.5f;originYaw=Yaw(rotations[0]);centered=true;Log("Recenter origin=(%.3f %.3f %.3f)",origin.x,origin.y,origin.z);}
    auto heading=Mul(baseRot,Inv(originYaw));float nearZ=std::max(.03f,il::Value<float>(il::Call(camera,"get_nearClipPlane"))),farZ=il::Value<float>(il::Call(camera,"get_farClipPlane"));farZ=std::max(nearZ+1,farZ);
    gameplay::Reference(baseRot,Mul(heading,rotations[0]),enabled,menu||vrsettings::InputBlocked());float zoom=gameplay::Zoom(camera);
    static float previousZoom=1;if(std::abs(previousZoom-zoom)>.001f){dlss::Invalidate();previousZoom=zoom;}
    // Keep the canonical gameplay camera alive for native UI/input/camera code.
    // Omit only its redundant world render; preserve every auxiliary camera.
    environment::Key environmentKey{(uintptr_t)camera,ActiveScene(),gameplay::CameraEpoch()};
    if(environmentWarmup.Observe(environmentKey)){resetEyeHistory=true;Log("Native environment warmup queued camera=%p scene=%d nodeEpoch=%llu frames=%u",camera,environmentKey.scene,environmentKey.gameplayCamera,environmentWarmup.Remaining());}
    bool sourceOnscreen=!il::Call(camera,"get_targetTexture");
    bool mirrorDesktop=skipDesktopWorld&&!environmentWarmup.NeedsNative()&&found&&ui::Ready()&&xr::MirrorAvailable()&&sourceOnscreen;int renderedDesktop=count;
    ListCall(eyeList,"Clear");for(int i=0;i<count;++i){void* args[]={&i};void* item=ListCall(cameras,"get_Item",1,args);if(mirrorDesktop&&item==camera){--renderedDesktop;continue;}void* add[]={item};ListCall(eyeList,"Add",1,add);}
    Vec3 gamePositions[2];Quat gameRotations[2];float fovs[2][4]{};
    sourcePersistentHistory=false;if(historyField&&sourceHD)il::field_get_value(sourceHD,historyField,&sourcePersistentHistory);
    bool retainHistory=(historyAvailable&&persistentEyeHistory)||sourcePersistentHistory||dlss::Active();
    bool no=false;int noAA=0;for(int i=0;i<2;++i){
        auto& eye=eyes[i];il::Call(eye.camera,"ResetCullingMatrix");SetRef(eye.camera,"CopyFrom","UnityEngine.Camera",camera);SetRef(eye.camera,"set_targetTexture","UnityEngine.RenderTexture",eye.texture);SetValue(eye.camera,"set_enabled","System.Boolean",&no);
        SetValue(eye.camera,"set_nearClipPlane","System.Single",&nearZ);SetValue(eye.camera,"set_farClipPlane","System.Single",&farZ);
        if(sourceHD){void* args[]={eye.hd};il::Call(sourceHD,"CopyTo",{"UnityEngine.Rendering.HighDefinition.HDAdditionalCameraData"},args);}
        ConfigureDecals(eye.hd,sourceHD);
        // CopyTo also copies hasPersistentHistory. Override it AFTER that copy:
        // disabled manual-render cameras otherwise lose HDCamera/RTs each frame.
        if(historyField)il::field_set_value(eye.hd,historyField,&retainHistory);
        il::Field(eye.hd,"xrRendering",&no);il::Field(eye.hd,"allowDynamicResolution",&no);il::Field(eye.hd,"allowDeepLearningSuperSampling",&no);il::Field(eye.hd,"antialiasing",&noAA);il::ReferenceField(eye.hd,"volumeAnchorOverride",transform);
        dlss::ConfigureEye(eye.camera,eye.hd);
        auto pos=basePos+Rotate(heading,positions[i]-origin)*worldScale;auto rot=Mul(heading,rotations[i]);SetValue(eye.transform,"set_position","UnityEngine.Vector3",&pos);SetValue(eye.transform,"set_rotation","UnityEngine.Quaternion",&rot);il::Call(eye.camera,"ResetWorldToCameraMatrix");
        gamePositions[i]=pos;gameRotations[i]=rot;auto f=frame.views[i].fov;f.angleLeft=gameplaymath::ZoomAngle(f.angleLeft,zoom);f.angleRight=gameplaymath::ZoomAngle(f.angleRight,zoom);f.angleUp=gameplaymath::ZoomAngle(f.angleUp,zoom);f.angleDown=gameplaymath::ZoomAngle(f.angleDown,zoom);fovs[i][0]=f.angleLeft;fovs[i][1]=f.angleRight;fovs[i][2]=f.angleUp;fovs[i][3]=f.angleDown;
        // Submit the physical runtime FOV unchanged; only the rendered native
        // projections narrow for zoom. Both eyes share the same magnification.
        auto projection=Projection(f.angleLeft,f.angleRight,f.angleUp,f.angleDown,nearZ,farZ);SetValue(eye.camera,"set_projectionMatrix","UnityEngine.Matrix4x4",&projection);void* add[]={eye.camera};ListCall(eyeList,"Add",1,add);
    }
    if(il::failed){enabled=false;Log("Stereo disabled after camera setup invocation failure");originalRender(pipeline,context,cameras,info);return;}
    ui::PrepareWorldGeometry(eyes[0].camera,eyes[1].camera);
    ResetEyeHistories();
    bool prepared=false;
    if(shadowAvailable&&sharedShadows&&shadowCamera){auto common=stereocull::Build(gamePositions,gameRotations,fovs,nearZ,farZ);if(common.valid){
        il::Call(shadowCamera,"ResetCullingMatrix");SetRef(shadowCamera,"CopyFrom","UnityEngine.Camera",camera);SetRef(shadowCamera,"set_targetTexture","UnityEngine.RenderTexture",eyes[0].texture);SetValue(shadowCamera,"set_enabled","System.Boolean",&no);SetValue(shadowCamera,"set_nearClipPlane","System.Single",&common.nearClip);SetValue(shadowCamera,"set_farClipPlane","System.Single",&common.farClip);SetValue(shadowTransform,"set_position","UnityEngine.Vector3",&common.position);SetValue(shadowTransform,"set_rotation","UnityEngine.Quaternion",&common.rotation);il::Call(shadowCamera,"ResetWorldToCameraMatrix");SetValue(shadowCamera,"set_projectionMatrix","UnityEngine.Matrix4x4",&common.projection);prepared=!il::failed;
        if(il::failed){sharedShadows=false;il::failed=false;Log("Shared shadow camera setup failed; baseline shadows retained");}
    }}
    bool commonShadowReady=shadowcull::Prepare(shadowCamera,eyes[0].camera,eyes[1].camera,prepared);
    decalprepass::Begin(pipeline,eyes[0].camera,eyes[1].camera);
    shadowreuse::Begin(eyes[0].camera,eyes[1].camera,frame.id,unityFrame,commonShadowReady);
    static bool firstRender=true;if(firstRender)Log("First eye camera list entering native HDRP Render");
    timing.End(1);frametrace::Mark(frame.id,frametrace::Stage::SetupDone);eyeMask=0;nativeSourceRendered=false;nativeSourceInFlight=camera;eyeHistoryRenderActive=true;{gcpacing::EyeScope gcRender;originalRender(pipeline,context,eyeList,info);}eyeHistoryRenderActive=false;nativeSourceInFlight=nullptr;timing.End(2);frametrace::Mark(frame.id,frametrace::Stage::HdrpDone);
    shadowcull::End();
    shadowreuse::End();
    decalprepass::End();
    dlssScope.End();
    if(!dlssScope.PairComplete())eyeMask=0;
    if(eyeMask!=3)resetEyeHistory=true;
    if(firstRender){firstRender=false;Log("First native eye list returned endEyeMask=%u",eyeMask);}
    ui::Render(context,camera,frame.id,origin,originYaw,zoom);
    frametrace::Mark(frame.id,frametrace::Stage::UiDone);
    if(environmentWarmup.Complete(environmentKey,unityFrame,nativeSourceRendered&&sourceOnscreen,eyeMask==3,ui::Ready()))Log("Native environment warmup complete camera=%p scene=%d nodeEpoch=%llu; desktop skip can resume",camera,environmentKey.scene,environmentKey.gameplayCamera);
    timing.End(3);perf.Add(timing,mirrorDesktop,renderedDesktop);
    if(menuStats)menustats::CpuRender(timing.elapsed[1]+timing.elapsed[2]+timing.elapsed[3]);
    xr::Publish(eyes[0].native,eyes[1].native,{frame.id,unityFrame,eyeMask},zoom,mirrorDesktop);issueEvent((void*)&PairRendered,(int)frame.id);
    if(captureFirst&&serial>=10){captureFirst=false;xr::RequestCapture();}
    if(GetTickCount64()-lastReport>5000){Log("Eye decals disableRequested=%d available=%d effectiveDecals=(%d %d) (Ctrl+F9 compares)",disableDecals,decalOverrideAvailable,eyes[0].effectiveDecals,eyes[1].effectiveDecals);decalprepass::Report();shadowreuse::Report();gcpacing::Report();}
    if(GetTickCount64()-lastReport>5000){Log("Native same-frame pair=%llu unityFrame=%llu endEyeMask=%u source=%s camera=%p desktopCameras=%d HMDposes=%d base=(%.3f %.3f %.3f) clip=(%.3f %.1f) retainedHistory=%d nativeHistory=%d historyFrames=(%u %u) freshHistory=%d HDCameras=(%p %p) resets=%u seedAO=%d AO=(renders:%u temporal:%u seeds:%u)",frame.id,unityFrame,eyeMask,il::Text(il::Call(camera,"get_name")).c_str(),camera,count,frame.render,basePos.x,basePos.y,basePos.z,nearZ,farZ,historyAvailable&&persistentEyeHistory,sourcePersistentHistory,eyes[0].historyFrames,eyes[1].historyFrames,FreshHistory(),eyes[0].historyInstance,eyes[1].historyInstance,historyResets,SeedAO(),aoRenderCalls,aoTemporalCalls,aoHistorySeeds);dlss::Report();postfx::Report();historyResets=aoRenderCalls=aoTemporalCalls=aoHistorySeeds=0;lastReport=GetTickCount64();}
}
}
bool InstallCameraHooks(){
    auto ini=modulePath.parent_path()/L"AmerzoneVR.ini";force=GetPrivateProfileIntW(L"Debug",L"ForceStereoWithoutHeadset",0,ini.c_str())!=0;captureFirst=GetPrivateProfileIntW(L"Debug",L"CaptureFirstPair",0,ini.c_str())!=0;menu=GetPrivateProfileIntW(L"UI",L"StartInMenu",0,ini.c_str())!=0;
    skipDesktopWorld=GetPrivateProfileIntW(L"Performance",L"SkipDesktopWorld",1,ini.c_str())!=0;perf.enabled=GetPrivateProfileIntW(L"Performance",L"LogTimings",0,ini.c_str())!=0;Log("Performance skip redundant desktop world=%d timings=%d (F11 compares)",skipDesktopWorld,perf.enabled);
    auto warmupFrames=std::clamp(GetPrivateProfileIntW(L"Performance",L"NativeEnvironmentWarmupFrames",3,ini.c_str()),0u,16u);environmentWarmup=environment::Warmup(warmupFrames);
    auto sceneClass=il::Class("UnityEngine.SceneManagement","Scene");uint32_t sceneAlignment{};if(sceneClass&&il::class_value_size(sceneClass,&sceneAlignment)==4){auto method=il::Exact("UnityEngine.SceneManagement","SceneManager","GetActiveScene");if(method&&il::Type(il::method_get_return_type(method))=="UnityEngine.SceneManagement.Scene")activeSceneMethod=method;}
    Log("Native environment warmup frames=%u sceneTracking=%d native node tracking=1",warmupFrames,activeSceneMethod!=nullptr);
    sharedShadows=GetPrivateProfileIntW(L"Shadows",L"SharedCamera",1,ini.c_str())!=0;shadowAvailable=shadowcull::Install();Log("Accepted shared shadow reference requested=%d available=%d",sharedShadows,shadowAvailable);
    wchar_t scaleText[64]{};GetPrivateProfileStringW(L"Tracking",L"WorldScale",L"1.0",scaleText,64,ini.c_str());worldScale=std::clamp((float)_wtof(scaleText),.01f,100.f);if(!std::isfinite(worldScale))return false;
    Log("Native zoom/locomotion integration available=%d",gameplay::Install(worldScale));
    auto objectClass=il::Class("UnityEngine","Object");auto field=objectClass?il::class_get_field_from_name(objectClass,"m_CachedPtr"):nullptr;if(!field||il::Type(il::field_get_type(field))!="System.IntPtr")return false;cachedPointerOffset=il::field_get_offset(field);if(cachedPointerOffset!=sizeof(il::Object))return false;
    uint32_t align{};auto contextClass=il::Class("UnityEngine.Rendering","ScriptableRenderContext");if(!contextClass||il::class_value_size(contextClass,&align)!=sizeof(void*)){Log("ScriptableRenderContext ABI mismatch");return false;}
    getMain=il::Exact("UnityEngine","Camera","get_main");getFrame=il::Exact("UnityEngine","Time","get_frameCount");issueEvent=(void(*)(void*,int))il::resolve_icall("UnityEngine.GL::GLIssuePluginEvent");
    auto render=il::Exact("UnityEngine.Rendering.HighDefinition","HDRenderPipeline","Render",{"UnityEngine.Rendering.ScriptableRenderContext","System.Collections.Generic.List<UnityEngine.Camera>"});auto end=il::Exact("UnityEngine.Rendering","RenderPipelineManager","EndCameraRendering",{"UnityEngine.Rendering.ScriptableRenderContext","UnityEngine.Camera"});
    auto renderPointer=il::Pointer(render),endPointer=il::Pointer(end);if(!renderPointer||!endPointer||!getMain||!getFrame||!issueEvent)return false;
    auto pipelineClass=il::Class("UnityEngine.Rendering.HighDefinition","HDRenderPipeline");void* nested{};void* requestClass{};
    while(auto candidate=il::class_get_nested_types(pipelineClass,&nested))if(!strcmp(il::class_get_name(candidate),"RenderRequest"))requestClass=candidate;
    auto requestField=requestClass?il::class_get_field_from_name(requestClass,"hdCamera"):nullptr;auto hdClass=il::Class("UnityEngine.Rendering.HighDefinition","HDCamera");hdCameraField=hdClass?il::class_get_field_from_name(hdClass,"camera"):nullptr;
    auto dataClass=il::Class("UnityEngine.Rendering.HighDefinition","HDAdditionalCameraData");historyField=dataClass?il::class_get_field_from_name(dataClass,"hasPersistentHistory"):nullptr;
    auto frameClass=il::Class("UnityEngine.Rendering.HighDefinition","FrameSettings"),maskClass=il::Class("UnityEngine.Rendering.HighDefinition","FrameSettingsOverrideMask"),bitsClass=il::Class("UnityEngine.Rendering","BitArray128");
    auto validatedField=[](void* cls,const char* name,const char* type,size_t offset)->void*{auto field=cls?il::class_get_field_from_name(cls,name):nullptr;return field&&il::Type(il::field_get_type(field))==type&&il::field_get_offset(field)==offset?field:nullptr;};
    customFrameField=validatedField(dataClass,"customRenderingSettings","System.Boolean",0xa7);
    frameSettingsField=validatedField(dataClass,"m_RenderingPathCustomFrameSettings","UnityEngine.Rendering.HighDefinition.FrameSettings",0x118);
    frameMaskField=validatedField(dataClass,"renderingPathCustomFrameSettingsOverrideMask","UnityEngine.Rendering.HighDefinition.FrameSettingsOverrideMask",0x158);
    effectiveSettingsField=validatedField(hdClass,"<frameSettings>k__BackingField","UnityEngine.Rendering.HighDefinition.FrameSettings",0x3e0);
    decalOverrideAvailable=customFrameField&&frameSettingsField&&frameMaskField&&effectiveSettingsField&&frameClass&&maskClass&&bitsClass&&
        il::class_value_size(frameClass,&align)==sizeof(cameraframes::Settings)&&il::class_value_size(maskClass,&align)==sizeof(cameraframes::Mask)&&il::class_value_size(bitsClass,&align)==16&&
        validatedField(frameClass,"bitDatas","UnityEngine.Rendering.BitArray128",sizeof(il::Object))&&validatedField(maskClass,"mask","UnityEngine.Rendering.BitArray128",sizeof(il::Object))&&
        validatedField(bitsClass,"data1","System.UInt64",sizeof(il::Object))&&validatedField(bitsClass,"data2","System.UInt64",sizeof(il::Object)+8);
    disableDecals=decalOverrideAvailable&&GetPrivateProfileIntW(L"Effects",L"DisableDecals",0,ini.c_str())!=0;
    Log("Optional decal depth-prepass comparison disableRequested=%d available=%d (Ctrl+F9; canonical camera unchanged)",disableDecals,decalOverrideAvailable);
    if(historyField&&il::Type(il::field_get_type(historyField))!="System.Boolean")historyField=nullptr;
    hdGetOrCreate=il::Exact(hdClass,"GetOrCreate",{"UnityEngine.Camera","System.Int32"});hdReset=il::Exact(hdClass,"Reset");
    hdFrameCountField=hdClass?il::class_get_field_from_name(hdClass,"cameraFrameCount"):nullptr;if(hdFrameCountField&&il::Type(il::field_get_type(hdFrameCountField))!="System.UInt32")hdFrameCountField=nullptr;
    historyAvailable=historyField&&il::Pointer(hdGetOrCreate)&&il::Pointer(hdReset)&&(il::method_get_flags(hdGetOrCreate,nullptr)&0x10)&&!(il::method_get_flags(hdReset,nullptr)&0x10)&&il::Type(il::method_get_return_type(hdGetOrCreate))=="UnityEngine.Rendering.HighDefinition.HDCamera"&&il::Type(il::method_get_return_type(hdReset))=="System.Void";
    persistentEyeHistory=historyAvailable&&GetPrivateProfileIntW(L"Performance",L"PersistentEyeHistory",1,ini.c_str())!=0;
    freshEyeHistory=GetPrivateProfileIntW(L"Performance",L"FreshEyeHistory",1,ini.c_str())!=0;
    seedEyeAOHistory=GetPrivateProfileIntW(L"Performance",L"SeedEyeAOHistory",1,ini.c_str())!=0;
    Log("Persistent eye history=%d available=%d flagOffset=%zu frameCounterOffset=%zu getOrCreate=%p reset=%p (Ctrl+F10 compares)",persistentEyeHistory,historyAvailable,historyField?il::field_get_offset(historyField):0,hdFrameCountField?il::field_get_offset(hdFrameCountField):0,il::Pointer(hdGetOrCreate),il::Pointer(hdReset));
    auto endRequest=il::Exact(pipelineClass,"EndRenderRequest",{"UnityEngine.Rendering.HighDefinition.HDRenderPipeline.RenderRequest&","UnityEngine.Rendering.CommandBuffer"});auto requestPointer=il::Pointer(endRequest);
    if(!requestClass||!requestField||!hdCameraField||!requestPointer||il::Type(il::field_get_type(requestField))!="UnityEngine.Rendering.HighDefinition.HDCamera"||il::Type(il::field_get_type(hdCameraField))!="UnityEngine.Camera"||il::field_get_offset(requestField)<sizeof(il::Object)||il::class_value_size(requestClass,&align)<16){Log("Render request completion ABI unavailable");return false;}
    requestCameraOffset=il::field_get_offset(requestField)-sizeof(il::Object);if(requestCameraOffset!=0){Log("Unexpected first render-request camera field offset=%zu",requestCameraOffset);return false;}
    bool freshFieldsReady=historyAvailable;for(auto& field:freshFields){field.field=hdClass?il::class_get_field_from_name(hdClass,field.name):nullptr;freshFieldsReady=freshFieldsReady&&field.field&&il::Type(il::field_get_type(field.field))==field.type&&il::field_get_offset(field.field)>=sizeof(il::Object);}
    freshHistoryAvailable=freshFieldsReady;Log("Fresh eye metadata requested=%d available=%d (F5 compares)",freshEyeHistory,freshHistoryAvailable);
    auto ao=il::Exact(pipelineClass,"RenderAmbientOcclusion",{"UnityEngine.Experimental.Rendering.RenderGraphModule.RenderGraph","UnityEngine.Rendering.HighDefinition.HDCamera","UnityEngine.Experimental.Rendering.RenderGraphModule.TextureHandle","UnityEngine.Experimental.Rendering.RenderGraphModule.TextureHandle","UnityEngine.Experimental.Rendering.RenderGraphModule.TextureHandle","UnityEngine.Experimental.Rendering.RenderGraphModule.TextureHandle","UnityEngine.Experimental.Rendering.RenderGraphModule.TextureHandle","UnityEngine.Rendering.HighDefinition.HDUtils.PackedMipChainInfo&","UnityEngine.Rendering.HighDefinition.ShaderVariablesRaytracing","UnityEngine.Experimental.Rendering.RenderGraphModule.TextureHandle"});
    auto temporalAO=il::Exact(pipelineClass,"TemporalDenoiseAO",{"UnityEngine.Experimental.Rendering.RenderGraphModule.RenderGraph","UnityEngine.Rendering.HighDefinition.HDRenderPipeline.RenderAOParameters&","UnityEngine.Experimental.Rendering.RenderGraphModule.TextureHandle","UnityEngine.Experimental.Rendering.RenderGraphModule.TextureHandle","UnityEngine.Experimental.Rendering.RenderGraphModule.TextureHandle","UnityEngine.Experimental.Rendering.RenderGraphModule.TextureHandle","UnityEngine.Experimental.Rendering.RenderGraphModule.TextureHandle"});
    auto textureHandle=il::Class("UnityEngine.Experimental.Rendering.RenderGraphModule","TextureHandle"),rayVariables=il::Class("UnityEngine.Rendering.HighDefinition","ShaderVariablesRaytracing");
    aoReadyField=il::class_get_field_from_name(pipelineClass,"m_AOHistoryReady");auto aoPointer=il::Pointer(ao),temporalPointer=il::Pointer(temporalAO);
    bool aoABI=historyAvailable&&aoPointer&&temporalPointer&&textureHandle&&il::class_value_size(textureHandle,&align)==sizeof(AOHandle)&&rayVariables&&il::class_value_size(rayVariables,&align)>8&&aoReadyField&&il::Type(il::field_get_type(aoReadyField))=="System.Boolean"&&il::field_get_offset(aoReadyField)>=sizeof(il::Object)&&il::Type(il::method_get_return_type(ao))=="UnityEngine.Experimental.Rendering.RenderGraphModule.TextureHandle"&&il::Type(il::method_get_return_type(temporalAO))=="UnityEngine.Experimental.Rendering.RenderGraphModule.TextureHandle"&&!(il::method_get_flags(ao,nullptr)&0x10)&&!(il::method_get_flags(temporalAO,nullptr)&0x10);
    if(aoABI){auto a=MH_CreateHook(aoPointer,&AmbientAO,(void**)&originalAO),b=MH_CreateHook(temporalPointer,&TemporalAO,(void**)&originalTemporalAO);auto c=a==MH_OK&&b==MH_OK?MH_EnableHook(aoPointer):MH_ERROR_NOT_CREATED;auto d=a==MH_OK&&b==MH_OK?MH_EnableHook(temporalPointer):MH_ERROR_NOT_CREATED;seedAOAvailable=a==MH_OK&&b==MH_OK&&c==MH_OK&&d==MH_OK;Log("Eye AO seeding requested=%d available=%d hooks=%d/%d %d/%d AO=%p temporal=%p readyOffset=%zu (Ctrl+F5 compares)",seedEyeAOHistory,seedAOAvailable,a,c,b,d,aoPointer,temporalPointer,il::field_get_offset(aoReadyField));}
    else Log("Eye AO seeding unavailable: exact-build method/value ABI checks failed");
    dlss::Install();
    postfx::Install();
    gcpacing::Install();
    decalprepass::Install();
    shadowreuse::Install();
    auto requestHook=MH_CreateHook(requestPointer,&EndRequest,(void**)&originalEndRequest);if(requestHook!=MH_OK||MH_EnableHook(requestPointer)!=MH_OK)return false;
    Log("Native request completion hook=%p requestSize=%d unboxedHDCameraOffset=%zu HDCamera.cameraOffset=%zu",requestPointer,il::class_value_size(requestClass,&align),requestCameraOffset,il::field_get_offset(hdCameraField));
    auto a=MH_CreateHook(endPointer,&EndCamera,(void**)&originalEnd);auto b=MH_CreateHook(renderPointer,&Render,(void**)&originalRender);if(a!=MH_OK||b!=MH_OK){Log("HDRP hook creation failure %d/%d",a,b);return false;}
    auto c=MH_EnableHook(endPointer);auto d=MH_EnableHook(renderPointer);Log("HDRP hooks=%d/%d render=%p end=%p cachedPtr=%zu contextSize=%zu worldScale=%.3f diagnosticFixedPose=%d",c,d,renderPointer,endPointer,cachedPointerOffset,sizeof(void*),worldScale,force);return c==MH_OK&&d==MH_OK;
}
