#include "Gameplay.h"
#include "GameplayMath.h"
#include "Il2Cpp.h"
#include "OpenXRBridge.h"
#include "WalkingGeometry.h"
#include "WalkingGeometryBank.h"
#include "WalkingPhysics.h"
#include "WalkingContext.h"
#include <MinHook.h>
#include <array>
#include <cstddef>
#include <future>
namespace gameplay {namespace {
using Axis=gameplaymath::Axis;using Hit=gameplaymath::Hit;using FloorRange=gameplaymath::FloorRange;
constexpr int DefaultLayers = -5;
constexpr int AudioLayer = 1 << 9;
constexpr int ArchitectureLayers = (1 << 0) | (1 << 8) | (1 << 10);
constexpr int IgnoreTriggers = 1;
constexpr int IncludeTriggers = 2;

// Exact-build UnityEngine.RaycastHit, stored unboxed in RaycastHit[].
using NativeRaycastHit=walkingphysics::NativeHit;
static_assert(sizeof(NativeRaycastHit) == 44 && offsetof(NativeRaycastHit, colliderId) == 40);

enum class FloorSource { None, Solid, AudioRoom, SceneGeometry };

void(*pushOriginal)(void*,void*,void*);Axis(*leftOriginal)(void*,void*);
void* currentCamField{};void* camTypeField{};void* boxVcamField{};
void* cameraManager{};void* inputManager{};void* uiManager{};
uint32_t managerRoots[3]{};void* lastBox{};uint32_t boxRoot{};
uint64_t cameraEpoch{};
void* getInputActive{};void* getLeft{};void* getPaused{};void* getJournal{};void* frameCount{};void* deltaTime{};void* getMain{};void* outputCamera{};void* isBlending{};void* activeCamera{};
void* raycastAll{};void* sphereCast{};void* componentMethod{};void* colliderType{};
void* findColliderById{};
void* meshColliderClass{};
void* sceneOfGameObject{};
void* scenePath{};
WalkingGeometryBank sceneGeometry;
walkingphysics::Queries collisionFilter;
FloorSource floorSource{};
int lastAudioRoomCollider{};
void* zoomField{};void* savedFovField{};void* cameraPausedField{};
bool installed{},enabled=true,zoomEnabled=true,consumeStick{},stereoEnabled=true,manualMenu{},headRelative=true,referenceValid{},resetRequested{},collisionProbe{};
Vec3 offset{},lastBase{};Quat relativeYaw{},rotationBias{};bool baseValid{};float eyeHeight{},worldScale=1,speed=4.5f,sprintMultiplier=2.f,deadzone=.2f;bool groundReady{};
gameplaymath::NeutralGate inputGate;gameplaymath::ZoomState zoomState;gameplaymath::Walking walking;
uint64_t discoverAt{},lastFrame=UINT64_MAX,reportAt{};unsigned outputCalls{},moveFrames{},blockedFrames{},suppressedReads{},bypassFrames{};
void* Field(void* object,const char* name){if(!object)return nullptr;for(auto c=((il::Object*)object)->klass;c;c=il::class_get_parent(c))if(auto f=il::class_get_field_from_name(c,name))return f;return nullptr;}
template<class T>T Value(void* object,void* field,T fallback={}){if(!object||!field)return fallback;T value{};il::field_get_value(object,field,&value);return value;}
bool Alive(void* object){if(!object)return false;static auto method=il::Exact("UnityEngine","Object","IsNativeObjectAlive",{"UnityEngine.Object"});void* args[]={object};return method&&il::Value<bool>(il::Invoke(method,nullptr,args));}
bool Invoke(void* method,void* self=nullptr,void** args=nullptr){bool ok{};il::Invoke(method,self,args,&ok);return ok;}
void* Find(const char* name){auto cls=il::Class("",name);static auto method=il::Exact("UnityEngine","Resources","FindObjectsOfTypeAll",{"System.Type"});if(!cls||!method)return nullptr;void* args[]={il::type_get_object(il::class_get_type(cls))};auto objects=(il::Array*)il::Invoke(method,nullptr,args);return objects&&objects->length==1?objects->items[0]:nullptr;}
void Discover(){
    if(GetTickCount64()<discoverAt)return;discoverAt=GetTickCount64()+2000;
    void** objects[]={&cameraManager,&inputManager,&uiManager};const char* names[]={"CameraManager","InputManager","UIManager"};
    for(int i=0;i<3;++i)if(!Alive(*objects[i])){if(managerRoots[i])il::gchandle_free(managerRoots[i]);*objects[i]=Find(names[i]);managerRoots[i]=*objects[i]?il::gchandle_new(*objects[i],false):0;Log("Gameplay manager %s=%p",names[i],*objects[i]);}
}
bool Foreground(){DWORD pid{};GetWindowThreadProcessId(GetForegroundWindow(),&pid);return pid==GetCurrentProcessId();}
float Setting(const wchar_t* section,const wchar_t* key,const wchar_t* fallback,float low,float high){wchar_t value[64];GetPrivateProfileStringW(section,key,fallback,value,64,(modulePath.parent_path()/L"AmerzoneVR.ini").c_str());float parsed=(float)_wtof(value);return std::isfinite(parsed)?std::clamp(parsed,low,high):(float)_wtof(fallback);}
void Reset(const char* reason){walkingcontext::Reset();offset={};rotationBias={};groundReady=false;eyeHeight=0;floorSource=FloorSource::None;lastAudioRoomCollider=0;inputGate.armed=false;baseValid=false;Log("Free locomotion reset: %s",reason);}
void* CurrentBox(){void* box{};if(currentCamField)il::field_static_get_value(currentCamField,&box);return Alive(box)?box:nullptr;}
bool Eligible(void* box,void* brain){
    if(!box||Value<int>(box,camTypeField,-1)!=0||!cameraManager||!inputManager||!uiManager)return false;
    if(Value<bool>(cameraManager,cameraPausedField,true)||il::Value<bool>(il::Invoke(getPaused,uiManager))||il::Value<bool>(il::Invoke(getJournal,uiManager)))return false;
    if(!il::Value<bool>(il::Invoke(getInputActive))||il::Value<bool>(il::Invoke(isBlending,brain)))return false;
    auto vcam=Value<void*>(box,boxVcamField);return vcam&&il::Invoke(activeCamera,brain)==vcam;
}
Axis Keyboard(){if(!Foreground())return {};return {(GetAsyncKeyState('D')&0x8000?1.f:0)-(GetAsyncKeyState('A')&0x8000?1.f:0),(GetAsyncKeyState('W')&0x8000?1.f:0)-(GetAsyncKeyState('S')&0x8000?1.f:0)};}
Axis LeftStick(void* self,void* method){auto value=leftOriginal(self,method);if(consumeStick&&self==inputManager&&Foreground()&&xr::InputFocused()){++suppressedReads;return {};}return value;}
// Exclude the camera's own interaction capsule only for the synchronous query
// scope, then restore its previous state before returning to the game loop.
struct SelfColliderGuard {void* collider{};bool enabled{};
    explicit SelfColliderGuard(void* camera,bool queryCollisions=true){if(!queryCollisions)return;void* args[]={colliderType};collider=componentMethod?il::Invoke(componentMethod,camera,args):nullptr;if(collider){enabled=il::Value<bool>(il::Call(collider,"get_enabled"));if(enabled){bool no=false;void* a[]={&no};il::Call(collider,"set_enabled",{"System.Boolean"},a);}}}
    ~SelfColliderGuard(){if(collider&&enabled){bool yes=true;void* a[]={&yes};il::Call(collider,"set_enabled",{"System.Boolean"},a);}}
};
bool IsAudioRoomMesh(int colliderId) {
    if (!colliderId) return false;
    if (colliderId == lastAudioRoomCollider) return true;
    void* args[]{&colliderId};
    auto collider = static_cast<il::Object*>(il::Invoke(findColliderById, nullptr, args));
    if (!collider || collider->klass != meshColliderClass) return false;

    // Indoor sectors may only expose Wwise room meshes in the physics scene.
    // Other Audio triggers include props and localized sound volumes.
    const auto name = il::Text(il::Call(il::Call(collider, "get_gameObject"), "get_name"));
    if (!name.starts_with("AKR_Sector_")) return false;
    lastAudioRoomCollider = colliderId;
    return true;
}

std::string WalkingScene(void* box) {
    if (!box || !sceneOfGameObject || !scenePath) return {};
    const bool previousFailure = il::failed;
    bool ok = false;
    auto object = il::Call(box, "get_gameObject");
    auto scene = object ? il::Invoke(sceneOfGameObject, object) : nullptr;
    auto value = scene ? il::Invoke(scenePath, il::object_unbox(scene), nullptr, &ok) : nullptr;
    auto path = il::Text(value);
    std::replace(path.begin(), path.end(), '\\', '/');
    il::failed = previousFailure;
    return ok ? WalkingGeometryBank::SceneKey(path) : std::string{};
}

void FinishLoadingGeometry() {
    if(sceneGeometry.Poll())Log("Walking chapter geometry ready scene=%s triangles=%zu",sceneGeometry.Requested().c_str(),sceneGeometry.Geometry().TriangleCount());
    static std::string lastFailure;
    if(sceneGeometry.Failed()&&lastFailure!=sceneGeometry.Requested()){
        lastFailure=sceneGeometry.Requested();Log("Walking chapter geometry unavailable scene=%s; native floor queries retained",lastFailure.c_str());
    }else if(!sceneGeometry.Failed())lastFailure.clear();
}

bool QueryFloor(Vec3 start, float distance, FloorRange range, FloorSource source, Hit& hit) {
    const bool audioRoom = source == FloorSource::AudioRoom;
    Vec3 down{0, -1, 0};
    int mask = audioRoom ? AudioLayer : DefaultLayers;
    int triggers = audioRoom ? IncludeTriggers : IgnoreTriggers;
    void* args[]{&start, &down, &distance, &mask, &triggers};
    auto hits = static_cast<il::Array*>(il::Invoke(raycastAll, nullptr, args));
    if (!hits || hits->length > 256) return false;
    const auto root = il::gchandle_new(hits, false);
    if (!root) return false;

    const auto data = reinterpret_cast<const uint8_t*>(hits) + offsetof(il::Array, items);
    bool found = false;
    float nearest = distance;
    for (uintptr_t i = 0; i < hits->length; ++i) {
        NativeRaycastHit native{};
        std::memcpy(&native, data + i * sizeof(native), sizeof(native));
        const Hit candidate{native.distance, native.point, native.normal};
        if (!gameplaymath::IsWalkableFloor(candidate, nearest, walking.slopeCos, range)) continue;
        if (collisionFilter.IsPostProcessCollider(native.colliderId)) continue;
        if (audioRoom && !IsAudioRoomMesh(native.colliderId)) continue;
        hit = candidate;
        nearest = candidate.distance;
        found = true;
    }
    il::gchandle_free(root);
    return found;
}

FloorSource Ground(Vec3 start, float distance, FloorRange range, Hit& hit) {
    // Too high a solid surface still blocks the step. A surface far below the
    // usable height may be another storey beneath an audio-only room.
    if (QueryFloor(start, distance, {range.minimumY, start.y}, FloorSource::Solid, hit))
        return hit.point.y <= range.maximumY ? FloorSource::Solid : FloorSource::None;
    if (findColliderById && QueryFloor(start, distance, range, FloorSource::AudioRoom, hit))
        return FloorSource::AudioRoom;
    return FloorSource::None;
}

bool GroundForStep(Vec3 start, float distance, FloorRange range, Hit& hit) {
    if (floorSource == FloorSource::SceneGeometry && sceneGeometry.Ready() &&
        sceneGeometry.Geometry().Floor(start,distance,range,walking.slopeCos,hit))return true;
    const auto native=Ground(start,distance,range,hit);
    if(native!=FloorSource::None){floorSource=native;return true;}
    if(sceneGeometry.Ready()&&sceneGeometry.Geometry().Floor(start,distance,range,walking.slopeCos,hit)){
        floorSource=FloorSource::SceneGeometry;return true;
    }
    return false;
}

FloorSource InitialGround(Vec3 position, Hit& hit) {
    auto start = position;
    start.y += .1f * worldScale;
    const auto architectural=[&]{return sceneGeometry.Ready()&&sceneGeometry.Geometry().Floor(start,4.f*worldScale,
            {position.y-2.55f*worldScale,position.y-.9f*worldScale},walking.slopeCos,hit);};
    if (sceneGeometry.Requested()=="Chapter01_Lighthouse" && architectural())
        return FloorSource::SceneGeometry;
    const auto native=Ground(start,6*worldScale,{position.y-4*worldScale,position.y-.6f*worldScale},hit);
    if(native!=FloorSource::None)return native;
    if (architectural())
        return FloorSource::SceneGeometry;
    return FloorSource::None;
}

bool Sweep(Vec3 start,float radius,Vec3 direction,float distance,Hit& hit){
    alignas(16) NativeRaycastHit native{};
    int mask = floorSource == FloorSource::SceneGeometry ? ArchitectureLayers : DefaultLayers;
    int triggers = IgnoreTriggers;
    float nativeLimit = distance;
    void* args[]{&start, &radius, &direction, &native, &distance, &mask, &triggers};
    bool found = il::Value<bool>(il::Invoke(sphereCast, nullptr, args)) &&
        gameplaymath::Finite(native.point) && gameplaymath::Finite(native.normal) &&
        native.distance >= 0 && native.distance <= distance;
    found=collisionFilter.FilterSphereHit(start,radius,direction,distance,mask,triggers,found,native);
    if (found) {
        hit = {native.distance, native.point, native.normal};
        nativeLimit = native.distance;
    }
    if (sceneGeometry.Ready() &&
        sceneGeometry.Geometry().Sweep(start, radius, direction, nativeLimit, hit)) return true;
    return found;
}
void Report(bool allowed,int mode,bool xrFocused=false,bool foreground=false,bool eligible=false){if(GetTickCount64()<reportAt)return;reportAt=GetTickCount64()+5000;Log("Locomotion enabled=%d allowed=%d mode=%d xrFocused=%d foreground=%d eligible=%d manualMenu=%d stereo=%d floorReady=%d eyeHeight=%.4f offset=(%.4f %.4f %.4f) outputCalls=%u moveFrames=%u blockedFrames=%u stickSuppressed=%u ctrlBypassFrames=%u",enabled,allowed,mode,xrFocused,foreground,eligible,manualMenu,stereoEnabled,groundReady,eyeHeight,offset.x,offset.y,offset.z,outputCalls,moveFrames,blockedFrames,suppressedReads,bypassFrames);outputCalls=moveFrames=blockedFrames=suppressedReads=bypassFrames=0;}
bool ClearContextPath(Vec3 from, Vec3 to) {
    const auto delta = to - from;
    const float distance = gameplaymath::Length(delta);
    if (distance < .001f) return true;
    SelfColliderGuard self(il::Invoke(getMain));
    Hit hit{};
    return !Sweep(from, .10f * worldScale, delta * (1 / distance), distance, hit);
}
void ApplyWalkTransform(void* transform, Vec3 base, Quat rotation) {
    auto position = base + offset;
    void* p[]{&position}; void* r[]{&rotation};
    il::Call(transform, "set_position", {"UnityEngine.Vector3"}, p);
    il::Call(transform, "set_rotation", {"UnityEngine.Quaternion"}, r);
}
void Push(void* brain,void* state,void* info){
    pushOriginal(brain,state,info);if(!installed)return;
    bool priorFailure=il::failed;il::failed=false;
    auto camera=il::Invoke(outputCamera,brain);if(!camera||camera!=il::Invoke(getMain)){il::failed=priorFailure;return;}
    FinishLoadingGeometry();
    Discover();auto box=CurrentBox();
    if(resetRequested&&walkingcontext::Waiting()){resetRequested=false;Reset("F9 return during native area handoff");}
    if(collisionProbe){collisionProbe=false;gameplay::ProbeCollision(camera);}
    auto transform=il::Call(camera,"get_transform");auto base=il::Value<Vec3>(il::Call(transform,"get_position"));auto rotation=il::Value<Quat>(il::Call(transform,"get_rotation"));int mode=box?Value<int>(box,camTypeField,-1):-1;
    bool nativeContext=box&&mode==0&&Value<void*>(box,boxVcamField)==il::Invoke(activeCamera,brain)&&!il::Value<bool>(il::Invoke(isBlending,brain));
    // Keep the held walking input armed through the native navigation/state
    // input blocker. Menus and focus loss still require a neutral release.
    const bool nativeReady = nativeContext && (!walkingcontext::Waiting() || Eligible(box,brain));
    const bool carried = gameplaymath::Finite(base) && walkingcontext::Continue(box, base, rotation, nativeReady, offset, rotationBias);
    if(box!=lastBox){++cameraEpoch;if(boxRoot)il::gchandle_free(boxRoot);lastBox=box;boxRoot=box?il::gchandle_new(box,false):0;sceneGeometry.Select(WalkingScene(box));collisionFilter.SelectScene(sceneGeometry.Requested());Log("Walking chapter selected scene=%s ready=%d",sceneGeometry.Requested().c_str(),sceneGeometry.Ready());zoomState={};if(!carried)Reset("native camera/scene changed");}
    rotation=Mul(rotationBias,rotation);
    if (carried && walkingcontext::Waiting()) {
        consumeStick=stereoEnabled&&!manualMenu&&xr::InputFocused();
        if(!consumeStick)inputGate.armed=false;
        ApplyWalkTransform(transform,base,rotation);
        Report(false,mode);il::failed=priorFailure;return;
    }
    if(!gameplaymath::Finite(base)||!nativeContext){consumeStick=false;inputGate.armed=false;Report(false,mode);il::failed=priorFailure;return;}
    uint64_t frame=(uint32_t)il::Value<int>(il::Invoke(frameCount));bool newFrame=frame!=lastFrame;
    if(newFrame){lastFrame=frame;++outputCalls;if(!carried&&baseValid&&gameplaymath::Length(base-lastBase)>worldScale){Reset("authored camera moved");rotation=il::Value<Quat>(il::Call(transform,"get_rotation"));}lastBase=base;baseValid=true;if(resetRequested){resetRequested=false;Reset("F9 return to authored position");rotation=il::Value<Quat>(il::Call(transform,"get_rotation"));lastBase=base;baseValid=true;}}
    // XR focus is authoritative for controller input. A VR runtime overlay can
    // take Windows foreground while the game session remains focused.
    const bool xrFocused=xr::InputFocused(),foreground=Foreground(),eligible=Eligible(box,brain);
    bool allowed=enabled&&stereoEnabled&&!manualMenu&&xrFocused&&eligible;
    consumeStick=allowed;
    bool movedThisFrame = false;
    if(newFrame){
        Axis pad=inputManager&&leftOriginal?leftOriginal(inputManager,getLeft):Axis{};Axis input=gameplaymath::Combine(Keyboard(),gameplaymath::Deadzone(pad,deadzone));input=inputGate.Filter(input,allowed);
        float dt=il::Value<float>(il::Invoke(deltaTime));auto heading=gameplaymath::WalkingHeading(rotation,relativeYaw,headRelative,referenceValid);bool sprint=allowed&&(GetAsyncKeyState(VK_SHIFT)&0x8000);auto displacement=gameplaymath::Movement(input,heading,speed*(sprint?sprintMultiplier:1.f)*worldScale,dt);
        if (gameplaymath::Length(displacement) > .00001f) {
            const bool bypassCollision=allowed&&(GetAsyncKeyState(VK_CONTROL)&0x8000);
            SelfColliderGuard self(camera,!bypassCollision);
            const auto position = base + offset;
            if (!bypassCollision&&!groundReady) {
                Hit floor{};
                const auto source = InitialGround(position, floor);
                if (source != FloorSource::None) {
                    eyeHeight = position.y - floor.point.y;
                    groundReady = true;
                    floorSource = source;
                    Log("Walking ground initialized source=%s eyeHeight=%.4f",
                        source == FloorSource::SceneGeometry ? "chapter architecture" :
                        source == FloorSource::AudioRoom ? "audio room mesh" : "solid collider", eyeHeight);
                }
            }
            auto next = position;
            if (groundReady||bypassCollision) {
                const float floorY = position.y - eyeHeight;
                const FloorRange range{floorY - walking.stepDown - .001f,
                                       floorY + walking.stepUp + .001f};
                const auto stepGround = [range](Vec3 start, float distance, Hit& floor) {
                    return GroundForStep(start, distance, range, floor);
                };
                next = gameplaymath::Walk(position, displacement, eyeHeight, walking, &Sweep, stepGround,bypassCollision);
            }
            if (gameplaymath::Length(next - position) > .000001f) {
                offset = next - base;
                movedThisFrame = true;
                ++moveFrames;
                if(bypassCollision)++bypassFrames;
            } else {
                ++blockedFrames;
            }
        }
    }
    if (!il::failed && movedThisFrame && allowed) {
        walkingcontext::Update(box,base+offset,rotation,&ClearContextPath,brain);
    }
    if(!il::failed&&(gameplaymath::Length(offset)>.000001f||std::abs(rotationBias.w-1.f)>.000001f))ApplyWalkTransform(transform,base,rotation);
    if(il::failed){consumeStick=false;enabled=false;Log("Locomotion disabled after optional gameplay API failure");}
    Report(allowed,mode,xrFocused,foreground,eligible);il::failed=priorFailure;
}
bool Type(void* field,const char* type){return field&&il::Type(il::field_get_type(field))==type;}
}
bool Install(float scale){
    worldScale=scale;auto ini=modulePath.parent_path()/L"AmerzoneVR.ini";enabled=GetPrivateProfileIntW(L"Locomotion",L"Enabled",1,ini.c_str())!=0;zoomEnabled=GetPrivateProfileIntW(L"Zoom",L"Enabled",1,ini.c_str())!=0;headRelative=GetPrivateProfileIntW(L"Locomotion",L"HeadRelative",1,ini.c_str())!=0;speed=Setting(L"Locomotion",L"SpeedMetersPerSecond",L"4.5",.1f,5);sprintMultiplier=Setting(L"Locomotion",L"SprintMultiplier",L"2.0",1,4);deadzone=Setting(L"Locomotion",L"StickDeadzone",L"0.2",.05f,.8f);
    collisionProbe=GetPrivateProfileIntW(L"Debug",L"ProbeCollisionAPIs",0,ini.c_str())!=0;
    walking.radius=Setting(L"Locomotion",L"BodyRadiusMeters",L"0.20",.1f,.5f)*worldScale;walking.skin=.02f*worldScale;walking.stepUp=Setting(L"Locomotion",L"StepHeightMeters",L"0.35",.05f,.5f)*worldScale;walking.stepDown=.5f*worldScale;
    walking.slideIterations=std::clamp<int>(GetPrivateProfileIntW(L"Locomotion",L"SlideIterations",6,ini.c_str()),2,8);
    walking.floorFootprint=GetPrivateProfileIntW(L"Locomotion",L"FloorFootprint",1,ini.c_str())!=0;
    auto cameraClass=il::Class("","CameraManager"),boxClass=il::Class("","GameplayCamBox"),camManagerClass=il::Class("","GameplayCamManager");if(!cameraClass||!boxClass||!camManagerClass)return false;
    zoomField=il::class_get_field_from_name(cameraClass,"isZoomed");savedFovField=il::class_get_field_from_name(cameraClass,"savedFOV");for(auto c=cameraClass;c&&!cameraPausedField;c=il::class_get_parent(c))cameraPausedField=il::class_get_field_from_name(c,"isPaused");
    currentCamField=il::class_get_field_from_name(camManagerClass,"currentCam");camTypeField=il::class_get_field_from_name(boxClass,"cameraType");boxVcamField=il::class_get_field_from_name(boxClass,"vcam");
    getInputActive=il::Exact("","InputManager","get_InputsActive");getLeft=il::Exact("","InputManager","get_leftStickValue");getPaused=il::Exact("","UIManager","get_IsInPause");getJournal=il::Exact("","UIManager","get_JournalOrNotebookOpen");frameCount=il::Exact("UnityEngine","Time","get_frameCount");deltaTime=il::Exact("UnityEngine","Time","get_deltaTime");getMain=il::Exact("UnityEngine","Camera","get_main");outputCamera=il::Exact("Cinemachine","CinemachineBrain","get_OutputCamera");isBlending=il::Exact("Cinemachine","CinemachineBrain","get_IsBlending");activeCamera=il::Exact("Cinemachine","CinemachineBrain","get_ActiveVirtualCamera");
    raycastAll=il::Exact("UnityEngine","Physics","RaycastAll",{"UnityEngine.Vector3","UnityEngine.Vector3","System.Single","System.Int32","UnityEngine.QueryTriggerInteraction"});sphereCast=il::Exact("UnityEngine","Physics","SphereCast",{"UnityEngine.Vector3","System.Single","UnityEngine.Vector3","UnityEngine.RaycastHit&","System.Single","System.Int32","UnityEngine.QueryTriggerInteraction"});
    componentMethod=il::Exact("UnityEngine","Component","GetComponent",{"System.Type"});auto colliderClass=il::Class("UnityEngine","CapsuleCollider");colliderType=colliderClass?il::type_get_object(il::class_get_type(colliderClass)):nullptr;
    auto hit=il::Class("UnityEngine","RaycastHit");uint32_t align{};auto hitPoint=hit?il::class_get_field_from_name(hit,"m_Point"):nullptr;auto hitNormal=hit?il::class_get_field_from_name(hit,"m_Normal"):nullptr;auto hitDistance=hit?il::class_get_field_from_name(hit,"m_Distance"):nullptr;
    auto push=il::Exact("Cinemachine","CinemachineBrain","PushStateToUnityCamera",{"Cinemachine.CameraState&"});auto target=il::Pointer(push),left=il::Pointer(getLeft);
    if(!Type(zoomField,"System.Boolean")||!Type(savedFovField,"System.Single")||!Type(cameraPausedField,"System.Boolean")||!Type(currentCamField,"GameplayCamBox")||!Type(camTypeField,"GameplayCamType")||!Type(boxVcamField,"Cinemachine.CinemachineVirtualCamera")||!target||!left||!getInputActive||!getPaused||!getJournal||!frameCount||!deltaTime||!getMain||!outputCamera||!isBlending||!activeCamera||!raycastAll||!sphereCast||!componentMethod||!colliderType||!hit||il::class_value_size(hit,&align)!=sizeof(NativeRaycastHit)||!hitPoint||!hitNormal||!hitDistance||il::field_get_offset(hitPoint)!=16||il::field_get_offset(hitNormal)!=28||il::field_get_offset(hitDistance)!=44){Log("Gameplay extension rejected unsupported exact-build ABI");return false;}
    auto hitCollider = il::class_get_field_from_name(hit, "m_Collider");
    meshColliderClass = il::Class("UnityEngine", "MeshCollider");
    if (meshColliderClass && Type(hitCollider, "System.Int32") &&
        il::field_get_offset(hitCollider) == sizeof(il::Object) + offsetof(NativeRaycastHit, colliderId)) {
        auto lookup = il::Exact("UnityEngine", "Object", "FindObjectFromInstanceID", {"System.Int32"});
        if (il::Pointer(lookup)) findColliderById = lookup;
    }
    Log("Walking audio room floor fallback available=%d", findColliderById != nullptr);
    const bool filterRequested=GetPrivateProfileIntW(L"Locomotion",L"IgnorePostProcessColliders",1,ini.c_str())!=0;
    Log("Walking post-process volume collision filter requested=%d available=%d radius=%.3f skin=%.3f",
        filterRequested,collisionFilter.Initialize(filterRequested),walking.radius,walking.skin);
    auto scene = il::Class("UnityEngine.SceneManagement", "Scene");
    uint32_t sceneAlignment{};
    if (scene && il::class_value_size(scene, &sceneAlignment) == sizeof(int32_t)) {
        auto gameObjectScene = il::Exact("UnityEngine", "GameObject", "get_scene");
        auto getPath = il::Exact(scene, "get_path");
        if (gameObjectScene && getPath &&
            il::Type(il::method_get_return_type(gameObjectScene)) == "UnityEngine.SceneManagement.Scene" &&
            il::Type(il::method_get_return_type(getPath)) == "System.String") {
            sceneOfGameObject = gameObjectScene;
            scenePath = getPath;
            sceneGeometry.Configure(modulePath.parent_path());
        }
    }
    walkingcontext::Install(worldScale);
    auto a=MH_CreateHook(target,&Push,(void**)&pushOriginal);auto b=MH_CreateHook(left,&LeftStick,(void**)&leftOriginal);if(a!=MH_OK||b!=MH_OK){Log("Gameplay hook creation=%d/%d",a,b);return false;}auto c=MH_EnableHook(left);auto d=MH_EnableHook(target);installed=c==MH_OK&&d==MH_OK;
    Log("Gameplay native output hooks installed=%d output=%p leftStick=%p zoom=%d walking=%d speed=%.3fm/s shiftSpeed=%.3fm/s headRelative=%d; hold Ctrl + movement for collision bypass at current height",installed,target,left,zoomEnabled,enabled,speed,speed*sprintMultiplier,headRelative);return installed;
}
float Zoom(void* camera){
    if(!installed||!zoomEnabled||!camera)return 1;bool prior=il::failed;il::failed=false;Discover();float current=il::Value<float>(il::Call(camera,"get_fieldOfView"));float factor=zoomState.Update(Value<bool>(cameraManager,zoomField),Value<float>(cameraManager,savedFovField,current),current);
    static float reported=-1;if(std::abs(factor-reported)>.02f){reported=factor;Log("VR zoom nativeFOV=%.5f unzoomedFOV=%.5f magnification=%.5f",current,zoomState.baseline,factor);}if(il::failed)factor=1;il::failed=prior;return factor;
}
void Reference(Quat nativeRotation,Quat headRotation,bool stereo,bool panel){relativeYaw=Mul(Inv(Yaw(nativeRotation)),Yaw(headRotation));referenceValid=true;Context(stereo,panel);}
void Context(bool stereo,bool panel){stereoEnabled=stereo;manualMenu=panel;if(!stereo||panel){consumeStick=false;inputGate.armed=false;}}
bool WalkingEnabled(){return enabled;}
void SetWalkingEnabled(bool value){if(enabled==value)return;enabled=value;consumeStick=false;inputGate.armed=false;Log("Free walking configured enabled=%d",enabled);}
void ResetLocomotion(){resetRequested=true;}
uint64_t CameraEpoch(){return cameraEpoch;}
float BodyRadiusMeters(){return walking.radius/worldScale;}
float StepHeightMeters(){return walking.stepUp/worldScale;}
int SlideIterations(){return walking.slideIterations;}
bool FloorFootprint(){return walking.floorFootprint;}
bool HeadRelativeWalking(){return headRelative;}
void SetHeadRelativeWalking(bool value){if(headRelative==value)return;headRelative=value;inputGate.armed=false;Log("Walking forward direction=%s",headRelative?"Headset":"Game");}
void ConfigureWalking(float radius,float step,int slides,bool footprint){
    if(!std::isfinite(radius)||!std::isfinite(step))return;
    walking.radius=std::clamp(radius,.1f,.5f)*worldScale;walking.stepUp=std::clamp(step,.05f,.5f)*worldScale;
    walking.slideIterations=std::clamp(slides,2,8);walking.floorFootprint=footprint;
    Log("Walking configured bodyDiameter=%.3fm step=%.3fm slides=%d footprint=%d",2*radius,step,walking.slideIterations,footprint);
}
void ToggleZoom(){zoomEnabled=!zoomEnabled;zoomState={};Log("F10 native zoom in VR=%d",zoomEnabled);}
void ProbeCollision(void* camera){if(!installed||!camera)return;auto transform=il::Call(camera,"get_transform");auto position=il::Value<Vec3>(il::Call(transform,"get_position"));Hit floor{};bool ground=InitialGround(position,floor)!=FloorSource::None;Hit obstacle{};auto direction=Rotate(Yaw(il::Value<Quat>(il::Call(transform,"get_rotation"))),{0,0,1});bool swept=Sweep(position,.2f,direction,2,obstacle);Log("Retained physics API queries ground=%d groundDistance=%.6f sweepHit=%d sweepDistance=%.6f",ground,floor.distance,swept,obstacle.distance);}
}
