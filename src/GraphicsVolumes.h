#pragma once
#include <windows.h>
namespace graphics72 {
bool InstallVolumeOverrides(int(*choice)(int));
void VolumeOwner(DWORD thread);
void RestoreVolumeOverrides();
}
