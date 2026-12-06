#include "SharedVisibility.h"
#include "CommonLayerDistances.h"
#include <limits>
#include <cassert>
#include <cstdio>
int main(){
    using namespace visibility;std::array<uint8_t,ParameterSize> original{},common{},a{},b{};
    for(size_t i=0;i<ParameterSize;++i){original[i]=(uint8_t)(i*31+7);common[i]=(uint8_t)(i*13+3);}a=original;
    assert(CommonGeometry(a.data(),a.size(),common.data(),common.size()));
    for(size_t i=0;i<ParameterSize;++i){bool spatial=(i>=4&&i<196)||(i>=348&&i<424)||(i>=1440&&i<1568);size_t p=i-shadowcull::PropertyOffset;bool props=i>=440&&i<1432;bool preserved=(p>=624&&p<628)||(p>=968&&p<984);assert(a[i]==(spatial||(props&&!preserved)?common[i]:original[i]));}
    auto invalid=original;assert(!CommonGeometry(invalid.data(),invalid.size()-1,common.data(),common.size()));assert(invalid==original);
    {
        std::array<uint8_t,ParameterSize> left{},right{},shared{};
        auto put=[]<class T>(auto& data,size_t offset,T value){memcpy(data.data()+offset,&value,sizeof(value));};
        for(auto* data:{&left,&right,&shared}){put(*data,192,6);put(*data,112,0.f);put(*data,116,0.f);put(*data,120,-1.f);put(*data,124,53.304229736328125f);}
        for(unsigned i=0;i<32;++i){put(left,216+i*4,52.3042106628418f);put(right,216+i*4,52.30421447753906f);put(shared,216+i*4,53.304229736328125f);}
        const auto initial=left;
        assert(!Equivalent(left.data(),right.data()));
        assert(CommonLayerDistances(left.data(),left.size(),shared.data(),shared.size())==LayerDistances::Applied);
        assert(CommonLayerDistances(right.data(),right.size(),shared.data(),shared.size())==LayerDistances::Applied);
        assert(Equivalent(left.data(),right.data()));
        assert(CommonLayerDistances(left.data(),left.size(),shared.data(),shared.size())==LayerDistances::AlreadyCommon);
        for(size_t i=0;i<ParameterSize;++i)assert(left[i]==(i>=216&&i<344?shared[i]:initial[i]));
        uintptr_t result[2]{0x1234,0x5678},out[2]{};PairCache cache;cache.Reset(1);cache.Store(left.data(),42,0,result);
        assert(cache.Try(right.data(),42,1,out)&&!memcmp(result,out,sizeof(result)));
        for(unsigned condition=0;condition<14;++condition){
            auto d=initial,s=shared;
            switch(condition){
                case 0:put(d,shadowcull::PropertyOffset+836,10.f);break;
                case 1:put(s,shadowcull::PropertyOffset+836,10.f);break;
                case 2:put(d,shadowcull::PropertyOffset+964,1);break;
                case 3:put(d,216+4,51.f);break;
                case 4:put(s,216+4,52.f);break;
                case 5:put(d,216,std::numeric_limits<float>::quiet_NaN());break;
                case 6:put(s,124,std::numeric_limits<float>::infinity());break;
                case 7:put(d,32,1.f);break;
                case 8:put(d,192,5);break;
                case 9:put(s,120,-2.f);break;
                case 10:put(d,0,1);break;
                case 11:put(s,shadowcull::PropertyOffset+964,1);break;
                case 12:put(s,shadowcull::PropertyOffset+836,std::numeric_limits<float>::quiet_NaN());break;
                case 13:put(s,124,52.f);break;
            }
            const auto prior=d;assert(CommonLayerDistances(d.data(),d.size(),s.data(),s.size())==LayerDistances::Declined&&d==prior);
        }
        auto inward=initial,s=shared;for(unsigned i=0;i<32;++i)put(inward,216+i*4,54.f);
        const auto prior=inward;assert(CommonLayerDistances(inward.data(),inward.size(),s.data(),s.size())==LayerDistances::Declined&&inward==prior);
        auto shortInput=initial;assert(CommonLayerDistances(shortInput.data(),shortInput.size()-1,shared.data(),shared.size())==LayerDistances::Declined&&shortInput==initial);
    }
    b=a;for(size_t i=208;i<216;++i)b[i]^=0x5a;for(size_t i=1416;i<1420;++i)b[i]^=0xa5;assert(Equivalent(a.data(),b.data()));
    auto padded=b;for(size_t i=1577;i<1580;++i)padded[i]^=0x6d;
    assert(!Equivalent(a.data(),padded.data(),false)&&Equivalent(a.data(),padded.data(),true));
    for(size_t byte=0;byte<ParameterSize;++byte){auto changed=b;changed[byte]^=1;bool identity=(byte>=208&&byte<216)||(byte>=1416&&byte<1420);bool alignment=byte>=1577&&byte<1580;assert(Equivalent(a.data(),changed.data(),true)==(identity||alignment));}
    uintptr_t result[2]{0x12345678,0xabcdef},output[2]{};
    for(int first:{0,1}){
        PairCache cache;cache.Reset(1,false);cache.Store(a.data(),42,first,result);
        assert(!cache.Try(padded.data(),42,1-first,output)&&cache.paddingDeclined==1&&cache.fieldDeclined==0);
        cache.Reset(1,true);cache.Store(a.data(),42,first,result);
        auto actualChange=padded;actualChange[1576]^=1;assert(!cache.Try(actualChange.data(),42,1-first,output)&&cache.fieldDeclined==1&&cache.lastField==1576);
        assert(!cache.Try(padded.data(),43,1-first,output));
        assert(cache.Try(padded.data(),42,1-first,output)&&!memcmp(result,output,sizeof(result))&&cache.paddingReused==1);
        assert(!cache.Try(padded.data(),42,1-first,output));cache.Reset(1,true);assert(!cache.Try(padded.data(),42,1-first,output));
        cache.ClearStats();assert(!cache.paddingDeclined&&!cache.paddingReused&&!cache.fieldDeclined&&cache.lastField==UINT32_MAX);
    }
    for(int first:{0,1}){
        PairCache cache;assert(!cache.Try(b.data(),42,1-first,output));cache.Store(a.data(),42,first,result);assert(cache.HasResult());
        assert(!cache.Try(a.data(),42,first,output));assert(!cache.Try(b.data(),43,1-first,output));
        for(size_t field:{0u,196u,200u,216u,432u,1064u,1412u,1568u,1572u,1580u}){auto changed=b;changed[field]^=1;assert(!cache.Try(changed.data(),42,1-first,output));}
        assert(cache.Try(b.data(),42,1-first,output));assert(!memcmp(result,output,sizeof(result)));assert(!cache.Try(b.data(),42,1-first,output));cache.Reset();assert(!cache.Try(b.data(),42,1-first,output));
        uintptr_t empty[2]{};cache.Store(a.data(),42,first,empty);assert(!cache.HasResult());
    }
    for(int first:{0,1}){
        auto phaseB=a,rightB=b;phaseB[432]^=4;rightB[432]^=4;uintptr_t secondResult[2]{0x77777777,0x88888888};
        PairCache passes;passes.Store(a.data(),42,first,result);passes.Store(phaseB.data(),42,first,secondResult);
        assert(!passes.Try(phaseB.data(),42,first,output));assert(!passes.Try(rightB.data(),43,1-first,output));
        assert(passes.Try(rightB.data(),42,1-first,output)&&!memcmp(secondResult,output,sizeof(output)));
        assert(passes.Try(b.data(),42,1-first,output)&&!memcmp(result,output,sizeof(output)));
        assert(!passes.Try(rightB.data(),42,1-first,output)&&!passes.Try(b.data(),42,1-first,output));
        passes.Reset();assert(!passes.Try(b.data(),42,1-first,output));
        // Repeated calls with the same policy retain distinct native results,
        // each available exactly once to the other eye, in native result order.
        passes.Store(a.data(),42,first,result);passes.Store(a.data(),42,first,secondResult);
        assert(passes.Try(b.data(),42,1-first,output)&&!memcmp(result,output,sizeof(output)));
        assert(passes.Try(b.data(),42,1-first,output)&&!memcmp(secondResult,output,sizeof(output)));assert(!passes.Try(b.data(),42,1-first,output));
        passes.Reset(1);passes.Store(a.data(),42,first,result);assert(!passes.CanStore());passes.Store(phaseB.data(),42,first,secondResult);assert(!passes.Try(rightB.data(),42,1-first,output));assert(passes.Try(b.data(),42,1-first,output));
        passes.Reset();for(unsigned i=0;i<8;++i)passes.Store(a.data(),42,first,result);assert(!passes.CanStore());passes.Store(phaseB.data(),42,first,secondResult);assert(!passes.Try(rightB.data(),42,1-first,output));
    }
    puts("Shared visibility policy/identity/context/pair guards and bounded per-pass reuse, both eye orders, repeated policies, wrong contexts and legacy single-result mode passed.");
}
