#pragma once
#include "VRSettings.h"
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <filesystem>
class VRMenuSurface {
public:
    static constexpr int Width=1024,Height=960;
    ~VRMenuSurface();
    ID3D11Texture2D* Update(ID3D11Device*,ID3D11DeviceContext*,const vrsettings::View&);
    bool SavePreview(const vrsettings::View&,const std::filesystem::path&);
private:
    bool CreateBitmap();
    bool Draw(const vrsettings::View&);
    HDC dc{};HBITMAP bitmap{},previousBitmap{};void* pixels{};
    HFONT title{},body{},value{},smallFont{};
    uint64_t revision=UINT64_MAX;
    uint64_t statsRevision=UINT64_MAX;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
};
