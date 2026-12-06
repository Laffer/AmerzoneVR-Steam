#pragma once
#include "VRMath.h"

namespace walkingcontext {
void Install(float worldScale);
void Reset();
bool Waiting();
// Called after native camera output, before the usual authored-node reset.
bool Continue(void* box, Vec3 nativePosition, Quat nativeRotation, bool nativeReady,
              Vec3& offset, Quat& rotationBias);
void Update(void* box, Vec3 position, Quat rotation, bool (*clearPath)(Vec3, Vec3), void* brain = nullptr);
}
