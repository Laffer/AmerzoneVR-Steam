#pragma once
#include "WalkingHitFilter.h"
namespace walkingphysics {
class Queries {
public:
    bool Initialize(bool enabled);
    void SelectScene(std::string_view scene){cache.SelectScene(scene);}
    bool IsPostProcessCollider(int colliderId);
    bool FilterSphereHit(Vec3 start,float radius,Vec3 direction,float distance,
                         int mask,int triggers,bool found,NativeHit& hit);
private:
    friend struct QueriesTestAccess;
    bool available{};
    void *findById{},*getComponent{},*volumeType{},*sphereCastNonAlloc{};
    uint32_t hitsRoot{};
    ColliderCache cache;
};
}
