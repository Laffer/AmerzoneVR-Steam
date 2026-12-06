#pragma once
#include <cstdint>
namespace shadowreuse {
bool Install();
void Begin(void* leftCamera,void* rightCamera,uint64_t pair,uint64_t frame,bool commonShadows);
void CompleteEye(void* camera);
void End();
void Toggle();
void Report();
}
