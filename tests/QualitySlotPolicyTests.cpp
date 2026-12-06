#include "QualitySlotPolicy.h"
#include <array>
#include <cassert>
#include <cstdio>
int main(){
    using namespace graphics72;int a,b,c,customA,customB,foreign;
    std::array<void*,3> original{&a,&b,&c},slots=original;int active=0;
    auto set=[&](void* value){slots[active]=value;return true;};
    slots[0]=&customA;
    assert(RestoreOwnedSlot(slots[active],&customA,&a,set)==SlotRestore::Restored);
    active=1;slots[1]=&customB;
    assert(RestoreOwnedSlot(slots[active],&customB,&b,set)==SlotRestore::Restored);
    active=0;assert(slots==original&&slots[active]==&a);
    slots[0]=&foreign;assert(RestoreOwnedSlot(slots[0],&customA,&a,set)==SlotRestore::Foreign&&slots[0]==&foreign);
    slots[0]=&customA;
    assert(RestoreOwnedSlot(slots[0],&customA,&a,[](void*){return false;})==SlotRestore::Failed&&slots[0]==&customA);
    puts("PASS High-custom -> Medium-custom -> High restores each native slot before retirement; foreign asset and failed restore preserve ownership.");
}
