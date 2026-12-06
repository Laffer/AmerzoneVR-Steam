#include "FlatFog.h"
#include "FlatFogPolicy.h"
#include "PlayerOptionsPolicy.h"
#include "PlayerOptionsBindings.h"
#include "Il2Cpp.h"
#include <vector>

namespace flatfog {namespace {
bool available{},disabled{},scanned{},rescan{};DWORD owner{};
uint64_t pollAt{},rescanAt{},sceneKey{};
void *findAll{},*rendererClass{},*rendererType{},*effectType{},*sharedMaterials{},*getShader{},*getName{},*getAsset{},*getComponent{},*sceneAt{},*sceneCount{};
uint8_t(*getHidden)(void*);void(*setHidden)(void*,uint8_t);
std::vector<uint32_t> roots;
// Restore explicitly on the Unity owner thread, never from a static destructor
// under the Windows loader lock during process teardown.
playeroptions::VisibilityScope<4096>* visibility{};
struct Root {uint32_t handle{};explicit Root(void* object):handle(object?il::gchandle_new(object,false):0){}~Root(){if(handle)il::gchandle_free(handle);}};
bool Alive(void* object){if(!object)return false;uintptr_t native{};memcpy(&native,static_cast<uint8_t*>(object)+16,8);return native!=0;}
bool IsRenderer(void* object){if(!object)return false;for(auto cls=static_cast<il::Object*>(object)->klass;cls;cls=il::class_get_parent(cls))if(cls==rendererClass)return true;return false;}
uint8_t Hidden(void* object){return Alive(object)?getHidden(object):1;}
void SetHidden(void* object,uint8_t value){if(Alive(object))setHidden(object,value);}
template<class T,size_t N>T Bind(HMODULE module,uintptr_t rva,const uint8_t(&prefix)[N]){
    if(!module)return nullptr;auto address=reinterpret_cast<uint8_t*>(module)+rva;MEMORY_BASIC_INFORMATION memory{};
    if(!VirtualQuery(address,&memory,sizeof(memory))||memory.AllocationBase!=module||
       !(memory.Protect&(PAGE_EXECUTE|PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE))||memcmp(address,prefix,N))return nullptr;
    return reinterpret_cast<T>(address);
}
void Restore(){delete visibility;visibility=nullptr;for(auto root:roots)il::gchandle_free(root);roots.clear();scanned=false;}
std::string Name(void* object){return object?il::Text(il::Invoke(getName,object)):std::string{};}
void Add(void* renderer){
    if(!IsRenderer(renderer)||!Alive(renderer)||roots.size()>=4096)return;
    for(auto root:roots)if(il::gchandle_get_target(root)==renderer)return;
    if(auto root=il::gchandle_new(renderer,false)){roots.push_back(root);visibility->Add(renderer);}
}
il::Array* Find(void* type){void* args[]{type};return static_cast<il::Array*>(il::Invoke(findAll,nullptr,args));}
void Scan(){
    Restore();visibility=new playeroptions::VisibilityScope<4096>(Hidden,SetHidden);
    auto all=Find(rendererType);
    Root allRoot(all);
    if(allRoot.handle&&all->length<1000000)for(uintptr_t i=0;i<all->length;++i){
        auto renderer=all->items[i];if(!IsRenderer(renderer)||!Alive(renderer))continue;
        auto materials=static_cast<il::Array*>(il::Invoke(sharedMaterials,renderer));
        Root materialRoot(materials);if(!materialRoot.handle||materials->length>128)continue;
        // A renderer with mixed materials also contains non-fog geometry. Keep
        // the whole renderer visible unless every material is a verified card.
        bool fog=materials->length!=0;
        for(uintptr_t m=0;m<materials->length&&fog;++m){auto material=materials->items[m];
            fog=Alive(material)&&FogMaterial(Name(il::Invoke(getShader,material)),Name(material));}
        if(fog)Add(renderer);
    }
    auto effects=Find(effectType);
    Root effectsRoot(effects);
    if(effectsRoot.handle&&effects->length<100000)for(uintptr_t i=0;i<effects->length;++i){
        auto effect=effects->items[i];if(!Alive(effect)||!FogEffect(Name(il::Invoke(getAsset,effect))))continue;
        void* args[]{rendererType};Add(il::Invoke(getComponent,effect,args));
    }
    scanned=true;Log("Optional 2D fog removal targets=%zu; exact smoke cards/FadeCam mist only, other FogFX materials retained",roots.size());
}
}
bool Install(){
    disabled=GetPrivateProfileIntW(L"Effects",L"Disable2DFog",0,(modulePath.parent_path()/L"AmerzoneVR.ini").c_str())!=0;
    auto object=il::Class("UnityEngine","Object");rendererClass=il::Class("UnityEngine","Renderer");auto effect=il::Class("UnityEngine.VFX","VisualEffect");
    auto sceneClass=il::Class("UnityEngine.SceneManagement","Scene");auto cached=object?il::class_get_field_from_name(object,"m_CachedPtr"):nullptr;uint32_t alignment{};
    if(!rendererClass||!effect||!cached||il::field_get_offset(cached)!=16||il::Type(il::field_get_type(cached))!="System.IntPtr"||
       !sceneClass||il::class_value_size(sceneClass,&alignment)!=sizeof(int))return false;
    rendererType=il::type_get_object(il::class_get_type(rendererClass));effectType=il::type_get_object(il::class_get_type(effect));
    findAll=il::Exact("UnityEngine","Resources","FindObjectsOfTypeAll",{"System.Type"});
    sharedMaterials=il::Exact(rendererClass,"get_sharedMaterials");getShader=il::Exact("UnityEngine","Material","get_shader");
    getName=il::Exact(object,"get_name");getAsset=il::Exact(effect,"get_visualEffectAsset");
    getComponent=il::Exact("UnityEngine","Component","GetComponent",{"System.Type"});
    sceneAt=il::Exact("UnityEngine.SceneManagement","SceneManager","GetSceneAt",{"System.Int32"});sceneCount=il::Exact("UnityEngine.SceneManagement","SceneManager","get_sceneCount");
    auto native=GetModuleHandleW(L"UnityPlayer.dll");
    getHidden=Bind<decltype(getHidden)>(native,player74::GetHiddenRva,player74::GetHiddenPrefix);setHidden=Bind<decltype(setHidden)>(native,player74::SetHiddenRva,player74::SetHiddenPrefix);
    for(auto method:{findAll,sharedMaterials,getShader,getName,getAsset,getComponent,sceneAt,sceneCount})if(!il::Pointer(method))return false;
    available=rendererType&&effectType&&getHidden&&setHidden&&
        il::Type(il::method_get_return_type(findAll))=="UnityEngine.Object[]"&&
        il::Type(il::method_get_return_type(sharedMaterials))=="UnityEngine.Material[]"&&
        il::Type(il::method_get_return_type(getShader))=="UnityEngine.Shader"&&
        il::Type(il::method_get_return_type(getName))=="System.String"&&
        il::Type(il::method_get_return_type(getAsset))=="UnityEngine.VFX.VisualEffectAsset"&&
        il::Type(il::method_get_return_type(getComponent))=="UnityEngine.Component"&&
        il::Type(il::method_get_return_type(sceneAt))=="UnityEngine.SceneManagement.Scene"&&
        il::Type(il::method_get_return_type(sceneCount))=="System.Int32";
    Log("Optional 2D fog removal available=%d requested=%d",available,disabled);return available;
}
bool Available(){return available;}
bool Disabled(){return disabled;}
void Configure(bool value){if(disabled!=value){disabled=value;scanned=false;pollAt=0;Log("Optional 2D fog removal=%d",disabled);}}
void Frame(bool immersive){
    if(!available)return;
    if(!owner)owner=GetCurrentThreadId();if(GetCurrentThreadId()!=owner)return;
    if(!disabled||!immersive){if(visibility)Restore();return;}
    const auto now=GetTickCount64();if(now<pollAt)return;pollAt=now+500;
    const auto prior=il::failed;il::failed=false;
    const int count=il::Value<int>(il::Invoke(sceneCount));uint64_t key=uint32_t(count);
    if(count<0||count>64)il::failed=true;
    for(int i=0;i<count&&!il::failed;++i){void* args[]{&i};const int handle=il::Value<int>(il::Invoke(sceneAt,nullptr,args));key=key*1099511628211ull^uint32_t(handle);}
    if(!il::failed&&(!scanned||sceneKey!=key)){sceneKey=key;Scan();rescan=true;rescanAt=now+2000;}
    else if(!il::failed&&rescan&&now>=rescanAt){Scan();rescan=false;}
    if(il::failed){Restore();pollAt=now+2000;Log("Optional 2D fog query failed; renderer state restored");}
    il::failed=prior;
}
}
