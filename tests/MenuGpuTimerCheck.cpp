#include "MenuGpuTimer.h"
#include <windows.h>
#include <cassert>
#include <cstdio>
using Microsoft::WRL::ComPtr;
int main(){
    ComPtr<ID3D11Device> device;ComPtr<ID3D11DeviceContext> context;
    assert(SUCCEEDED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&device,nullptr,&context)));
    menustats::GpuTimer timer;timer.Graphics(device.Get(),context.Get());assert(!timer.Pending());
    D3D11_TEXTURE2D_DESC desc{};desc.Width=desc.Height=64;desc.MipLevels=desc.ArraySize=desc.SampleDesc.Count=1;desc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;desc.BindFlags=D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> texture;ComPtr<ID3D11RenderTargetView> target;
    assert(SUCCEEDED(device->CreateTexture2D(&desc,nullptr,&texture)));assert(SUCCEEDED(device->CreateRenderTargetView(texture.Get(),nullptr,&target)));
    assert(timer.Begin(17,5));const float colour[]{.2f,.3f,.4f,1};context->ClearRenderTargetView(target.Get(),colour);timer.End(17,true);
    assert(timer.Pending());unsigned samples{};double measured{};
    auto collect=[&](uint32_t pair,uint64_t epoch,double ms){assert(pair==17&&epoch==5&&ms>=0&&ms<2000);++samples;measured=ms;};
    // This standalone fixture has no Present to submit its commands. The
    // production timer contains no Flush, polling wait or busy loop.
    context->Flush();const auto deadline=GetTickCount64()+3000;
    while(timer.Pending()&&GetTickCount64()<deadline){timer.Poll(collect);if(timer.Pending())Sleep(1);}
    assert(samples==1&&!timer.Pending());
    assert(timer.Begin(18,6));timer.End(999,true);context->Flush();
    const auto invalidDeadline=GetTickCount64()+3000;while(timer.Pending()&&GetTickCount64()<invalidDeadline){timer.Poll(collect);if(timer.Pending())Sleep(1);}
    assert(samples==1&&!timer.Pending());timer.Poll(collect);
    printf("PASS real D3D11 asynchronous timestamp ring: one valid sample %.5fms, mismatched pair discarded, pending slots drained; production polls DONOTFLUSH only.\n",measured);
}
