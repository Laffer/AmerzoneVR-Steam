#pragma once
#include <d3d11.h>
#include <dxgi.h>
#define XR_USE_PLATFORM_WIN32
#define XR_USE_GRAPHICS_API_D3D11
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#include "PairGate.h"
namespace xr {
struct Frame {uint64_t id{},unityFrame{};XrTime time{};bool render{},batched=true;XrView views[2]{{XR_TYPE_VIEW},{XR_TYPE_VIEW}};};
struct UIPlacement {XrPosef pose{};XrExtent2Df size{};bool valid{};};
bool InstallPresentHook();
bool Begin(Frame& frame);
bool BeginDiagnostic(const Frame& frame);
bool GraphicsReady();
bool InputFocused();
uint32_t Width();uint32_t Height();
void Publish(ID3D11Texture2D* left,ID3D11Texture2D* right,const PairStamp& stamp,float renderZoom=1,bool desktopMirror=false);
bool MirrorAvailable();
bool ToggleBatchTransfers();
void PublishUI(ID3D11Texture2D* texture,uint64_t pair,const UIPlacement& placement);
void MarkRendered(uint32_t pair);
void SetMenu(bool visible);
void Recenter();
void RequestCapture();
}
