#pragma once
#include "MenuStatsModel.h"
#include <d3d11.h>
#include <wrl/client.h>
#include <array>
namespace menustats {
class GpuTimer {
    template<class T>using Com=Microsoft::WRL::ComPtr<T>;
    struct Slot {Com<ID3D11Query> disjoint,begin,end;uint64_t epoch{};uint32_t pair{};bool pending{},ended{},valid{};};
    std::array<Slot,16> slots;
    Com<ID3D11Device> device;Com<ID3D11DeviceContext> context;
    int active=-1;unsigned next{},outstanding{};bool attempted{},ready{};
    bool Create(){
        if(attempted)return ready;attempted=true;if(!device||!context)return false;
        for(auto& slot:slots){D3D11_QUERY_DESC desc{D3D11_QUERY_TIMESTAMP_DISJOINT,0};
            if(FAILED(device->CreateQuery(&desc,&slot.disjoint)))return false;
            desc.Query=D3D11_QUERY_TIMESTAMP;if(FAILED(device->CreateQuery(&desc,&slot.begin))||FAILED(device->CreateQuery(&desc,&slot.end)))return false;
        }return ready=true;
    }
public:
    void Graphics(ID3D11Device* d,ID3D11DeviceContext* c){if(device.Get()!=d){*this={};device=d;context=c;}}
    bool Pending()const{return outstanding!=0;}
    bool Begin(uint32_t pair,uint64_t epoch){
        if(!Create())return false;
        if(active>=0)End(slots[active].pair,false);
        for(unsigned n=0;n<slots.size();++n){const auto index=next++%slots.size();auto& s=slots[index];if(s.pending)continue;
            s.epoch=epoch;s.pair=pair;s.pending=true;s.ended=false;s.valid=true;active=int(index);++outstanding;
            context->Begin(s.disjoint.Get());context->End(s.begin.Get());return true;
        }return false;
    }
    void End(uint32_t pair,bool valid){
        if(active<0)return;auto& slot=slots[active];slot.valid=valid&&slot.pair==pair;
        context->End(slot.end.Get());context->End(slot.disjoint.Get());slot.ended=true;active=-1;
    }
    template<class Result>void Poll(Result result){
        if(!context||!Pending())return;
        for(auto& slot:slots)if(slot.pending&&slot.ended){
            D3D11_QUERY_DATA_TIMESTAMP_DISJOINT d{};uint64_t begin{},end{};
            const auto a=context->GetData(slot.disjoint.Get(),&d,sizeof(d),D3D11_ASYNC_GETDATA_DONOTFLUSH);
            if(a==S_FALSE)continue;
            const auto b=context->GetData(slot.begin.Get(),&begin,sizeof(begin),D3D11_ASYNC_GETDATA_DONOTFLUSH);
            const auto c=context->GetData(slot.end.Get(),&end,sizeof(end),D3D11_ASYNC_GETDATA_DONOTFLUSH);
            if(b==S_FALSE||c==S_FALSE)continue;
            double ms{};if(slot.valid&&a==S_OK&&b==S_OK&&c==S_OK&&TimestampMilliseconds(begin,end,d.Frequency,d.Disjoint!=FALSE,ms))result(slot.pair,slot.epoch,ms);
            slot.pending=false;--outstanding;
        }
    }
};
}
