#include "DlssCompletionGate.h"
#include <cassert>
#include <cstdio>
int main(){
    DlssCompletionGate<4> gate;
    assert(gate.Consume(101)); // Native frames do not require NGX work.
    assert(gate.Arm(1));assert(gate.Complete(1,0,true));assert(!gate.Consume(1)); // Never submit one eye.
    assert(!gate.Complete(1,1,true)); // Retired work cannot alter the pair.
    assert(gate.Arm(2));assert(gate.Complete(2,1,true));assert(gate.Complete(2,0,true));assert(gate.Consume(2));assert(!gate.Consume(2));
    assert(gate.Arm(3));assert(gate.Complete(3,0,true));assert(gate.Complete(3,1,false));assert(!gate.Consume(3)); // Failed output never submits.
    assert(gate.Arm(4));assert(gate.Complete(4,0,true));assert(gate.Complete(4,0,true));assert(gate.Complete(4,1,true));assert(!gate.Consume(4)); // Duplicate eye rejected.
    assert(gate.Arm(5));assert(!gate.Arm(9));assert(!gate.Complete(9,0,true));assert(!gate.Complete(5,-1,true));assert(!gate.Complete(5,2,true));assert(gate.Complete(5,0,true));assert(gate.Complete(5,1,true));assert(gate.Consume(5));
    assert(gate.Arm(9));assert(!gate.Complete(5,0,false));assert(gate.Complete(9,0,true));assert(gate.Complete(9,1,true));assert(gate.Consume(9)); // Ring reuse after retirement.
    assert(gate.Arm(6));assert(!gate.Consume(6));assert(gate.Consume(7)); // Missing callbacks fail; native fallback frame succeeds.
    std::puts("DLSS GPU completion gate passed: both eye orders, missing/failed/duplicate/late eyes, native fallback and bounded slot reuse.");
}
