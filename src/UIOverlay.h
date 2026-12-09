#pragma once
#include <cstdint>
#include "VRMath.h"
namespace ui {void PrepareWorldGeometry(void* leftCamera,void* rightCamera);void Render(void* context,void* camera,uint64_t pair,Vec3 recenterOrigin,Quat recenterYaw,float renderZoom=1);bool ToggleViewportCorrection();bool ToggleInteractionDepth();bool Ready();}
