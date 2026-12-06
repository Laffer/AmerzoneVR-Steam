#pragma once
#include "ShadowProperties.h"
#include <cmath>

namespace visibility {
enum class LayerDistances {Declined,AlreadyCommon,Applied};
// Match the existing shared CPU frustum. Only the default planar policy is
// eligible: all Camera layer distances are zero, spherical culling is off,
// native layer far distances are uniform, and the common far array is exactly
// its normalized far-plane distance. Custom policies keep their original data.
inline LayerDistances CommonLayerDistances(void* destination,size_t bytes,const void* source,size_t sourceBytes){
    if(!destination||!source||bytes!=shadowcull::ParameterSize||sourceBytes!=shadowcull::ParameterSize)return LayerDistances::Declined;
    auto d=static_cast<uint8_t*>(destination);auto s=static_cast<const uint8_t*>(source);
    auto read=[]<class T>(const uint8_t* p,size_t offset){T value{};memcpy(&value,p+offset,sizeof(value));return value;};
    if(read.template operator()<int>(d,0)||read.template operator()<int>(s,0)||
       read.template operator()<int>(d,192)!=6||read.template operator()<int>(s,192)!=6)return LayerDistances::Declined;
    constexpr size_t props=shadowcull::PropertyOffset;
    if(read.template operator()<int>(d,props+964)||read.template operator()<int>(s,props+964))return LayerDistances::Declined;
    for(unsigned i=0;i<32;++i)if(read.template operator()<float>(d,props+836+i*4)!=0||read.template operator()<float>(s,props+836+i*4)!=0)return LayerDistances::Declined;
    // Both eyes already use these exact common planes via CommonGeometry.
    if(memcmp(d+32,s+32,96))return LayerDistances::Declined;
    const float far=read.template operator()<float>(s,124),old=read.template operator()<float>(d,216);
    if(!std::isfinite(far)||!std::isfinite(old))return LayerDistances::Declined;
    float norm=0;
    for(unsigned i=0;i<3;++i){const float n=read.template operator()<float>(s,112+i*4);if(!std::isfinite(n))return LayerDistances::Declined;norm+=n*n;}
    if(std::abs(norm-1.f)>0.0001f)return LayerDistances::Declined;
    // With equal inward plane normals, increasing D only expands n.x + D >=0.
    // No original layer limit is moved inward or replaced by an infinite plane.
    if(far<old)return LayerDistances::Declined;
    for(unsigned i=0;i<32;++i)if(read.template operator()<float>(d,216+i*4)!=old||read.template operator()<float>(s,216+i*4)!=far)return LayerDistances::Declined;
    if(!memcmp(d+216,s+216,128))return LayerDistances::AlreadyCommon;
    memcpy(d+216,s+216,128);return LayerDistances::Applied;
}
}
