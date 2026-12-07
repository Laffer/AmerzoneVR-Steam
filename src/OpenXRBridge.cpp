#include "OpenXRBridge.h"
#include "Log.h"
#include "VRMath.h"
#include "FlipBlit.h"
#include "UIBlit.h"
#include "DesktopMirror.h"
#include "BufferUploads.h"
#include "BatchContextLock.h"
#include "FrameTrace.h"
#include "GcPacing.h"
#include "VRSettings.h"
#include "VRMenuSurface.h"
#include "MenuStats.h"
#include <MinHook.h>
#include <d3d11_4.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#include <atomic>
#include <algorithm>
#include <fstream>
#include <vector>
using Microsoft::WRL::ComPtr;
namespace xr { namespace {
XrInstance instance{};XrSystemId system{};XrSession session{};XrSpace space{},viewSpace{};
XrSwapchain chains[2]{},uiChain{},menuChain{};
XrSwapchain settingsChain{};std::vector<XrSwapchainImageD3D11KHR> settingsImages;VRMenuSurface settingsSurface;
std::vector<XrSwapchainImageD3D11KHR> images[2],uiImages,menuImages;
XrSessionState state{XR_SESSION_STATE_UNKNOWN};
std::atomic<bool> ready{},running{},frameOpen{},planOpen{},capture{},menu{};
std::atomic<bool> graphicsReady{};
std::atomic<bool> inputFocused{};float renderZoom=1;
std::atomic<bool> mirrorFailed{};bool desktopMirror{};DesktopMirror mirrorBlit;
std::atomic<bool> batchTransfers{true};
std::atomic<uint32_t> width{},height{},completed{};
std::atomic<uint64_t> published{},uiPublished{},anchorGeneration{};
PairStamp stamp{};Frame pending{};
UIPlacement uiPlacement{};
ComPtr<ID3D11Texture2D> source[2],uiSource;
ComPtr<ID3D11Device> device;ComPtr<ID3D11DeviceContext> context;
HANDLE frameDone=CreateEventW(nullptr,TRUE,TRUE,nullptr);
HRESULT (STDMETHODCALLTYPE* originalPresent)(IDXGISwapChain*,UINT,UINT);
HRESULT (STDMETHODCALLTYPE* originalPresent1)(IDXGISwapChain1*,UINT,UINT,const DXGI_PRESENT_PARAMETERS*);
bool stopping{},terminal{},compositorFlip{},flipY=true,uiFlip=true,uiEnabled=true,flipReady{},anchorValid{};
uint64_t anchorSeen{},freshPairs{},lastReport{};
uint32_t uiWidth{},uiHeight{},menuWidth{},menuHeight{};
DXGI_FORMAT sceneFormat{},uiFormat{},menuFormat{};
XrPosef anchor{};FlipBlit flipBlit,uiBlit;UIBlit menuBlit;
bool Check(XrResult result,const char* name){if(XR_FAILED(result)){Log("OpenXR %s failed %d",name,result);return false;}return true;}
void Poll(){
    if(!instance)return;XrEventDataBuffer event{XR_TYPE_EVENT_DATA_BUFFER};
    while(xrPollEvent(instance,&event)==XR_SUCCESS){
        if(event.type==XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED){state=((XrEventDataSessionStateChanged*)&event)->state;inputFocused=state==XR_SESSION_STATE_FOCUSED;Log("OpenXR session state=%d",state);
            if(state==XR_SESSION_STATE_READY){XrSessionBeginInfo info{XR_TYPE_SESSION_BEGIN_INFO};info.primaryViewConfigurationType=XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;running=Check(xrBeginSession(session,&info),"xrBeginSession");}
            if(state==XR_SESSION_STATE_STOPPING){running=false;if(frameOpen.load())stopping=true;else xrEndSession(session);}
            if(state==XR_SESSION_STATE_EXITING||state==XR_SESSION_STATE_LOSS_PENDING){running=false;ready=false;terminal=true;}
        }event={XR_TYPE_EVENT_DATA_BUFFER};
    }
}
void ResetStartup(){
    if(viewSpace)xrDestroySpace(viewSpace);if(space)xrDestroySpace(space);if(session)xrDestroySession(session);if(instance)xrDestroyInstance(instance);
    viewSpace=space=XR_NULL_HANDLE;session=XR_NULL_HANDLE;instance=XR_NULL_HANDLE;system=XR_NULL_SYSTEM_ID;
}
bool Initialize(IDXGISwapChain* swap){
    if(FAILED(swap->GetDevice(IID_PPV_ARGS(&device)))){Log("D3D11 device missing; launcher must select -force-d3d11");return false;}
    graphicsReady.store(true,std::memory_order_release);
    device->GetImmediateContext(&context);menustats::Graphics(device.Get(),context.Get());ComPtr<ID3D11Multithread> multithread;if(SUCCEEDED(context.As(&multithread)))multithread->SetMultithreadProtected(TRUE);
    static bool batchLockAttempted=false;if(!batchLockAttempted){batchLockAttempted=true;batchlocks::Install(context.Get());}
    static bool uploadAttempted=false;if(!uploadAttempted){uploadAttempted=true;bufferuploads::Install(device.Get(),context.Get());}
    XrInstanceCreateInfo info{XR_TYPE_INSTANCE_CREATE_INFO};strcpy_s(info.applicationInfo.applicationName,"AmerzoneVR experimental");info.applicationInfo.applicationVersion=2;info.applicationInfo.apiVersion=XR_MAKE_VERSION(1,0,0);
    uint32_t count{};if(!Check(xrEnumerateInstanceExtensionProperties(nullptr,0,&count,nullptr),"enumerate extensions"))return false;
    std::vector<XrExtensionProperties> available(count,{XR_TYPE_EXTENSION_PROPERTIES});if(!Check(xrEnumerateInstanceExtensionProperties(nullptr,count,&count,available.data()),"enumerate extensions"))return false;
    std::vector<const char*> extensions{XR_KHR_D3D11_ENABLE_EXTENSION_NAME};compositorFlip=false;
    for(auto& e:available)if(!strcmp(e.extensionName,XR_FB_COMPOSITION_LAYER_IMAGE_LAYOUT_EXTENSION_NAME)){compositorFlip=true;extensions.push_back(XR_FB_COMPOSITION_LAYER_IMAGE_LAYOUT_EXTENSION_NAME);}
    info.enabledExtensionCount=(uint32_t)extensions.size();info.enabledExtensionNames=extensions.data();if(!Check(xrCreateInstance(&info,&instance),"xrCreateInstance"))return false;
    XrInstanceProperties props{XR_TYPE_INSTANCE_PROPERTIES};xrGetInstanceProperties(instance,&props);Log("OpenXR runtime=%s requestedAPI=1.0",props.runtimeName);
    XrSystemGetInfo systemInfo{XR_TYPE_SYSTEM_GET_INFO};systemInfo.formFactor=XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;if(!Check(xrGetSystem(instance,&systemInfo,&system),"xrGetSystem"))return false;
    PFN_xrGetD3D11GraphicsRequirementsKHR requirementsFunction{};xrGetInstanceProcAddr(instance,"xrGetD3D11GraphicsRequirementsKHR",(PFN_xrVoidFunction*)&requirementsFunction);
    XrGraphicsRequirementsD3D11KHR requirements{XR_TYPE_GRAPHICS_REQUIREMENTS_D3D11_KHR};if(!requirementsFunction||!Check(requirementsFunction(instance,system,&requirements),"D3D11 requirements"))return false;
    ComPtr<IDXGIDevice> dxgi;ComPtr<IDXGIAdapter> adapter;DXGI_ADAPTER_DESC desc{};if(FAILED(device.As(&dxgi))||FAILED(dxgi->GetAdapter(&adapter))||FAILED(adapter->GetDesc(&desc)))return false;
    if(memcmp(&desc.AdapterLuid,&requirements.adapterLuid,sizeof(LUID))||device->GetFeatureLevel()<requirements.minFeatureLevel){Log("Runtime/game D3D11 adapter or feature-level mismatch");return false;}
    XrGraphicsBindingD3D11KHR binding{XR_TYPE_GRAPHICS_BINDING_D3D11_KHR};binding.device=device.Get();XrSessionCreateInfo sessionInfo{XR_TYPE_SESSION_CREATE_INFO};sessionInfo.next=&binding;sessionInfo.systemId=system;
    if(!Check(xrCreateSession(instance,&sessionInfo,&session),"xrCreateSession"))return false;
    XrReferenceSpaceCreateInfo reference{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};reference.referenceSpaceType=XR_REFERENCE_SPACE_TYPE_LOCAL;reference.poseInReferenceSpace.orientation.w=1;
    if(!Check(xrCreateReferenceSpace(session,&reference,&space),"local reference space"))return false;reference.referenceSpaceType=XR_REFERENCE_SPACE_TYPE_VIEW;
    if(!Check(xrCreateReferenceSpace(session,&reference,&viewSpace),"view reference space"))return false;
    if(!Check(xrEnumerateViewConfigurationViews(instance,system,XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,0,&count,nullptr),"view count")||count!=2)return false;
    XrViewConfigurationView views[2]{{XR_TYPE_VIEW_CONFIGURATION_VIEW},{XR_TYPE_VIEW_CONFIGURATION_VIEW}};if(!Check(xrEnumerateViewConfigurationViews(instance,system,XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,2,&count,views),"view configuration"))return false;
    auto ini=modulePath.parent_path()/L"AmerzoneVR.ini";float scale=std::clamp(GetPrivateProfileIntW(L"Render",L"ResolutionPercent",100,ini.c_str()),25u,150u)*.01f;
    width=std::min(views[0].maxImageRectWidth,((uint32_t)(std::max(views[0].recommendedImageRectWidth,views[1].recommendedImageRectWidth)*scale)+1)&~1u);
    height=std::min(views[0].maxImageRectHeight,((uint32_t)(std::max(views[0].recommendedImageRectHeight,views[1].recommendedImageRectHeight)*scale)+1)&~1u);
    flipY=GetPrivateProfileIntW(L"Render",L"FlipY",1,ini.c_str())!=0;uiFlip=GetPrivateProfileIntW(L"UI",L"FlipY",1,ini.c_str())!=0;uiEnabled=GetPrivateProfileIntW(L"UI",L"Enabled",1,ini.c_str())!=0;
    batchTransfers=GetPrivateProfileIntW(L"Performance",L"BatchEyeTransfers",1,ini.c_str())!=0;Log("Batched eye transfers requested=%d",batchTransfers.load());
    Log("OpenXR eye target=%ux%u recommended=%ux%u scale=%.2f flip=%d compositorFlip=%d UI=%d",width.load(),height.load(),views[0].recommendedImageRectWidth,views[0].recommendedImageRectHeight,scale,flipY,compositorFlip,uiEnabled);
    ready.store(true,std::memory_order_release);return true;
}
DXGI_FORMAT SRGB(DXGI_FORMAT format){switch(format){case DXGI_FORMAT_R8G8B8A8_TYPELESS:case DXGI_FORMAT_R8G8B8A8_UNORM:case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:return DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;case DXGI_FORMAT_B8G8R8A8_TYPELESS:case DXGI_FORMAT_B8G8R8A8_UNORM:case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:return DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;default:return DXGI_FORMAT_UNKNOWN;}}
bool CreateChain(XrSwapchain& chain,std::vector<XrSwapchainImageD3D11KHR>& output,uint32_t w,uint32_t h,DXGI_FORMAT format){
    uint32_t count{};if(!Check(xrEnumerateSwapchainFormats(session,0,&count,nullptr),"format count"))return false;std::vector<int64_t> formats(count);if(!Check(xrEnumerateSwapchainFormats(session,count,&count,formats.data()),"swapchain formats")||std::find(formats.begin(),formats.end(),(int64_t)format)==formats.end()){Log("Runtime lacks source-compatible sRGB format=%d",format);return false;}
    XrSwapchainCreateInfo ci{XR_TYPE_SWAPCHAIN_CREATE_INFO};ci.usageFlags=XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT|XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT;ci.format=format;ci.sampleCount=1;ci.width=w;ci.height=h;ci.faceCount=1;ci.arraySize=1;ci.mipCount=1;
    if(!Check(xrCreateSwapchain(session,&ci,&chain),"xrCreateSwapchain"))return false;
    bool ok=Check(xrEnumerateSwapchainImages(chain,0,&count,nullptr),"image count");output.resize(count,{XR_TYPE_SWAPCHAIN_IMAGE_D3D11_KHR});
    if(ok)ok=Check(xrEnumerateSwapchainImages(chain,count,&count,(XrSwapchainImageBaseHeader*)output.data()),"swapchain images");
    if(!ok){xrDestroySwapchain(chain);chain=XR_NULL_HANDLE;output.clear();}return ok;
}
bool SceneChains(){
    if(chains[0]&&chains[1])return true;
    D3D11_TEXTURE2D_DESC d[2]{};for(int i=0;i<2;++i)source[i]->GetDesc(&d[i]);
    if(d[0].Width!=width||d[0].Height!=height||d[0].SampleDesc.Count!=1||memcmp(&d[0],&d[1],sizeof(d[0]))){Log("Eye sources do not match the XR target");return false;}
    sceneFormat=SRGB(d[0].Format);if(!sceneFormat)return false;
    for(int i=0;i<2;++i)if(!chains[i]&&!CreateChain(chains[i],images[i],width,height,sceneFormat))return false;
    if(flipY&&!compositorFlip&&!flipReady){flipReady=flipBlit.Initialize(device.Get(),context.Get(),source[0].Get(),source[1].Get(),sceneFormat);if(!flipReady)return false;}
    return true;
}
struct Lease {XrSwapchain chain{};uint32_t index{};bool waited{};
    bool Acquire(XrSwapchain c){chain=c;XrSwapchainImageAcquireInfo a{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};if(!Check(xrAcquireSwapchainImage(c,&a,&index),"acquire image")){chain=XR_NULL_HANDLE;return false;}XrSwapchainImageWaitInfo w{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};w.timeout=XR_INFINITE_DURATION;waited=Check(xrWaitSwapchainImage(c,&w),"wait image");return waited;}
    ~Lease(){if(chain&&waited){XrSwapchainImageReleaseInfo r{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};Check(xrReleaseSwapchainImage(chain,&r),"release image");}}
};
void SaveBMP(ID3D11Texture2D* texture,const wchar_t* label,uint64_t pair){
    if(!texture||!device)return;D3D11_TEXTURE2D_DESC d{};texture->GetDesc(&d);auto format=SRGB(d.Format);if(!format)return;
    auto stagingDesc=d;stagingDesc.Usage=D3D11_USAGE_STAGING;stagingDesc.BindFlags=stagingDesc.MiscFlags=0;stagingDesc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;if(FAILED(device->CreateTexture2D(&stagingDesc,nullptr,&staging)))return;context->CopyResource(staging.Get(),texture);D3D11_MAPPED_SUBRESOURCE map{};if(FAILED(context->Map(staging.Get(),0,D3D11_MAP_READ,0,&map)))return;
    auto folder=modulePath.parent_path()/L"captures";std::error_code ec;std::filesystem::create_directories(folder,ec);auto path=folder/(L"pair-"+std::to_wstring(pair)+L"-"+label+L".bmp");
    BITMAPFILEHEADER fh{};BITMAPINFOHEADER ih{};ih.biSize=sizeof(ih);ih.biWidth=d.Width;ih.biHeight=-(LONG)d.Height;ih.biPlanes=1;ih.biBitCount=32;ih.biSizeImage=d.Width*d.Height*4;fh.bfType=0x4d42;fh.bfOffBits=sizeof(fh)+sizeof(ih);fh.bfSize=fh.bfOffBits+ih.biSizeImage;
    std::ofstream output(path,std::ios::binary);output.write((char*)&fh,sizeof(fh));output.write((char*)&ih,sizeof(ih));std::vector<unsigned char> row(d.Width*4);bool rgba=format==DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    for(uint32_t y=0;y<d.Height;++y){auto input=(unsigned char*)map.pData+y*map.RowPitch;for(uint32_t x=0;x<d.Width;++x){row[x*4]=input[x*4+(rgba?2:0)];row[x*4+1]=input[x*4+1];row[x*4+2]=input[x*4+(rgba?0:2)];row[x*4+3]=input[x*4+3];}output.write((char*)row.data(),row.size());}
    context->Unmap(staging.Get(),0);Log("Captured %ls",path.c_str());
}
void SavePair(){
    SaveBMP(source[0].Get(),L"left",stamp.pair);SaveBMP(source[1].Get(),L"right",stamp.pair);if(uiSource&&uiPublished==stamp.pair)SaveBMP(uiSource.Get(),L"ui",stamp.pair);
    std::ofstream json(modulePath.parent_path()/L"captures"/(L"pair-"+std::to_wstring(stamp.pair)+L".json"));
    json<<"{\n  \"pair\": "<<stamp.pair<<",\n  \"unityFrame\": "<<stamp.unityFrame<<",\n  \"eyeMask\": "<<stamp.eyes<<",\n  \"renderMarker\": "<<completed.load()<<",\n  \"xrDisplayTime\": "<<pending.time<<",\n  \"xrShouldRender\": "<<(pending.render?"true":"false")<<",\n  \"renderZoom\": "<<renderZoom<<",\n  \"rawRenderTextures\": true\n}\n";
}
bool CopyUI(){
    if(!uiEnabled||!uiSource||uiPublished!=pending.id)return false;D3D11_TEXTURE2D_DESC d{};uiSource->GetDesc(&d);
    if(uiChain&&(uiWidth!=d.Width||uiHeight!=d.Height)){xrDestroySwapchain(uiChain);uiChain=XR_NULL_HANDLE;uiImages.clear();}
    if(!uiChain){uiWidth=d.Width;uiHeight=d.Height;uiFormat=SRGB(d.Format);if(!uiFormat||!CreateChain(uiChain,uiImages,uiWidth,uiHeight,uiFormat))return false;
        if(uiFlip&&!compositorFlip&&!uiBlit.Initialize(device.Get(),context.Get(),uiSource.Get(),uiSource.Get(),uiFormat))return false;}
    Lease lease;if(!lease.Acquire(uiChain))return false;auto target=uiImages[lease.index].texture;
    if(uiFlip&&!compositorFlip){if(!uiBlit.BindSources(uiSource.Get(),uiSource.Get(),uiFormat))return false;return uiBlit.Copy(0,target,uiFormat,uiWidth,uiHeight);}context->CopyResource(target,uiSource.Get());return true;
}
bool CopyMenu(IDXGISwapChain* swap){
    ComPtr<ID3D11Texture2D> back;if(FAILED(swap->GetBuffer(0,IID_PPV_ARGS(&back))))return false;D3D11_TEXTURE2D_DESC d{};back->GetDesc(&d);
    if(menuChain&&(menuWidth!=d.Width||menuHeight!=d.Height)){xrDestroySwapchain(menuChain);menuChain=XR_NULL_HANDLE;menuImages.clear();}
    if(!menuChain){menuWidth=d.Width;menuHeight=d.Height;menuFormat=SRGB(d.Format);if(!menuFormat||d.SampleDesc.Count!=1||!CreateChain(menuChain,menuImages,menuWidth,menuHeight,menuFormat))return false;}
    Lease lease;if(!lease.Acquire(menuChain))return false;auto target=menuImages[lease.index].texture;context->CopyResource(target,back.Get());if(menuBlit.Initialize(device.Get(),context.Get()))menuBlit.Cursor(swap,target,menuFormat);return true;
}
bool CopySettings(){
    static vrsettings::View view;vrsettings::RefreshView(view);
    view.stats=menustats::Read();
    auto texture=settingsSurface.Update(device.Get(),context.Get(),view);if(!texture)return false;
    if(!settingsChain&&!CreateChain(settingsChain,settingsImages,VRMenuSurface::Width,VRMenuSurface::Height,DXGI_FORMAT_B8G8R8A8_UNORM_SRGB))return false;
    Lease lease;if(!lease.Acquire(settingsChain))return false;context->CopyResource(settingsImages[lease.index].texture,texture);return true;
}
void Anchor(){
    if(anchorValid&&anchorSeen==anchorGeneration.load())return;auto a=pending.views[0].pose.position,b=pending.views[1].pose.position;auto r=pending.views[0].pose.orientation;auto q=Yaw({r.x,r.y,r.z,r.w});auto offset=Rotate(q,{0,0,-1.5f});
    anchor.position={(a.x+b.x)*.5f+offset.x,(a.y+b.y)*.5f+offset.y,(a.z+b.z)*.5f+offset.z};anchor.orientation={q.x,q.y,q.z,q.w};anchorSeen=anchorGeneration.load();anchorValid=true;
}
template<class Original> HRESULT PresentCore(IDXGISwapChain* swap,UINT sync,UINT flags,const char* api,Original&& original){
    if(flags&DXGI_PRESENT_TEST)return original(swap,sync,flags);
    static std::atomic<bool> callbackLogged{},foreignLogged{},descriptionLogged{};if(!callbackLogged.exchange(true))Log("DXGI %s callback entered swap=%p",api,swap);
    DXGI_SWAP_CHAIN_DESC swapDesc{};if(FAILED(swap->GetDesc(&swapDesc))){if(!descriptionLogged.exchange(true))Log("DXGI %s GetDesc failed",api);return original(swap,sync,flags);}DWORD pid{};GetWindowThreadProcessId(swapDesc.OutputWindow,&pid);if(pid!=GetCurrentProcessId()){if(!foreignLogged.exchange(true))Log("DXGI %s output window belongs to pid=%lu, game pid=%lu",api,pid,GetCurrentProcessId());return original(swap,sync,flags);}
    static uint64_t retryAt{};if(!ready&&!terminal&&GetTickCount64()>=retryAt){retryAt=GetTickCount64()+5000;if(!Initialize(swap))ResetStartup();}
    if(instance)Poll();
    bool hasPlan=planOpen.load(std::memory_order_acquire);
    const uint64_t tracePair=hasPlan?pending.id:0;
    if(tracePair)frametrace::Mark(tracePair,frametrace::Stage::DeliveryBegin);
    uint64_t publishedId=published.load(std::memory_order_acquire);uint32_t rendered=completed.load(std::memory_order_acquire);
    if(capture&&publishedId&&stamp.eyes==3&&rendered==(uint32_t)publishedId&&source[0]&&source[1]){capture=false;SavePair();}
    if(frameOpen.load(std::memory_order_acquire)){
        bool valid=pending.render&&CompletePair({pending.id,pending.unityFrame,3},stamp,rendered)&&publishedId==pending.id&&source[0]&&source[1];bool copied=false,uiCopied=false,menuCopied=false;
        XrCompositionLayerProjectionView views[2]{{XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW},{XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW}};
        if(valid&&!menu&&SceneChains()){
            Lease leases[2];if(leases[0].Acquire(chains[0])&&leases[1].Acquire(chains[1])){
                bool batched=pending.batched&&flipY&&!compositorFlip;copied=true;
                if(batched&&!flipBlit.CopyPair(images[0][leases[0].index].texture,images[1][leases[1].index].texture,sceneFormat,width,height)){batchTransfers=false;batched=false;Log("Batched eye transfers unavailable; restoring individual transfers");}
                for(int eye=0;eye<2;++eye){auto target=images[eye][leases[eye].index].texture;if(!batched){if(flipY&&!compositorFlip)copied=flipBlit.Copy(eye,target,sceneFormat,width,height)&&copied;else context->CopyResource(target,source[eye].Get());}
                    views[eye].pose=pending.views[eye].pose;views[eye].fov=pending.views[eye].fov;views[eye].subImage.swapchain=chains[eye];views[eye].subImage.imageRect.extent={(int32_t)width.load(),(int32_t)height.load()};}
                if(copied)++freshPairs;
            }
        }
        if(pending.render){if(menu)menuCopied=CopyMenu(swap);else if(copied)uiCopied=CopyUI();}
        if(valid&&desktopMirror&&!menu&&!mirrorFailed){
            ComPtr<ID3D11Texture2D> back;auto overlay=uiPublished==pending.id?uiSource.Get():nullptr;
            if(FAILED(swap->GetBuffer(0,IID_PPV_ARGS(&back)))||!mirrorBlit.Initialize(device.Get(),context.Get())||!mirrorBlit.Copy(source[0].Get(),overlay,back.Get(),flipY,uiFlip)){mirrorFailed=true;Log("Desktop eye mirror unavailable; restoring native desktop world render");}
        }
        XrCompositionLayerImageLayoutFB layout{XR_TYPE_COMPOSITION_LAYER_IMAGE_LAYOUT_FB};layout.flags=XR_COMPOSITION_LAYER_IMAGE_LAYOUT_VERTICAL_FLIP_BIT_FB;
        XrCompositionLayerProjection projection{XR_TYPE_COMPOSITION_LAYER_PROJECTION};projection.space=space;projection.viewCount=2;projection.views=views;if(flipY&&compositorFlip)projection.next=&layout;
        XrCompositionLayerQuad quad{XR_TYPE_COMPOSITION_LAYER_QUAD};quad.space=space;quad.eyeVisibility=XR_EYE_VISIBILITY_BOTH;Anchor();quad.pose=anchor;quad.size={1.8f,1.8f*(menuCopied?menuHeight:uiHeight)/std::max(1u,menuCopied?menuWidth:uiWidth)};
        quad.subImage.swapchain=menuCopied?menuChain:uiChain;quad.subImage.imageRect.extent={(int32_t)(menuCopied?menuWidth:uiWidth),(int32_t)(menuCopied?menuHeight:uiHeight)};
        if(uiCopied&&!menuCopied&&uiPlacement.valid){quad.pose=uiPlacement.pose;quad.size=uiPlacement.size;}
        if(!menuCopied){quad.layerFlags=XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;if(uiFlip&&compositorFlip)quad.next=&layout;}
        menustats::EndGpu(tracePair,copied||menuCopied);
        XrCompositionLayerQuad settingsQuad{XR_TYPE_COMPOSITION_LAYER_QUAD};
        bool settingsCopied=false;if(pending.render&&vrsettings::Open()){settingsCopied=CopySettings();if(!settingsCopied&&vrsettings::Open())vrsettings::RequestClose();}
        if(settingsCopied){settingsQuad.space=viewSpace;settingsQuad.eyeVisibility=XR_EYE_VISIBILITY_BOTH;settingsQuad.pose.orientation.w=1;settingsQuad.pose.position.z=-1.65f;
            settingsQuad.size={1.45f,1.45f*VRMenuSurface::Height/VRMenuSurface::Width};settingsQuad.subImage.swapchain=settingsChain;settingsQuad.subImage.imageRect.extent={VRMenuSurface::Width,VRMenuSurface::Height};}
        const XrCompositionLayerBaseHeader* layers[3]{};uint32_t layerCount{};if(copied)layers[layerCount++]=(const XrCompositionLayerBaseHeader*)&projection;if(menuCopied||uiCopied)layers[layerCount++]=(const XrCompositionLayerBaseHeader*)&quad;
        if(settingsCopied)layers[layerCount++]=reinterpret_cast<const XrCompositionLayerBaseHeader*>(&settingsQuad);
        XrFrameEndInfo end{XR_TYPE_FRAME_END_INFO};end.displayTime=pending.time;end.environmentBlendMode=XR_ENVIRONMENT_BLEND_MODE_OPAQUE;end.layerCount=layerCount;end.layers=layerCount?layers:nullptr;frametrace::Mark(tracePair,frametrace::Stage::EndFrameBegin);const bool submitted=Check(xrEndFrame(session,&end),"xrEndFrame");frametrace::Mark(tracePair,frametrace::Stage::EndFrameDone);
        menustats::Presented(submitted&&(copied||menuCopied));
        frametrace::Metadata(tracePair,pending.unityFrame,0,(inputFocused?frametrace::Focused:0)|(pending.render?frametrace::ShouldRender:0)|(copied?frametrace::StereoSubmitted:0)|(menuCopied?frametrace::Menu:0)|(desktopMirror?frametrace::Mirror:0));
        if(stopping){xrEndSession(session);stopping=false;}
        if(GetTickCount64()-lastReport>5000){Log("XR pair=%llu unityFrame=%llu freshPairs=%llu eyeMask=%u marker=%u shouldRender=%d stereoSubmitted=%d UI=%d menu=%d state=%d batched=%d",pending.id,pending.unityFrame,freshPairs,stamp.eyes,rendered,pending.render,copied,uiCopied,menuCopied,state,pending.batched&&batchTransfers.load());bufferuploads::Report();batchlocks::Report();lastReport=GetTickCount64();}
        frameOpen.store(false,std::memory_order_release);
    }
    if(hasPlan){planOpen.store(false,std::memory_order_release);SetEvent(frameDone);}
    if(tracePair)frametrace::Mark(tracePair,frametrace::Stage::PresentBegin);
    auto presentResult=original(swap,ready?0:sync,flags);
    if(tracePair)frametrace::Mark(tracePair,frametrace::Stage::PresentDone);
    return presentResult;
}
HRESULT STDMETHODCALLTYPE Present(IDXGISwapChain* swap,UINT sync,UINT flags){return PresentCore(swap,sync,flags,"Present",[](IDXGISwapChain* chain,UINT interval,UINT options){return originalPresent(chain,interval,options);});}
HRESULT STDMETHODCALLTYPE Present1(IDXGISwapChain1* swap,UINT sync,UINT flags,const DXGI_PRESENT_PARAMETERS* parameters){return PresentCore(swap,sync,flags,"Present1",[=](IDXGISwapChain* chain,UINT interval,UINT options){return originalPresent1(static_cast<IDXGISwapChain1*>(chain),interval,options,parameters);});}
} // namespace
bool InstallPresentHook(){
    std::ifstream input(modulePath.parent_path()/L"AmerzoneVR.present");uintptr_t rva{},rva1{};uint32_t timestamp{},size{};input>>std::hex>>rva>>rva1>>timestamp>>size;auto dxgi=GetModuleHandleW(L"dxgi.dll");if(!input||!dxgi)return false;
    auto dos=(IMAGE_DOS_HEADER*)dxgi;auto nt=(IMAGE_NT_HEADERS*)((char*)dxgi+dos->e_lfanew);if(timestamp!=nt->FileHeader.TimeDateStamp||size!=nt->OptionalHeader.SizeOfImage||rva>=size||(rva1&&rva1>=size))return false;
    auto target=(char*)dxgi+rva;auto result=MH_CreateHook(target,&Present,(void**)&originalPresent);auto enabled=result==MH_OK?MH_EnableHook(target):result;
    MH_STATUS create1=MH_ERROR_NOT_CREATED,enable1=MH_ERROR_NOT_CREATED;if(rva1&&rva1!=rva){auto target1=(char*)dxgi+rva1;create1=MH_CreateHook(target1,&Present1,(void**)&originalPresent1);if(create1==MH_OK)enable1=MH_EnableHook(target1);}
    const bool presentOK=result==MH_OK&&enabled==MH_OK,present1OK=create1==MH_OK&&enable1==MH_OK;
    Log("DXGI hooks Present=%d/%d RVA=%zx Present1=%d/%d RVA=%zx",result,enabled,rva,create1,enable1,rva1);return presentOK||present1OK;
}
bool Begin(Frame& frame){
    if(!ready.load(std::memory_order_acquire)||!running.load()||WaitForSingleObject(frameDone,1000)!=WAIT_OBJECT_0)return false;
    frametrace::Mark(frame.id,frametrace::Stage::BarrierDone);
    gcpacing::BeforeWait(inputFocused.load()&&!menu.load());
    frametrace::Mark(frame.id,frametrace::Stage::PrewaitGcDone);
    LARGE_INTEGER waitStart{},waitEnd{};QueryPerformanceCounter(&waitStart);
    ResetEvent(frameDone);XrFrameWaitInfo wait{XR_TYPE_FRAME_WAIT_INFO};XrFrameState timing{XR_TYPE_FRAME_STATE};if(!Check(xrWaitFrame(session,&wait,&timing),"xrWaitFrame")){SetEvent(frameDone);return false;}
    QueryPerformanceCounter(&waitEnd);
    frametrace::Mark(frame.id,frametrace::Stage::WaitDone);frametrace::Metadata(frame.id,frame.unityFrame,timing.predictedDisplayPeriod,0);
    XrFrameBeginInfo begin{XR_TYPE_FRAME_BEGIN_INFO};if(!Check(xrBeginFrame(session,&begin),"xrBeginFrame")){SetEvent(frameDone);return false;}
    frametrace::Mark(frame.id,frametrace::Stage::BeginDone);
    frame.time=timing.predictedDisplayTime;frame.render=timing.shouldRender;
    XrViewLocateInfo locate{XR_TYPE_VIEW_LOCATE_INFO};locate.viewConfigurationType=XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;locate.displayTime=frame.time;locate.space=space;XrViewState viewState{XR_TYPE_VIEW_STATE};uint32_t count{};
    bool located=Check(xrLocateViews(session,&locate,&viewState,2,&count,frame.views),"xrLocateViews");bool valid=located&&count==2&&(viewState.viewStateFlags&XR_VIEW_STATE_ORIENTATION_VALID_BIT)&&(viewState.viewStateFlags&XR_VIEW_STATE_POSITION_VALID_BIT);frame.render=frame.render&&valid;
    if(!valid)anchorValid=false;
    gcpacing::ObserveWait(waitStart.QuadPart,waitEnd.QuadPart,timing.predictedDisplayTime,timing.predictedDisplayPeriod,frame.render);
    frame.batched=batchTransfers.load();pending=frame;published=0;uiPublished=0;completed=0;stamp={};frameOpen.store(true,std::memory_order_release);planOpen.store(true,std::memory_order_release);return true;
}
bool BeginDiagnostic(const Frame& frame){
    if(WaitForSingleObject(frameDone,1000)!=WAIT_OBJECT_0)return false;ResetEvent(frameDone);pending=frame;pending.batched=batchTransfers.load();published=0;uiPublished=0;completed=0;stamp={};planOpen.store(true,std::memory_order_release);return true;
}
uint32_t Width(){return width.load();}uint32_t Height(){return height.load();}
bool GraphicsReady(){return graphicsReady.load(std::memory_order_acquire);}
bool InputFocused(){return inputFocused.load(std::memory_order_acquire);}
void Publish(ID3D11Texture2D* left,ID3D11Texture2D* right,const PairStamp& next,float zoom,bool mirror){source[0]=left;source[1]=right;stamp=next;renderZoom=zoom;desktopMirror=mirror;published.store(next.pair,std::memory_order_release);}
bool MirrorAvailable(){return !mirrorFailed.load(std::memory_order_acquire);}
bool ToggleBatchTransfers(){bool next=!batchTransfers.load();batchTransfers=next;Log("F12 batched eye transfers=%d",next);return next;}
void PublishUI(ID3D11Texture2D* texture,uint64_t pair,const UIPlacement& placement){uiSource=texture;uiPlacement=placement;uiPublished.store(pair,std::memory_order_release);}
void MarkRendered(uint32_t pair){completed.store(pair,std::memory_order_release);}
void SetMenu(bool visible){menu=visible;}
void Recenter(){anchorGeneration.fetch_add(1);}
void RequestCapture(){capture=true;}
}