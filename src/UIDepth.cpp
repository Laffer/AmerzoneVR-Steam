#include "UIDepth.h"
#include "UIDepthPolicy.h"
#include "Il2Cpp.h"
#include <algorithm>
#include <cstddef>
#include <utility>
#include <atomic>

namespace uidepth { namespace {
struct V2 {float x,y;};
struct Ray {Vec3 origin,direction;};
struct Hit {Vec3 point,normal;uint32_t face;float distance;float uv[2];int collider;};
struct Bounds {Vec3 center,extents;};
static_assert(sizeof(V2)==8&&sizeof(Ray)==24&&sizeof(Hit)==44&&offsetof(Hit,collider)==40&&sizeof(Bounds)==24);
template<class R,class... A>struct Method {
    using Fn=R(*)(A...,void*);Fn fn{};void* info{};
    bool Bind(void* cls,const char* name,const char* result,std::initializer_list<const char*> args={},uintptr_t rva=0){
        info=il::Exact(cls,name,args);auto p=il::Pointer(info);
        if(!p||il::Type(il::method_get_return_type(info))!=result||(rva&&reinterpret_cast<uintptr_t>(p)!=reinterpret_cast<uintptr_t>(GetModuleHandleW(L"GameAssembly.dll"))+rva)){
            Log("Interaction UI depth binding declined method=%s expectedResult=%s expectedRva=%llx",name,result,static_cast<unsigned long long>(rva));return false;
        }
        fn=reinterpret_cast<Fn>(p);return true;
    }
    R operator()(A... args)const{return fn(args...,info);}
};
Method<void*,void*> transform,getCursor,getCanvas,myCol,gameObject,parent;
Method<void*> getCursorManager;
Method<Vec3,void*> position;
Method<Quat,void*> rotation;
Method<V2,void*> cursorPosition;
Method<float,void*> canvasScale;
Method<Ray,void*,Vec3> screenRay;
Method<bool,void*,Ray,Hit*,float> raycast;
Method<Bounds,void*> bounds;
Method<bool,void*> alive,paused,journal,colliderEnabled,objectActive;
Method<bool> inputsActive;
void *currentCam{},*cameraType{},*hovered{},*grabbed{},*gizmoTarget{},*gizmoPlaced{},*overrideIcon{};
void *currentItem{},*itemActive{},*itemPivot{},*itemDistance{},*currentManip{},*manipActive{},*manipSelected{};
void *uiManager{},*lastColliderClass{};uint32_t uiRoot{};
bool configured{},attempted{},available{},enabled=true;
float scale=1,lastDepth=DefaultDistance;int lastType=-1,lastView{};unsigned lastSource{};
uint64_t discoverAt{},reportAt{},samples{},hits{},fallbacks{},heldFrames{},ignoredGrabbed{};
DepthMemory memory;
bool Field(void* cls,const char* name,const char* type,void*& out,size_t offset=SIZE_MAX){
    out=cls?il::class_get_field_from_name(cls,name):nullptr;
    const bool good=out&&il::Type(il::field_get_type(out))==type&&(offset==SIZE_MAX||il::field_get_offset(out)==offset);
    if(!good)Log("Interaction UI depth field declined name=%s expectedType=%s expectedOffset=%zu actualOffset=%zu",name,type,offset,out?il::field_get_offset(out):SIZE_MAX);
    return good;
}
void* Read(void* object,void* field){void* result{};if(object&&field)il::field_get_value(object,field,&result);return result;}
void* Static(void* field){void* result{};if(field)il::field_static_get_value(field,&result);return result;}
bool IsAlive(void* object){return object&&alive(object);}
bool Flag(void* object,void* field){bool value{};if(object&&field)il::field_get_value(object,field,&value);return value;}
bool Under(void* child,void* root){
    if(!IsAlive(root))return false;
    for(unsigned i=0;child&&i<64;++i){if(child==root)return true;child=parent(child);}
    return false;
}
struct Target {void* interaction{};void* collider{};Bounds box{};};
Target ColliderTarget(void* target){
    if(!IsAlive(target))return {};
    auto cls=static_cast<il::Object*>(target)->klass;
    if(cls!=lastColliderClass){myCol={};if(myCol.Bind(cls,"get_MyCol","UnityEngine.Collider"))lastColliderClass=cls;else lastColliderClass=nullptr;}
    auto collider=myCol.fn?myCol(target):nullptr;
    if(!IsAlive(collider)||!colliderEnabled(collider))return {};
    auto go=gameObject(collider);if(!IsAlive(go)||!objectActive(go))return {};
    auto b=bounds(collider);
    if(!std::isfinite(b.extents.x)||!std::isfinite(b.extents.y)||!std::isfinite(b.extents.z)||(b.extents.x<=0&&b.extents.y<=0&&b.extents.z<=0))return {};
    return {target,collider,b};
}
bool Initialize(){
    auto engine=[&](const char* name){return il::Class("UnityEngine",name);};
    auto game=[&](const char* name){return il::Class("",name);};
    auto cam=engine("Camera"),component=engine("Component"),tr=engine("Transform"),col=engine("Collider"),cursor=game("CursorBox"),ic=game("InteractionCollider");
    uint32_t alignment{};
    if(!cam||!component||!tr||!col||!cursor||!ic)return false;
    for(auto spec:{std::pair{"Vector2",8},std::pair{"Vector3",12},std::pair{"Quaternion",16},std::pair{"Ray",24},std::pair{"RaycastHit",44},std::pair{"Bounds",24}}){
        auto cls=engine(spec.first);if(!cls||il::class_value_size(cls,&alignment)!=spec.second)return false;
    }
    void *hitPoint{},*hitDistance{},*hitCollider{},*rayOrigin{},*rayDirection{},*boundsCenter{},*boundsExtents{};
    if(!Field(engine("RaycastHit"),"m_Point","UnityEngine.Vector3",hitPoint,16)||
       !Field(engine("RaycastHit"),"m_Distance","System.Single",hitDistance,44)||
       !Field(engine("RaycastHit"),"m_Collider","System.Int32",hitCollider,56)||
       !Field(engine("Ray"),"m_Origin","UnityEngine.Vector3",rayOrigin,16)||
       !Field(engine("Ray"),"m_Direction","UnityEngine.Vector3",rayDirection,28)||
       !Field(engine("Bounds"),"m_Center","UnityEngine.Vector3",boundsCenter,16)||
       !Field(engine("Bounds"),"m_Extents","UnityEngine.Vector3",boundsExtents,28))return false;
    bool ok=Field(game("GameplayCamManager"),"currentCam","GameplayCamBox",currentCam)&&
        Field(game("GameplayCamBox"),"cameraType","GameplayCamType",cameraType,0x5c)&&
        Field(game("InteractionManager"),"<hoveredCollider>k__BackingField","InteractionCollider",hovered,8)&&
        Field(game("ManipulationBox"),"grabbedCollider","GrabCollider",grabbed,0)&&
        Field(cursor,"currentGizmoTarget","UnityEngine.Transform",gizmoTarget,0x130)&&
        Field(cursor,"gizmoPlaced","System.Boolean",gizmoPlaced,0x128)&&
        Field(ic,"overrideIconPosition","UnityEngine.Transform",overrideIcon,0x40)&&
        Field(game("ItemZoomManager"),"currentZoom","ItemZoomBox",currentItem,0)&&
        Field(game("ItemZoomBox"),"isActive","System.Boolean",itemActive,0x11c)&&
        Field(game("ItemZoomBox"),"pivot","UnityEngine.Transform",itemPivot,0xc8)&&
        Field(game("ItemZoomBox"),"zoomedDistanceFromCamera","System.Single",itemDistance,0x70)&&
        Field(cursor,"currentManip","ManipulationBox",currentManip,0)&&
        Field(game("ManipulationBox"),"isActive","System.Boolean",manipActive,0x120)&&
        Field(game("ManipulationBox"),"isSelected","System.Boolean",manipSelected,0x13c);
    ok=ok&&transform.Bind(component,"get_transform","UnityEngine.Transform")&&
        gameObject.Bind(component,"get_gameObject","UnityEngine.GameObject")&&
        parent.Bind(tr,"get_parent","UnityEngine.Transform")&&
        colliderEnabled.Bind(col,"get_enabled","System.Boolean",{},0x2c283c0)&&
        objectActive.Bind(engine("GameObject"),"get_activeInHierarchy","System.Boolean",{},0x2b9e480)&&
        position.Bind(tr,"get_position","UnityEngine.Vector3",{},0x2bb00e0)&&
        rotation.Bind(tr,"get_rotation","UnityEngine.Quaternion",{},0x2bb0d20)&&
        cursorPosition.Bind(cursor,"get_CursorPosition","UnityEngine.Vector2",{},0x753c70)&&
        getCanvas.Bind(cursor,"get_MyCanvas","UnityEngine.Canvas",{},0x754070)&&
        canvasScale.Bind(engine("Canvas"),"get_scaleFactor","System.Single")&&
        screenRay.Bind(cam,"ScreenPointToRay","UnityEngine.Ray",{"UnityEngine.Vector3"},0x2b3adf0)&&
        raycast.Bind(col,"Raycast","System.Boolean",{"UnityEngine.Ray","UnityEngine.RaycastHit&","System.Single"},0x2c286b0)&&
        bounds.Bind(col,"get_bounds","UnityEngine.Bounds",{},0x2c285a0)&&
        alive.Bind(engine("Object"),"IsNativeObjectAlive","System.Boolean",{"UnityEngine.Object"})&&
        getCursorManager.Bind(ic,"get_CursorManager","CursorManager",{},0x81e720)&&
        getCursor.Bind(game("CursorManager"),"get_cursor","CursorBox",{},0x7c2300)&&
        paused.Bind(game("UIManager"),"get_IsInPause","System.Boolean",{},0x7fec60)&&
        journal.Bind(game("UIManager"),"get_JournalOrNotebookOpen","System.Boolean",{},0x7fe5c0)&&
        inputsActive.Bind(game("InputManager"),"get_InputsActive","System.Boolean");
    Log("Interaction UI depth exact-build metadata/native signatures available=%d",ok);
    return ok;
}
void DiscoverUI(){
    if(IsAlive(uiManager)||GetTickCount64()<discoverAt)return;
    discoverAt=GetTickCount64()+2000;if(uiRoot){il::gchandle_free(uiRoot);uiRoot=0;}uiManager=nullptr;
    auto cls=il::Class("","UIManager");auto find=il::Exact("UnityEngine","Resources","FindObjectsOfTypeAll",{"System.Type"});
    if(!cls||!find)return;
    void* args[]{il::type_get_object(il::class_get_type(cls))};bool success{};
    auto list=static_cast<il::Array*>(il::Invoke(find,nullptr,args,&success));
    if(success&&list&&list->length==1){uiManager=list->items[0];uiRoot=il::gchandle_new(uiManager,false);}
}
}
void Configure(const std::filesystem::path& ini){
    if(configured)return;configured=true;
    enabled=GetPrivateProfileIntW(L"UI",L"InteractionDepth",1,ini.c_str())!=0;
    wchar_t text[64]{};GetPrivateProfileStringW(L"Tracking",L"WorldScale",L"1.0",text,64,ini.c_str());scale=static_cast<float>(_wtof(text));
    if(!std::isfinite(scale)||scale<.01f||scale>100.f)scale=1;
    Log("Interaction UI target depth requested=%d worldScale=%.6f (Alt+PageDown compares)",enabled,scale);
}
float Resolve(void* camera){
    if(!enabled)return DefaultDistance;
    if(!attempted){attempted=true;available=Initialize();if(!available)Log("Interaction UI depth unavailable; fixed plane retained");}
    if(!available||!IsAlive(camera))return DefaultDistance;
    DiscoverUI();auto node=Static(currentCam);auto item=Static(currentItem);
    const bool inspectingItem=IsAlive(item)&&Flag(item,itemActive);
    int type=-1;if(IsAlive(node))il::field_get_value(node,cameraType,&type);
    const int view=ViewKind(type,inspectingItem);auto key=inspectingItem?item:node;
    if(!view||!IsAlive(key)||!IsAlive(uiManager)||paused(uiManager)||(!inspectingItem&&(journal(uiManager)||!inputsActive()))){
        memory.Clear();lastSource=0;lastType=type;lastView=view;lastDepth=DefaultDistance;++fallbacks;Report();return DefaultDistance;
    }
    ++samples;auto cameraTransform=transform(camera);if(!IsAlive(cameraTransform))return DefaultDistance;
    const auto cameraPosition=position(cameraTransform);const auto cameraRotation=rotation(cameraTransform);
    auto manager=getCursorManager();auto cursor=IsAlive(manager)?getCursor(manager):nullptr;
    auto manip=Static(currentManip);auto grab=Static(grabbed);Target target{};
    if(IsAlive(manip)&&UseGrabbed(Flag(manip,manipActive),Flag(manip,manipSelected)))target=ColliderTarget(grab);
    if(!target.collider){if(IsAlive(grab))++ignoredGrabbed;target=ColliderTarget(Static(hovered));}
    auto pivot=inspectingItem?Read(item,itemPivot):nullptr;
    auto itemRoot=inspectingItem?transform(item):nullptr;
    if(inspectingItem&&target.collider){auto t=transform(target.collider);if(!Under(t,pivot)&&!Under(t,itemRoot))target={};}
    float measured{};unsigned source{};
    if(target.collider){
        auto collider=target.collider;
            if(IsAlive(cursor)){
                const auto xy=cursorPosition(cursor);auto canvas=getCanvas(cursor);Vec3 pixel{};
                // Native CursorPosition divides cursorParent.position by Canvas.scaleFactor.
                // Camera.ScreenPointToRay expects physical screen pixels.
                if(IsAlive(canvas)&&CursorPixels(xy.x,xy.y,canvasScale(canvas),pixel)){
                    auto ray=screenRay(camera,pixel);Hit hit{};
                    if(raycast(collider,ray,&hit,100.f*scale))measured=ForwardDepth(hit.point,cameraPosition,cameraRotation,scale);
                }
                if(measured){source=1;++hits;}
            }
            if(!measured){measured=ForwardDepth(target.box.center,cameraPosition,cameraRotation,scale);if(measured)source=2;}
        if(!measured){auto icon=Read(target.interaction,overrideIcon);if(IsAlive(icon)){measured=ForwardDepth(position(icon),cameraPosition,cameraRotation,scale);if(measured)source=3;}}
    }
    if(!measured&&inspectingItem){
        if(IsAlive(pivot)){measured=ForwardDepth(position(pivot),cameraPosition,cameraRotation,scale);if(measured)source=6;}
        if(!measured){float distance{};il::field_get_value(item,itemDistance,&distance);distance/=scale;if(ValidDepth(distance)){measured=distance;source=7;}}
    }
    if(!measured&&!inspectingItem&&IsAlive(cursor)){
        bool placed{};il::field_get_value(cursor,gizmoPlaced,&placed);auto targetTransform=placed?Read(cursor,gizmoTarget):nullptr;
        if(IsAlive(targetTransform)){measured=ForwardDepth(position(targetTransform),cameraPosition,cameraRotation,scale);if(measured)source=4;}
    }
    const float result=memory.Select(reinterpret_cast<uintptr_t>(key),view,false,measured);
    if(!measured&&result!=DefaultDistance){source=5;++heldFrames;}else if(!measured)++fallbacks;
    lastDepth=result;lastType=type;lastView=view;lastSource=source;Report();return result;
}
void SetEnabled(bool value){enabled=value;memory.Clear();Log("Interaction UI target depth enabled=%d",enabled);}
bool Toggle(){enabled=!enabled;memory.Clear();Log("Alt+PageDown interaction UI target depth=%d",enabled);return enabled;}
#if defined(UI_CONTEXT_AUDIT66) || defined(UI_DEPTH_REVISION67)
float Inspect(void* camera){
    static std::atomic<bool> taken{};if(taken.exchange(true))return DefaultDistance;
    const bool previousFailure=il::failed;
    struct Restore {bool previous;~Restore(){il::failed=previous;}} restore{previousFailure};il::failed=false;
    if(!attempted){attempted=true;available=Initialize();}
    Log("UI context snapshot available=%d camera=%p; read-only, no placement change",available,camera);
    if(!available)return DefaultDistance;
    auto field=[](void* object,const char* name){
        for(auto c=object?static_cast<il::Object*>(object)->klass:nullptr;c;c=il::class_get_parent(c))if(auto f=il::class_get_field_from_name(c,name))return f;
        return static_cast<void*>(nullptr);
    };
    auto objectField=[&](void* object,const char* name){void* value{};if(auto f=field(object,name))il::field_get_value(object,f,&value);return value;};
    auto intField=[&](void* object,const char* name){int value=-1;if(auto f=field(object,name))il::field_get_value(object,f,&value);return value;};
    auto boolField=[&](void* object,const char* name){bool value{};if(auto f=field(object,name))il::field_get_value(object,f,&value);return value;};
    auto floatField=[&](void* object,const char* name){float value=NAN;if(auto f=field(object,name))il::field_get_value(object,f,&value);return value;};
    auto staticField=[](const char* cls,const char* name){auto c=il::Class("",cls);void* value{};if(auto f=c?il::class_get_field_from_name(c,name):nullptr)il::field_static_get_value(f,&value);return value;};
    auto describe=[&](const char* label,void* object){
        if(!object){Log("UI context %s=null",label);return;}
        auto c=static_cast<il::Object*>(object)->klass;
        auto nativeName=il::Exact(c,"get_name");auto name=nativeName?il::Text(il::Invoke(nativeName,object)):std::string{};
        Vec3 p{NAN,NAN,NAN};auto getTr=il::Exact(c,"get_transform");
        if(getTr){auto t=il::Invoke(getTr,object);if(IsAlive(t))p=position(t);}
        Log("UI context %s=%p class=%s name=%s position=(%.5f %.5f %.5f)",label,object,il::class_get_name(c),name.c_str(),p.x,p.y,p.z);
    };
    auto find=[&](const char* name){
        auto cls=il::Class("",name);auto method=il::Exact("UnityEngine","Resources","FindObjectsOfTypeAll",{"System.Type"});
        if(!cls||!method)return static_cast<void*>(nullptr);
        void* args[]{il::type_get_object(il::class_get_type(cls))};auto objects=static_cast<il::Array*>(il::Invoke(method,nullptr,args));
        Log("UI context manager %s count=%llu",name,objects?objects->length:0);
        return objects&&objects->length==1?objects->items[0]:nullptr;
    };
    DiscoverUI();auto node=Static(currentCam);auto gameplayManager=find("GameplayCamManager");auto camManager=find("CameraManager");
    describe("nativeCamera",camera);describe("currentGameplayBox",node);
    Log("UI context states boxType=%d effectiveGameplayType=%d inputActive=%d pause=%d journal=%d cameraDofDistance=%.5f cameraBlending=%d",
        intField(node,"cameraType"),intField(gameplayManager,"currentGameplayCamType"),inputsActive(),IsAlive(uiManager)?paused(uiManager):0,IsAlive(uiManager)?journal(uiManager):0,
        floatField(camManager,"<DofDistance>k__BackingField"),boolField(camManager,"isBlending"));
    auto vcam=objectField(node,"vcam");describe("gameplayVcam",vcam);
    if(IsAlive(vcam))describe("vcamLookAt",il::Call(vcam,"get_LookAt"));
    auto manager=getCursorManager();auto cursor=IsAlive(manager)?getCursor(manager):nullptr;describe("cursor",cursor);
    auto cameraTransform=IsAlive(camera)?transform(camera):nullptr;
    const auto cp=IsAlive(cameraTransform)?position(cameraTransform):Vec3{};
    const auto cq=IsAlive(cameraTransform)?rotation(cameraTransform):Quat{};
    Log("UI context cameraBasis position=(%.5f %.5f %.5f) rotation=(%.6f %.6f %.6f %.6f) fov=%.5f aspect=%.5f",cp.x,cp.y,cp.z,cq.x,cq.y,cq.z,cq.w,il::Value<float>(il::Call(camera,"get_fieldOfView")),il::Value<float>(il::Call(camera,"get_aspect")));
    Ray ray{};bool hasRay{};
    if(IsAlive(cursor)){
        auto canvas=getCanvas(cursor);auto xy=cursorPosition(cursor);Vec3 pixel{};const float factor=IsAlive(canvas)?canvasScale(canvas):0;
        hasRay=CursorPixels(xy.x,xy.y,factor,pixel);if(hasRay)ray=screenRay(camera,pixel);
        Log("UI context cursor logical=(%.4f %.4f) canvasScale=%.5f pixel=(%.4f %.4f) gizmoPlaced=%d ray=(%.5f %.5f %.5f)/(%.5f %.5f %.5f)",xy.x,xy.y,factor,pixel.x,pixel.y,boolField(cursor,"gizmoPlaced"),ray.origin.x,ray.origin.y,ray.origin.z,ray.direction.x,ray.direction.y,ray.direction.z);
        describe("gizmoTarget",objectField(cursor,"currentGizmoTarget"));
    }
    for(auto label:{"hovered","grabbed"}){
        auto target=Static(!strcmp(label,"hovered")?hovered:grabbed);describe(label,target);if(!IsAlive(target))continue;
        auto collider=il::Call(target,"get_MyCol");describe("nativeCollider",collider);
        describe("overrideIcon",objectField(target,"overrideIconPosition"));
        if(IsAlive(collider)){
            const auto b=bounds(collider);Hit hit{};const bool hitFound=hasRay&&raycast(collider,ray,&hit,100.f*scale);
            if(!hitFound)hit={};
            Log("UI context collider boundsCenter=(%.5f %.5f %.5f) extents=(%.5f %.5f %.5f) centreDepth=%.5f rayHit=%d hitPoint=(%.5f %.5f %.5f) hitDepth=%.5f enabled=%d",b.center.x,b.center.y,b.center.z,b.extents.x,b.extents.y,b.extents.z,ForwardDepth(b.center,cp,cq,scale),hitFound,hit.point.x,hit.point.y,hit.point.z,hitFound?ForwardDepth(hit.point,cp,cq,scale):0,colliderEnabled(collider));
        }
    }
    auto manip=staticField("CursorBox","currentManip");describe("currentManipulation",manip);
    Log("UI context manipulation active=%d selected=%d",boolField(manip,"isActive"),boolField(manip,"isSelected"));
    auto zoom=staticField("ItemZoomManager","currentZoom");describe("currentItemZoom",zoom);
    Log("UI context itemZoom active=%d distance=%.5f fromJournal=%d",boolField(zoom,"isActive"),floatField(zoom,"zoomedDistanceFromCamera"),boolField(zoom,"fromJournal"));
    for(auto name:{"item","easyItem","prop","easyProp","pivot"})describe(name,objectField(zoom,name));
    Log("UI context snapshot complete invocationFailure=%d; original placement preserved",il::failed);
    return DefaultDistance;
}
#endif
void Report(){
    if(GetTickCount64()<reportAt)return;reportAt=GetTickCount64()+5000;
    Log("Interaction UI depth enabled=%d available=%d metres=%.5f cameraType=%d view=%d source=%u samples=%llu hits=%llu held=%llu fallback=%llu ignoredGrabbed=%llu",enabled,available,lastDepth,lastType,lastView,lastSource,samples,hits,heldFrames,fallbacks,ignoredGrabbed);
}
}
