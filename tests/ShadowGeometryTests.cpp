#include "StereoCulling.h"
#include "ShadowProperties.h"
#include <array>
#include <cassert>
#include <cstdio>
int main(){
    std::array<uint8_t,shadowcull::ParameterSize> original{},common{},destination{};for(size_t i=0;i<original.size();++i){original[i]=(uint8_t)(i*31+7);common[i]=(uint8_t)(i*13+3);}destination=original;
    assert(shadowcull::CopyGeometry(destination.data(),destination.size(),common.data(),common.size()));
    for(size_t i=0;i<destination.size();++i){size_t p=i-shadowcull::PropertyOffset;bool geometry=i>=shadowcull::PropertyOffset&&i<shadowcull::PropertyOffset+shadowcull::PropertySize;bool identity=(p>=624&&p<628)||(p>=968&&p<984);assert(destination[i]==(geometry&&!identity?common[i]:original[i]));}
    destination=original;assert(!shadowcull::CopyGeometry(destination.data(),destination.size()-8,common.data(),common.size()));assert(destination==original);
    for(float cant:{0.f,.04f})for(float separation:{.064f,.1f}){
        Quat yaw{0,std::sin(.3f),0,std::cos(.3f)},pitch{std::sin(.15f),0,0,std::cos(.15f)};Quat base=Mul(yaw,pitch);Vec3 center{-4.16f,-8.48f,164.13f};Vec3 positions[2]{center+Rotate(base,{-.5f*separation,0,0}),center+Rotate(base,{.5f*separation,0,0})};Quat rotations[2]{Mul(base,{0,std::sin(-cant*.5f),0,std::cos(cant*.5f)}),Mul(base,{0,std::sin(cant*.5f),0,std::cos(cant*.5f)})};float fovs[2][4]{{-.85f,.65f,.8f,-.7f},{-.65f,.85f,.8f,-.7f}};
        auto shared=stereocull::Build(positions,rotations,fovs,.03f,2600.f);assert(shared.valid);
        for(int eye=0;eye<2;++eye)for(float depth:{.03f,2600.f})for(int corner=0;corner<4;++corner){auto ray=Vec3{std::tan(fovs[eye][corner&1])*depth,std::tan(fovs[eye][corner&2?2:3])*depth,depth};auto world=positions[eye]+Rotate(rotations[eye],ray);float v[4]{world.x,world.y,world.z,1},clip[4]{};for(int r=0;r<4;++r)for(int c=0;c<4;++c)clip[r]+=shared.matrix.m[c*4+r]*v[c];assert(clip[3]>0);assert(std::abs(clip[0]/clip[3])<=1.002f&&std::abs(clip[1]/clip[3])<=1.002f);assert(clip[2]/clip[3]>=-1.002f&&clip[2]/clip[3]<=1.002f);}
    }
    puts("Shared frustum contains both eye frusta; eye identity, filters and unrelated culling data are preserved; wrong layouts rejected.");
}
