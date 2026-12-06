#include "GraphicsVolumes.h"
#include "VRSettingsModel.h"
#include "NativeQualityBindings.h"
#include "Il2Cpp.h"
#include <MinHook.h>
#include <array>
namespace graphics72 {namespace {
using Update=void(*)(void*,void*,void*,int,void*);Update original{};
int(*choice)(int);DWORD owner{};
void *getComponent{},*reflectionType{},*qualityField{},*transparentField{},*qualityValue{},*transparentValue{};
struct Saved {void* stack{};uint32_t stackRoot{},qualityRoot{},transparentRoot{};int quality{};bool transparent{},qualityApplied{},transparentApplied{};};
std::array<Saved,128> saved;
void* Field(void* cls,const char* name){for(auto c=cls;c;c=il::class_get_parent(c))if(auto f=il::class_get_field_from_name(c,name))return f;return nullptr;}
void Restore(Saved& s){
    if(s.qualityApplied){if(auto p=il::gchandle_get_target(s.qualityRoot))il::field_set_value(p,qualityValue,&s.quality);s.qualityApplied=false;}
    if(s.transparentApplied){if(auto p=il::gchandle_get_target(s.transparentRoot))il::field_set_value(p,transparentValue,&s.transparent);s.transparentApplied=false;}
}
void CaptureRoot(uint32_t& root,void* parameter){if(root&&il::gchandle_get_target(root)==parameter)return;if(root)il::gchandle_free(root);root=parameter?il::gchandle_new(parameter,false):0;}
void VolumeUpdate(void* self,void* stack,void* trigger,int layers,void* method){
    if(GetCurrentThreadId()!=owner||!stack){original(self,stack,trigger,layers,method);return;}
    auto oldFailure=il::failed;Saved* record{};
    for(auto& entry:saved)if(entry.stack==stack){record=&entry;Restore(entry);break;}
    original(self,stack,trigger,layers,method);
    int q=choice(settingsmodel::SSR),t=choice(settingsmodel::SSR+1);
    if(q<0&&t<0){il::failed=oldFailure;return;}
    if(!record){for(auto& entry:saved)if(!entry.stack){record=&entry;entry.stack=stack;entry.stackRoot=il::gchandle_new(stack,false);break;}}
    if(record){
        void* args[]{reflectionType};auto component=il::Invoke(getComponent,stack,args);
        if(component){void *quality{},*transparent{};il::field_get_value(component,qualityField,&quality);il::field_get_value(component,transparentField,&transparent);
            if(q>=0&&quality){CaptureRoot(record->qualityRoot,quality);il::field_get_value(quality,qualityValue,&record->quality);il::field_set_value(quality,qualityValue,&q);record->qualityApplied=true;}
            if(t>=0&&transparent){CaptureRoot(record->transparentRoot,transparent);il::field_get_value(transparent,transparentValue,&record->transparent);bool value=t!=0;il::field_set_value(transparent,transparentValue,&value);record->transparentApplied=true;}
        }
    }
    il::failed=oldFailure;
}
}
bool InstallVolumeOverrides(int(*read)(int)){
    choice=read;auto reflection=il::Class("UnityEngine.Rendering.HighDefinition","ScreenSpaceReflection");
    auto quality=il::Class("UnityEngine.Rendering.HighDefinition","ScalableSettingLevelParameter"),boolean=il::Class("UnityEngine.Rendering","BoolParameter");
    qualityField=Field(reflection,"quality");transparentField=Field(reflection,"enabledTransparent");qualityValue=Field(quality,"m_Value");transparentValue=Field(boolean,"m_Value");
    getComponent=il::Exact("UnityEngine.Rendering","VolumeStack","GetComponent",{"System.Type"});
    if(!reflection||!qualityField||!transparentField||!qualityValue||!transparentValue||!getComponent||
       il::Type(il::field_get_type(qualityValue))!="System.Int32"||il::Type(il::field_get_type(transparentValue))!="System.Boolean")return false;
    reflectionType=il::type_get_object(il::class_get_type(reflection));
    auto method=il::Exact("UnityEngine.Rendering","VolumeManager","Update",{"UnityEngine.Rendering.VolumeStack","UnityEngine.Transform","UnityEngine.LayerMask"});
    auto target=il::Pointer(method);auto base=reinterpret_cast<uintptr_t>(GetModuleHandleW(L"GameAssembly.dll"));
    auto mask=il::Class("UnityEngine","LayerMask");uint32_t alignment{};
    if(!target||!mask||il::class_value_size(mask,&alignment)!=sizeof(int)||
        il::Type(il::method_get_return_type(method))!="System.Void"||(il::method_get_flags(method,nullptr)&0x10)||
        reinterpret_cast<uintptr_t>(target)!=base+nativequality72::VolumeUpdateRva||
        memcmp(target,nativequality72::VolumeUpdatePrefix,sizeof(nativequality72::VolumeUpdatePrefix)))return false;
    return MH_CreateHook(target,&VolumeUpdate,reinterpret_cast<void**>(&original))==MH_OK&&MH_EnableHook(target)==MH_OK;
}
void VolumeOwner(DWORD thread){owner=thread;}
void RestoreVolumeOverrides(){
    for(auto& entry:saved){Restore(entry);if(entry.qualityRoot)il::gchandle_free(entry.qualityRoot);if(entry.transparentRoot)il::gchandle_free(entry.transparentRoot);if(entry.stackRoot)il::gchandle_free(entry.stackRoot);entry={};}
}
}
