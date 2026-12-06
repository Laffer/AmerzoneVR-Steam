#pragma once
#include "VRMath.h"
#include <cstdint>
namespace uidepth {
constexpr float DefaultDistance=1.5f;
constexpr int ItemView=3;
inline int ViewKind(int cameraType,bool activeItem){return activeItem?ItemView:(cameraType==1||cameraType==2)?cameraType:0;}
inline bool UseGrabbed(bool manipulationActive,bool selected){return manipulationActive&&selected;}
inline bool CursorPixels(float x,float y,float canvasScale,Vec3& pixel){
    if(!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(canvasScale)||canvasScale<=0)return false;
    pixel={x*canvasScale,y*canvasScale,0};return std::isfinite(pixel.x)&&std::isfinite(pixel.y);
}
inline bool ValidDepth(float value){return std::isfinite(value)&&value>=.12f&&value<=20.f;}
// Native camera-forward depth, converted from game units to OpenXR metres.
inline float ForwardDepth(Vec3 point,Vec3 camera,Quat orientation,float worldScale){
    if(!std::isfinite(worldScale)||worldScale<=0)return 0;
    const auto local=Rotate(Inv(orientation),point-camera);
    const float depth=local.z/worldScale;
    return std::isfinite(local.x)&&std::isfinite(local.y)&&ValidDepth(depth)?depth:0;
}
struct DepthMemory {
    uintptr_t node{};float held{};int context=-1;
    void Clear(){node=0;held=0;context=-1;}
    float Select(uintptr_t current,int view,bool blocked,float measured){
        // Hovering a target during ordinary panoramic gameplay is insufficient.
        if(blocked||!current||(view!=1&&view!=2&&view!=ItemView)){Clear();return DefaultDistance;}
        if(node!=current||context!=view){node=current;context=view;held=0;}
        if(ValidDepth(measured)){held=measured;return measured;}
        // Keep the close-up surface while crossing gaps between its controls.
        if(ValidDepth(held))return held;
        held=0;return DefaultDistance;
    }
};
}
