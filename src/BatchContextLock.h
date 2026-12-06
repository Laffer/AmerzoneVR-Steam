#pragma once
#include <d3d11.h>
namespace batchlocks {
bool Install(ID3D11DeviceContext* context);
void Toggle();
void ToggleStateGroups();
void Report(); // Called only by the graphics owner, outside native batches.
}
