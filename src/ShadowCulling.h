#pragma once
namespace shadowcull {
bool Install();
bool Prepare(void* commonCamera,void* leftCamera,void* rightCamera,bool enabled);
void End();
bool ToggleSharedVisibility();
bool ToggleVisibilityPasses();
bool ToggleCullingPadding();
bool ToggleCommonLayerDistances();
}
