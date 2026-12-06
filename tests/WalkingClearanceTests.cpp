#include "WalkingGeometry.h"
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
using namespace gameplaymath;
struct Triangle {Vec3 a,b,c;uint32_t flags;};
int main(){
    auto file=std::filesystem::temp_directory_path()/"AmerzoneWalkingClearance72.azwalk";
    Triangle triangles[]{
        {{-4,0,-4},{-4,0,4},{4,0,4},1},{{-4,0,-4},{4,0,4},{4,0,-4},1},
        {{-.16f,0,0},{-.16f,2,0},{-.16f,2,2},2},{{-.16f,0,0},{-.16f,2,2},{-.16f,0,2},2},
        {{.16f,0,0},{.16f,2,0},{.16f,2,2},2},{{.16f,0,0},{.16f,2,2},{.16f,0,2},2}};
    {std::ofstream out(file,std::ios::binary);out.write("AZWALK1\0",8);uint32_t count=6;out.write(reinterpret_cast<char*>(&count),4);out.write(reinterpret_cast<char*>(triangles),sizeof(triangles));}
    gameplay::WalkingGeometry geometry;assert(geometry.Load(file));std::filesystem::remove(file);
    auto sweep=[&](Vec3 start,float radius,Vec3 direction,float distance,Hit& hit){return geometry.Sweep(start,radius,direction,distance,hit);};
    auto floor=[&](Vec3 start,float distance,Hit& hit){return geometry.Floor(start,distance,{-.5f,.35f},.6427876f,hit);};
    auto corridor=[&](float radius){Walking settings;settings.radius=radius;Vec3 at{0,1.7f,-.5f};for(int frame=0;frame<30;++frame)at=Walk(at,{0,0,.05f},1.7f,settings,sweep,floor);return at;};
    const auto wide=corridor(.2f),narrow=corridor(.14f);
    assert(wide.z<0&&narrow.z>.95f&&std::abs(narrow.x)<.001f&&std::abs(narrow.y-1.7f)<.001f);
    // The narrower body must still stop when pushing sideways into tunnel walls.
    Walking settings;settings.radius=.14f;
    auto side=Walk({0,1.7f,1},{.45f,0,0},1.7f,settings,sweep,floor);assert(side.x<=.021f&&side.x>=-.001f);
    auto noWalls=[](Vec3,float,Vec3,float,Hit&){return false;};
    auto seam=[](Vec3 ray,float distance,Hit& hit){if(std::abs(ray.x)<.02f)return false;hit={ray.y,{ray.x,0,ray.z},{0,1,0}};return hit.distance<=distance;};
    Vec3 start{-.05f,1.7f,0};settings.floorFootprint=false;
    auto stopped=Walk(start,{.05f,0,0},1.7f,settings,noWalls,seam);assert(stopped.x==start.x);
    settings.floorFootprint=true;auto across=Walk(start,{.05f,0,0},1.7f,settings,noWalls,seam);assert(std::abs(across.x)<.001f&&std::abs(across.y-1.7f)<.001f);
    auto gap=[](Vec3 ray,float,Hit& hit){if(ray.x>-.1f)return false;hit={ray.y,{ray.x,0,ray.z},{0,1,0}};return true;};
    auto ledge=Walk(start,{.2f,0,0},1.7f,settings,noWalls,gap);assert(ledge.x==start.x);
    auto drop=[](Vec3 ray,float,Hit& hit){hit={ray.y+2,{ray.x,-2,ray.z},{0,1,0}};return true;};
    assert(Walk(start,{.05f,0,0},1.7f,settings,noWalls,drop).x==start.x);
    std::printf("PASS actual BVH:40cm body blocks at32cm doorway,28cm body clears;9m/s swept wall retained;4cm floor seam supported, larger gap and unsafe drop rejected. WideZ=%.4f narrowZ=%.4f\n",wide.z,narrow.z);
}
