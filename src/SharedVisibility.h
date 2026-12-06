#pragma once
#include "ShadowProperties.h"
#include <array>
#include <cstdint>
#include <cstring>
namespace visibility {
inline constexpr size_t ParameterSize=shadowcull::ParameterSize,ResultSize=16;
// Exact Unity 2022.3.49f1 unboxed layout. Keep masks, layer distances,
// occlusion policy, renderer counts and per-camera identity from the real eye.
inline bool CommonGeometry(void* destination,size_t bytes,const void* common,size_t commonBytes){
    if(!shadowcull::CopyGeometry(destination,bytes,common,commonBytes))return false;
    auto d=(uint8_t*)destination;auto s=(const uint8_t*)common;
    memcpy(d+4,s+4,192);       // LOD, ten culling planes and plane count.
    memcpy(d+348,s+348,76);   // Culling matrix and origin.
    memcpy(d+1440,s+1440,128);// Stereo matrices; preserve native separation.
    return true;
}
inline constexpr size_t PaddingBegin=1577,PaddingEnd=1580;
inline bool Equivalent(const void* a,const void* b,bool ignorePadding=false){
    auto x=(const uint8_t*)a,y=(const uint8_t*)b;
    // Only ViewID and CameraProperties.coreCameraValues.instanceID differ by
    // identity. Every policy byte and all geometry must otherwise match.
    if(memcmp(x,y,208)||memcmp(x+216,y+216,1200))return false;
    // Validated Boolean1576 + alignment bytes1577..1579 + Int32 at1580.
    return ignorePadding?(!memcmp(x+1420,y+1420,PaddingBegin-1420)&&!memcmp(x+PaddingEnd,y+PaddingEnd,ParameterSize-PaddingEnd)):
        !memcmp(x+1420,y+1420,ParameterSize-1420);
}
class PairCache {
    struct Entry {std::array<uint8_t,ParameterSize> parameters{};std::array<uint8_t,ResultSize> result{};uintptr_t context{};int eye=-1;bool reused{};};
    std::array<Entry,8> entries{};unsigned count{},limit=8;bool ignorePadding{};
public:
    uint64_t paddingDeclined{},paddingReused{},fieldDeclined{};unsigned lastField=UINT32_MAX;
    bool HasResult()const{return count!=0;}
    bool CanStore()const{return count<limit;}
    bool HasOtherEye(int eye)const{for(unsigned i=0;i<count;++i)if(entries[i].eye!=eye)return true;return false;}
    void Reset(unsigned capacity=8,bool normalizePadding=false){count=0;limit=capacity>=1&&capacity<=8?capacity:8;ignorePadding=normalizePadding;}
    void ClearStats(){paddingDeclined=paddingReused=fieldDeclined=0;lastField=UINT32_MAX;}
    void Store(const void* params,uintptr_t ctx,int eye,const void* value){
        if(!CanStore()||!params||!ctx||eye<0||eye>1||!value)return;uintptr_t pointer{};memcpy(&pointer,value,sizeof(pointer));if(!pointer)return;
        auto& entry=entries[count++];memcpy(entry.parameters.data(),params,ParameterSize);memcpy(entry.result.data(),value,ResultSize);entry.context=ctx;entry.eye=eye;entry.reused=false;
    }
    bool Try(const void* params,uintptr_t ctx,int eye,void* output){
        if(!params||!output||eye<0||eye>1)return false;
        for(unsigned i=0;i<count;++i){auto& entry=entries[i];if(entry.reused||entry.eye==eye||ctx!=entry.context)continue;
            if(!Equivalent(params,entry.parameters.data(),ignorePadding)){
                if(Equivalent(params,entry.parameters.data(),true))++paddingDeclined;
                else{++fieldDeclined;auto a=static_cast<const uint8_t*>(params);const auto* b=entry.parameters.data();for(unsigned p=0;p<ParameterSize;++p){if((p>=208&&p<216)||(p>=1416&&p<1420)||(p>=PaddingBegin&&p<PaddingEnd))continue;if(a[p]!=b[p]){lastField=p;break;}}}
                continue;
            }
            if(ignorePadding&&!Equivalent(params,entry.parameters.data(),false))++paddingReused;
            memcpy(output,entry.result.data(),ResultSize);entry.reused=true;return true;
        }return false;
    }
};
}
