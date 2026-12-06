#include "DlssBridge.h"
#include "DlssRuntime.h"
#include "Il2Cpp.h"
#include "UnityTexture.h"
#include "NativeTextureCache.h"
#include "DlssCompletionGate.h"
#include <MinHook.h>
#include <atomic>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>

namespace dlss {namespace {
enum Status {Cold,Starting,Ready,Failed};
std::atomic<int> status{Cold};bool requested{},installed{},preBlit{};int quality=2;
std::atomic<int> activeQuality{2};bool externalStateGuard{};
std::atomic<uint64_t> epoch{1},queued[2]{},completed[2]{};uint64_t passCalls[2]{};
std::atomic<float> renderPercent{100};std::atomic<unsigned> inputWidths[2]{},inputHeights[2]{};
bool cacheRequested=true,cacheReady{};size_t cachedPointerOffset{};std::mutex textureMutex;NativeTextureCache<32> textureCache;uint64_t textureEpoch{};
void* renderTextureClass{};uint64_t nativePointerFetches{};
bool (*originalTextureCreate)(void*);void (*originalTextureRelease)(void*);
thread_local bool frameActive{},frameValid=true;thread_local unsigned frameEyes{};thread_local uint32_t currentPair{};void* cameras[2]{};DlssCompletionGate<> completion;
void* passObject{};uint32_t passRoot{};Runtime runtime;
Microsoft::WRL::ComPtr<ID3D11Device> initializeDevice;unsigned outputWidth{},outputHeight{};
void (*glEvent)(void*,int);void (*cmdEvent)(void*,void*,int,void*);
void (*originalCallback)(void*,void*,void*,void*);
void *pipelineAsset{},*pipelinePass{},*pipelinePassEnabled{},*pipelineBiasMaterial{},*detected{},*assetSettings{},*dynamicSettings{};int beforePost{};
void *dataParameters{},*dataHandles{},*parameterCamera{},*parameterExposure{},*parameterReset{},*hdCamera{},*hdJitter{};
void *contextCommands{},*getResources{},*getWidth{},*getHeight{},*getDelta{},*blit{},*identifierClass{},*identifierCtor{};
struct CameraResources {void* source;void* output;void* depth;void* motion;void* bias;bool copyToViews;char pad[7];void* other[10];};
static_assert(sizeof(CameraResources)==128);
struct EyeField {const char* name;const char* type;void* field{};};
EyeField fields[]={{"allowDynamicResolution","System.Boolean"},{"allowDeepLearningSuperSampling","System.Boolean"},{"deepLearningSuperSamplingUseCustomQualitySettings","System.Boolean"},{"deepLearningSuperSamplingQuality","System.UInt32"},{"deepLearningSuperSamplingUseCustomAttributes","System.Boolean"},{"deepLearningSuperSamplingUseOptimalSettings","System.Boolean"}};
struct Packet {
    std::atomic<bool> busy{false};int eye{};uint32_t pair{};uint64_t generation{};Input input;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> resources[5];
};
Packet packets[8];uint64_t lastEpoch[2]{};
struct Identifier {void* output{};void* boxed{};uint32_t root{};};Identifier identifiers[2];
void* Nested(void* parent,const char* name){void* it{};while(parent)if(auto c=il::class_get_nested_types(parent,&it)){if(!strcmp(il::class_get_name(c),name))return c;}else break;return nullptr;}
void* Field(void* c,const char* name,const char* type,size_t offset=SIZE_MAX){auto f=c?il::class_get_field_from_name(c,name):nullptr;if(!f||il::Type(il::field_get_type(f))!=type||(offset!=SIZE_MAX&&il::field_get_offset(f)!=offset))return nullptr;return f;}
bool Size(void* c,int size){uint32_t alignment{};return c&&il::class_value_size(c,&alignment)==size;}
void ReleaseCachedRoot(uint32_t root){il::gchandle_free(root);}
void InvalidateTexture(void* texture){std::lock_guard lock(textureMutex);textureCache.Invalidate(texture);}
bool TextureCreate(void* texture){InvalidateTexture(texture);return originalTextureCreate(texture);}
void TextureRelease(void* texture){InvalidateTexture(texture);originalTextureRelease(texture);}
Microsoft::WRL::ComPtr<ID3D11Texture2D> ResolveTexture(void* texture){
    if(!texture)return {};
    // Only RenderTextures have the verified lifecycle hooks. Other texture
    // types can replace their native resource through Apply/streaming APIs.
    if(!cacheRequested||!cacheReady||((il::Object*)texture)->klass!=renderTextureClass){++nativePointerFetches;return NativeTexture(texture);}
    uintptr_t identity{};std::memcpy(&identity,(char*)texture+cachedPointerOffset,sizeof(identity));
    if(!identity){InvalidateTexture(texture);return {};}
    {std::lock_guard lock(textureMutex);auto found=textureCache.Find(texture,identity);if(found)return found;}
    // This potentially synchronizing Unity call must stay outside the lock:
    // creating the native texture can reenter the lifecycle hooks above.
    ++nativePointerFetches;Microsoft::WRL::ComPtr<ID3D11Texture2D> native=NativeTexture(texture);if(!native)return {};
    uintptr_t after{};std::memcpy(&after,(char*)texture+cachedPointerOffset,sizeof(after));if(after!=identity)return native;
    auto root=il::gchandle_new(texture,false);if(!root)return native;
    {std::lock_guard lock(textureMutex);textureCache.Store(texture,identity,native,root,&ReleaseCachedRoot);}return native;
}
void Fail(const char* reason){if(frameActive)frameValid=false;status=Failed;Log("DLSS disabled, full-resolution native path resumes: %s",reason);}
void __stdcall InitializeEvent(int mode){float percent{};if(runtime.Initialize(initializeDevice.Get(),modulePath.parent_path(),mode,outputWidth,outputHeight,percent)){renderPercent=percent;activeQuality=mode;status=Ready;}else Fail("NGX backend unavailable for requested mode");}
void __stdcall EvaluateEvent(int,void* data){
    auto packet=(Packet*)data;if(!packet||!packet->busy.load())return;
    auto eye=packet->eye;auto input=packet->input;input.reset=input.reset||lastEpoch[eye]!=packet->generation;
    bool success=runtime.Evaluate(eye,input);completion.Complete(packet->pair,eye,success);
    if(success){lastEpoch[eye]=packet->generation;++completed[eye];inputWidths[eye]=input.width;inputHeights[eye]=input.height;}
    else Fail("NGX eye evaluation failed; GPU pair marker rejects incomplete output");
    for(auto& resource:packet->resources)resource.Reset();packet->busy.store(false,std::memory_order_release);
}
bool Fallback(void* command,void* source,void* output,int eye){
    auto& id=identifiers[eye];if(id.output!=output){
        auto boxed=il::object_new(identifierClass);if(!boxed)return false;auto root=il::gchandle_new(boxed,false);bool good{};void* args[]={output};il::Invoke(identifierCtor,il::object_unbox(boxed),args,&good);
        if(!good){il::gchandle_free(root);return false;}if(id.root)il::gchandle_free(id.root);id={output,boxed,root};
    }
    bool good{};void* args[]={source,il::object_unbox(id.boxed)};il::Invoke(blit,command,args,&good);return good;
}
void Callback(void* self,void* data,void* context,void* info){
    if(!frameActive||!data||!context){originalCallback(self,data,context,info);return;}
    auto parameters=(char*)data+il::field_get_offset(dataParameters);void* hd{};std::memcpy(&hd,parameters+il::field_get_offset(parameterCamera)-sizeof(il::Object),sizeof(hd));
    void* camera{};if(hd)il::field_get_value(hd,hdCamera,&camera);int eye=camera==cameras[0]?0:camera==cameras[1]?1:-1;
    if(eye<0){originalCallback(self,data,context,info);return;}
    ++passCalls[eye];frameEyes|=1u<<eye;bool prior=il::failed,got{};void* args[]={(char*)data+il::field_get_offset(dataHandles)};auto boxed=il::Invoke(getResources,nullptr,args,&got);
    if(!got||!boxed){il::failed=prior;Fail("HDRP pass resources unavailable");originalCallback(self,data,context,info);return;}
    auto resourcesRoot=il::gchandle_new(boxed,false);auto resources=il::Value<CameraResources>(boxed);void* command{};il::field_get_value(context,contextCommands,&command);
    // No steady-state full-resolution pre-blit. NGX writes the actual output;
    // the pair marker requires two successful GPU evaluations before submission.
    if(resources.copyToViews||!command||!resources.source||!resources.output||(preBlit&&!Fallback(command,resources.source,resources.output,eye))){
        il::gchandle_free(resourcesRoot);il::failed=prior;Fail("HDRP fallback setup unavailable");originalCallback(self,data,context,info);return;
    }
    Packet* packet{};for(auto& candidate:packets){bool free=false;if(candidate.busy.compare_exchange_strong(free,true)){packet=&candidate;break;}}
    if(!packet){il::gchandle_free(resourcesRoot);il::failed=prior;Fail("bounded GPU queue exhausted");return;}
    void* textures[]={resources.source,resources.depth,resources.motion,resources.output,resources.bias};
    for(int i=0;i<5;++i)packet->resources[i]=ResolveTexture(textures[i]);
    il::gchandle_free(resourcesRoot);Input input{};input.color=packet->resources[0].Get();input.depth=packet->resources[1].Get();input.motion=packet->resources[2].Get();input.output=packet->resources[3].Get();input.bias=packet->resources[4].Get();
    bool reset{};std::memcpy(&reset,parameters+il::field_get_offset(parameterReset)-sizeof(il::Object),1);std::memcpy(&input.preExposure,parameters+il::field_get_offset(parameterExposure)-sizeof(il::Object),4);
    float jitter[4]{};il::field_get_value(hd,hdJitter,jitter);input.jitterX=-jitter[0];input.jitterY=-jitter[1];input.reset=reset;
    input.width=il::Value<int>(il::Invoke(getWidth,hd));input.height=il::Value<int>(il::Invoke(getHeight,hd));input.frameMs=1000*il::Value<float>(il::Invoke(getDelta));
    if(input.output){D3D11_TEXTURE2D_DESC d{};input.output->GetDesc(&d);input.outWidth=d.Width;input.outHeight=d.Height;}
    bool inputsValid=!il::failed&&input.color&&input.depth&&input.motion&&input.output&&input.width&&input.height;
    if(inputsValid)for(int i=0;i<4;++i){D3D11_TEXTURE2D_DESC d{};packet->resources[i]->GetDesc(&d);Microsoft::WRL::ComPtr<ID3D11Device> owner;packet->resources[i]->GetDevice(&owner);inputsValid=inputsValid&&d.Width>=input.width&&d.Height>=input.height&&d.SampleDesc.Count==1&&owner.Get()==initializeDevice.Get()&&(i!=3||(d.BindFlags&D3D11_BIND_UNORDERED_ACCESS));}
    if(!inputsValid){for(auto& r:packet->resources)r.Reset();packet->busy=false;il::failed=prior;Fail("real full-sized HDRP color/depth/motion/output unavailable");return;}
    packet->eye=eye;packet->pair=currentPair;packet->generation=epoch.load();input.externalStateGuard=externalStateGuard;packet->input=input;++queued[eye];
    cmdEvent(command,(void*)&EvaluateEvent,eye,packet);il::failed=prior;
}
}
bool Install(){
    auto ini=modulePath.parent_path()/L"AmerzoneVR.ini";requested=GetPrivateProfileIntW(L"DLSS",L"Enabled",0,ini.c_str())!=0;quality=std::clamp((int)GetPrivateProfileIntW(L"DLSS",L"Quality",2,ini.c_str()),0,3);
    cacheRequested=GetPrivateProfileIntW(L"DLSS",L"CacheNativeTextures",1,ini.c_str())!=0;
    preBlit=GetPrivateProfileIntW(L"DLSS",L"PreBlit",0,ini.c_str())!=0;
    externalStateGuard=GetPrivateProfileIntW(L"DLSS",L"ExternalStateGuard",0,ini.c_str())!=0;Log("DLSS external D3D11 state guard=%d (Insert compares; NGX preserves state)",externalStateGuard);
    auto pipeline=il::Class("UnityEngine.Rendering.HighDefinition","HDRenderPipeline"),pass=il::Class("UnityEngine.Rendering.HighDefinition","DLSSPass"),hd=il::Class("UnityEngine.Rendering.HighDefinition","HDCamera"),additional=il::Class("UnityEngine.Rendering.HighDefinition","HDAdditionalCameraData");
    auto parameters=Nested(pass,"Parameters"),handles=Nested(pass,"CameraResourcesHandles"),data=Nested(pipeline,"DLSSData"),closure=Nested(pipeline,"<>c");
    auto resources=Nested(pass,"CameraResources"),view=Nested(pass,"ViewResources"),drs=il::Class("UnityEngine.Rendering","GlobalDynamicResolutionSettings");
    auto graphContext=il::Class("UnityEngine.Experimental.Rendering.RenderGraphModule","RenderGraphContext"),asset=il::Class("UnityEngine.Rendering.HighDefinition","HDRenderPipelineAsset"),settings=il::Class("UnityEngine.Rendering.HighDefinition","RenderPipelineSettings");
    auto capabilities=il::Class("UnityEngine.Rendering.HighDefinition","HDDynamicResolutionPlatformCapabilities");
    pipelineAsset=Field(pipeline,"m_Asset","UnityEngine.Rendering.HighDefinition.HDRenderPipelineAsset");pipelinePass=Field(pipeline,"m_DLSSPass","UnityEngine.Rendering.HighDefinition.DLSSPass");pipelinePassEnabled=Field(pipeline,"m_DLSSPassEnabled","System.Boolean");
    pipelineBiasMaterial=Field(pipeline,"m_DLSSBiasColorMaskMaterial","UnityEngine.Material");
    detected=Field(capabilities,"m_DLSSDetected","System.Boolean");assetSettings=Field(asset,"m_RenderPipelineSettings","UnityEngine.Rendering.HighDefinition.RenderPipelineSettings");dynamicSettings=Field(settings,"dynamicResolutionSettings","UnityEngine.Rendering.GlobalDynamicResolutionSettings");
    dataParameters=Field(data,"parameters","UnityEngine.Rendering.HighDefinition.DLSSPass.Parameters",16);dataHandles=Field(data,"resourceHandles","UnityEngine.Rendering.HighDefinition.DLSSPass.CameraResourcesHandles",96);
    parameterCamera=Field(parameters,"hdCamera","UnityEngine.Rendering.HighDefinition.HDCamera",24);parameterExposure=Field(parameters,"preExposure","System.Single",20);parameterReset=Field(parameters,"resetHistory","System.Boolean",16);
    hdCamera=Field(hd,"camera","UnityEngine.Camera");hdJitter=Field(hd,"taaJitter","UnityEngine.Vector4");contextCommands=Field(graphContext,"cmd","UnityEngine.Rendering.CommandBuffer",24);
    bool valid=pipelineAsset&&pipelinePass&&pipelinePassEnabled&&pipelineBiasMaterial&&detected&&assetSettings&&dynamicSettings&&dataParameters&&dataHandles&&parameterCamera&&parameterExposure&&parameterReset&&hdCamera&&hdJitter&&contextCommands&&Size(drs,60)&&Size(parameters,80)&&Size(handles,124)&&Size(resources,128)&&Size(view,40);
    auto schedule=Nested(il::Class("UnityEngine.Rendering","DynamicResolutionHandler"),"UpsamplerScheduleType");auto beforePostField=schedule?il::class_get_field_from_name(schedule,"BeforePost"):nullptr;valid=valid&&Size(schedule,4)&&beforePostField;if(beforePostField)il::field_static_get_value(beforePostField,&beforePost);
    const char* names[]={"enabled","enableDLSS","forceResolution","forcedPercentage","dynResType","DLSSInjectionPoint"};const char* types[]={"System.Boolean","System.Boolean","System.Boolean","System.Single","UnityEngine.Rendering.DynamicResolutionType","UnityEngine.Rendering.DynamicResolutionHandler.UpsamplerScheduleType"};size_t offsets[]={0,2,38,40,36,8};
    for(int i=0;i<6;++i)valid=valid&&Field(drs,names[i],types[i],sizeof(il::Object)+offsets[i]);
    for(auto& field:fields){field.field=Field(additional,field.name,field.type);valid=valid&&field.field;}
    getResources=il::Exact(pass,"GetCameraResources",{"UnityEngine.Rendering.HighDefinition.DLSSPass.CameraResourcesHandles&"});getWidth=il::Exact(hd,"get_actualWidth");getHeight=il::Exact(hd,"get_actualHeight");getDelta=il::Exact("UnityEngine","Time","get_unscaledDeltaTime");
    identifierClass=il::Class("UnityEngine.Rendering","RenderTargetIdentifier");identifierCtor=il::Exact(identifierClass,".ctor",{"UnityEngine.Texture"});blit=il::Exact("UnityEngine.Rendering","CommandBuffer","Blit",{"UnityEngine.Texture","UnityEngine.Rendering.RenderTargetIdentifier"});
    glEvent=(decltype(glEvent))il::resolve_icall("UnityEngine.GL::GLIssuePluginEvent");cmdEvent=(decltype(cmdEvent))il::resolve_icall("UnityEngine.Rendering.CommandBuffer::IssuePluginEventAndDataInternal");
    // Independently verified in this UnityPlayer's matching public PDB: this
    // wrapper accepts the managed CommandBuffer, callback, ID and data in order.
    valid=valid&&(uintptr_t)cmdEvent==(uintptr_t)GetModuleHandleW(L"UnityPlayer.dll")+0x138770;
    auto callback=il::Exact(closure,"<DoDLSSPass>b__909_0",{"UnityEngine.Rendering.HighDefinition.HDRenderPipeline.DLSSData","UnityEngine.Experimental.Rendering.RenderGraphModule.RenderGraphContext"});auto address=il::Pointer(callback);
    valid=valid&&getResources&&getWidth&&getHeight&&getDelta&&identifierCtor&&blit&&glEvent&&cmdEvent&&address&&NativeTextureAPI();
    if(!valid){Log("DLSS bridge unavailable: exact HDRP pass/layout/binding check failed requested=%d",requested);return false;}
    auto cachedField=Field(il::Class("UnityEngine","Object"),"m_CachedPtr","System.IntPtr",sizeof(il::Object));
    renderTextureClass=il::Class("UnityEngine","RenderTexture");
    auto create=il::resolve_icall("UnityEngine.RenderTexture::Create"),release=il::resolve_icall("UnityEngine.RenderTexture::Release");auto unity=(uintptr_t)GetModuleHandleW(L"UnityPlayer.dll");
    // Exact matching UnityPlayer PDB/disassembly verifies managed-object input,
    // Boolean Create return, void Release return and these wrapper RVAs.
    if(cachedField&&renderTextureClass&&(uintptr_t)create==unity+0xe8930&&(uintptr_t)release==unity+0xe8a60){cachedPointerOffset=il::field_get_offset(cachedField);auto a=MH_CreateHook(create,&TextureCreate,(void**)&originalTextureCreate),b=MH_CreateHook(release,&TextureRelease,(void**)&originalTextureRelease);auto c=a==MH_OK&&b==MH_OK?MH_EnableHook(create):MH_ERROR_NOT_CREATED;auto d=a==MH_OK&&b==MH_OK?MH_EnableHook(release):MH_ERROR_NOT_CREATED;cacheReady=a==MH_OK&&b==MH_OK&&c==MH_OK&&d==MH_OK;Log("DLSS native texture cache requested=%d ready=%d lifecycle hooks=%d/%d %d/%d (Ctrl+F7 compares)",cacheRequested,cacheReady,a,c,b,d);}else Log("DLSS texture cache unavailable; original verified texture lookup retained");
    passObject=il::object_new(pass);if(!passObject)return false;passRoot=il::gchandle_new(passObject,false);
    auto a=MH_CreateHook(address,&Callback,(void**)&originalCallback);auto b=a==MH_OK?MH_EnableHook(address):MH_ERROR_NOT_CREATED;installed=a==MH_OK&&b==MH_OK;
    Log("DLSS HDRP callback hook=%d/%d requested=%d quality=%d preBlit=%d callback=%p commandEvent=%p (F6 cycles modes)",a,b,requested,quality,preBlit,address,cmdEvent);return installed;
}
void QueueInitialize(ID3D11Texture2D* target,uint32_t width,uint32_t height){
    if(!installed||!requested||!target)return;int cold=Cold;if(!status.compare_exchange_strong(cold,Starting))return;
    target->GetDevice(&initializeDevice);outputWidth=width;outputHeight=height;glEvent((void*)&InitializeEvent,quality);
}
bool Active(){return frameActive;}
void Invalidate(){++epoch;}
void CycleMode(){
    if(!requested){requested=true;quality=2;}else if(quality==2)quality=1;else if(quality==1)quality=0;else if(quality==0)quality=3;else requested=false;
    Invalidate();const char* name=!requested?"OFF":quality==2?"Quality":quality==1?"Balanced":quality==0?"Performance":"Ultra Performance";
    Log("F6 DLSS=%s quality=%d backendStatus=%d (accepted shadow correction retained)",name,quality,status.load());
    if(installed&&requested&&initializeDevice&&status!=Cold){status=Starting;glEvent((void*)&InitializeEvent,quality);}
}
void ToggleStateGuard(){externalStateGuard=!externalStateGuard;Log("Insert DLSS external D3D11 state guard=%d (NGX still preserves native state)",externalStateGuard);}
int MenuMode(){return !requested?0:quality==2?1:quality==1?2:quality==0?3:4;}
void SetMenuMode(int mode){
    mode=std::clamp(mode,0,4);if(MenuMode()==mode)return;
    requested=mode!=0;if(requested)quality=mode==1?2:mode==2?1:mode==3?0:3;
    Invalidate();Log("VR menu DLSS mode=%d quality=%d",mode,quality);
    if(installed&&requested&&initializeDevice&&status!=Cold){status=Starting;glEvent((void*)&InitializeEvent,quality);}
}
void ToggleNativeCache(){cacheRequested=!cacheRequested;{std::lock_guard lock(textureMutex);textureCache.Clear();}Log("Ctrl+F7 DLSS native texture cache requested=%d ready=%d",cacheRequested,cacheReady);}
void ConfigureEye(void*,void* hd){if(!frameActive||!hd)return;bool yes=true,no=false;uint32_t mode=quality;for(int i=0;i<6;++i)il::field_set_value(hd,fields[i].field,i==3?(void*)&mode:i==5?(void*)&no:(void*)&yes);}
Scope::Scope(void* p,void* left,void* right,uint32_t pair){
    if(!installed||!requested||status!=Ready||activeQuality.load()!=quality||!p)return;
    if(textureEpoch!=epoch.load()){std::lock_guard lock(textureMutex);textureCache.Clear();textureEpoch=epoch.load();}
    cameras[0]=left;cameras[1]=right;il::field_get_value(p,pipelineAsset,&asset);if(!asset)return;void* material{};il::field_get_value(p,pipelineBiasMaterial,&material);if(!material){Fail("native HDRP DLSS color-mask material is unavailable");return;}
    if(!completion.Arm(pair)){Fail("GPU pair completion ring is busy; native rendering retained");return;}currentPair=pair;
    settings=(char*)asset+il::field_get_offset(assetSettings)+il::field_get_offset(dynamicSettings)-sizeof(il::Object);
    std::memcpy(previousSettings.data(),settings,60);pipeline=p;il::field_get_value(p,pipelinePass,&previousPass);if(previousPass)previousRoot=il::gchandle_new(previousPass,false);
    il::field_get_value(p,pipelinePassEnabled,&previousPassEnabled);il::field_static_get_value(detected,&previousDetected);
    bool yes=true;il::field_set_value_object(p,pipelinePass,passObject);il::field_set_value(p,pipelinePassEnabled,&yes);il::field_static_set_value(detected,&yes);
    settings[0]=settings[2]=settings[38]=1;settings[36]=0;float percent=renderPercent.load();std::memcpy(settings+40,&percent,4);std::memcpy(settings+8,&beforePost,4);
    frameEyes=0;frameValid=true;applied=frameActive=true;
}
void Scope::End(){if(!applied)return;pairComplete=frameValid&&frameEyes==3;if(!pairComplete)Fail("HDRP did not execute both owned eye passes; incomplete pair skipped");frameActive=false;std::memcpy(settings,previousSettings.data(),60);il::field_set_value_object(pipeline,pipelinePass,previousPass);il::field_set_value(pipeline,pipelinePassEnabled,&previousPassEnabled);il::field_static_set_value(detected,&previousDetected);if(previousRoot)il::gchandle_free(previousRoot);applied=false;}
bool PairSucceeded(uint32_t pair){bool good=completion.Consume(pair);if(!good)Fail("DLSS GPU pair was incomplete or failed; XR submission skipped");return good;}
void Report(){Log("DLSS requested=%d installed=%d status=%d quality=%d nativeScale=%.4f%% passCalls=(%llu %llu) queued=(%llu %llu) evaluated=(%llu %llu) nativeInput=(%ux%u %ux%u) output=%ux%u",requested,installed,status.load(),quality,renderPercent.load(),passCalls[0],passCalls[1],queued[0].load(),queued[1].load(),completed[0].load(),completed[1].load(),inputWidths[0].load(),inputHeights[0].load(),inputWidths[1].load(),inputHeights[1].load(),outputWidth,outputHeight);NativeTextureCache<32>::Counters counts;{std::lock_guard lock(textureMutex);counts=textureCache.counters;}Log("DLSS native pointer cache requested=%d ready=%d hits=%llu misses=%llu invalidations=%llu evictions=%llu nativeFetches=%llu",cacheRequested,cacheReady,counts.hits,counts.misses,counts.invalidations,counts.evictions,nativePointerFetches);}
}
