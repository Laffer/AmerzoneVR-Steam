#include "GcPacingPolicy.h"
#include <cassert>
#include <cstdio>

namespace {uint64_t slice=3'000'000;bool incremental=true;unsigned writes{};
bool Enabled(){return incremental;}uint64_t Read(){return slice;}void Write(uint64_t value){slice=value;++writes;}}
int main(){
    using namespace gcpacing;
    // Recorded Amerzone counter shape: wrapped unmanaged counters cancel. The
    // native signed clamp also tolerates frees/finalizer accounting overflows.
    assert(AdjustedAllocation(2'205'680,0,0,0,0,UINT64_MAX-2'214'319,UINT64_MAX-2'214'319)==2'205'680);
    assert(AdjustedAllocation(800,0,900,0,0,0,0)==100);
    assert(AdjustedAllocation(800,1000,0,0,50,0,0)==850);
    Pressure pressure{182,45'396'614,2'205'680,true,false,false,false};
    assert(!pressure.NearDue(UINT64_MAX));
    pressure.allocated=pressure.threshold-3*1024*1024;assert(pressure.NearDue(UINT64_MAX));
    assert(!pressure.NearDue(182));
    for(unsigned reason=0;reason<4;++reason){auto blocked=pressure;if(reason==0)blocked.valid=false;if(reason==1)blocked.busy=true;if(reason==2)blocked.manual=true;if(reason==3)blocked.heapPressure=true;assert(!blocked.NearDue(UINT64_MAX));}
    auto invalid=pressure;invalid.threshold=0;assert(!invalid.NearDue(UINT64_MAX));invalid=pressure;invalid.generation=0;assert(!invalid.NearDue(UINT64_MAX));
    Forecast forecast;constexpr uint64_t period=11'111'111;
    uint64_t wake=100'000'000,display=200'000'000;
    for(unsigned i=0;i<3;++i){forecast.Observe(wake-5'000'000,wake,display,period,true);if(i<2)assert(!forecast.Budget(wake+6'000'000));wake+=period;display+=period;}
    wake-=period;display-=period;
    assert(forecast.Budget(wake+6'000'000)==4'000'000);
    assert(!forecast.Budget(wake+7'000'000)); // No borrowing from rendering/deadline.
    assert(!forecast.Budget(wake-1));
    assert(!forecast.Budget(wake+period));
    assert(3'434'000<forecast.Budget(wake+6'000'000)); // Observed pause fits the accepted slot.
    forecast.Observe(wake+period-5'000'000,wake+period,display+period,period,false);assert(!forecast.Budget(wake+period));
    forecast.Reset();for(unsigned i=0;i<3;++i){wake+=period;display+=period;forecast.Observe(wake-2'000'000,wake,display,period,true);}assert(!forecast.Budget(wake+6'000'000));
    forecast.Observe(wake+period,wake+period+6'000'000,display+period,period,true);assert(!forecast.Budget(wake+period+6'000'001));
    forecast.Reset();assert(!forecast.Budget(wake)); // Mode/scene comparison must rewarm cadence.
    SliceApi api{&Enabled,&Read,&Write};
    {SliceScope scope(api,3'200'000);assert(slice==3'000'000&&writes==0);}
    {SliceScope scope(api,2'200'000);assert(slice==2'200'000);}assert(slice==3'000'000&&writes==2);
    try {SliceScope scope(api,2'000'000);assert(slice==2'000'000);throw 7;}catch(int value){assert(value==7);}assert(slice==3'000'000);
    {SliceScope scope(api,2'000'000);slice=1'500'000;}assert(slice==1'500'000); // Preserve an external change.
    incremental=false;{SliceScope scope(api,1'000'000);assert(slice==1'500'000);}
    puts("PASS: exact native pressure arithmetic; near-due/once-per-generation eligibility; focused steady-wait budget boundaries; late/inactive/reset rejection; scoped time limit restoration and external-change preservation.");
}
