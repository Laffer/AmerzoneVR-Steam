#include "GameplayMath.h"
#include <cassert>
#include <cstdio>
#include <limits>
using namespace gameplaymath;
bool Near(float a,float b){return std::abs(a-b)<.0001f;}
int main(){
    Walking settings;unsigned wallQueries{},floorQueries{};
    auto walls=[&](Vec3 start,float radius,Vec3 direction,float maximum,Hit& hit){
        ++wallQueries;if(direction.x==0)return false;bool found=false;float nearest=maximum;
        for(float plane:{.3f,1.3f}){
            const float contact=plane+(direction.x<0?radius:-radius);
            const float distance=(contact-start.x)/direction.x;
            if(distance<0||distance>nearest)continue;
            nearest=distance;hit={distance,start+direction*distance,{direction.x<0?1.f:-1.f,0,0}};found=true;
        }return found;
    };
    auto floor=[&](Vec3 ray,float distance,Hit& hit){++floorQueries;hit={ray.y,{ray.x,0,ray.z},{0,1,0}};return hit.distance<=distance;};
    const Vec3 start{0,1.7f,0};const auto sprint=Movement({1,0},{},9,.05f);
    assert(Near(sprint.x,.45f));
    auto stopped=Walk(start,sprint,1.7f,settings,walls,floor);
    assert(Near(stopped.x,.08f)&&Near(stopped.y,start.y)&&wallQueries&&floorQueries);
    wallQueries=floorQueries=0;
    auto passed=Walk(stopped,sprint,1.7f,settings,walls,floor,true);
    assert(Near(passed.x,.53f)&&Near(passed.y,start.y)&&wallQueries==0&&floorQueries==0);
    // Release Ctrl without releasing movement: the very next step is checked.
    auto released=Walk(passed,{1,0,0},1.7f,settings,walls,floor,false);
    assert(Near(released.x,1.08f)&&Near(released.y,start.y)&&wallQueries&&floorQueries);
    wallQueries=floorQueries=0;
    auto reheld=Walk(released,sprint,1.7f,settings,walls,floor,true);
    assert(Near(reheld.x,1.53f)&&wallQueries==0&&floorQueries==0);
    auto reverse=Walk(reheld,{-1,0,0},1.7f,settings,walls,floor,false);
    assert(reverse.x>=1.519f&&reverse.x<reheld.x&&wallQueries&&floorQueries);
    // Bypass must work before initial ground is found, and when a missing floor
    // would otherwise reject a move. Its current Y is deliberately unchanged.
    auto missing=[&](Vec3,float,Hit&){++floorQueries;return false;};
    wallQueries=floorQueries=0;
    auto unsupported=Walk(start,{.2f,9,.1f},0,settings,walls,missing,true);
    assert(Near(unsupported.x,.2f)&&Near(unsupported.z,.1f)&&Near(unsupported.y,start.y));
    assert(wallQueries==0&&floorQueries==0);
    auto afterRelease=Walk(unsupported,{0,0,.1f},1.7f,settings,walls,missing,false);
    assert(Near(Length(afterRelease-unsupported),0)&&floorQueries>0);
    wallQueries=floorQueries=0;
    auto noInput=Walk(start,{},1.7f,settings,walls,floor,true);
    assert(Near(Length(noInput-start),0)&&wallQueries==0&&floorQueries==0);
    // The existing neutral/focus/menu gate still controls the displacement.
    NeutralGate input;
    auto gated=Movement(input.Filter({1,0},false),{},9,.05f);
    assert(Near(Length(Walk(start,gated,0,settings,walls,missing,true)-start),0));
    assert(Near(input.Filter({1,0},true).x,0));input.Filter({},true);assert(Near(input.Filter({1,0},true).x,1));
    const float nan=std::numeric_limits<float>::quiet_NaN(),large=std::numeric_limits<float>::max();
    auto invalid=Walk(start,{nan,0,0},0,settings,walls,missing,true);assert(Near(Length(invalid-start),0));
    Vec3 extreme{large,1,0};auto overflow=Walk(extreme,{large,0,0},0,settings,walls,missing,true);assert(overflow.x==large&&Finite(overflow));
    puts("PASS held collision bypass crosses walls at fixed height with zero wall/floor calls, release immediately restores wall/floor checks while moving, re-hold works, missing initial floor is bypassed, Shift speed/neutral gating and invalid motion guards retained.");
}
