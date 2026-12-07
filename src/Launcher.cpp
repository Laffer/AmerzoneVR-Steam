#include <windows.h>
#include <tlhelp32.h>
#include <shellapi.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <bcrypt.h>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include <cstdio>
static std::string Hash(const std::filesystem::path& file){
    BCRYPT_ALG_HANDLE algorithm{};BCRYPT_HASH_HANDLE hash{};DWORD objectSize{},used{};std::string result;
    if(BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0)return {};
    BCryptGetProperty(algorithm,BCRYPT_OBJECT_LENGTH,(PUCHAR)&objectSize,sizeof(objectSize),&used,0);std::vector<unsigned char> object(objectSize),buffer(1024*1024);unsigned char digest[32]{};
    if(BCryptCreateHash(algorithm,&hash,object.data(),objectSize,nullptr,0,0)>=0){
        std::ifstream input(file,std::ios::binary);bool ok=input.good();while(ok&&input){input.read((char*)buffer.data(),buffer.size());auto n=input.gcount();if(n&&BCryptHashData(hash,buffer.data(),(ULONG)n,0)<0)ok=false;}
        if(ok&&BCryptFinishHash(hash,digest,sizeof(digest),0)>=0){char hex[3];for(auto b:digest){sprintf_s(hex,"%02X",b);result+=hex;}}
        BCryptDestroyHash(hash);
    }BCryptCloseAlgorithmProvider(algorithm,0);return result;
}
static bool Supported(const std::filesystem::path& folder){
    struct File {const wchar_t* name;};
    const File files[]={{L"Amerzone.exe"},{L"UnityPlayer.dll"},{L"GameAssembly.dll"},{L"Amerzone_Data\\il2cpp_data\\Metadata\\global-metadata.dat"}};
    struct Build {const wchar_t* name;const char* hashes[4];};
    const Build builds[]={
        {L"GOG x64",{"FB2540CE79AC9114CD89A46E69A79E3FCA6618B23C1A3BD3706397332F50350D","ADBBA26D38AC71482F5D71DAB1E5DA8751776CC0CF825CD87608A5C179CF4B53","6272F96D782CC1E77ACBE13F965E7285173847999FFF58FE94206227C8A9633E","B1879663895E2D36CAEF911841FA50D5652A8382622ECDB0CE0F93ADA164A1B1"}},
        {L"Steam x64",{"FB2540CE79AC9114CD89A46E69A79E3FCA6618B23C1A3BD3706397332F50350D","ADBBA26D38AC71482F5D71DAB1E5DA8751776CC0CF825CD87608A5C179CF4B53","8E9068FE58564314DA5E30E727420BB6C7457A3B284962E7FA0A2DC17D3914CB","21009A6CB7B1B35B2427C491488398BB72A71869800630D406E95E342766BDFF"}}
    };
    std::string actual[std::size(files)];
    for(size_t i=0;i<std::size(files);++i)actual[i]=Hash(folder/files[i].name);
    for(const auto& build:builds){
        bool matches=true;for(size_t i=0;i<std::size(files);++i)matches=matches&&actual[i]==build.hashes[i];
        if(matches){fwprintf(stdout,L"Detected supported game build: %ls\n",build.name);return true;}
    }
    fwprintf(stderr,L"Unsupported or modified Amerzone build. Observed file hashes:\n");
    for(size_t i=0;i<std::size(files);++i)fwprintf(stderr,L"  %ls: %hs\n",files[i].name,actual[i].c_str());
    return false;
}
static bool Probe(const std::filesystem::path& output){
    WNDCLASSW wc{};wc.lpfnWndProc=DefWindowProcW;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"AmerzoneVRProbe";RegisterClassW(&wc);
    HWND window=CreateWindowW(wc.lpszClassName,L"",WS_OVERLAPPED,0,0,32,32,nullptr,nullptr,wc.hInstance,nullptr);
    DXGI_SWAP_CHAIN_DESC desc{};desc.BufferDesc.Width=32;desc.BufferDesc.Height=32;desc.BufferDesc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;desc.SampleDesc.Count=1;desc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;desc.BufferCount=1;desc.OutputWindow=window;desc.Windowed=TRUE;desc.SwapEffect=DXGI_SWAP_EFFECT_DISCARD;
    IDXGISwapChain* swap{};ID3D11Device* device{};ID3D11DeviceContext* context{};bool ok=false;
    if(SUCCEEDED(D3D11CreateDeviceAndSwapChain(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&desc,&swap,&device,nullptr,&context))){
        auto dxgi=GetModuleHandleW(L"dxgi.dll");auto target=(*(uintptr_t**)swap)[8];HMODULE owner{};GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,(LPCWSTR)target,&owner);
        uintptr_t present1Rva{};IDXGISwapChain1* swap1{};
        if(dxgi&&SUCCEEDED(swap->QueryInterface(__uuidof(IDXGISwapChain1),(void**)&swap1))){auto target1=(*(uintptr_t**)swap1)[22];HMODULE owner1{};GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,(LPCWSTR)target1,&owner1);if(owner1==dxgi)present1Rva=target1-(uintptr_t)dxgi;swap1->Release();}
        if(owner==dxgi){auto dos=(IMAGE_DOS_HEADER*)owner;auto nt=(IMAGE_NT_HEADERS*)((char*)owner+dos->e_lfanew);std::ofstream f(output);f<<std::hex<<(target-(uintptr_t)owner)<<" "<<present1Rva<<" "<<nt->FileHeader.TimeDateStamp<<" "<<nt->OptionalHeader.SizeOfImage<<"\n";ok=f.good();}
        swap->Release();context->Release();device->Release();
    }DestroyWindow(window);UnregisterClassW(wc.lpszClassName,wc.hInstance);return ok;
}
static bool Inject(HANDLE process,const std::filesystem::path& dll){
    auto path=dll.wstring();size_t size=(path.size()+1)*sizeof(wchar_t);auto remote=VirtualAllocEx(process,nullptr,size,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE);if(!remote)return false;
    if(!WriteProcessMemory(process,remote,path.c_str(),size,nullptr)){VirtualFreeEx(process,remote,0,MEM_RELEASE);return false;}
    auto thread=CreateRemoteThread(process,nullptr,0,(LPTHREAD_START_ROUTINE)GetProcAddress(GetModuleHandleW(L"kernel32.dll"),"LoadLibraryW"),remote,0,nullptr);if(!thread){VirtualFreeEx(process,remote,0,MEM_RELEASE);return false;}
    DWORD wait=WaitForSingleObject(thread,30000),code{};if(wait==WAIT_OBJECT_0){GetExitCodeThread(thread,&code);VirtualFreeEx(process,remote,0,MEM_RELEASE);}CloseHandle(thread);return wait==WAIT_OBJECT_0&&code;
}
static DWORD FindGameProcess(const std::filesystem::path& game){
    auto snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);if(snapshot==INVALID_HANDLE_VALUE)return 0;
    PROCESSENTRY32W entry{sizeof(entry)};DWORD found=0;
    if(Process32FirstW(snapshot,&entry))do{
        if(_wcsicmp(entry.szExeFile,game.filename().c_str()))continue;
        auto process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,entry.th32ProcessID);if(!process)continue;
        wchar_t path[32768];DWORD length=32768;
        if(QueryFullProcessImageNameW(process,0,path,&length)&&!_wcsicmp(path,game.c_str()))found=entry.th32ProcessID;
        CloseHandle(process);if(found)break;
    }while(Process32NextW(snapshot,&entry));
    CloseHandle(snapshot);return found;
}
int wmain(int argc,wchar_t** argv){
    if(argc<3){fwprintf(stderr,L"Usage: AmerzoneVRLauncher <Amerzone.exe> <AmerzoneVR.dll> [game arguments]\n");return 2;}
    auto game=std::filesystem::absolute(argv[1]),dll=std::filesystem::absolute(argv[2]);
    if(!std::filesystem::is_regular_file(game)||!std::filesystem::is_regular_file(dll)){fprintf(stderr,"Game or mod file missing\n");return 3;}
    if(!Supported(game.parent_path()))return 4;
    if(!Probe(dll.parent_path()/L"AmerzoneVR.present")){fprintf(stderr,"D3D11 launch probe failed\n");return 5;}
    bool attach=argc==5&&!wcscmp(argv[3],L"--attach");
    std::wstring command=L"\""+game.wstring()+L"\"";for(int i=3;i<argc&&!attach;++i)command+=L" \""+std::wstring(argv[i])+L"\"";
    STARTUPINFOW startup{sizeof(startup)};PROCESS_INFORMATION process{};
    if(attach){process.dwProcessId=wcstoul(argv[4],nullptr,10);process.hProcess=OpenProcess(PROCESS_CREATE_THREAD|PROCESS_QUERY_INFORMATION|PROCESS_VM_OPERATION|PROCESS_VM_READ|PROCESS_VM_WRITE|SYNCHRONIZE,FALSE,process.dwProcessId);if(!process.hProcess)return 8;
        wchar_t path[32768];DWORD length=32768;if(!QueryFullProcessImageNameW(process.hProcess,0,path,&length)||_wcsicmp(path,game.c_str())){fprintf(stderr,"Attach process path mismatch\n");CloseHandle(process.hProcess);return 9;}}
    else {
        wchar_t steamPath[32768];DWORD steamLength=32768;
        if(RegGetValueW(HKEY_CURRENT_USER,L"Software\\Valve\\Steam",L"SteamExe",RRF_RT_REG_SZ,nullptr,steamPath,&steamLength)!=ERROR_SUCCESS){
            if(RegGetValueW(HKEY_CURRENT_USER,L"Software\\Valve\\Steam",L"SteamPath",RRF_RT_REG_SZ,nullptr,steamPath,&steamLength)!=ERROR_SUCCESS){fprintf(stderr,"Steam installation was not found\n");return 6;}
            std::filesystem::path path(steamPath);path/=L"steam.exe";wcscpy_s(steamPath,path.c_str());
        }
        std::wstring params=L"-applaunch 2429190";for(int i=3;i<argc;++i)params+=L" \""+std::wstring(argv[i])+L"\"";
        SHELLEXECUTEINFOW launch{sizeof(launch)};launch.fMask=SEE_MASK_NOCLOSEPROCESS;launch.lpFile=steamPath;launch.lpParameters=params.c_str();launch.nShow=SW_SHOWNORMAL;
        if(!ShellExecuteExW(&launch)){fprintf(stderr,"Steam launch failed %lu\n",GetLastError());return 6;}
        if(launch.hProcess)CloseHandle(launch.hProcess);
        printf("Requested Amerzone through Steam (App ID 2429190).\n");fflush(stdout);
        for(int attempt=0;attempt<1200&&!process.hProcess;++attempt){
            auto pid=FindGameProcess(game);if(pid)process.hProcess=OpenProcess(PROCESS_CREATE_THREAD|PROCESS_QUERY_INFORMATION|PROCESS_VM_OPERATION|PROCESS_VM_READ|PROCESS_VM_WRITE|SYNCHRONIZE,FALSE,pid);
            if(!process.hProcess)Sleep(100);
        }
        if(!process.hProcess){fprintf(stderr,"Amerzone did not start through Steam within 120 seconds\n");return 6;}
        process.dwProcessId=GetProcessId(process.hProcess);
    }
    std::ofstream(dll.parent_path()/L"AmerzoneVR.pid")<<process.dwProcessId;
    printf("Amerzone PID %lu\n",process.dwProcessId);fflush(stdout);
    bool ready=false;for(int attempt=0;attempt<600&&!ready;++attempt){
        if(WaitForSingleObject(process.hProcess,0)==WAIT_OBJECT_0)break;
        auto snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPMODULE|TH32CS_SNAPMODULE32,process.dwProcessId);
        if(snapshot!=INVALID_HANDLE_VALUE){MODULEENTRY32W module{sizeof(module)};if(Module32FirstW(snapshot,&module))do{if(!_wcsicmp(module.szModule,L"GameAssembly.dll"))ready=true;}while(!ready&&Module32NextW(snapshot,&module));CloseHandle(snapshot);}if(!ready)Sleep(100);
    }
    if(ready&&!attach){WaitForInputIdle(process.hProcess,15000);printf("Waiting for native game startup before loading graphics-linked VR code.\n");fflush(stdout);Sleep(25000);}
    bool loaded=ready&&Inject(process.hProcess,dll);printf("Mod loaded=%d\n",loaded);fflush(stdout);
    if(loaded&&!attach){printf("Keeping the game session alive. Close Amerzone normally when finished.\n");fflush(stdout);WaitForSingleObject(process.hProcess,INFINITE);DWORD exitCode{};GetExitCodeProcess(process.hProcess,&exitCode);printf("Amerzone exit code=%lu\n",exitCode);}
    if(process.hThread)CloseHandle(process.hThread);CloseHandle(process.hProcess);return loaded?0:7;
}
