#pragma once
#include "CameraFrameOverrides.h"
#include "MenuStatsModel.h"
#include <array>
#include <cstdint>
#include <string>
namespace vrsettings {
struct View {
    uint64_t revision{};bool open{},dirty{};int selected{},first{},total{},category{};
    std::string categoryName,status;
    std::array<std::string,10> labels,values;
    menustats::Snapshot stats;
};
bool Install();
bool Open();
bool InputBlocked();
View Snapshot();
bool RefreshView(View& view);
bool ConsumeRenderReset();
bool HasCameraOverrides();
void RequestClose();
void CameraSettings(cameraframes::Settings&,cameraframes::Mask&,bool&);
}
