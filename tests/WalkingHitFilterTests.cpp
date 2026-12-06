#include "WalkingHitFilter.h"
#include <cassert>
#include <cstdio>
#include <limits>
using namespace walkingphysics;
using namespace gameplaymath;
NativeHit Wall(int id,float distance){return {{0,0,distance},{0,0,-1},0,distance,{},id};}
bool Near(float a,float b){return std::abs(a-b)<.0001f;}
int main() {
    ColliderCache cache;cache.SelectScene("Chapter01_Lighthouse");unsigned resolves{};
    auto resolve=[&](int id){++resolves;return id==17?Purpose::PostProcess:Purpose::Physical;};
    assert(cache.IsPostProcess(17,resolve));assert(cache.IsPostProcess(17,resolve));
    assert(!cache.IsPostProcess(-7,resolve));assert(!cache.IsPostProcess(-7,resolve));assert(resolves==2);
    cache.SelectScene("Chapter01_Lighthouse");assert(cache.IsPostProcess(17,resolve));assert(resolves==2);
    cache.SelectScene("Chapter02_Island");assert(cache.IsPostProcess(17,resolve));assert(resolves==3);
    unsigned retry{};
    assert(!cache.IsPostProcess(29,[&](int){++retry;return Purpose::Unknown;}));
    assert(cache.IsPostProcess(29,[&](int){++retry;return Purpose::PostProcess;}));assert(retry==2);
    // More collider IDs than cache slots must still be classified correctly.
    for(int id=100;id<1300;++id)assert(cache.IsPostProcess(id,[](int i){return i%2?Purpose::PostProcess:Purpose::Physical;})==bool(id%2));
    assert(!cache.IsPostProcess(0,resolve));

    const auto ignore=[](int id){return id==17||id==18;};NativeHit selected{};
    std::array hits{Wall(2,.06f),Wall(17,.02f),Wall(18,.025f),Wall(-8,.04f)};
    assert(NearestPhysical(hits,.07f,ignore,selected));assert(selected.colliderId==-8&&Near(selected.distance,.04f));
    assert(!NearestPhysical(std::span(hits).subspan(1,2),.07f,ignore,selected));
    assert(!NearestPhysical(hits,.03f,ignore,selected));
    std::array invalid{Wall(1,-.01f),Wall(0,.01f),Wall(2,.2f),Wall(3,.03f)};
    invalid[3].point.x=std::numeric_limits<float>::quiet_NaN();
    assert(!NearestPhysical(invalid,.07f,ignore,selected));
    std::array endpoint{Wall(1,.07f)};assert(NearestPhysical(endpoint,.07f,ignore,selected));

    // Replay the measured invisible Volume boundary without reducing the
    // 0.20m player radius. A second, physical wall still stops walking.
    Walking settings;const Vec3 start{-0.981336f,-2.663743f,5.30585f};
    const float eyeHeight=1.695876f,volumePlane=5.52615738f,wallPlane=6.52615738f;
    auto floor=[&](Vec3 ray,float distance,Hit& hit) {
        const float y=start.y-eyeHeight;hit={ray.y-y,{ray.x,y,ray.z},{0,1,0}};return hit.distance<=distance;
    };
    auto simulate=[&](bool filtering) {
        Vec3 at=start;
        for(unsigned frame=0;frame<60;++frame) {
            auto sweep=[&](Vec3 from,float radius,Vec3 direction,float maximum,Hit& hit) {
                if(direction.z<=0)return false;
                const float v=(volumePlane-from.z-radius)/direction.z,w=(wallPlane-from.z-radius)/direction.z;
                std::array candidates{Wall(17,v),Wall(2,w)};NativeHit native{};
                auto excluded=[&](int id){return filtering&&ignore(id);};
                if(!NearestPhysical(candidates,maximum,excluded,native))return false;
                hit={native.distance,from+direction*native.distance,native.normal};return true;
            };
            at=Walk(at,{0,0,.05f},eyeHeight,settings,sweep,floor);
        }
        return at;
    };
    const auto blocked=simulate(false),filtered=simulate(true);
    assert(Near(blocked.z,volumePlane-settings.radius-settings.skin));
    assert(Near(filtered.z,wallPlane-settings.radius-settings.skin));
    assert(filtered.z>blocked.z+.99f&&Near(filtered.y,start.y));
    std::printf("PASS per-scene collider cache, unknown retry, capacity fallback, unsorted multi-hit selection, invalid-hit rejection, endpoint collision; captured tunnel plane blocks at %.6f before filtering, crosses Volume and stops at real wall %.6f with unchanged radius.\n",blocked.z,filtered.z);
}
