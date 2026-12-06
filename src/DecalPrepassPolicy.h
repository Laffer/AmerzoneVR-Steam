#pragma once
#include <cstdint>
namespace decalprepass {
// Unity RendererListStatus: processing=-1, invalid=-2, empty=0, populated=1.
// No previous-frame results or waits are used to authorize a narrower prepass.
inline bool CanUseAlphaOnly(int projectors,int meshStatus,int vfxStatus,
    int lowerQueue,int upperQueue,bool sameCamera,bool validLists) {
    return projectors==0 && meshStatus==0 && vfxStatus==0 &&
        lowerQueue==2225 && upperQueue==2500 && sameCamera && validLists;
}
}
