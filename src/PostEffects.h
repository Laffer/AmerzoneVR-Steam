#pragma once

namespace postfx {
bool Install();
void ToggleDepthOfField();
void ToggleExtraEffects();
void Report();
bool EffectDisabled(int index);
void SetEffectDisabled(int index,bool value);
}
