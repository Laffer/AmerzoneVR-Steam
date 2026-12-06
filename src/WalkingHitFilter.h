#pragma once
#include "GameplayMath.h"
#include <array>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>

namespace walkingphysics {
// Exact-build UnityEngine.RaycastHit, unboxed inside RaycastHit[].
struct NativeHit {
    Vec3 point;
    Vec3 normal;
    uint32_t face;
    float distance;
    float uv[2];
    int colliderId;
};
static_assert(sizeof(NativeHit)==44 && offsetof(NativeHit,colliderId)==40);
enum class Purpose { Unknown, Physical, PostProcess };

// Collider instance IDs are cached only within the current chapter. Unknown
// lookups remain solid and are retried; no managed objects are retained.
class ColliderCache {
public:
    void SelectScene(std::string_view value) {
        if(scene!=value){scene=value;entries={};}
    }
    template<class Resolve> bool IsPostProcess(int id,Resolve resolve) {
        if(!id)return false;
        size_t slot=(uint32_t(id)*2654435761u)&(entries.size()-1);
        for(size_t count=0;count<entries.size();++count) {
            auto& e=entries[slot];
            if(e.id==id)return e.purpose==Purpose::PostProcess;
            if(!e.id) {
                const auto purpose=resolve(id);
                if(purpose!=Purpose::Unknown)e={id,purpose};
                return purpose==Purpose::PostProcess;
            }
            slot=(slot+1)&(entries.size()-1);
        }
        return resolve(id)==Purpose::PostProcess;
    }
private:
    struct Entry {int id{};Purpose purpose{};};
    std::array<Entry,512> entries{};
    std::string scene;
};

inline bool Valid(const NativeHit& hit,float distance) {
    return hit.colliderId && hit.distance>=0 && hit.distance<=distance &&
        gameplaymath::Finite(hit.point) && gameplaymath::Finite(hit.normal);
}
// Multi-hit sphere queries are not sorted. Excluding a nonphysical nearest hit must still
// find any actual wall behind it, at the original radius and sweep distance.
template<class Ignore> bool NearestPhysical(std::span<const NativeHit> hits,float distance,
                                          Ignore ignore,NativeHit& result) {
    bool found=false;float nearest=distance;
    for(const auto& hit:hits) {
        if(!Valid(hit,distance)||(found&&hit.distance>=nearest)||ignore(hit.colliderId))continue;
        result=hit;nearest=hit.distance;found=true;
    }
    return found;
}
}
