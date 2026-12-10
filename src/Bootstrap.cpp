#include "Il2Cpp.h"
#include "OpenXRBridge.h"
#include "StereoCamera.h"
#include "FrameTrace.h"
#include "VRSettings.h"
#include "PlayerOptions.h"
#include "FlatFog.h"
#include <MinHook.h>
static DWORD WINAPI Worker(void*) {
    const bool logWriterReady=StartLogWriter();
    Log("Asynchronous log worker ready=%d; Ctrl+Delete compares",logWriterReady);
    Log("Bounded CPU frame recorder ready=%d (Ctrl+Backspace starts 20 seconds)",frametrace::Initialize());
    Log("AmerzoneVR Stage77 horizontal camera input restored under pitch lock; walking toggle moved from F8 to menu");
    bool visible=false;
    for(int i=0;i<600&&!visible;++i){
        EnumWindows([](HWND w,LPARAM data)->BOOL{DWORD pid{};GetWindowThreadProcessId(w,&pid);wchar_t cls[128]{};GetClassNameW(w,cls,128);
            if(pid==GetCurrentProcessId()&&IsWindowVisible(w)&&wcscmp(cls,L"UnityWndClass")==0){*(bool*)data=true;return FALSE;}return TRUE;
        },(LPARAM)&visible);
        if(!visible)Sleep(100);
    }
    if(!visible){Log("Unity player window timeout");return 1;}
    Log("Unity player window found; waiting for VM startup");
    Sleep(10000);
    if(!il::Init()){Log("Initialized IL2CPP API unavailable");return 1;}
    Log("IL2CPP APIs resolved");
    auto thread=il::thread_attach(il::domain_get());
    Log("Worker attached to initialized VM");
    if(GetPrivateProfileIntW(L"Debug",L"AuditAPIs",0,(modulePath.parent_path()/L"AmerzoneVR.ini").c_str())){
    for(auto name:{"Object","Camera","GameObject","Transform","RenderTexture","Texture","Canvas","Application","QualitySettings"})il::Dump("UnityEngine",name);
    for(auto name:{"HDRenderPipeline","HDAdditionalCameraData","HDCamera"})il::Dump("UnityEngine.Rendering.HighDefinition",name);
    il::Dump("UnityEngine.Rendering","RenderPipelineManager");
    Log("Game camera classes:");
    size_t count{};auto assemblies=il::domain_get_assemblies(il::domain_get(),&count);
    for(size_t a=0;a<count;++a){auto image=il::assembly_get_image(assemblies[a]);if(strcmp(il::image_get_name(image),"Assembly-CSharp.dll"))continue;
        for(size_t i=0;i<il::image_get_class_count(image);++i){auto cls=il::image_get_class(image,i);auto name=il::class_get_name(cls);if(strstr(name,"Camera")||strstr(name,"Player")||strstr(name,"Menu"))Log("  game class %s.%s",il::class_get_namespace(cls),name);}
    }
    il::Dump("UnityEngine.Rendering","ScriptableRenderContext");
    for(auto name:{"CameraManager","GameplayCameraBase","PlayerMovement","GameManager"})il::Dump("",name);
    Log("API audit complete");
    }
    auto hooks=MH_Initialize();Log("Hook library initialized result=%d",hooks);bool installed=hooks==MH_OK&&xr::InstallPresentHook()&&InstallCameraHooks();Log("Prototype hooks installed=%d",installed);
    if(installed){Log("Optional player controls installed=%d",playeroptions::Install());Log("Optional 2D fog removal installed=%d",flatfog::Install());Log("VR settings menu installed=%d",vrsettings::Install());}
    il::thread_detach(thread);return installed?0:1;
}
BOOL WINAPI DllMain(HINSTANCE h,DWORD reason,LPVOID){
    if(reason==DLL_PROCESS_ATTACH){
        DisableThreadLibraryCalls(h);
        // Avoid a 64 KiB stack frame while the loader is attaching this DLL.
        // The game can load it with very little stack remaining, which made
        // the local 32,768-character buffer overflow in __chkstk.
        static wchar_t path[32768];
        constexpr DWORD capacity=static_cast<DWORD>(sizeof(path)/sizeof(path[0]));
        const DWORD length=GetModuleFileNameW(h,path,capacity);
        if(!length||length>=capacity)return TRUE;
        modulePath=std::wstring(path,length);
        auto thread=CreateThread(nullptr,0,Worker,nullptr,0,nullptr);if(thread)CloseHandle(thread);
    }
    return TRUE;
}
