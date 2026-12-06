#include "VRMenuSurface.h"
#include "VRSettingsModel.h"
#include <cassert>
#include <cstdio>
int wmain(int argc,wchar_t** argv){
    assert(argc==2);vrsettings::View view;view.open=true;view.revision=1;view.categoryName="Shadows";view.status="Changes pending. Enter / A applies; Esc / B discards.";view.dirty=true;
    const auto rows=settingsmodel::Rows(1);view.total=int(rows.size());view.selected=3;
    view.stats={1,90,1000./90,5.25,4.75,true,true,true};
    for(int i=0;i<10&&i<rows.size();++i){view.labels[i]=settingsmodel::Label(rows[i]);view.values[i]=settingsmodel::Value(rows[i],i%3);}
    VRMenuSurface surface;assert(surface.SavePreview(view,argv[1]));
    ID3D11Device* device{};ID3D11DeviceContext* context{};
    assert(SUCCEEDED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&device,nullptr,&context)));
    auto texture=surface.Update(device,context,view);assert(texture);D3D11_TEXTURE2D_DESC desc{};texture->GetDesc(&desc);
    assert(desc.Width==1024&&desc.Height==960&&desc.Format==DXGI_FORMAT_B8G8R8A8_UNORM);
    auto previous=texture;assert(surface.Update(device,context,view)==previous);
    view.revision++;view.selected=2;assert(surface.Update(device,context,view)==previous);
    view.stats.revision++;view.stats.fps=89.7;view.stats.cpuMs=5.8;assert(surface.Update(device,context,view)==previous);
    view.open=false;assert(!surface.Update(device,context,view));
    context->Release();device->Release();puts("PASS real D3D11 menu texture creation, retained texture and revision uploads, closed bypass; top-down GDI preview saved.");
}
