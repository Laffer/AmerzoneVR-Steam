#include "PlayerOptions.h"
#include "PlayerOptionsBindings.h"
#include "PlayerCursorBindings.h"
#include "PlayerCursorMoveBindings.h"
#include "Il2Cpp.h"
#include <MinHook.h>
#include <atomic>
#include <cstdlib>
#include <intrin.h>
namespace playeroptions {namespace {
using Axis=gameplaymath::Axis;
using CameraUpdate=void(*)(void*,void*);CameraUpdate originalUpdate{};
using Border=Axis(*)(Axis,const void*,float,void*);Border originalBorder{};
using CursorLock=uint8_t(*)(void*,void*);CursorLock originalCursorLock{};
using CursorMove=void(*)(void*,Vec3,bool,void*);CursorMove originalCursorMove{};
void(*centerCursor)(void*,bool,void*);void *cursorLockMethod{},*cursorCenterMethod{},*cursorManagerField{};
uint32_t cursorManagerRoot{};
uintptr_t cursorCallers[2]{};
Axis(*managerSpeed)(void*,void*);void* speedMethod{};
uint8_t(*getHidden)(void*);void(*setHidden)(void*,uint8_t);
bool hideBody{},lockPitch{},immersive=true,bodyAvailable{},pitchAvailable{};
void *currentCam{},*cameraMode{},*cameraSpeedFlag{},*cameraSpeed{},*cameraRotation{},*cameraInitialized{};
void *avatarManagerType{},*avatarClass{},*outfitClass{},*skinClass{},*skinType{},*findAll{},*children{},*outfitGameObject{};
void *boxesField{},*listItems{},*listSize{},*outfitField{};
uint32_t avatarRoot{},outfitRoot{};void* cachedOutfit{};uint64_t retryAt{};
std::array<uint32_t,64> skins{};size_t skinCount{};
thread_local unsigned cameraDepth{};
enum class CursorRoute {Native,Vertical};thread_local CursorRoute cursorRoute{};
struct CursorRouting {CursorRoute previous;explicit CursorRouting(CursorRoute next):previous(cursorRoute){cursorRoute=next;}~CursorRouting(){cursorRoute=previous;}};
std::atomic<DWORD> cameraThread{};
template<class T>T Read(void* object,void* field){T value{};if(object&&field)il::field_get_value(object,field,&value);return value;}
bool Alive(void* object){if(!object)return false;uintptr_t native{};memcpy(&native,static_cast<uint8_t*>(object)+16,8);return native!=0;}
bool IsA(void* object,void* cls){if(!object||!cls)return false;for(auto c=static_cast<il::Object*>(object)->klass;c;c=il::class_get_parent(c))if(c==cls)return true;return false;}
void* Field(void* cls,const char* name){for(auto c=cls;c;c=il::class_get_parent(c))if(auto f=il::class_get_field_from_name(c,name))return f;return nullptr;}
void* ExactField(void* cls,const char* name,const char* type,size_t offset){auto f=Field(cls,name);return f&&il::Type(il::field_get_type(f))==type&&il::field_get_offset(f)==offset?f:nullptr;}
template<class T,size_t N>T Bind(HMODULE module,uintptr_t rva,const uint8_t(&prefix)[N]){
    if(!module)return nullptr;auto address=reinterpret_cast<uint8_t*>(module)+rva;MEMORY_BASIC_INFORMATION memory{};
    if(!VirtualQuery(address,&memory,sizeof(memory))||memory.AllocationBase!=module||
        !(memory.Protect&(PAGE_EXECUTE|PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE))||memcmp(address,prefix,N))return nullptr;
    return reinterpret_cast<T>(address);
}
Axis BorderControl(Axis previous,const void* caps,float cooldown,void* method){
    return BorderPitch(previous,originalBorder(previous,caps,cooldown,method),cameraDepth!=0);
}
bool PitchCursorActive(){
    if(!lockPitch||!immersive)return false;
    void* current{};il::field_static_get_value(currentCam,&current);
    return current&&Read<bool>(current,cameraInitialized)&&CameraLookScope(lockPitch,immersive,true,Read<int>(current,cameraMode));
}
void RestoreCursor(){
    if(!cursorManagerRoot)return;auto manager=il::gchandle_get_target(cursorManagerRoot);
    if(Alive(manager)&&originalCursorLock(manager,cursorLockMethod))centerCursor(manager,true,cursorCenterMethod);
    il::gchandle_free(cursorManagerRoot);cursorManagerRoot=0;
}
uint8_t CursorLockedAt(void* self,void* method,uintptr_t caller){
    const auto native=originalCursorLock(self,method);
    if(!native||!lockPitch||!immersive||(caller!=cursorCallers[0]&&caller!=cursorCallers[1]))return native;
    // The internal locked branch supplies camera-turn deltas. Preserve it for
    // horizontal input; only the vertical pass takes the cursor branch. The
    // outer SetDelta check remains free so it clamps the moved cursor to view.
    if(caller==cursorCallers[1]&&cursorRoute!=CursorRoute::Vertical)return native;
    return PitchCursorActive()?0:native;
}
#ifdef AMERZONE_PLAYER_OPTIONS_TESTS
uintptr_t lastCursorTestCaller{};
#endif
__declspec(noinline) uint8_t CursorLocked(void* self,void* method){
    const auto caller=reinterpret_cast<uintptr_t>(_ReturnAddress());
#ifdef AMERZONE_PLAYER_OPTIONS_TESTS
    lastCursorTestCaller=caller;
#endif
    return CursorLockedAt(self,method,caller);
}
void MoveCursor(void* self,Vec3 delta,bool pad,void* method){
    if(!PitchCursorActive()||!std::isfinite(delta.x)||!std::isfinite(delta.y)||!std::isfinite(delta.z)){originalCursorMove(self,delta,pad,method);return;}
    auto manager=Read<void*>(self,cursorManagerField);
    if(!manager||!originalCursorLock(manager,cursorLockMethod)){originalCursorMove(self,delta,pad,method);return;}
    {CursorRouting horizontal(CursorRoute::Native);originalCursorMove(self,{delta.x,0,delta.z},pad,method);}
    if(delta.y!=0){
        if(!cursorManagerRoot||il::gchandle_get_target(cursorManagerRoot)!=manager){
            if(cursorManagerRoot)il::gchandle_free(cursorManagerRoot);cursorManagerRoot=il::gchandle_new(manager,false);
        }
        if(!cursorManagerRoot)return;
        CursorRouting vertical(CursorRoute::Vertical);originalCursorMove(self,{0,delta.y,0},pad,method);
    }
}
void BoxUpdate(void* self,void* method){
    if(!lockPitch||!immersive){originalUpdate(self,method);return;}
    void* current{};
    il::field_static_get_value(currentCam,&current);
    if(!CameraLookScope(lockPitch,immersive,self==current,Read<int>(self,cameraMode))){originalUpdate(self,method);return;}
    // Both input sources are combined in native BoxUpdate. Limit only its
    // pitch speed, and preserve the border-control Y while inside this call.
    auto flag=Read<bool>(self,cameraSpeedFlag);auto local=Read<Axis>(self,cameraSpeed);
    const auto effective=flag?managerSpeed(self,speedMethod):local;
    if(!std::isfinite(effective.x)){originalUpdate(self,method);return;}
    auto write=[self](bool useManager,Axis speed){il::field_set_value(self,cameraSpeed,&speed);il::field_set_value(self,cameraSpeedFlag,&useManager);};
    PitchSpeedScope scope(flag,local,effective,write);
    struct Depth {Depth(){++cameraDepth;}~Depth(){--cameraDepth;}} depth;
    originalUpdate(self,method);
}
void ClearSkins(){for(size_t i=0;i<skinCount;++i)if(skins[i])il::gchandle_free(skins[i]);skins={};skinCount=0;if(outfitRoot)il::gchandle_free(outfitRoot);outfitRoot=0;cachedOutfit=nullptr;}
void* Avatar(){
    auto manager=avatarRoot?il::gchandle_get_target(avatarRoot):nullptr;
    if(!Alive(manager)){
        if(GetTickCount64()<retryAt)return nullptr;retryAt=GetTickCount64()+2000;
        if(avatarRoot)il::gchandle_free(avatarRoot);avatarRoot=0;ClearSkins();
        bool ok{};void* args[]{avatarManagerType};auto all=static_cast<il::Array*>(il::Invoke(findAll,nullptr,args,&ok));
        if(!ok||!all||all->length!=1||!Alive(all->items[0]))return nullptr;
        manager=all->items[0];avatarRoot=il::gchandle_new(manager,false);if(!avatarRoot)return nullptr;
    }
    auto list=Read<void*>(manager,boxesField);if(!list)return nullptr;
    const auto count=Read<int>(list,listSize);auto items=Read<il::Array*>(list,listItems);
    if(count<=0||count>64||!items||items->length<uintptr_t(count))return nullptr;
    auto box=items->items[0];return IsA(box,avatarClass)&&Alive(box)?box:nullptr;
}
void ResolveBodyQueries(){
    findAll=il::Exact("UnityEngine","Resources","FindObjectsOfTypeAll",{"System.Type"});
    outfitGameObject=il::Exact("UnityEngine","Component","get_gameObject");
    children=il::Exact("UnityEngine","GameObject","GetComponentsInChildren",{"System.Type","System.Boolean"});
}
il::Array* QueryOutfitSkins(void* outfit,bool& ok){
    ok=false;auto object=il::Invoke(outfitGameObject,outfit,nullptr,&ok);
    if(!ok||!object){ok=false;return nullptr;}
    bool includeInactive=true;void* args[]{skinType,&includeInactive};
    return static_cast<il::Array*>(il::Invoke(children,object,args,&ok));
}
void RefreshSkins(){
    auto box=Avatar();auto outfit=Read<void*>(box,outfitField);
    if(outfit==cachedOutfit)return;
    ClearSkins();
    if(!IsA(outfit,outfitClass)||!Alive(outfit))return;
    const auto handle=il::gchandle_new(outfit,false);if(!handle)return;
    bool ok{};auto all=QueryOutfitSkins(outfit,ok);
    if(!ok||!all||all->length>skins.size()){il::gchandle_free(handle);return;}
    const auto arrayRoot=il::gchandle_new(all,false);if(!arrayRoot){il::gchandle_free(handle);return;}
    for(uintptr_t i=0;i<all->length;++i)if(IsA(all->items[i],skinClass)&&Alive(all->items[i])){
        auto root=il::gchandle_new(all->items[i],false);if(root)skins[skinCount++]=root;
    }
    il::gchandle_free(arrayRoot);cachedOutfit=outfit;outfitRoot=handle;
    Log("Optional player body target=%p skinnedMeshes=%zu; held-item MeshRenderers retained",outfit,skinCount);
}
bool InstallBody(){
    using namespace player74;auto unity=GetModuleHandleW(L"UnityPlayer.dll");
    getHidden=Bind<decltype(getHidden)>(unity,GetHiddenRva,GetHiddenPrefix);setHidden=Bind<decltype(setHidden)>(unity,SetHiddenRva,SetHiddenPrefix);
    auto manager=il::Class("","AvatarManager");avatarClass=il::Class("","AvatarBox");outfitClass=il::Class("","AvatarOutfit");skinClass=il::Class("UnityEngine","SkinnedMeshRenderer");
    auto renderer=il::Class("UnityEngine","Renderer");auto cached=Field(renderer,"m_CachedPtr");
    if(!manager||!avatarClass||!outfitClass||!skinClass||!cached||il::field_get_offset(cached)!=16||il::Type(il::field_get_type(cached))!="System.IntPtr")return false;
    auto classFromType=reinterpret_cast<void*(*)(void*)>(GetProcAddress(GetModuleHandleW(L"GameAssembly.dll"),"il2cpp_class_from_type"));
    boxesField=ExactField(manager,"boxes","System.Collections.Generic.List<Box>",0x38);
    auto list=boxesField&&classFromType?classFromType(il::field_get_type(boxesField)):nullptr;
    listItems=ExactField(list,"_items","Box[]",0x10);listSize=ExactField(list,"_size","System.Int32",0x18);
    outfitField=ExactField(avatarClass,"currentOutfit","AvatarOutfit",0x40);
    avatarManagerType=il::type_get_object(il::class_get_type(manager));skinType=il::type_get_object(il::class_get_type(skinClass));
    ResolveBodyQueries();
    Log("Optional body query bindings resource=%d outfitGameObject=%d gameObjectChildren=%d",findAll!=nullptr,outfitGameObject!=nullptr,children!=nullptr);
    return getHidden&&setHidden&&listItems&&listSize&&outfitField&&avatarManagerType&&skinType&&
        il::Pointer(findAll)&&il::Pointer(outfitGameObject)&&il::Pointer(children)&&
        il::Type(il::method_get_return_type(outfitGameObject))=="UnityEngine.GameObject"&&
        il::Type(il::method_get_return_type(findAll))=="UnityEngine.Object[]"&&
        il::Type(il::method_get_return_type(children))=="UnityEngine.Component[]";
}
bool InstallPitch(){
    using namespace player74;auto box=il::Class("","GameplayCamBox"),manager=il::Class("","GameplayCamManager");
    cameraMode=ExactField(box,"cameraType","GameplayCamType",0x5c);
    cameraSpeedFlag=ExactField(box,"overrideSpeed","System.Boolean",0x69);cameraSpeed=ExactField(box,"speed","UnityEngine.Vector2",0x6c);
    cameraRotation=ExactField(box,"rotation","UnityEngine.Vector2",0xe8);currentCam=Field(manager,"currentCam");
    cameraInitialized=ExactField(box,"initialized","System.Boolean",0xf3);
    auto update=il::Exact(box,"BoxUpdate");speedMethod=il::Exact(box,"GetManagerSpeed");
    auto border=il::Exact(box,"BorderControl",{"UnityEngine.Vector2","System.Nullable<UnityEngine.Vector4>","System.Single"});
    auto classFromType=reinterpret_cast<void*(*)(void*)>(GetProcAddress(GetModuleHandleW(L"GameAssembly.dll"),"il2cpp_class_from_type"));
    auto nullable=border&&classFromType?classFromType(il::method_get_param(border,1)):nullptr;
    uint32_t alignment{};auto axis=il::Class("UnityEngine","Vector2");
    auto assembly=GetModuleHandleW(L"GameAssembly.dll");
    auto target=Bind<void*>(assembly,CameraBoxUpdateRva,CameraBoxUpdatePrefix);
    managerSpeed=Bind<decltype(managerSpeed)>(assembly,CameraSpeedRva,CameraSpeedPrefix);
    auto borderTarget=Bind<void*>(assembly,BorderControlRva,BorderControlPrefix);
    auto cursorMethod=il::Exact("","CursorManager","get_Locked");
    cursorLockMethod=cursorMethod;
    auto cursorClass=il::Class("","CursorBox");cursorManagerField=ExactField(cursorClass,"_CursorManager","CursorManager",0x158);
    auto moveMethod=il::Exact(cursorClass,"SetDeltaInternal",{"UnityEngine.Vector3","System.Boolean"});
    cursorCenterMethod=il::Exact("","CursorManager","SetCursorCentered",{"System.Boolean"});
    auto moveTarget=Bind<void*>(assembly,cursor77::MoveRva,cursor77::MovePrefix);
    centerCursor=Bind<decltype(centerCursor)>(assembly,cursor77::CenterRva,cursor77::CenterPrefix);
    auto vector3=il::Class("UnityEngine","Vector3");
    auto cursorTarget=Bind<void*>(assembly,cursor76::CursorLockedRva,cursor76::CursorLockedPrefix);
    auto cursorDelta=Bind<void*>(assembly,cursor76::CursorDeltaLockRva,cursor76::CursorDeltaLockPrefix);
    auto cursorInternal=Bind<void*>(assembly,cursor76::CursorInternalLockRva,cursor76::CursorInternalLockPrefix);
    if(!cameraMode||!cameraSpeedFlag||!cameraSpeed||!cameraRotation||!cameraInitialized||!currentCam||il::Type(il::field_get_type(currentCam))!="GameplayCamBox"||
       !cursorTarget||cursorTarget!=il::Pointer(cursorMethod)||!cursorDelta||!cursorInternal||
       !cursorManagerField||!moveTarget||moveTarget!=il::Pointer(moveMethod)||!centerCursor||reinterpret_cast<void*>(centerCursor)!=il::Pointer(cursorCenterMethod)||
       !vector3||il::class_value_size(vector3,&alignment)!=sizeof(Vec3)||
       !ExactField(vector3,"x","System.Single",16)||!ExactField(vector3,"y","System.Single",20)||!ExactField(vector3,"z","System.Single",24)||
       il::Type(il::method_get_return_type(moveMethod))!="System.Void"||(il::method_get_flags(moveMethod,nullptr)&0x10)||
       il::Type(il::method_get_return_type(cursorCenterMethod))!="System.Void"||(il::method_get_flags(cursorCenterMethod,nullptr)&0x10)||
       il::Type(il::method_get_return_type(cursorMethod))!="System.Boolean"||(il::method_get_flags(cursorMethod,nullptr)&0x10)||
       !target||target!=il::Pointer(update)||!managerSpeed||reinterpret_cast<void*>(managerSpeed)!=il::Pointer(speedMethod)||
       !borderTarget||borderTarget!=il::Pointer(border)||!nullable||il::class_value_size(nullable,&alignment)!=20||
       !ExactField(nullable,"hasValue","System.Boolean",16)||!ExactField(nullable,"value","UnityEngine.Vector4",20)||
       !axis||il::class_value_size(axis,&alignment)!=sizeof(Axis)||il::Type(il::method_get_return_type(update))!="System.Void"||
       !ExactField(axis,"x","System.Single",16)||!ExactField(axis,"y","System.Single",20)||
       il::Type(il::method_get_return_type(speedMethod))!="UnityEngine.Vector2"||il::Type(il::method_get_return_type(border))!="UnityEngine.Vector2"||
       (il::method_get_flags(update,nullptr)&0x10)||(il::method_get_flags(speedMethod,nullptr)&0x10)||!(il::method_get_flags(border,nullptr)&0x10))return false;
    cursorCallers[0]=reinterpret_cast<uintptr_t>(cursorDelta)+5;cursorCallers[1]=reinterpret_cast<uintptr_t>(cursorInternal)+5;
    if(MH_CreateHook(target,&BoxUpdate,reinterpret_cast<void**>(&originalUpdate))!=MH_OK||
       MH_CreateHook(borderTarget,&BorderControl,reinterpret_cast<void**>(&originalBorder))!=MH_OK||
       MH_CreateHook(cursorTarget,&CursorLocked,reinterpret_cast<void**>(&originalCursorLock))!=MH_OK||
       MH_CreateHook(moveTarget,&MoveCursor,reinterpret_cast<void**>(&originalCursorMove))!=MH_OK)return false;
    MH_QueueEnableHook(target);MH_QueueEnableHook(borderTarget);MH_QueueEnableHook(cursorTarget);MH_QueueEnableHook(moveTarget);return MH_ApplyQueued()==MH_OK;
}
uint8_t ReadHidden(void* renderer){return Alive(renderer)&&getHidden?getHidden(renderer):1;}
void WriteHidden(void* renderer,uint8_t value){if(Alive(renderer)&&setHidden)setHidden(renderer,value);}
}
bool Install(){
    auto ini=modulePath.parent_path()/L"AmerzoneVR.ini";
    hideBody=GetPrivateProfileIntW(L"Player",L"HideBody",0,ini.c_str())!=0;lockPitch=GetPrivateProfileIntW(L"Player",L"LockPitch",0,ini.c_str())!=0;
    bodyAvailable=InstallBody();pitchAvailable=InstallPitch();
    Log("Optional player features body=%d requested=%d cameraPitch=%d requested=%d",bodyAvailable,hideBody,pitchAvailable,lockPitch);
    return bodyAvailable||pitchAvailable;
}
void Context(bool active){if(!active)RestoreCursor();immersive=active;}
bool HideBody(){return hideBody;}bool LockPitch(){return lockPitch;}
bool BodyAvailable(){return bodyAvailable;}bool PitchAvailable(){return pitchAvailable;}
void Configure(bool body,bool pitch){if(!pitch)RestoreCursor();hideBody=body;lockPitch=pitch;Log("Optional player settings hideBody=%d lockMouseGamepadPitch=%d (horizontal camera input retained; vertical cursor/HMD look independent)",body,pitch);}
BodyScope::BodyScope():visibility(ReadHidden,WriteHidden){
    if(!bodyAvailable||!hideBody||!immersive)return;
    const auto thread=GetCurrentThreadId();DWORD expected{};cameraThread.compare_exchange_strong(expected,thread);if(cameraThread.load()!=thread)return;
    const bool failure=il::failed;RefreshSkins();
    if(!il::failed)for(size_t i=0;i<skinCount;++i){auto renderer=il::gchandle_get_target(skins[i]);if(Alive(renderer))visibility.Add(renderer);}
    il::failed=failure;
}
#ifdef AMERZONE_PLAYER_OPTIONS_TESTS
namespace {
struct FixtureBox {int mode{};bool flag{};Axis speed{};bool initialized=true;};
struct FixtureCaps {uint32_t words[5];};static_assert(sizeof(FixtureCaps)==20);
FixtureBox *fixtureCurrent{};FixtureCaps fixtureCaps{{1,2,3,4,0xdeadbeef}};
bool fixtureOkay=true,fixtureFiltered{};unsigned fixtureUpdates{},fixtureSpeedCalls{},fixtureBorders{},fixtureLocks{};
uint8_t fixtureLocked=1;
struct FixtureCursorManager {void* klass{};void* monitor{};uintptr_t native=1;} fixtureCursorManager;
struct FixtureCursorBox {void* manager=&fixtureCursorManager;} fixtureCursorBox;
Vec3 fixtureCursorPosition{};Axis fixtureCameraInput[2]{};bool fixtureExpectedPad{};
unsigned fixtureMoves{},fixtureCenters{},fixtureRootCreates{},fixtureRootFrees{};bool fixtureRootLive{};
void* fixtureInfo=reinterpret_cast<void*>(0x12345678);
Axis SpeedFixture(void* self,void* method){++fixtureSpeedCalls;fixtureOkay&=self==fixtureCurrent&&method==reinterpret_cast<void*>(5);return {7,8};}
Axis BorderFixture(Axis previous,const void* caps,float cooldown,void* method){
    ++fixtureBorders;fixtureOkay&=previous.x==21&&previous.y==-17&&caps&&memcmp(caps,&fixtureCaps,20)==0&&cooldown==.25f&&method==fixtureInfo;return {35,99};
}
uint8_t CursorLockFixture(void* self,void* method){++fixtureLocks;fixtureOkay&=self==&fixtureCursorManager&&method==fixtureInfo;return fixtureLocked;}
unsigned fixtureCursorReturns{};
__declspec(noinline) uint8_t CallCursorFixture(){auto value=CursorLocked(&fixtureCursorManager,fixtureInfo);++fixtureCursorReturns;return value;}
void CenterFixture(void* self,bool centered,void* method){fixtureOkay&=self==&fixtureCursorManager&&centered&&method==fixtureInfo;++fixtureCenters;fixtureCursorPosition={640,360,0};}
__declspec(noinline) void MoveFixture(void* self,Vec3 delta,bool pad,void* method){
    fixtureOkay&=self==&fixtureCursorBox&&method==fixtureInfo&&pad==fixtureExpectedPad;++fixtureMoves;
    // Mirror the two native branches: locked writes camera deltas; free moves
    // the cursor. Native fast-cursor scaling happens independently per call.
    delta=delta*3;
    if(CursorLocked(&fixtureCursorManager,fixtureInfo))fixtureCameraInput[pad?1:0]={delta.x,delta.y};
    else fixtureCursorPosition=fixtureCursorPosition+delta;
}
void UpdateFixture(void* self,void* method){
    ++fixtureUpdates;fixtureOkay&=self==fixtureCurrent&&method==fixtureInfo;
    const auto box=static_cast<FixtureBox*>(self);fixtureFiltered=!box->flag&&box->speed.y==0;
    // Native MSVC passes this20-byte value through a pointer. Exercise the
    // actual wrapper through the public native signature, rather than a mock
    // of its forwarding convention.
    using NativeBorder=Axis(*)(Axis,FixtureCaps,float,void*);
    const auto call=reinterpret_cast<NativeBorder>(&BorderControl);
    const auto result=call({21,-17},fixtureCaps,.25f,fixtureInfo);
    fixtureOkay&=result.x==35&&result.y==(cameraDepth?-17:99);
    if(cameraDepth)fixtureOkay&=box->speed.x==7||box->speed.x==2;
}
}
bool NativeSelfTest(){
    currentCam=reinterpret_cast<void*>(1);cameraMode=reinterpret_cast<void*>(2);cameraSpeedFlag=reinterpret_cast<void*>(3);cameraSpeed=reinterpret_cast<void*>(4);speedMethod=reinterpret_cast<void*>(5);cameraInitialized=reinterpret_cast<void*>(6);cursorManagerField=reinterpret_cast<void*>(7);
    il::field_static_get_value=[](void* field,void* out){fixtureOkay&=field==reinterpret_cast<void*>(1);memcpy(out,&fixtureCurrent,sizeof(void*));};
    il::field_get_value=[](void* object,void* field,void* out){auto box=static_cast<FixtureBox*>(object);
        if(field==reinterpret_cast<void*>(7)){fixtureOkay&=object==&fixtureCursorBox;memcpy(out,&fixtureCursorBox.manager,sizeof(void*));return;}
        if(field==reinterpret_cast<void*>(2))memcpy(out,&box->mode,4);
        else if(field==reinterpret_cast<void*>(3))memcpy(out,&box->flag,1);
        else if(field==reinterpret_cast<void*>(4))memcpy(out,&box->speed,8);
        else if(field==reinterpret_cast<void*>(6))memcpy(out,&box->initialized,1);else fixtureOkay=false;
    };
    il::field_set_value=[](void* object,void* field,void* value){auto box=static_cast<FixtureBox*>(object);
        if(field==reinterpret_cast<void*>(3))memcpy(&box->flag,value,1);
        else if(field==reinterpret_cast<void*>(4))memcpy(&box->speed,value,8);else fixtureOkay=false;
    };
    originalUpdate=UpdateFixture;originalBorder=BorderFixture;managerSpeed=SpeedFixture;
    for(bool useManager:{false,true}){
        FixtureBox box{0,useManager,{2,3}};fixtureCurrent=&box;immersive=lockPitch=true;
        BoxUpdate(&box,fixtureInfo);fixtureOkay&=fixtureFiltered&&box.flag==useManager&&box.speed.x==2&&box.speed.y==3&&!cameraDepth;
        immersive=false;BoxUpdate(&box,fixtureInfo);fixtureOkay&=!fixtureFiltered&&box.flag==useManager&&box.speed.y==3;
        immersive=true;lockPitch=false;BoxUpdate(&box,fixtureInfo);fixtureOkay&=!fixtureFiltered&&box.speed.y==3;
    }
    return fixtureOkay&&fixtureUpdates==6&&fixtureBorders==6&&fixtureSpeedCalls==1&&!cameraDepth;
}
bool CursorSelfTest(){
    originalCursorLock=CursorLockFixture;cursorCallers[0]=0x1000;cursorCallers[1]=0x2000;
    auto call=[](uintptr_t caller){return CursorLockedAt(&fixtureCursorManager,fixtureInfo,caller);};
    FixtureBox box;fixtureCurrent=&box;lockPitch=immersive=true;
    for(int mode=0;mode<5;++mode){box.mode=mode;
        {CursorRouting native(CursorRoute::Native);if(call(cursorCallers[0])!=(mode<=2?0:1)||call(cursorCallers[1])!=1)return false;}
        {CursorRouting vertical(CursorRoute::Vertical);for(auto caller:cursorCallers)if(call(caller)!=(mode<=2?0:1))return false;}
    }
    box.mode=0;if(call(0x3000)!=1)return false;
    box.initialized=false;if(call(cursorCallers[0])!=1)return false;
    box.initialized=true;immersive=false;if(call(cursorCallers[0])!=1)return false;
    immersive=true;lockPitch=false;if(call(cursorCallers[0])!=1)return false;
    lockPitch=true;fixtureCurrent=nullptr;if(call(cursorCallers[0])!=1)return false;
    fixtureCurrent=&box;fixtureLocked=0;if(call(cursorCallers[0])!=0)return false;
    fixtureLocked=1;if(CallCursorFixture()!=1||!lastCursorTestCaller)return false;
    cursorCallers[0]=lastCursorTestCaller;if(CallCursorFixture()!=0)return false;
    immersive=false;if(CallCursorFixture()!=1)return false;
    return fixtureOkay&&fixtureLocks==29&&fixtureCursorReturns==3&&cursorRoute==CursorRoute::Native;
}
bool CursorMoveSelfTest(){
    originalCursorMove=MoveFixture;centerCursor=CenterFixture;cursorLockMethod=cursorCenterMethod=fixtureInfo;
    il::gchandle_new=[](void* object,bool pinned)->uint32_t{fixtureOkay&=object==&fixtureCursorManager&&!pinned&&!fixtureRootLive;fixtureRootLive=true;++fixtureRootCreates;return 99;};
    il::gchandle_get_target=[](uint32_t handle)->void*{fixtureOkay&=handle==99&&fixtureRootLive;return fixtureRootLive?&fixtureCursorManager:nullptr;};
    il::gchandle_free=[](uint32_t handle){fixtureOkay&=handle==99&&fixtureRootLive;fixtureRootLive=false;++fixtureRootFrees;};
    FixtureBox box;fixtureCurrent=&box;fixtureLocked=1;immersive=true;lockPitch=false;fixtureExpectedPad=false;
    // Execute the real12-byte Vector3 wrapper and real return-address getter.
    // Learn the native fixture's call site without bypassing the actual hook.
    MoveCursor(&fixtureCursorBox,{0,0,0},false,fixtureInfo);if(!lastCursorTestCaller)return false;
    cursorCallers[1]=lastCursorTestCaller;lockPitch=true;
    const auto approximate=[](float a,float b){return std::abs(a-b)<.00001f;};
    for(bool pad:{false,true}){
        fixtureExpectedPad=pad;fixtureMoves=0;fixtureCursorPosition={};fixtureCameraInput[0]=fixtureCameraInput[1]={};
        const Vec3 raw{4.25f,-3.5f,0};MoveCursor(&fixtureCursorBox,raw,pad,fixtureInfo);const auto camera=fixtureCameraInput[pad?1:0];
        if(fixtureMoves!=2||!approximate(camera.x,12.75f)||camera.y!=0||fixtureCursorPosition.x!=0||!approximate(fixtureCursorPosition.y,-10.5f)||raw.x!=4.25f||raw.y!=-3.5f)return false;
    }
    fixtureExpectedPad=false;fixtureMoves=0;fixtureCursorPosition={};
    {CursorRouting nested(CursorRoute::Vertical);MoveCursor(&fixtureCursorBox,{5,2,0},false,fixtureInfo);if(cursorRoute!=CursorRoute::Vertical)return false;}
    if(cursorRoute!=CursorRoute::Native||fixtureCameraInput[0].x!=15||fixtureCameraInput[0].y!=0||fixtureCursorPosition.y!=6)return false;
    fixtureMoves=0;MoveCursor(&fixtureCursorBox,{7,0,0},false,fixtureInfo);if(fixtureMoves!=1||fixtureCameraInput[0].x!=21||fixtureCameraInput[0].y!=0)return false;
    // Native free-cursor interactions keep both axes and every Vector3 field.
    fixtureLocked=0;fixtureCursorPosition={};fixtureMoves=0;MoveCursor(&fixtureCursorBox,{2,3,4},false,fixtureInfo);
    if(fixtureMoves!=1||fixtureCursorPosition.x!=6||fixtureCursorPosition.y!=9||fixtureCursorPosition.z!=12)return false;
    fixtureLocked=1;
    for(int mode:{3,4}){box.mode=mode;fixtureMoves=0;MoveCursor(&fixtureCursorBox,{2,3,0},false,fixtureInfo);if(fixtureMoves!=1||fixtureCameraInput[0].x!=6||fixtureCameraInput[0].y!=9)return false;}
    box.mode=0;box.initialized=false;fixtureMoves=0;MoveCursor(&fixtureCursorBox,{2,3,0},false,fixtureInfo);if(fixtureMoves!=1||fixtureCameraInput[0].y!=9)return false;box.initialized=true;
    Context(false);if(cursorManagerRoot||fixtureCenters!=1||fixtureRootFrees!=1)return false;
    fixtureMoves=0;MoveCursor(&fixtureCursorBox,{2,3,0},false,fixtureInfo);if(fixtureMoves!=1||fixtureCameraInput[0].y!=9)return false;
    Context(true);MoveCursor(&fixtureCursorBox,{2,3,0},false,fixtureInfo);Configure(false,false);
    if(cursorManagerRoot||fixtureCenters!=2||fixtureRootFrees!=2)return false;
    fixtureMoves=0;MoveCursor(&fixtureCursorBox,{2,3,0},false,fixtureInfo);if(fixtureMoves!=1||fixtureCameraInput[0].y!=9)return false;
    Configure(false,true);MoveCursor(&fixtureCursorBox,{2,3,0},false,fixtureInfo);fixtureLocked=0;Configure(false,false);
    if(cursorManagerRoot||fixtureCenters!=2||fixtureRootFrees!=3)return false;
    fixtureLocked=1;Configure(false,true);MoveCursor(&fixtureCursorBox,{2,3,0},false,fixtureInfo);fixtureCursorManager.native=0;Context(false);
    return fixtureOkay&&!cursorManagerRoot&&fixtureCenters==2&&fixtureRootCreates==4&&fixtureRootFrees==4&&cursorRoute==CursorRoute::Native;
}
namespace {
struct QueryType {const char* name;};
struct QueryMethod {const char* name;std::initializer_list<QueryType*> parameters;};
struct QueryClass {const char* name;std::initializer_list<QueryMethod*> methods;};
QueryType querySystemType{"System.Type"},queryBoolean{"System.Boolean"};
QueryMethod findQuery{"FindObjectsOfTypeAll",{&querySystemType}},objectQuery{"get_gameObject",{}},childrenQuery{"GetComponentsInChildren",{&querySystemType,&queryBoolean}};
QueryClass resourcesQuery{"Resources",{&findQuery}},componentQuery{"Component",{&objectQuery}},gameObjectQuery{"GameObject",{&childrenQuery}};
void* queryAssembly=reinterpret_cast<void*>(0x100);void* queryOutfit=reinterpret_cast<void*>(0x200);void* queryObject=reinterpret_cast<void*>(0x300);
struct QueryArray : il::Object {void* bounds{};uintptr_t length=3;void* items[3]{reinterpret_cast<void*>(1),reinterpret_cast<void*>(2),reinterpret_cast<void*>(3)};};
QueryArray queryArray;unsigned queryGets{},querySearches{};bool queryOkay=true,queryMissingObject{};
}
bool BodyQuerySelfTest(){
    // The real build retains this overload on GameObject only. Component has
    // get_gameObject, deliberately no GetComponentsInChildren(Type,bool).
    il::domain_get=[]()->void*{return queryAssembly;};
    il::domain_get_assemblies=[](void*,size_t* size)->void**{*size=1;return &queryAssembly;};
    il::assembly_get_image=[](void* a)->void*{return a;};
    il::class_from_name=[](void*,const char* ns,const char* name)->void*{
        if(strcmp(ns,"UnityEngine"))return nullptr;
        for(auto c:{&resourcesQuery,&componentQuery,&gameObjectQuery})if(!strcmp(name,c->name))return c;return nullptr;
    };
    il::class_get_parent=[](void*)->void*{return nullptr;};
    il::class_get_methods=[](void* type,void** iterator)->void*{auto c=static_cast<QueryClass*>(type);const auto index=reinterpret_cast<uintptr_t>(*iterator);if(index>=c->methods.size())return nullptr;*iterator=reinterpret_cast<void*>(index+1);return *(c->methods.begin()+index);};
    il::method_get_name=[](void* method){return static_cast<QueryMethod*>(method)->name;};
    il::method_get_param_count=[](void* method)->uint32_t{return uint32_t(static_cast<QueryMethod*>(method)->parameters.size());};
    il::method_get_param=[](void* method,uint32_t index)->void*{return *(static_cast<QueryMethod*>(method)->parameters.begin()+index);};
    il::type_get_name=[](void* type)->char*{const char* name=static_cast<QueryType*>(type)->name;auto result=static_cast<char*>(malloc(strlen(name)+1));strcpy_s(result,strlen(name)+1,name);return result;};
    il::free=[](void* memory){free(memory);};
    ResolveBodyQueries();
    queryOkay=findAll==&findQuery&&outfitGameObject==&objectQuery&&children==&childrenQuery;
    queryOkay&=il::Exact("UnityEngine","Component","GetComponentsInChildren",{"System.Type","System.Boolean"})==nullptr;
    skinType=reinterpret_cast<void*>(0x400);
    il::runtime_invoke=[](void* method,void* self,void** args,void** exception)->void*{
        *exception=nullptr;
        if(method==&objectQuery){++queryGets;queryOkay&=self==queryOutfit&&args==nullptr;
            return queryMissingObject?nullptr:queryObject;
        }
        if(method==&childrenQuery){++querySearches;queryOkay&=self==queryObject&&self!=queryOutfit&&args[0]==skinType&&*static_cast<bool*>(args[1]);return &queryArray;}
        queryOkay=false;return nullptr;
    };
    bool ok{};auto result=QueryOutfitSkins(queryOutfit,ok);queryOkay&=ok&&result==reinterpret_cast<il::Array*>(&queryArray)&&result->length==3;
    queryMissingObject=true;result=QueryOutfitSkins(queryOutfit,ok);queryOkay&=!ok&&!result&&querySearches==1;
    queryMissingObject=false;
    return queryOkay&&queryGets==2&&querySearches==1;
}
#endif
}
