#include "VRMenuSurface.h"
#include <fstream>
namespace {
std::wstring Wide(const std::string& value){if(value.empty())return {};const int n=MultiByteToWideChar(CP_UTF8,0,value.data(),int(value.size()),nullptr,0);std::wstring text(n,0);MultiByteToWideChar(CP_UTF8,0,value.data(),int(value.size()),text.data(),n);return text;}
void Fill(HDC dc,RECT r,COLORREF colour){auto brush=CreateSolidBrush(colour);FillRect(dc,&r,brush);DeleteObject(brush);}
void Text(HDC dc,HFONT font,const std::string& text,RECT r,COLORREF colour,UINT flags=DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS){
    auto old=SelectObject(dc,font);SetTextColor(dc,colour);SetBkMode(dc,TRANSPARENT);auto wide=Wide(text);DrawTextW(dc,wide.c_str(),int(wide.size()),&r,flags);SelectObject(dc,old);
}
HFONT Font(int size,int weight=FW_NORMAL){return CreateFontW(-size,0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");}
}
VRMenuSurface::~VRMenuSurface(){
    if(dc&&previousBitmap)SelectObject(dc,previousBitmap);if(bitmap)DeleteObject(bitmap);if(dc)DeleteDC(dc);
    for(auto font:{title,body,value,smallFont})if(font)DeleteObject(font);
}
bool VRMenuSurface::CreateBitmap(){
    if(bitmap)return true;dc=CreateCompatibleDC(nullptr);if(!dc)return false;
    BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=Width;info.bmiHeader.biHeight=-Height;
    info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
    bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&pixels,nullptr,0);if(!bitmap||!pixels)return false;
    previousBitmap=static_cast<HBITMAP>(SelectObject(dc,bitmap));title=Font(37,FW_SEMIBOLD);body=Font(25);value=Font(23,FW_SEMIBOLD);smallFont=Font(20);
    return title&&body&&value&&smallFont;
}
bool VRMenuSurface::Draw(const vrsettings::View& view){
    if(!CreateBitmap())return false;
    constexpr COLORREF white=RGB(233,241,247),grey=RGB(161,179,194),accent=RGB(101,226,207);
    Fill(dc,{0,0,Width,Height},RGB(13,20,29));Fill(dc,{0,0,Width,94},RGB(21,32,44));
    Text(dc,title,"AMERZONE VR",{34,17,660,77},white);
    Text(dc,smallFont,view.dirty?"CHANGES PENDING":"SETTINGS",{700,24,984,74},view.dirty?accent:grey,DT_RIGHT|DT_VCENTER|DT_SINGLELINE);
    Text(dc,body,view.categoryName,{36,106,800,149},accent);
    const auto position=std::to_string(view.first+1)+"-"+std::to_string(std::min(view.first+10,view.total))+" / "+std::to_string(view.total);
    Text(dc,smallFont,position,{800,106,982,149},grey,DT_RIGHT|DT_VCENTER|DT_SINGLELINE);
    for(int row=0;row<10&&!view.labels[row].empty();++row){
        const int y=164+row*58;const bool selected=row==view.selected;
        Fill(dc,{24,y,1000,y+54},selected?RGB(31,66,74):row%2?RGB(18,28,39):RGB(15,24,34));
        if(selected)Fill(dc,{24,y,29,y+54},accent);
        Text(dc,body,view.labels[row],{43,y,541,y+54},white);
        Text(dc,value,view.values[row],{552,y,979,y+54},selected?accent:grey,DT_RIGHT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
    }
    Fill(dc,{24,761,1000,763},RGB(42,59,73));
    char stats[64];const auto& m=view.stats;
    if(m.fpsValid)std::snprintf(stats,sizeof(stats),"FPS  %.1f",m.fps);else strcpy_s(stats,"FPS  --");
    Text(dc,value,stats,{38,772,194,807},accent);
    if(m.fpsValid)std::snprintf(stats,sizeof(stats),"Frame  %.2f ms",m.frameMs);else strcpy_s(stats,"Frame  --");
    Text(dc,smallFont,stats,{204,772,407,807},grey);
    if(m.cpuValid)std::snprintf(stats,sizeof(stats),"CPU render  %.2f ms",m.cpuMs);else strcpy_s(stats,"CPU render  --");
    Text(dc,smallFont,stats,{420,772,697,807},white);
    if(m.gpuValid)std::snprintf(stats,sizeof(stats),"GPU render  %.2f ms",m.gpuMs);else strcpy_s(stats,"GPU render  --");
    Text(dc,smallFont,stats,{709,772,985,807},white);
    Text(dc,smallFont,view.status,{38,810,981,842},grey);
    Text(dc,smallFont,"Up / Down: select     Left / Right: change",{37,851,660,884},grey);
    Text(dc,smallFont,view.category==8?"Hold Ctrl + walk: pass through obstacles":"Tab / shoulder: category    R: reset graphics",{37,889,660,923},grey);
    Fill(dc,{685,850,985,891},RGB(40,100,95));Text(dc,value,"Enter / A: Apply",{693,850,977,891},white,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    Text(dc,smallFont,"Home / Start opens menu; Esc / B closes",{665,895,1000,927},grey,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    GdiFlush();auto data=static_cast<uint8_t*>(pixels);for(size_t i=3;i<size_t(Width)*Height*4;i+=4)data[i]=255;
    return true;
}
ID3D11Texture2D* VRMenuSurface::Update(ID3D11Device* device,ID3D11DeviceContext* context,const vrsettings::View& view){
    if(!device||!context||!view.open)return nullptr;
    if(!texture){D3D11_TEXTURE2D_DESC desc{};desc.Width=Width;desc.Height=Height;desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;desc.MipLevels=desc.ArraySize=desc.SampleDesc.Count=1;desc.Usage=D3D11_USAGE_DEFAULT;
        if(FAILED(device->CreateTexture2D(&desc,nullptr,&texture)))return nullptr;}
    if(revision!=view.revision||statsRevision!=view.stats.revision){if(!Draw(view))return nullptr;context->UpdateSubresource(texture.Get(),0,nullptr,pixels,Width*4,0);revision=view.revision;statsRevision=view.stats.revision;}
    return texture.Get();
}
bool VRMenuSurface::SavePreview(const vrsettings::View& view,const std::filesystem::path& path){
    if(!Draw(view))return false;BITMAPFILEHEADER file{};BITMAPINFOHEADER info{};
    info.biSize=sizeof(info);info.biWidth=Width;info.biHeight=-Height;info.biPlanes=1;info.biBitCount=32;info.biSizeImage=Width*Height*4;
    file.bfType=0x4d42;file.bfOffBits=sizeof(file)+sizeof(info);file.bfSize=file.bfOffBits+info.biSizeImage;
    std::ofstream out(path,std::ios::binary);out.write(reinterpret_cast<char*>(&file),sizeof(file));out.write(reinterpret_cast<char*>(&info),sizeof(info));out.write(static_cast<char*>(pixels),info.biSizeImage);return out.good();
}
