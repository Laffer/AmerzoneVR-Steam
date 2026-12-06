#pragma once
#include "MenuStatsModel.h"
#include <d3d11.h>
namespace menustats {
void Graphics(ID3D11Device*,ID3D11DeviceContext*);
// CPU render wall time excludes xrWaitFrame. GPU timestamp span covers native
// app rendering plus its delivery copies, ending before xrEndFrame/Present.
bool BeginMain(uint64_t pair,bool render,bool virtualScreen,void(*issueEvent)(void*,int));
void CpuRender(double milliseconds);
void EndGpu(uint64_t pair,bool valid);
void Presented(bool submitted);
Snapshot Read();
}
