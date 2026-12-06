#pragma once
#include "PlayerOptionsPolicy.h"
namespace playeroptions {
bool Install();
void Context(bool immersive);
bool HideBody();bool LockPitch();
bool BodyAvailable();bool PitchAvailable();
void Configure(bool hideBody,bool lockPitch);
class BodyScope {
    VisibilityScope<64> visibility;
public:
    BodyScope();
};
}
