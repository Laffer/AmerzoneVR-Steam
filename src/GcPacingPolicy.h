#pragma once
#include <algorithm>
#include <bit>
#include <cstdint>

namespace gcpacing {
constexpr uint64_t MaximumSlotNs=4'000'000, MinimumSlotNs=3'800'000;
constexpr uint64_t WakeMarginNs=500'000, PreparationNs=800'000;
struct Pressure {
    uint64_t generation{},threshold{},allocated{};
    bool valid{},busy{},manual{},heapPressure{};
    bool NearDue(uint64_t lastStarted) const {
        if(!valid||!generation||generation==lastStarted||!threshold||busy||manual||heapPressure)return false;
        const auto lead=std::min<uint64_t>(threshold/4,3*1024*1024);
        return allocated>=threshold-lead;
    }
};
inline uint64_t AdjustedAllocation(uint64_t allocated,uint64_t dropped,uint64_t freed,
    uint64_t finalizerFreed,uint64_t finalized,uint64_t unmanaged,uint64_t previousUnmanaged) {
    const auto adjusted=std::bit_cast<int64_t>(allocated+dropped-freed+finalizerFreed-unmanaged+previousUnmanaged);
    const auto clamped=std::min(adjusted,std::bit_cast<int64_t>(allocated));
    return static_cast<uint64_t>(std::max(std::bit_cast<int64_t>(static_cast<uint64_t>(clamped)+finalized),static_cast<int64_t>(allocated>>3)));
}
struct Forecast {
    uint64_t wake{},wait{},display{},period{};
    unsigned stable{};
    void Reset(){*this={};}
    void Observe(uint64_t start,uint64_t end,uint64_t nextDisplay,uint64_t nextPeriod,bool renderable) {
        if(!renderable||!nextPeriod||nextPeriod>1'000'000'000||end<start||end-start>=nextPeriod){Reset();return;}
        const auto fits=[nextPeriod](uint64_t delta){return delta>=nextPeriod*4/5&&delta<=nextPeriod*6/5;};
        const bool same=period&&nextPeriod>=period*99/100&&nextPeriod<=period*101/100;
        stable=same&&end>=wake&&nextDisplay>=display&&fits(end-wake)&&fits(nextDisplay-display)?std::min(stable+1,3u):0;
        wake=end;wait=end-start;display=nextDisplay;period=nextPeriod;
    }
    uint64_t Budget(uint64_t now) const {
        if(stable<2||!wake||!wait||now<wake||now-wake>=period)return 0;
        const auto slack=std::min(period-(now-wake),wait);
        if(slack<MinimumSlotNs+WakeMarginNs)return 0;
        return std::min(MaximumSlotNs,slack-WakeMarginNs);
    }
};
struct SliceApi {bool(*incremental)(){};uint64_t(*read)(){};void(*write)(uint64_t){};};
class SliceScope {
    SliceApi api;uint64_t previous{},applied{};
public:
    SliceScope(SliceApi value,uint64_t requested):api(value){
        if(!requested||!api.incremental||!api.read||!api.write||!api.incremental())return;
        const auto current=api.read();if(!current||requested>=current)return;
        api.write(requested);if(api.read()==requested){previous=current;applied=requested;}
    }
    ~SliceScope(){if(applied&&api.read()==applied)api.write(previous);}
    SliceScope(const SliceScope&)=delete;SliceScope& operator=(const SliceScope&)=delete;
};
}
