#include "DecalPrepassPolicy.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
int main(){
    using decalprepass::CanUseAlphaOnly;
    assert(CanUseAlphaOnly(0,0,0,2225,2500,true,true));
    for(int projectors : {-1,1,4})assert(!CanUseAlphaOnly(projectors,0,0,2225,2500,true,true));
    // Never mistake a not-yet-prepared, invalid or populated list for empty.
    for(int status : {-2,-1,1,2}){
        assert(!CanUseAlphaOnly(0,status,0,2225,2500,true,true));
        assert(!CanUseAlphaOnly(0,0,status,2225,2500,true,true));
    }
    assert(!CanUseAlphaOnly(0,0,0,1000,2500,true,true)); // Native full prepass is untouched.
    assert(!CanUseAlphaOnly(0,0,0,2450,2500,true,true));
    assert(!CanUseAlphaOnly(0,0,0,2225,2499,true,true));
    assert(!CanUseAlphaOnly(0,0,0,2225,2500,false,true));
    assert(!CanUseAlphaOnly(0,0,0,2225,2500,true,false));
    puts("Empty decal proof, unknown-status fallback and native full-prepass/camera guards passed.");
}
