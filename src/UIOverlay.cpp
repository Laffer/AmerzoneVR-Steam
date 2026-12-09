#include "UIOverlay.h"
#include "Il2Cpp.h"
#include "OpenXRBridge.h"
#include "UnityTexture.h"
#include "UISizing.h"
#include "UIPlacement.h"
#include "UIDepth.h"
#include "UIDepthPolicy.h"
#include "GameplayMath.h"
namespace ui {namespace {
struct Capture {void* texture{};void* prepare{};void* restore{};void* backIdentifier{};ID3D11Texture2D* native{};uisizing::Size size{};uisizing::Rect restoreRect{};std::vector<uint32_t> roots;};
Capture current;
void* emitWorldGeometry{};
bool worldGeometryChecked{},worldGeometryAvailable{},worldGeometryRequested=true,worldGeometryReported{};
void* setup{};void* execute{};void* draw{};void* submit{};void* screenWidth{};void* screenHeight{};
void* textureClass{};void* bufferClass{};void* identifierClass{};void* textureCtor{};void* bufferCtor{};void* setTarget{};void* clearTarget{};void* setViewport{};void* targetCtor{};void* backCtor{};void* destroy{};
bool attempted{},available{},configured{},followNative=true,captured{};uisizing::Size legacy{1280,720};unsigned generation{};
void Configure(){
    if(configured)return;configured=true;auto ini=modulePath.parent_path()/L"AmerzoneVR.ini";
    followNative=GetPrivateProfileIntW(L"UI",L"FollowNativeResolution",1,ini.c_str())!=0;
    legacy.width=GetPrivateProfileIntW(L"UI",L"LegacyCaptureWidth",1280,ini.c_str());legacy.height=GetPrivateProfileIntW(L"UI",L"LegacyCaptureHeight",720,ini.c_str());
    if(!uisizing::Valid(legacy))legacy={1280,720};
    uidepth::Configure(ini);
    Log("UI native viewport correction initial=%d comparisonSize=%dx%d (F7 compares)",followNative,legacy.width,legacy.height);
}
void* Root(Capture& capture,void* obj){if(obj)capture.roots.push_back(il::gchandle_new(obj,false));return obj;}
bool Invoke(void* method,void* self=nullptr,void** args=nullptr){bool ok{};il::Invoke(method,self,args,&ok);return ok;}
void Release(Capture& capture){
    if(capture.prepare)il::Call(capture.prepare,"Release");if(capture.restore)il::Call(capture.restore,"Release");
    if(capture.texture&&destroy){void* args[]={capture.texture};Invoke(destroy,nullptr,args);}
    for(auto handle:capture.roots)il::gchandle_free(handle);capture={};
}
bool Initialize(){
    auto ctx=il::Class("UnityEngine.Rendering","ScriptableRenderContext");bufferClass=il::Class("UnityEngine.Rendering","CommandBuffer");textureClass=il::Class("UnityEngine","RenderTexture");identifierClass=il::Class("UnityEngine.Rendering","RenderTargetIdentifier");
    setup=il::Exact(ctx,"SetupCameraProperties",{"UnityEngine.Camera","System.Boolean"});execute=il::Exact(ctx,"ExecuteCommandBuffer",{"UnityEngine.Rendering.CommandBuffer"});draw=il::Exact(ctx,"DrawUIOverlay",{"UnityEngine.Camera"});submit=il::Exact(ctx,"Submit");
    textureCtor=il::Exact(textureClass,".ctor",{"System.Int32","System.Int32","System.Int32","UnityEngine.RenderTextureFormat","UnityEngine.RenderTextureReadWrite"});bufferCtor=il::Exact(bufferClass,".ctor");setTarget=il::Exact(bufferClass,"SetRenderTarget",{"UnityEngine.Rendering.RenderTargetIdentifier"});clearTarget=il::Exact(bufferClass,"ClearRenderTarget",{"System.Boolean","System.Boolean","UnityEngine.Color","System.Single"});setViewport=il::Exact(bufferClass,"SetViewport",{"UnityEngine.Rect"});
    targetCtor=il::Exact(identifierClass,".ctor",{"UnityEngine.Texture"});backCtor=il::Exact(identifierClass,".ctor",{"UnityEngine.Rendering.BuiltinRenderTextureType"});destroy=il::Exact("UnityEngine","Object","Destroy",{"UnityEngine.Object"});screenWidth=il::Exact("UnityEngine","Screen","get_width");screenHeight=il::Exact("UnityEngine","Screen","get_height");
    if(!ctx||!bufferClass||!textureClass||!identifierClass||!setup||!execute||!draw||!submit||!textureCtor||!bufferCtor||!setTarget||!clearTarget||!setViewport||!targetCtor||!backCtor||!destroy||!screenWidth||!screenHeight||!NativeTextureAPI()){Log("UI capture APIs unavailable; F3 desktop-menu mode remains available");return false;}
    uint32_t align{};if(il::class_value_size(ctx,&align)!=8||il::class_value_size(identifierClass,&align)!=40){Log("UI context/target value-type ABI mismatch");return false;}return true;
}
bool RestoreCommands(Capture& capture,uisizing::Rect rect){
    il::Call(capture.restore,"Clear");void* targetArgs[]={il::object_unbox(capture.backIdentifier)};void* viewportArgs[]={&rect};
    bool ok=Invoke(setTarget,capture.restore,targetArgs)&&Invoke(setViewport,capture.restore,viewportArgs);if(ok)capture.restoreRect=rect;return ok;
}
bool Create(Capture& capture,uisizing::Size size,uisizing::Rect restoreRect){
    int w=size.width,h=size.height,depth=24,format=0,rw=2,hide=61;capture.texture=Root(capture,il::object_new(textureClass));void* args[]={&w,&h,&depth,&format,&rw};if(!Invoke(textureCtor,capture.texture,args))return false;
    void* hideArgs[]={&hide};il::Call(capture.texture,"set_hideFlags",{"UnityEngine.HideFlags"},hideArgs);void* nameArgs[]={il::string_new("AmerzoneVR_UI")};il::Call(capture.texture,"set_name",{"System.String"},nameArgs);if(!il::Value<bool>(il::Call(capture.texture,"Create")))return false;
    capture.native=NativeTexture(capture.texture);if(!capture.native)return false;D3D11_TEXTURE2D_DESC nativeDesc{};capture.native->GetDesc(&nativeDesc);if(nativeDesc.Width!=w||nativeDesc.Height!=h||nativeDesc.SampleDesc.Count!=1)return false;
    capture.prepare=Root(capture,il::object_new(bufferClass));capture.restore=Root(capture,il::object_new(bufferClass));if(!Invoke(bufferCtor,capture.prepare)||!Invoke(bufferCtor,capture.restore))return false;
    auto target=Root(capture,il::object_new(identifierClass));capture.backIdentifier=Root(capture,il::object_new(identifierClass));void* targetArgs[]={capture.texture};int cameraTarget=2;void* backArgs[]={&cameraTarget};
    if(!Invoke(targetCtor,il::object_unbox(target),targetArgs)||!Invoke(backCtor,il::object_unbox(capture.backIdentifier),backArgs))return false;
    uisizing::Rect rect{0,0,(float)w,(float)h};struct Color {float r,g,b,a;} color{};bool yes=true;float farDepth=1;
    void* bind[]={il::object_unbox(target)};void* clearArgs[]={&yes,&yes,&color,&farDepth};void* viewportArgs[]={&rect};
    bool ok=Invoke(setTarget,capture.prepare,bind)&&Invoke(clearTarget,capture.prepare,clearArgs)&&Invoke(setViewport,capture.prepare,viewportArgs)&&RestoreCommands(capture,restoreRect);if(ok)capture.size=size;return ok;
}
}
void PrepareWorldGeometry(void* leftCamera,void* rightCamera){
    if(!leftCamera||!rightCamera||leftCamera==rightCamera)return;
    if(!worldGeometryChecked){
        worldGeometryChecked=true;
        auto ini=modulePath.parent_path()/L"AmerzoneVR.ini";
        worldGeometryRequested=GetPrivateProfileIntW(L"UI",L"WorldSpaceGeometry",1,ini.c_str())!=0;
        emitWorldGeometry=il::Exact("UnityEngine.Rendering","ScriptableRenderContext","EmitGeometryForCamera",{"UnityEngine.Camera"});
        worldGeometryAvailable=emitWorldGeometry&&il::Pointer(emitWorldGeometry)
            &&il::Type(il::method_get_return_type(emitWorldGeometry))=="System.Void"
            &&(il::method_get_flags(emitWorldGeometry,nullptr)&0x10)!=0;
        Log("World-space UI geometry requested=%d available=%d method=%p (UI.WorldSpaceGeometry; manually rendered eye cameras)",worldGeometryRequested,worldGeometryAvailable,emitWorldGeometry);
    }
    if(!worldGeometryRequested||!worldGeometryAvailable)return;
    // The disabled manual Game cameras do not receive the normal player-loop
    // UI emission. HDRP only emits it itself for Reflection/Preview cameras.
    // Emit before HDRP obtains culling parameters/renderer lists so world-space
    // computer screens remain real scene geometry at their authored depth.
    // Do not change any Canvas, its event camera, transform, shader or UI plane.
    const bool priorFailure=il::failed;
    bool leftOkay{},rightOkay{};
    void* leftArgs[]{leftCamera};void* rightArgs[]{rightCamera};
    il::Invoke(emitWorldGeometry,nullptr,leftArgs,&leftOkay);
    il::Invoke(emitWorldGeometry,nullptr,rightArgs,&rightOkay);
    il::failed=priorFailure;
    if(!leftOkay||!rightOkay){
        worldGeometryAvailable=false;
        Log("World-space UI emission unavailable after invocation failure left=%d right=%d; legacy rendering retained",leftOkay,rightOkay);
    }else if(!worldGeometryReported){
        worldGeometryReported=true;
        Log("World-space UI geometry emitted before HDRP culling for both eyes left=%p right=%p",leftCamera,rightCamera);
    }
}
bool ToggleViewportCorrection(){Configure();followNative=!followNative;Log("F7 UI native viewport correction=%d",followNative);return followNative;}
bool ToggleInteractionDepth(){Configure();return uidepth::Toggle();}
bool Ready(){return available&&captured;}
void Render(void* context,void* camera,uint64_t pair,Vec3 recenterOrigin,Quat recenterYaw,float renderZoom){
    captured=false;
    Configure();if(!attempted){attempted=true;available=Initialize();}if(!available)return;
    uisizing::Size screen{il::Value<int>(il::Invoke(screenWidth)),il::Value<int>(il::Invoke(screenHeight))};auto cameraRect=il::Value<uisizing::Rect>(il::Call(camera,"get_pixelRect"));
    auto nativeSize=uisizing::Resolve(screen,cameraRect);auto desired=followNative?nativeSize:legacy;if(!uisizing::Valid(desired))return;
    bool created=current.texture&&il::Value<bool>(il::Call(current.texture,"IsCreated"));
    if(!created||current.size!=desired){
        Capture next;if(!Create(next,desired,cameraRect)){Release(next);Log("UI capture resize failed requested=%dx%d; stale-sized UI skipped",desired.width,desired.height);return;}
        auto old=std::move(current);current=std::move(next);Release(old);++generation;
        Log("UI viewport generation=%u correction=%d screen=%dx%d cameraRect=(%.1f %.1f %.1f %.1f) capture=%dx%d native=%p",generation,followNative,screen.width,screen.height,cameraRect.x,cameraRect.y,cameraRect.width,cameraRect.height,current.size.width,current.size.height,current.native);
    }else if(current.restoreRect!=cameraRect&&!RestoreCommands(current,cameraRect))return;
    void* ctx=context;bool stereo=false;void* setupArgs[]={camera,&stereo};void* cameraArgs[]={camera};void* prepareArgs[]={current.prepare};void* restoreArgs[]={current.restore};
    bool ok=Invoke(setup,&ctx,setupArgs)&&Invoke(execute,&ctx,prepareArgs)&&Invoke(draw,&ctx,cameraArgs);bool restored=Invoke(execute,&ctx,restoreArgs);bool submitted=Invoke(submit,&ctx);
    if(!ok||!restored||!submitted){available=false;Log("UI capture disabled after invocation failure");return;}
    xr::UIPlacement placement{};
    if(followNative){auto projection=gameplaymath::UnzoomUI(il::Value<Matrix>(il::Call(camera,"get_projectionMatrix")),renderZoom);auto mapped=uiplacement::Build(projection,cameraRect,current.size,recenterOrigin,recenterYaw);if(mapped.valid){mapped=uiplacement::AtDistance(mapped,{recenterOrigin.x,recenterOrigin.y,-recenterOrigin.z},uidepth::DefaultDistance,uidepth::Resolve(camera));placement.pose.position={mapped.position.x,mapped.position.y,mapped.position.z};placement.pose.orientation={mapped.orientation.x,mapped.orientation.y,mapped.orientation.z,mapped.orientation.w};placement.size={mapped.width,mapped.height};placement.valid=true;}}
    xr::PublishUI(current.native,pair,placement);
    captured=true;
}
}
