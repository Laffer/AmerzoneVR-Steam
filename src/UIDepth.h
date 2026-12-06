#pragma once
#include "VRMath.h"
#include <filesystem>
namespace uidepth {
void Configure(const std::filesystem::path& ini);
float Resolve(void* camera);
float Inspect(void* camera);
bool Toggle();
void SetEnabled(bool value);
void Report();
}
