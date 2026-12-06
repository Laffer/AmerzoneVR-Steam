#include "GameplayMath.h"
#include <cassert>
#include <cstdio>
using namespace gameplaymath;
bool Near(float a,float b){return std::abs(a-b)<.0001f;}
int main(){
    ZoomState zoom;assert(Near(zoom.Update(false,30,60),1));assert(Near(zoom.Update(true,60,30),2.1547005f));assert(zoom.Update(false,60,40)>1);assert(Near(zoom.Update(false,60,60),1));assert(!zoom.following);
    zoom={};assert(Near(zoom.Update(false,60,30),1));assert(Near(ZoomFactor(60,0),1));
    float factor=ZoomFactor(60,30);auto native=Projection(-.7984257f,.7984257f,.5235988f,-.5235988f,.03f,1000);auto zoomed=Projection(ZoomAngle(-.7984257f,factor),ZoomAngle(.7984257f,factor),ZoomAngle(.5235988f,factor),ZoomAngle(-.5235988f,factor),.03f,1000);assert(Near(zoomed.m[0]/native.m[0],factor)&&Near(zoomed.m[5]/native.m[5],factor));auto ui=UnzoomUI(zoomed,factor);assert(Near(ui.m[0],native.m[0])&&Near(ui.m[5],native.m[5]));assert(Near(ZoomAngle(-.8f,1),-.8f));
    assert(Near(Deadzone({.1f,0},.2f).x,0));assert(Near(Deadzone({1,0},.2f).x,1));assert(Near(Length(Movement(Combine({1,1},{1,1}),{},1,1)),.05f));
    NeutralGate gate;assert(Near(gate.Filter({0,1},false).y,0));assert(Near(gate.Filter({0,1},true).y,0));gate.Filter({},true);assert(Near(gate.Filter({0,1},true).y,1));gate.Filter({},false);assert(Near(gate.Filter({0,1},true).y,0));
    for(float angle:{0.f,1.5707963f,3.14159265f,-1.5707963f}){Quat yaw{0,std::sin(angle*.5f),0,std::cos(angle*.5f)};auto move=Movement({0,1},yaw,1,.01f);assert(Near(move.x,std::sin(angle)*.01f)&&Near(move.z,std::cos(angle)*.01f));auto strafe=Movement({1,0},yaw,1,.01f);assert(Near(strafe.x,std::cos(angle)*.01f)&&Near(strafe.z,-std::sin(angle)*.01f));}
    for(float native:{0.f,1.5707963f,-1.5707963f,3.14159265f})for(float head:{0.f,1.5707963f,-1.5707963f,3.14159265f}){
        Quat game{0,std::sin(native*.5f),0,std::cos(native*.5f)},relative{0,std::sin(head*.5f),0,std::cos(head*.5f)};
        for(bool headset:{false,true}){auto heading=WalkingHeading(game,relative,headset,true);auto move=Movement({0,1},heading,1,.01f);
            const float angle=native+(headset?head:0);assert(Near(move.x,std::sin(angle)*.01f)&&Near(move.z,std::cos(angle)*.01f)&&Near(move.y,0));}
        auto fallback=Movement({0,1},WalkingHeading(game,relative,true,false),1,.01f);assert(Near(fallback.x,std::sin(native)*.01f)&&Near(fallback.z,std::cos(native)*.01f));
    }
    auto noWalls=[](Vec3,float,Vec3,float,Hit&){return false;};auto flat=[](Vec3 start,float distance,Hit& h){h={start.y,{start.x,0,start.z},{0,1,0}};return h.distance<=distance;};Walking settings;Vec3 start{0,1.7f,0};
    auto moved=Walk(start,{.1f,0,.1f},1.7f,settings,noWalls,flat);assert(Near(moved.x,.1f)&&Near(moved.z,.1f)&&Near(moved.y,1.7f));
    auto edge=[](Vec3,float,Hit&){return false;};assert(Near(Length(Walk(start,{.1f,0,0},1.7f,settings,noWalls,edge)-start),0));
    auto step=[](Vec3 from,float,Hit& h){h={from.y-.25f,{from.x,.25f,from.z},{0,1,0}};return true;};assert(Near(Walk(start,{.1f,0,0},1.7f,settings,noWalls,step).y,1.95f));
    auto tooHigh=[](Vec3 from,float,Hit& h){h={from.y-.8f,{from.x,.8f,from.z},{0,1,0}};return true;};assert(Near(Length(Walk(start,{.1f,0,0},1.7f,settings,noWalls,tooHigh)-start),0));
    auto wall=[](Vec3 from,float radius,Vec3 direction,float maximum,Hit& h){if(direction.x<=0)return false;float d=(.3f-radius-from.x)/direction.x;if(d<0||d>maximum)return false;h={d,from+direction*d,{-1,0,0}};return true;};auto slid=Walk(start,{.2f,0,.2f},1.7f,settings,wall,flat);assert(slid.x<.101f&&slid.z>.19f&&Near(slid.y,1.7f));
    auto sprintMove=Movement({1,0},{},9,.05f);assert(Near(sprintMove.x,.45f));auto sprintWall=Walk(start,sprintMove,1.7f,settings,wall,flat);assert(sprintWall.x>.079f&&sprintWall.x<.081f&&Near(sprintWall.y,1.7f));
    // Replay the floor at the blocked node and the lower tunnel below it.
    const Vec3 roomStart{1.039f, 9.7699f, -1.277f};
    const Hit roomFloor{1.8399f, {roomStart.x, 8.03f, roomStart.z}, {.006f, 1.f, 0.f}};
    const Hit tunnelFloor{9.6352f, {roomStart.x, .2347f, roomStart.z}, {0.f, 1.f, .020f}};
    const FloorRange roomRange{roomStart.y - 4.f, roomStart.y - .6f};
    assert(IsWalkableFloor(roomFloor, 12.f, settings.slopeCos, roomRange));
    assert(!IsWalkableFloor(tunnelFloor, 12.f, settings.slopeCos, roomRange));

    const float roomEyeHeight = roomStart.y - roomFloor.point.y;
    const FloorRange stepRange{roomFloor.point.y - settings.stepDown, roomFloor.point.y + settings.stepUp};
    const auto roomSurface = [&](Vec3 ray, float distance, Hit& floor) {
        const float y = roomFloor.point.y - (ray.x - roomStart.x) * roomFloor.normal.x;
        floor = {ray.y - y, {ray.x, y, ray.z}, roomFloor.normal};
        return IsWalkableFloor(floor, distance, settings.slopeCos, stepRange);
    };
    const auto roomStep = Walk(roomStart, {.1f, 0, .1f}, roomEyeHeight, settings, noWalls, roomSurface);
    assert(Near(roomStep.x, roomStart.x + .1f) && Near(roomStep.z, roomStart.z + .1f));
    assert(Near(roomStep.y, roomStart.y - .0006f));
    puts("Native zoom and release blend, UI zoom mapping, stick deadzone/neutral rearming, cardinal directions, bounded motion, floor/step/edge rejection, wall sliding and 9m/s swept-wall rejection passed.");
}
