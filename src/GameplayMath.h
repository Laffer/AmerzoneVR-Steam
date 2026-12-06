#pragma once
#include "VRMath.h"
#include <algorithm>
#include <cstdint>
#include <type_traits>
namespace gameplaymath {
inline Quat WalkingHeading(Quat gameRotation,Quat relativeHeadYaw,bool headsetForward,bool referenceValid){
    return headsetForward&&referenceValid?Mul(Yaw(gameRotation),relativeHeadYaw):Yaw(gameRotation);
}
// Match UnityEngine.Vector2's POD return convention for the native getter.
struct Axis {float x,y;};
static_assert(sizeof(Axis)==8&&std::is_trivial_v<Axis>&&std::is_standard_layout_v<Axis>);
inline float Dot(Vec3 a,Vec3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
inline float Length(Vec3 v){return std::sqrt(Dot(v,v));}
inline bool Finite(Vec3 v){return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);}
inline Axis Normalize(Axis a){if(!std::isfinite(a.x)||!std::isfinite(a.y))return {};float n=std::sqrt(a.x*a.x+a.y*a.y);return n>1?Axis{a.x/n,a.y/n}:a;}
inline Axis Deadzone(Axis a,float deadzone){if(!std::isfinite(a.x)||!std::isfinite(a.y))return {};float n=std::sqrt(a.x*a.x+a.y*a.y);deadzone=std::clamp(deadzone,0.f,.95f);if(n<=deadzone)return {};float scaled=std::clamp((n-deadzone)/(1-deadzone),0.f,1.f);return {a.x/n*scaled,a.y/n*scaled};}
inline Axis Combine(Axis keyboard,Axis pad){return Normalize({keyboard.x+pad.x,keyboard.y+pad.y});}
struct NeutralGate {bool armed{};Axis Filter(Axis axis,bool allowed){if(!allowed){armed=false;return {};}if(!armed){armed=std::abs(axis.x)<.001f&&std::abs(axis.y)<.001f;return {};}return axis;}};
inline Vec3 Movement(Axis axis,Quat heading,float speed,float deltaTime){if(!std::isfinite(speed)||!std::isfinite(deltaTime)||speed<=0||deltaTime<=0)return {};axis=Normalize(axis);return Rotate(Yaw(heading),{axis.x,0,axis.y})*(speed*std::min(deltaTime,.05f));}
inline float ZoomFactor(float baselineFov,float currentFov){constexpr float radians=.017453292519943295f;if(!std::isfinite(baselineFov)||!std::isfinite(currentFov)||baselineFov<5||baselineFov>150||currentFov<2||currentFov>150)return 1;return std::clamp(std::tan(baselineFov*radians*.5f)/std::tan(currentFov*radians*.5f),1.f,8.f);}
struct ZoomState {
    bool following{};float baseline{};
    float Update(bool zoomed,float savedFov,float currentFov){
        if(zoomed&&savedFov>=5&&savedFov<=150){following=true;baseline=savedFov;}
        if(!following){baseline=currentFov;return 1;}
        float factor=ZoomFactor(baseline,currentFov);if(!zoomed&&factor<1.001f){following=false;baseline=currentFov;return 1;}return factor;
    }
};
inline float ZoomAngle(float angle,float factor){return std::atan(std::tan(angle)/std::clamp(factor,1.f,8.f));}
inline Matrix UnzoomUI(Matrix projection,float factor){if(std::isfinite(factor)&&factor>=1){projection.m[0]/=factor;projection.m[5]/=factor;}return projection;}
struct Hit {float distance{};Vec3 point{},normal{};};
struct Walking {float radius=.2f,skin=.02f,stepUp=.35f,stepDown=.5f,slopeCos=.6427876f;int slideIterations=6;bool floorFootprint=true;};
struct FloorRange {
    float minimumY;
    float maximumY;
};

inline bool IsWalkableFloor(const Hit& hit, float nearest, float slopeCos, FloorRange range) {
    return hit.distance >= 0.f && hit.distance < nearest && Finite(hit.point) &&
           Finite(hit.normal) && hit.normal.y >= slopeCos &&
           hit.point.y >= range.minimumY && hit.point.y <= range.maximumY;
}

// Queries return collision hits in native world units. The caller owns filtering.
template<class Sweep,class Ground> Vec3 Walk(Vec3 position,Vec3 displacement,float eyeHeight,const Walking& settings,Sweep sweep,Ground ground,bool bypassCollision=false){
    if(!Finite(position)||!Finite(displacement))return position;
    displacement.y=0;
    // Momentary horizontal pass-through: no wall or floor queries, no gravity
    // or height snap. The caller supplies the current held-key state each step.
    if(bypassCollision){const auto next=position+displacement;return Finite(next)?next:position;}
    if(!std::isfinite(eyeHeight)||eyeHeight<settings.radius*2)return position;
    Vec3 moved=position;const auto requested=displacement;
    for(int iteration=0;iteration<std::clamp(settings.slideIterations,2,8);++iteration){float distance=Length(displacement);if(distance<.00001f)break;Vec3 direction=displacement*(1/distance);Hit nearest{};bool blocked=false;nearest.distance=distance+settings.skin;
        float groundY=moved.y-eyeHeight;
        float heights[]={std::min(eyeHeight,settings.radius+settings.stepUp+.05f),eyeHeight*.5f,std::max(settings.radius,eyeHeight-.1f)};
        for(float height:heights){Hit hit{};auto start=moved;start.y=groundY+height;if(sweep(start,settings.radius,direction,distance+settings.skin,hit)&&hit.distance<nearest.distance&&hit.distance>=0){nearest=hit;blocked=true;}}
        if(!blocked){moved=moved+displacement;break;}
        float advance=std::clamp(nearest.distance-settings.skin,0.f,distance);moved=moved+direction*advance;Vec3 remaining=displacement-direction*advance;
        auto normal=nearest.normal;normal.y=0;float length=Length(normal);if(length<.01f)break;normal=normal*(1/length);float into=Dot(remaining,normal);if(into>=0)break;displacement=remaining-normal*into;
    }
    Hit floor{};Vec3 ray=moved;ray.y=position.y+settings.stepUp+.05f;
    const float groundDistance=eyeHeight+settings.stepUp+settings.stepDown+.1f;
    auto validFloor=[&](const Hit& hit){return Finite(hit.point)&&Finite(hit.normal)&&hit.normal.y>=settings.slopeCos&&hit.distance>=0&&hit.distance<=groundDistance;};
    bool supported=ground(ray,groundDistance,floor)&&validFloor(floor);
    if(!supported&&settings.floorFootprint){
        // A narrow seam must not require the exact centre ray to hit. Sample
        // only within half the collision radius; ledges still lose support.
        Vec3 forward=Length(requested)>.00001f?requested*(1/Length(requested)):Vec3{0,0,1};
        Vec3 side{forward.z,0,-forward.x};
        for(Vec3 axis:{forward*-1.f,side,side*-1.f,forward}){
            Hit candidate{};if(!ground(ray+axis*(settings.radius*.5f),groundDistance,candidate)||!validFloor(candidate))continue;
            const float y=candidate.point.y-(candidate.normal.x*(moved.x-candidate.point.x)+candidate.normal.z*(moved.z-candidate.point.z))/candidate.normal.y;
            const float eyeY=y+eyeHeight;
            if(!std::isfinite(y)||eyeY-position.y>settings.stepUp+.001f||position.y-eyeY>settings.stepDown+.001f)continue;
            floor=candidate;floor.point={moved.x,y,moved.z};supported=true;break;
        }
    }
    if(!supported)return position;
    float targetY=floor.point.y+eyeHeight;if(targetY-position.y>settings.stepUp+.001f||position.y-targetY>settings.stepDown+.001f)return position;
    moved.y=targetY;return moved;
}
}
