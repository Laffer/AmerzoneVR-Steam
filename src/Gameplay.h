#pragma once
#include "VRMath.h"
#include <cstdint>
namespace gameplay {
bool Install(float worldScale);
float Zoom(void* camera);
void Reference(Quat nativeRotation,Quat headRotation,bool stereoEnabled,bool manualMenu);
void Context(bool stereoEnabled,bool manualMenu);
bool WalkingEnabled();
void SetWalkingEnabled(bool enabled);
void ResetLocomotion();
void ToggleZoom();
void ProbeCollision(void* camera);
uint64_t CameraEpoch();
float BodyRadiusMeters();
float StepHeightMeters();
int SlideIterations();
bool FloorFootprint();
bool HeadRelativeWalking();
void SetHeadRelativeWalking(bool headsetForward);
void ConfigureWalking(float radiusMeters,float stepMeters,int slides,bool footprint);
}
