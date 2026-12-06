#include "DecalPrepass.h"
#include "DecalPrepassPolicy.h"
#include "Il2Cpp.h"
#include <MinHook.h>
#include <array>
#include <atomic>
#include <cwchar>

namespace decalprepass { namespace {
constexpr const char* rgNamespace="UnityEngine.Experimental.Rendering.RenderGraphModule";
struct RendererList { uintptr_t context; uint32_t index,frame,type,pad; };
struct Resource { std::array<uint8_t,208> desc; RendererList list; };
static_assert(sizeof(RendererList)==24 && sizeof(Resource)==232);
void (*original)(void*,void*,int,void*);
void (*originalPrepare)(void*,void*,void*,bool,void*);
void* entry{};
void* prepareEntry{};
void *queryList{},*createList{},*validList{},*pipelineGetter{};
void *projectorField{},*depthNamesField{},*meshNamesField{},*vfxNamesField{};
int (*stringLength)(void*);const wchar_t* (*stringChars)(void*);
std::atomic<bool> installed{};bool readOnly{},enabled{},active{},earlyRendererLists{};
DWORD owner{};void* pipeline{};void* owned[2]{};
std::atomic<unsigned> inFlight{};
struct Counters { uint64_t prepared{},matched{},eligible{},applied{},projectors{},mesh{},vfx{},processing{},invalid{},layout{},apiFailures{},otherCamera{},earlyPrepared{}; } counts;
template<class T>T Read(const void* p,size_t offset){T result{};memcpy(&result,static_cast<const uint8_t*>(p)+offset,sizeof(result));return result;}
bool Field(void* cls,const char* name,const char* type,size_t expected){
    auto f=cls?il::class_get_field_from_name(cls,name):nullptr;
    return f && il::field_get_offset(f)==expected && il::Type(il::field_get_type(f))==type;
}
bool Equals(void* s,const wchar_t* expected){return s && stringLength(s)==wcslen(expected) && !wmemcmp(stringChars(s),expected,wcslen(expected));}
bool Owned(void* camera){
    if(!readOnly)return camera && (camera==owned[0]||camera==owned[1]);
    auto name=camera?il::Call(camera,"get_name"):nullptr;
    return Equals(name,L"AmerzoneVR_LeftEye")||Equals(name,L"AmerzoneVR_RightEye");
}
int Status(void* context,RendererList& list){
    if(!list.context)return -2;
    bool success{};void* args[]{&list};
    auto result=il::Invoke(queryList,context,args,&success);
    return success?il::Value<int>(result):-2;
}
Resource* ResourcesFromRegistry(void* registry,int& count){
    auto dynamic=registry?Read<void*>(registry,0x18):nullptr;
    if(!dynamic)return nullptr;
    auto cls=static_cast<il::Object*>(dynamic)->klass;
    // Closed generic offsets must be checked on the actual runtime class.
    static void* validatedClass{};
    if(cls!=validatedClass){
        if(!Field(cls,"m_Array","UnityEngine.Experimental.Rendering.RenderGraphModule.RendererListResource[]",0x10)||
            !Field(cls,"<size>k__BackingField","System.Int32",0x18))return nullptr;
        validatedClass=cls;
    }
    auto array=Read<il::Array*>(dynamic,0x10);count=Read<int>(dynamic,0x18);
    if(!array||count<1||count>1024||count>array->length)return nullptr;
    return reinterpret_cast<Resource*>(array->items);
}
void PrepareLists(void* registry,void* lists,void* context,bool manualDispatch,void* method){
    bool dispatch=false;
    if(installed&&!readOnly&&(enabled||earlyRendererLists)&&active&&GetCurrentThreadId()==owner){
        int count{};auto resources=ResourcesFromRegistry(registry,count);
        if(resources)for(int i=0;i<count;++i){
            auto camera=Read<void*>(resources[i].desc.data(),0xb8);
            if(camera&&(camera==owned[0]||camera==owned[1])){dispatch=true;break;}
        }
    }
    // Unity's status API requires explicit preparation. Dispatch the native
    // registry's own current lists early; keep graph pass-culling policy intact.
    // This starts background work and adds no wait or prior-frame state.
    if(dispatch&&!manualDispatch){++counts.prepared;if(earlyRendererLists)++counts.earlyPrepared;}
    originalPrepare(registry,lists,context,manualDispatch||dispatch,method);
}
void Consider(void* graph){
    int count{};auto resources=ResourcesFromRegistry(Read<void*>(graph,0x10),count);
    if(!resources){++counts.layout;return;}
    auto currentPipeline=pipeline;
    if(readOnly)currentPipeline=il::Invoke(pipelineGetter);
    if(!currentPipeline){++counts.layout;return;}
    void *depthNames{},*meshNames{},*vfxNames{};
    il::field_get_value(currentPipeline,depthNamesField,&depthNames);
    il::field_get_value(currentPipeline,meshNamesField,&meshNames);
    il::field_get_value(currentPipeline,vfxNamesField,&vfxNames);
    Resource *depth{},*mesh{},*vfx{};
    int depths{},meshes{},vfxs{};void* camera{};
    for(int i=0;i<count;++i){
        auto& r=resources[i];
        if(Read<void*>(r.desc.data(),0xc8)!=depthNames||Read<int>(r.desc.data(),8)!=2225||Read<int>(r.desc.data(),12)!=2500)continue;
        auto candidate=Read<void*>(r.desc.data(),0xb8);
        if(!Owned(candidate))continue;
        depth=&r;camera=candidate;++depths;
    }
    if(depths!=1||!depthNames||!meshNames||!vfxNames){++counts.layout;return;}
    ++counts.matched;
    for(int i=0;i<count;++i){
        auto& r=resources[i];
        if(Read<void*>(r.desc.data(),0xb8)!=camera)continue;
        auto names=Read<void*>(r.desc.data(),0xc8);
        if(names==meshNames){mesh=&r;++meshes;}
        if(names==vfxNames){vfx=&r;++vfxs;}
    }
    if(meshes!=1||vfxs!=1){++counts.layout;return;}
    auto graphContext=Read<void*>(graph,0x58);
    void* context=graphContext?Read<void*>(graphContext,0x10):nullptr;
    if(readOnly&&counts.matched<=4){
        auto d=depth->list,m=mesh->list,v=vfx->list;
        const bool dv=il::Value<bool>(il::Invoke(validList,&d)),mv=il::Value<bool>(il::Invoke(validList,&m)),vv=il::Value<bool>(il::Invoke(validList,&v));
        int projectors=-1;il::field_static_get_value(projectorField,&projectors);
        const int ms=context&&mv?Status(&context,m):-2,vs=context&&vv?Status(&context,v):-2;
        Log("Empty decal tuple context=%p depth=(%llx %u %u %u valid:%d) mesh=(%llx %u %u %u valid:%d status:%d) vfx=(%llx %u %u %u valid:%d status:%d) projectors=%d",
            context,d.context,d.index,d.frame,d.type,dv,m.context,m.index,m.frame,m.type,mv,ms,v.context,v.index,v.frame,v.type,vv,vs,projectors);
    }
    if(!context||!depth->list.context||mesh->list.context!=depth->list.context||vfx->list.context!=depth->list.context||
        mesh->list.frame!=depth->list.frame||vfx->list.frame!=depth->list.frame){++counts.invalid;return;}
    int projectors=-1;il::field_static_get_value(projectorField,&projectors);
    if(projectors!=0){++counts.projectors;return;}
    auto meshList=mesh->list,vfxList=vfx->list;
    const int meshState=Status(&context,meshList),vfxState=Status(&context,vfxList);
    counts.mesh+=meshState==1;counts.vfx+=vfxState==1;
    counts.processing+=meshState==-1||vfxState==-1;
    counts.invalid+=meshState<-1||vfxState<-1||meshState>1||vfxState>1;
    if(!CanUseAlphaOnly(projectors,meshState,vfxState,2225,2500,true,true))return;
    ++counts.eligible;
    if(readOnly)return;
    // The native pass, its buffers and its alpha-to-mask state all remain.
    // Only replace its current-frame renderer list with the native alpha-only
    // queue. Decal shader/material state and the DBuffer passes remain enabled.
    auto desc=depth->desc;
    const int alphaQueue=2450;memcpy(desc.data()+8,&alphaQueue,sizeof(alphaQueue));
    void* args[]{desc.data()};bool success{};
    auto boxed=il::Invoke(createList,&context,args,&success);
    if(!success||!boxed){++counts.apiFailures;return;}
    auto replacement=il::Value<RendererList>(boxed);
    const bool valid=il::Value<bool>(il::Invoke(validList,&replacement));
    if(!valid||replacement.context!=depth->list.context||replacement.frame!=depth->list.frame||replacement.type!=depth->list.type){++counts.invalid;return;}
    depth->list=replacement;
    ++counts.applied;
}
void Compiled(void* graph,void* info,int index,void* method){
    struct Flight{Flight(){++inFlight;}~Flight(){--inFlight;}}flight;
    if(installed&&(readOnly||(enabled&&active&&GetCurrentThreadId()==owner))&&graph&&info&&!Read<bool>(info,0x1c)){
        auto pass=Read<void*>(info,0);
        if(pass&&Equals(Read<void*>(pass,0x10),L"Partial Depth Prepass (Deferred - Decal + AlphaTest)")){
            const bool prior=il::failed;il::failed=false;
            Consider(graph);
            if(il::failed){++counts.apiFailures;if(!readOnly)enabled=false;}
            il::failed=prior;
        }
    }
    original(graph,info,index,method);
}
bool Resolve(){
    auto graph=il::Class(rgNamespace,"RenderGraph"),pass=il::Class(rgNamespace,"RenderGraphPass"),ctx=il::Class(rgNamespace,"RenderGraphContext");
    auto registry=il::Class(rgNamespace,"RenderGraphResourceRegistry"),resource=il::Class(rgNamespace,"RendererListResource");
    auto desc=il::Class("UnityEngine.Rendering.RendererUtils","RendererListDesc"),list=il::Class("UnityEngine.Rendering","RendererList");
    auto nativeContext=il::Class("UnityEngine.Rendering","ScriptableRenderContext");
    auto pipe=il::Class("UnityEngine.Rendering.HighDefinition","HDRenderPipeline"),decals=il::Class("UnityEngine.Rendering.HighDefinition","DecalSystem");
    void *compiledInfo{},*iterator{};
    while(graph){auto nested=il::class_get_nested_types(graph,&iterator);if(!nested)break;if(!strcmp(il::class_get_name(nested),"CompiledPassInfo")){compiledInfo=nested;break;}}
    uint32_t alignment{};
    if(!graph||!pass||!ctx||!registry||!resource||!desc||!list||!nativeContext||!pipe||!decals||!compiledInfo||il::class_value_size(compiledInfo,&alignment)!=72||
        il::class_value_size(resource,&alignment)!=sizeof(Resource)||il::class_value_size(desc,&alignment)!=208||
        il::class_value_size(list,&alignment)!=sizeof(RendererList)||il::class_value_size(nativeContext,&alignment)!=8)return false;
    bool fields=Field(compiledInfo,"pass","UnityEngine.Experimental.Rendering.RenderGraphModule.RenderGraphPass",0x10)&&Field(compiledInfo,"culled","System.Boolean",0x2c)&&Field(graph,"m_Resources","UnityEngine.Experimental.Rendering.RenderGraphModule.RenderGraphResourceRegistry",0x10)&&
        Field(graph,"m_RenderGraphContext","UnityEngine.Experimental.Rendering.RenderGraphModule.RenderGraphContext",0x58)&&
        Field(pass,"<name>k__BackingField","System.String",0x10)&&Field(ctx,"renderContext","UnityEngine.Rendering.ScriptableRenderContext",0x10)&&
        Field(registry,"m_RendererListResources","UnityEngine.Rendering.DynamicArray<UnityEngine.Experimental.Rendering.RenderGraphModule.RendererListResource>",0x18)&&
        Field(resource,"desc","UnityEngine.Rendering.RendererUtils.RendererListDesc",0x10)&&Field(resource,"rendererList","UnityEngine.Rendering.RendererList",0xe0)&&
        Field(desc,"renderQueueRange","UnityEngine.Rendering.RenderQueueRange",0x18)&&Field(desc,"<camera>k__BackingField","UnityEngine.Camera",0xc8)&&
        Field(desc,"<passNames>k__BackingField","UnityEngine.Rendering.ShaderTagId[]",0xd8)&&Field(list,"context","System.UIntPtr",0x10)&&Field(list,"frame","System.UInt32",0x1c)&&
        Field(pipe,"m_DepthOnlyPassNames","UnityEngine.Rendering.ShaderTagId[]",0x2818)&&Field(pipe,"m_MeshDecalsPassNames","UnityEngine.Rendering.ShaderTagId[]",0x2850)&&
        Field(pipe,"m_VfxDecalsPassNames","UnityEngine.Rendering.ShaderTagId[]",0x2858)&&Field(decals,"m_DecalsVisibleThisFrame","System.Int32",0x90);
    Log("Decal prepass metadata fields=%d resourceSize=%d descSize=%d listSize=%d",fields,il::class_value_size(resource,&alignment),il::class_value_size(desc,&alignment),il::class_value_size(list,&alignment));
    if(!fields)return false;
    depthNamesField=il::class_get_field_from_name(pipe,"m_DepthOnlyPassNames");meshNamesField=il::class_get_field_from_name(pipe,"m_MeshDecalsPassNames");vfxNamesField=il::class_get_field_from_name(pipe,"m_VfxDecalsPassNames");projectorField=il::class_get_field_from_name(decals,"m_DecalsVisibleThisFrame");
    auto compiled=il::Exact(graph,"ExecuteCompiledPass",{"UnityEngine.Experimental.Rendering.RenderGraphModule.RenderGraph.CompiledPassInfo&","System.Int32"});
    auto prepare=il::Exact(registry,"CreateRendererLists",{"System.Collections.Generic.List<UnityEngine.Experimental.Rendering.RenderGraphModule.RendererListHandle>","UnityEngine.Rendering.ScriptableRenderContext","System.Boolean"});
    queryList=il::Exact(nativeContext,"QueryRendererListStatus",{"UnityEngine.Rendering.RendererList"});
    createList=il::Exact(nativeContext,"CreateRendererList",{"UnityEngine.Rendering.RendererUtils.RendererListDesc"});validList=il::Exact(list,"get_isValid");pipelineGetter=il::Exact(pipe,"get_currentPipeline");
    const auto assembly=reinterpret_cast<uintptr_t>(GetModuleHandleW(L"GameAssembly.dll"));
    entry=il::Pointer(compiled);
    prepareEntry=il::Pointer(prepare);
    constexpr uint8_t head[]{0x44,0x89,0x44,0x24,0x18,0x48,0x89,0x54,0x24,0x10,0x48,0x89,0x4c,0x24,0x08,0x53};
    constexpr uint8_t prepareHead[]{0x44,0x88,0x4c,0x24,0x20,0x4c,0x89,0x44,0x24,0x18,0x48,0x89,0x4c,0x24,0x08,0x53};
    auto rva=[assembly](void* method,uintptr_t offset){return reinterpret_cast<uintptr_t>(il::Pointer(method))==assembly+offset;};
    auto module=GetModuleHandleW(L"GameAssembly.dll");stringLength=reinterpret_cast<decltype(stringLength)>(GetProcAddress(module,"il2cpp_string_length"));stringChars=reinterpret_cast<decltype(stringChars)>(GetProcAddress(module,"il2cpp_string_chars"));
    return rva(compiled,0x265f6c0)&&!memcmp(entry,head,sizeof(head))&&rva(prepare,0x266c450)&&!memcmp(prepareEntry,prepareHead,sizeof(prepareHead))&&rva(queryList,0x2bddc60)&&rva(createList,0x2bdd8c0)&&rva(validList,0x2bd8090)&&rva(pipelineGetter,0x2788a70)&&stringLength&&stringChars;
}
}
bool Install(bool readOnlyAudit){
    readOnly=readOnlyAudit;
    if(!Resolve()){Log("Decal prepass unavailable: exact-build ABI gate");return false;}
    const auto create=MH_CreateHook(entry,&Compiled,reinterpret_cast<void**>(&original));
    const auto createPrepare=!readOnly?MH_CreateHook(prepareEntry,&PrepareLists,reinterpret_cast<void**>(&originalPrepare)):MH_OK;
    const auto enable=create==MH_OK&&createPrepare==MH_OK?MH_EnableHook(entry):MH_ERROR_NOT_CREATED;
    const auto enablePrepare=!readOnly&&enable==MH_OK?MH_EnableHook(prepareEntry):readOnly?MH_OK:MH_ERROR_NOT_CREATED;
    installed=create==MH_OK&&enable==MH_OK&&createPrepare==MH_OK&&enablePrepare==MH_OK;
    if(!installed){if(enable==MH_OK)MH_DisableHook(entry);if(!readOnly&&enablePrepare==MH_OK)MH_DisableHook(prepareEntry);}
    enabled=installed&&GetPrivateProfileIntW(L"Performance",L"OptimizeEmptyDecalPrepass",0,(modulePath.parent_path()/L"AmerzoneVR.ini").c_str())!=0;
    earlyRendererLists=installed&&!readOnly&&GetPrivateProfileIntW(L"Performance",L"EarlyRendererListPreparation",0,(modulePath.parent_path()/L"AmerzoneVR.ini").c_str())!=0;
    Log("Early renderer-list preparation enabled=%d installed=%d (Alt+PageUp compares; native lists/passes retained)",earlyRendererLists,installed.load());
    Log("Empty decal prepass installed=%d enabled=%d readOnly=%d hook=%d/%d prepareHook=%d/%d; decals preserved, Ctrl+F4 compares",installed.load(),enabled,readOnly,create,enable,createPrepare,enablePrepare);
    return installed;
}
void Begin(void* p,void* left,void* right){pipeline=p;owned[0]=left;owned[1]=right;owner=GetCurrentThreadId();active=true;}
void End(){active=false;pipeline=nullptr;owned[0]=owned[1]=nullptr;}
bool Toggle(){if(installed){enabled=!enabled;Log("Ctrl+F4 optimize empty decal prepass=%d (decals remain native)",enabled);}return enabled;}
bool ToggleEarlyRendererLists(){if(installed&&!readOnly){earlyRendererLists=!earlyRendererLists;Log("Alt+PageUp early renderer-list preparation=%d (native lists/passes retained)",earlyRendererLists);}else Log("Early renderer-list preparation unavailable");return earlyRendererLists;}
void Report(){
    Log("Early renderer-list preparation enabled=%d dispatched=%llu",earlyRendererLists,counts.earlyPrepared);
    Log("Empty decal prepass enabled=%d readOnly=%d prepared=%llu matched=%llu eligible=%llu applied=%llu projectors=%llu mesh=%llu vfx=%llu processing=%llu invalid=%llu layout=%llu apiFailures=%llu",
        enabled,readOnly,counts.prepared,counts.matched,counts.eligible,counts.applied,counts.projectors,counts.mesh,counts.vfx,counts.processing,counts.invalid,counts.layout,counts.apiFailures);
    counts={};
}
bool StopAudit(){
    if(!readOnly||!installed)return false;
    installed=false;
    const auto disabled=MH_DisableHook(entry);
    const auto until=GetTickCount64()+2000;while(inFlight&&GetTickCount64()<until)Sleep(1);
    Report();Log("Empty decal audit retired disable=%d inFlight=%u",disabled,inFlight.load());
    return disabled==MH_OK&&!inFlight;
}
}
