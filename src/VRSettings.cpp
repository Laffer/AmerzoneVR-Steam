#include "VRSettings.h"
#include "VRSettingsModel.h"
#include "GraphicsAccess.h"
#include "GraphicsVolumes.h"
#include "NativeQualityBindings.h"
#include "QualitySlotPolicy.h"
#include "Gameplay.h"
#include "PlayerOptions.h"
#include "FlatFog.h"
#include "PostEffects.h"
#include "DlssBridge.h"
#include "Il2Cpp.h"
#include "OpenXRBridge.h"
#include <MinHook.h>
#include <Xinput.h>
#include <atomic>
#include <mutex>
#include <cwchar>
#include <bit>

namespace vrsettings {namespace {
using namespace settingsmodel;
Model applied,draft;
std::atomic<bool> opened{},visible{},blocked{},renderReset{},closeRequested{};
std::mutex viewMutex;View publishedView;
std::array<bool,Count> supported;
std::array<graphics72::AssetPath,Assets> paths;
std::filesystem::path ini;
void *instantiate{},*destroy{},*setPipeline{},*getPipeline{},*getLod{},*setLod{},*getMaxLod{},*setMaxLod{};
void *findAll{},*inputType{},*setInput{},*token{},*inputManager{};uint32_t tokenRoot{},managerRoot{};
void *assetClass{},*originalAsset{},*customAsset{};uint32_t originalRoot{},customRoot{};
std::vector<std::pair<void*,uint32_t>> retired;
int(*getMip)();void(*setMip)(int);int(*getAniso)();void(*setAniso)(int);
int originalMip{},originalAniso{},originalMaxLod{};float originalLod=1;
using RenderLoop=void(*)(void*,uintptr_t,void*,void*);RenderLoop originalLoop{};
using QualitySwitch=void(*)(int,bool,void*);QualitySwitch originalQualitySwitch{};
bool initialized{},requestApply{},releasePending{},initialApply=true,globalsDirty{},volumeAvailable{},menuArmed{};
int category{},selection{};std::string status="Ready";uint64_t revision{};DWORD owner{};
std::array<bool,256> held{};std::array<uint64_t,256> repeats{};
WORD padHeld{};std::array<uint64_t,16> padRepeats{};
const wchar_t* effectKeys[]{L"DisableDepthOfField",L"DisableMotionBlur",L"DisableBloom",L"DisableLensFlare",L"DisableChromaticAberration",L"DisableLensDistortion",L"DisableVignette",L"DisableFilmGrain"};
template<class T>bool InvokeScalar(void* method,T value){if(!method)return false;bool ok{};void* args[]{&value};il::Invoke(method,nullptr,args,&ok);return ok;}
template<class T,size_t N>T Bind(HMODULE module,uintptr_t rva,const uint8_t(&prefix)[N]){
    auto address=reinterpret_cast<uint8_t*>(module)+rva;MEMORY_BASIC_INFORMATION memory{};
    if(!module||!VirtualQuery(address,&memory,sizeof(memory))||memory.AllocationBase!=module||
       !(memory.Protect&(PAGE_EXECUTE|PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE))||memcmp(address,prefix,N))return nullptr;
    return reinterpret_cast<T>(address);
}
void* ExactNativeMethod(HMODULE module,void* method){
    if(!module||!method)return nullptr;
    auto address=il::Pointer(method);MEMORY_BASIC_INFORMATION memory{};
    if(!address||!VirtualQuery(address,&memory,sizeof(memory))||memory.AllocationBase!=module)return nullptr;
    const DWORD protection=memory.Protect&0xff;
    if(protection!=PAGE_EXECUTE&&protection!=PAGE_EXECUTE_READ&&
       protection!=PAGE_EXECUTE_READWRITE&&protection!=PAGE_EXECUTE_WRITECOPY)return nullptr;
    return address;
}
void PublishView(){
    View v;v.open=opened;v.dirty=!(draft==applied);v.revision=++revision;v.category=category;
    v.categoryName=Categories[category];v.status=status;
    auto rows=Rows(category);selection=std::clamp(selection,0,std::max(0,int(rows.size())-1));
    v.total=int(rows.size());v.first=selection/10*10;v.selected=selection-v.first;
    for(int n=0;n<10&&v.first+n<v.total;++n){int i=rows[v.first+n];v.labels[n]=Label(i);
        v.values[n]=supported[i]?Value(i,draft.values[i]):"Unavailable";}
    std::lock_guard lock(viewMutex);publishedView=std::move(v);visible.store(publishedView.open,std::memory_order_release);
}
bool Alive(void* object){
    // InstallCameraHooks already validates UnityEngine.Object.m_CachedPtr at16.
    // Both callers keep a GC root; this avoids boxed liveness queries per frame.
    if(!object)return false;uintptr_t native{};std::memcpy(&native,static_cast<uint8_t*>(object)+sizeof(il::Object),sizeof(native));return native!=0;
}
bool Focused(){return xr::InputFocused();}
bool InputToken(bool active){
    if(token&&!Alive(token)){if(tokenRoot)il::gchandle_free(tokenRoot);tokenRoot=0;token=nullptr;}
    if(!token){auto cls=il::Class("UnityEngine","GameObject");auto ctor=il::Exact(cls,".ctor",{"System.String"});
        if(!cls||!ctor)return false;
        token=il::object_new(cls);tokenRoot=token?il::gchandle_new(token,false):0;
        if(!token||!tokenRoot)return false;
        void* args[]{il::string_new("AmerzoneVR_Settings_Input")};bool ok{};il::Invoke(ctor,token,args,&ok);
        if(!ok){il::gchandle_free(tokenRoot);tokenRoot=0;token=nullptr;return false;}
        int flags=61;void* hide[]{&flags};il::Call(token,"set_hideFlags",{"UnityEngine.HideFlags"},hide);}
    auto keep=il::Exact("UnityEngine","Object","DontDestroyOnLoad",{"UnityEngine.Object"});
    if(!keep)return false;void* keepArgs[]{token};il::Invoke(keep,nullptr,keepArgs);
    if(!Alive(inputManager)){
        void* args[]{inputType};auto all=static_cast<il::Array*>(il::Invoke(findAll,nullptr,args));
        if(!all||all->length!=1)return false;
        if(managerRoot)il::gchandle_free(managerRoot);inputManager=all->items[0];managerRoot=il::gchandle_new(inputManager,false);
    }
    bool ok{};void* args[]{&active,token};il::Invoke(setInput,inputManager,args,&ok);return ok;
}
void SyncRuntime(){
    for(int e=0;e<8;++e)applied.values[Effects+e]=postfx::EffectDisabled(e)?0:1;
    applied.values[Walking]=Closest(Diameters,200*gameplay::BodyRadiusMeters());
    applied.values[Walking+1]=Closest(Steps,100*gameplay::StepHeightMeters());
    applied.values[Walking+2]=Closest(Slides,float(gameplay::SlideIterations()));
    applied.values[Walking+3]=gameplay::FloorFootprint()?1:0;applied.values[Dlss]=dlss::MenuMode();
    applied.values[HideBody]=playeroptions::HideBody()?1:0;applied.values[LockPitch]=playeroptions::LockPitch()?1:0;
    applied.values[WalkDirection]=gameplay::HeadRelativeWalking()?0:1;applied.values[RemoveFog]=flatfog::Disabled()?1:0;
    applied.values[WalkEnabled]=gameplay::WalkingEnabled()?1:0;
}
void Close(){opened=false;draft=applied;releasePending=true;PublishView();}
bool ReadyToRelease(const XINPUT_STATE& pad,bool connected){
    for(int key:std::initializer_list<int>{VK_HOME,VK_ESCAPE,VK_RETURN,VK_UP,VK_DOWN,VK_LEFT,VK_RIGHT,VK_TAB,VK_LBUTTON,VK_RBUTTON,VK_MBUTTON,'R','W','A','S','D'})if(GetAsyncKeyState(key)&0x8000)return false;
    for(int key=VK_F1;key<=VK_F12;++key)if(GetAsyncKeyState(key)&0x8000)return false;
    if(connected&&(pad.Gamepad.wButtons||std::abs(int(pad.Gamepad.sThumbLX))>6000||std::abs(int(pad.Gamepad.sThumbLY))>6000||
        std::abs(int(pad.Gamepad.sThumbRX))>6000||std::abs(int(pad.Gamepad.sThumbRY))>6000||pad.Gamepad.bLeftTrigger>20||pad.Gamepad.bRightTrigger>20))return false;
    return true;
}
bool Key(int key,bool repeat=false){
    const bool down=(GetAsyncKeyState(key)&0x8000)!=0;const uint64_t now=GetTickCount64();
    const bool fire=down&&(!held[key]||(repeat&&now>=repeats[key]));
    if(fire)repeats[key]=now+(held[key]?140:420);held[key]=down;return fire;
}
bool Pad(WORD buttons,WORD bit,bool repeat=false){
    const int i=std::countr_zero(unsigned(bit));const bool down=(buttons&bit)!=0,old=(padHeld&bit)!=0;const auto now=GetTickCount64();
    const bool fire=down&&(!old||(repeat&&now>=padRepeats[i]));if(fire)padRepeats[i]=now+(old?140:420);return fire;
}
void PollInput(){
    if(closeRequested.exchange(false)&&opened)Close();
    if(opened&&(!Alive(token)||!Alive(inputManager))&&!InputToken(false)){Close();Log("VR menu closed after input manager was replaced");}
    if(!Focused()){
        if(opened)Close();if(blocked&&InputToken(true)){blocked=false;releasePending=false;}
        held.fill(false);padHeld=0;return;
    }
    XINPUT_STATE pad{};bool connected=false;
    for(DWORD i=0;i<4&&!connected;++i)connected=XInputGetState(i,&pad)==ERROR_SUCCESS;
    const bool home=Key(VK_HOME)&&!(GetAsyncKeyState(VK_CONTROL)&0x8000)&&!(GetAsyncKeyState(VK_MENU)&0x8000)&&!(GetAsyncKeyState(VK_SHIFT)&0x8000);
    const WORD buttons=connected?pad.Gamepad.wButtons:0;
    const bool menuButton=Pad(buttons,XINPUT_GAMEPAD_START);
    if(home||menuButton){
        if(opened)Close();else if(!blocked){
            if(InputToken(false)){blocked=true;opened=true;releasePending=false;menuArmed=false;SyncRuntime();draft=applied;status="Edit settings, then press Enter or A to apply.";PublishView();}
            else Log("VR menu refused to open because its input blocker was unavailable");
        }
    }
    if(opened&&!menuArmed){menuArmed=ReadyToRelease(pad,connected);padHeld=buttons;return;}
    if(opened&&!home){
        if(Key(VK_ESCAPE)||Pad(buttons,XINPUT_GAMEPAD_B)){Close();}
        else{
            bool changed=false;auto rows=Rows(category);
            int move=int(Key(VK_DOWN,true)||Pad(buttons,XINPUT_GAMEPAD_DPAD_DOWN,true))-int(Key(VK_UP,true)||Pad(buttons,XINPUT_GAMEPAD_DPAD_UP,true));
            if(move&&!rows.empty()){selection=(selection+move+int(rows.size()))%int(rows.size());changed=true;}
            int tab=int(Key(VK_TAB)||Pad(buttons,XINPUT_GAMEPAD_RIGHT_SHOULDER))-int(Pad(buttons,XINPUT_GAMEPAD_LEFT_SHOULDER));
            if(tab){category=(category+tab+int(Categories.size()))%int(Categories.size());selection=0;rows=Rows(category);changed=true;}
            int delta=int(Key(VK_RIGHT,true)||Pad(buttons,XINPUT_GAMEPAD_DPAD_RIGHT,true))-int(Key(VK_LEFT,true)||Pad(buttons,XINPUT_GAMEPAD_DPAD_LEFT,true));
            if(delta&&!rows.empty()){int i=rows[selection];if(supported[i]){draft.values[i]=Change(i,draft.values[i],delta);status="Changes pending. Enter / A applies; Esc / B discards.";changed=true;}}
            if(Key('R')){for(int i=0;i<Effects;++i)draft.values[i]=-1;for(int e=0;e<8;++e)draft.values[Effects+e]=applied.values[Effects+e];status="Graphics overrides reset. Enter / A applies.";changed=true;}
            if(Key(VK_RETURN)||Pad(buttons,XINPUT_GAMEPAD_A))requestApply=true;
            if(changed)PublishView();
        }
    }
    if(releasePending&&ReadyToRelease(pad,connected)){
        if(InputToken(true)){releasePending=false;blocked=false;}
    }
    padHeld=buttons;
}
void Destroy(void* object){if(object){void* args[]{object};il::Invoke(destroy,nullptr,args);}}
bool SetAsset(void* object){bool ok{};void* args[]{object};il::Invoke(setPipeline,nullptr,args,&ok);return ok;}
void ChangeQuality(int index,bool expensive,void* method){
    if(customAsset&&GetCurrentThreadId()==owner){
        const bool previousFailure=il::failed;bool got{};auto current=il::Invoke(getPipeline,nullptr,nullptr,&got);
        const auto result=got?graphics72::RestoreOwnedSlot(current,customAsset,originalAsset,[](void* original){return SetAsset(original);}):graphics72::SlotRestore::Failed;
        il::failed=previousFailure;
        if(result==graphics72::SlotRestore::Failed){Log("Native quality switch declined: could not restore its owned pipeline slot");return;}
        retired.emplace_back(customAsset,customRoot);customAsset=nullptr;customRoot=0;renderReset=true;globalsDirty=true;
    }
    originalQualitySwitch(index,expensive,method);
}
bool NeedsAsset(const Model& model){for(int i=0;i<Assets;++i)if(model.values[i]>=0)return true;return model.values[Features+5]==1;}
bool AssetChanged(const Model& a,const Model& b){for(int i=0;i<Assets;++i)if(a.values[i]!=b.values[i])return true;return a.values[Features+5]!=b.values[Features+5];}
void CaptureGlobals(){
    originalMip=getMip?getMip():0;originalAniso=getAniso?getAniso():1;
    originalLod=il::Value<float>(il::Invoke(getLod));originalMaxLod=il::Value<int>(il::Invoke(getMaxLod));
    globalsDirty=true;
}
void* ApplyAsset(void* incoming,const Model& next,bool changed,bool& ok){
    ok=true;
    if(incoming!=customAsset&&incoming!=originalAsset){
        if(originalAsset)renderReset=true;
        if(originalRoot)il::gchandle_free(originalRoot);originalAsset=incoming;originalRoot=il::gchandle_new(incoming,false);CaptureGlobals();changed=true;
    }
    if(!NeedsAsset(next)){
        if(incoming==customAsset&&customAsset){if(!SetAsset(originalAsset)){ok=false;return incoming;}retired.emplace_back(customAsset,customRoot);customAsset=nullptr;customRoot=0;renderReset=true;}
        return originalAsset;
    }
    if(!changed&&incoming==customAsset)return customAsset;
    bool cloned{};void* cloneArgs[]{originalAsset};auto clone=il::Invoke(instantiate,nullptr,cloneArgs,&cloned);
    if(!cloned||!clone){status="Could not create custom graphics settings.";ok=false;return incoming;}
    const auto root=il::gchandle_new(clone,false);if(!root){Destroy(clone);ok=false;return incoming;}
    for(int i=0;i<Assets;++i){int choice=next.values[i];
        if(choice<0&&next.values[Features+5]==1&&std::string_view(graphics72::AssetOptions[i].path).ends_with("supportSubsurfaceScattering"))choice=2;
        if(choice>=0&&(!supported[i]||!paths[i].Write(clone,graphics72::AssetOptions[i].values[choice],originalAsset))){
            status="Could not safely apply "+Label(i)+". No graphics changes applied.";il::gchandle_free(root);Destroy(clone);ok=false;return incoming;
        }
    }
    if(!SetAsset(clone)){il::gchandle_free(root);Destroy(clone);ok=false;return incoming;}
    auto old=customAsset;auto oldRoot=customRoot;customAsset=clone;customRoot=root;
    graphics72::RestoreVolumeOverrides();if(old)retired.emplace_back(old,oldRoot);
    renderReset=true;return clone;
}
void ApplyOther(const Model& next){
    const int mip=next.values[Quality],aniso=next.values[Quality+1],lod=next.values[Quality+2],maxLod=next.values[Quality+3];
    const int nextMip=mip<0?originalMip:mip==0?1:0,nextAniso=aniso<0?originalAniso:aniso;
    if(setMip&&getMip&&getMip()!=nextMip)setMip(nextMip);
    if(setAniso&&getAniso&&getAniso()!=nextAniso)setAniso(nextAniso);
    InvokeScalar(setLod,lod<0?originalLod:lod==2?2.f:1.f);
    InvokeScalar(setMaxLod,maxLod<0?originalMaxLod:maxLod==0?1:0);
    for(int e=0;e<8;++e)postfx::SetEffectDisabled(e,next.values[Effects+e]==0);
    gameplay::ConfigureWalking(Diameters[next.values[Walking]]*.005f,Steps[next.values[Walking+1]]*.01f,Slides[next.values[Walking+2]],next.values[Walking+3]!=0);
    dlss::SetMenuMode(next.values[Dlss]);
    playeroptions::Configure(next.values[HideBody]!=0,next.values[LockPitch]!=0);
    gameplay::SetHeadRelativeWalking(next.values[WalkDirection]==0);flatfog::Configure(next.values[RemoveFog]!=0);
    gameplay::SetWalkingEnabled(next.values[WalkEnabled]!=0);
    for(int i=0;i<Walking;++i)if(next.values[i]!=applied.values[i])renderReset=true;
    if(next.values[Dlss]!=applied.values[Dlss])renderReset=true;
    if(next.values[HideBody]!=applied.values[HideBody])renderReset=true;
    if(next.values[RemoveFog]!=applied.values[RemoveFog])renderReset=true;
}
bool Save(){
    bool saved=true;
    for(int i=0;i<Effects;++i){wchar_t key[256],value[16];
        if(i<Assets)swprintf_s(key,L"%hs",graphics72::AssetOptions[i].path);else swprintf_s(key,L"Control%d",i);
        swprintf_s(value,L"%d",applied.values[i]);saved=WritePrivateProfileStringW(L"Graphics",key,value,ini.c_str())&&saved;}
    for(int e=0;e<8;++e)saved=WritePrivateProfileStringW(L"Effects",effectKeys[e],applied.values[Effects+e]?L"0":L"1",ini.c_str())&&saved;
    auto writeFloat=[&](const wchar_t* key,float value){wchar_t text[32];swprintf_s(text,L"%.4f",value);saved=WritePrivateProfileStringW(L"Locomotion",key,text,ini.c_str())&&saved;};
    writeFloat(L"BodyRadiusMeters",gameplay::BodyRadiusMeters());writeFloat(L"StepHeightMeters",gameplay::StepHeightMeters());
    auto slides=std::to_wstring(gameplay::SlideIterations());saved=WritePrivateProfileStringW(L"Locomotion",L"SlideIterations",slides.c_str(),ini.c_str())&&saved;
    saved=WritePrivateProfileStringW(L"Locomotion",L"FloorFootprint",gameplay::FloorFootprint()?L"1":L"0",ini.c_str())&&saved;
    saved=WritePrivateProfileStringW(L"DLSS",L"Enabled",dlss::MenuMode()?L"1":L"0",ini.c_str())&&saved;
    const int mode=dlss::MenuMode();auto quality=std::to_wstring(mode==1?2:mode==2?1:mode==3?0:3);
    if(mode)saved=WritePrivateProfileStringW(L"DLSS",L"Quality",quality.c_str(),ini.c_str())&&saved;
    saved=WritePrivateProfileStringW(L"Player",L"HideBody",applied.values[HideBody]?L"1":L"0",ini.c_str())&&saved;
    saved=WritePrivateProfileStringW(L"Player",L"LockPitch",applied.values[LockPitch]?L"1":L"0",ini.c_str())&&saved;
    saved=WritePrivateProfileStringW(L"Locomotion",L"HeadRelative",gameplay::HeadRelativeWalking()?L"1":L"0",ini.c_str())&&saved;
    saved=WritePrivateProfileStringW(L"Effects",L"Disable2DFog",applied.values[RemoveFog]?L"1":L"0",ini.c_str())&&saved;
    saved=WritePrivateProfileStringW(L"Locomotion",L"Enabled",gameplay::WalkingEnabled()?L"1":L"0",ini.c_str())&&saved;
    return saved;
}
bool Initialize(void* asset){
    if(!asset||!assetClass)return false;
    supported.fill(true);for(int i=0;i<Assets;++i){const auto& a=graphics72::AssetOptions[i];supported[i]=paths[i].Compile(assetClass,a.path,a.count)&&paths[i].Resolve(asset).data;
        if(!supported[i])Log("VR graphics control unavailable: %s",a.path);}
    supported[Quality]=getMip&&setMip;supported[Quality+1]=getAniso&&setAniso;
    supported[Quality+2]=getLod&&setLod;supported[Quality+3]=getMaxLod&&setMaxLod;
    supported[SSR]=supported[SSR+1]=volumeAvailable;
    supported[HideBody]=playeroptions::BodyAvailable();supported[LockPitch]=playeroptions::PitchAvailable();
    supported[RemoveFog]=flatfog::Available();
    for(int i=0;i<Effects;++i){wchar_t key[256];if(i<Assets)swprintf_s(key,L"%hs",graphics72::AssetOptions[i].path);else swprintf_s(key,L"Control%d",i);
        const int value=GetPrivateProfileIntW(L"Graphics",key,-1,ini.c_str());applied.values[i]=supported[i]?std::clamp(value,Minimum(i),Maximum(i)):-1;}
    SyncRuntime();draft=applied;initialized=true;PublishView();
    unsigned available{};for(bool value:supported)available+=value;Log("VR settings controls ready=%u/%d; Home opens, Enter applies, arrows/Tab navigate",available,Count);return true;
}
void Loop(void* asset,uintptr_t loop,void* request,void* info){
    if(!owner){owner=GetCurrentThreadId();graphics72::VolumeOwner(owner);}
    const bool prior=il::failed;il::failed=false;
    if(asset&&GetCurrentThreadId()==owner&&(initialized||Initialize(asset))){
        PollInput();bool okay=true;
        const bool applying=requestApply;
        const auto next=applying?draft:applied;
        if(Valid(next)){
            auto selected=ApplyAsset(asset,next,applying&&AssetChanged(applied,next),okay);
            if(okay){asset=selected;if(initialApply||applying||globalsDirty){ApplyOther(next);initialApply=false;globalsDirty=false;}
                if(applying){applied=next;draft=applied;const bool saved=Save();status=saved?"Applied and saved.":"Applied. Could not save the INI file.";Log("VR settings applied; customHDRP=%d saved=%d",customAsset!=nullptr,saved);}}
        }else{okay=false;status="Invalid setting rejected.";}
        if(applying){requestApply=false;if(!okay)Log("VR graphics apply rejected: %s",status.c_str());PublishView();}
    }
    il::failed=prior;originalLoop(asset,loop,request,info);
    // Let Unity retire the old pipeline before destroying its private asset.
    if(!retired.empty()){const bool before=il::failed;for(auto [object,root]:retired){Destroy(object);if(root)il::gchandle_free(root);}retired.clear();il::failed=before;}
}
int Choice(int index){return index>=0&&index<Count?applied.values[index]:-1;}
}
bool Install(){
    ini=modulePath.parent_path()/L"AmerzoneVR.ini";
    if(!GetPrivateProfileIntW(L"VRSettings",L"Enabled",1,ini.c_str())){Log("VR settings menu unavailable: disabled in AmerzoneVR.ini");return false;}
    if(!graphics72::InitializeReflection()){Log("VR settings menu unavailable: HDRP reflection initialization failed");return false;}
    assetClass=il::Class("UnityEngine.Rendering.HighDefinition","HDRenderPipelineAsset");
    instantiate=il::Exact("UnityEngine","Object","Instantiate",{"UnityEngine.Object"});destroy=il::Exact("UnityEngine","Object","Destroy",{"UnityEngine.Object"});
    setPipeline=il::Exact("UnityEngine","QualitySettings","set_renderPipeline",{"UnityEngine.Rendering.RenderPipelineAsset"});
    getPipeline=il::Exact("UnityEngine","QualitySettings","get_renderPipeline");
    getLod=il::Exact("UnityEngine","QualitySettings","get_lodBias");setLod=il::Exact("UnityEngine","QualitySettings","set_lodBias",{"System.Single"});
    getMaxLod=il::Exact("UnityEngine","QualitySettings","get_maximumLODLevel");setMaxLod=il::Exact("UnityEngine","QualitySettings","set_maximumLODLevel",{"System.Int32"});
    findAll=il::Exact("UnityEngine","Resources","FindObjectsOfTypeAll",{"System.Type"});auto input=il::Class("","InputManager");
    inputType=input?il::type_get_object(il::class_get_type(input)):nullptr;setInput=il::Exact(input,"SetInputActive",{"System.Boolean","UnityEngine.Object"});
    auto native=GetModuleHandleW(L"UnityPlayer.dll");using namespace nativequality72;
    getMip=Bind<decltype(getMip)>(native,GetMipRva,GetMipPrefix);setMip=Bind<decltype(setMip)>(native,SetMipRva,SetMipPrefix);
    getAniso=Bind<decltype(getAniso)>(native,GetAnisoRva,GetAnisoPrefix);setAniso=Bind<decltype(setAniso)>(native,SetAnisoRva,SetAnisoPrefix);
    auto gameAssembly=GetModuleHandleW(L"GameAssembly.dll");
    auto method=il::Exact("UnityEngine.Rendering","RenderPipelineManager","DoRenderLoop_Internal",{"UnityEngine.Rendering.RenderPipelineAsset","System.IntPtr","UnityEngine.Object"});
    auto address=ExactNativeMethod(gameAssembly,method);
    auto pointerType=il::Class("System","IntPtr");uint32_t alignment{};
    auto switchMethod=il::Exact("UnityEngine","QualitySettings","SetQualityLevel",{"System.Int32","System.Boolean"});
    auto switchAddress=ExactNativeMethod(gameAssembly,switchMethod);
    if(!assetClass||!instantiate||!destroy||!setPipeline||!getPipeline||!findAll||!inputType||!setInput||!address||
        !pointerType||il::class_value_size(pointerType,&alignment)!=sizeof(uintptr_t)||
        il::Type(il::method_get_return_type(method))!="System.Void"||!(il::method_get_flags(method,nullptr)&0x10)||
        !switchAddress||il::Type(il::method_get_return_type(switchMethod))!="System.Void"||!(il::method_get_flags(switchMethod,nullptr)&0x10)){
        Log("VR settings menu unavailable: binding check failed asset=%d instantiate=%d destroy=%d setPipeline=%d getPipeline=%d findAll=%d inputType=%d setInput=%d renderMethod=%d renderTarget=%d pointerType=%d qualityMethod=%d qualityTarget=%d",
            assetClass!=nullptr,instantiate!=nullptr,destroy!=nullptr,setPipeline!=nullptr,getPipeline!=nullptr,findAll!=nullptr,inputType!=nullptr,setInput!=nullptr,method!=nullptr,address!=nullptr,pointerType!=nullptr,switchMethod!=nullptr,switchAddress!=nullptr);
        return false;
    }
    const bool volume=graphics72::InstallVolumeOverrides(&Choice);volumeAvailable=volume;
    const auto renderHook=MH_CreateHook(address,&Loop,reinterpret_cast<void**>(&originalLoop));
    if(renderHook!=MH_OK){Log("VR settings menu unavailable: render-loop hook creation failed status=%d",renderHook);return false;}
    const auto qualityHook=MH_CreateHook(switchAddress,&ChangeQuality,reinterpret_cast<void**>(&originalQualitySwitch));
    if(qualityHook!=MH_OK){MH_RemoveHook(address);Log("VR settings menu unavailable: quality hook creation failed status=%d",qualityHook);return false;}
    MH_QueueEnableHook(address);MH_QueueEnableHook(switchAddress);if(MH_ApplyQueued()!=MH_OK){Log("VR settings menu unavailable: hook activation failed");return false;}
    Log("VR settings render-loop hook installed; mip/aniso=%d/%d volume=%d",getMip&&setMip,getAniso&&setAniso,volume);return true;
}
bool Open(){return visible.load(std::memory_order_acquire);}
bool InputBlocked(){return blocked.load();}
void RequestClose(){closeRequested=true;}
View Snapshot(){std::lock_guard lock(viewMutex);return publishedView;}
bool RefreshView(View& view){std::lock_guard lock(viewMutex);if(view.revision==publishedView.revision)return false;view=publishedView;return true;}
bool ConsumeRenderReset(){return renderReset.exchange(false);}
bool HasCameraOverrides(){if(!initialized)return false;for(int i=0;i<8;++i)if(applied.values[Features+i]>=0)return true;return false;}
void CameraSettings(cameraframes::Settings& settings,cameraframes::Mask& mask,bool& custom){
    if(!initialized)return;
    for(int i=0;i<8;++i){int value=applied.values[Features+i];if(value<0)continue;
        if(!custom){mask={};custom=true;}const int bit=FeatureBits[i];
        const uint64_t flag=uint64_t(1)<<(bit%64);mask.bits[bit/64]|=flag;
        if(value)settings.bits[bit/64]|=flag;else settings.bits[bit/64]&=~flag;
        if(i==6){constexpr uint64_t layers=uint64_t(1)<<(96-64);mask.bits[1]|=layers;if(value)settings.bits[1]|=layers;else settings.bits[1]&=~layers;}
    }
}
}
