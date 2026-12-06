#pragma once
// Rejected Stage36 research only; excluded from the active renderer.
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace decalreceiver {
struct Bounds {
    std::array<float,3> minimum{},maximum{};bool valid{};unsigned spheres{};
    bool Include(float x,float y,float z,float radius=0){
        if(!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(z)||!std::isfinite(radius)||radius<0)return false;
        const float p[]{x,y,z};
        for(int i=0;i<3;++i){
            if(!std::isfinite(p[i]-radius)||!std::isfinite(p[i]+radius))return false;
            if(!valid){minimum[i]=p[i]-radius;maximum[i]=p[i]+radius;}
            else{minimum[i]=std::min(minimum[i],p[i]-radius);maximum[i]=std::max(maximum[i],p[i]+radius);}
        }
        valid=true;return true;
    }
    bool Sphere(float x,float y,float z,float radius){if(radius<=0||!Include(x,y,z,radius))return false;++spheres;return true;}
    bool Supported()const{
        if(!valid||!spheres||spheres>64)return false;
        for(int i=0;i<3;++i)if(!std::isfinite(minimum[i])||!std::isfinite(maximum[i])||maximum[i]-minimum[i]>128)return false;
        return true;
    }
};
struct Plane {float x,y,z,distance;};
inline bool Parameters(void* params,size_t bytes,const Bounds& bounds){
    if(!params||bytes!=1584||!bounds.Supported())return false;
    constexpr float pad=.10f;
    const Plane planes[]{
        {1,0,0,-bounds.minimum[0]+pad},{-1,0,0,bounds.maximum[0]+pad},
        {0,1,0,-bounds.minimum[1]+pad},{0,-1,0,bounds.maximum[1]+pad},
        {0,0,1,-bounds.minimum[2]+pad},{0,0,-1,bounds.maximum[2]+pad}};
    auto p=static_cast<uint8_t*>(params);memcpy(p+32,planes,sizeof(planes));
    const int count=6;memcpy(p+192,&count,sizeof(count));
    uint32_t options{};memcpy(&options,p+432,sizeof(options));
    // Geometry-only query. Explicit box planes include foreground occluders;
    // do not use portal occlusion with this custom non-perspective frustum.
    options&=~uint32_t(2|4|8|16|32|64);memcpy(p+432,&options,sizeof(options));
    return true;
}
}
