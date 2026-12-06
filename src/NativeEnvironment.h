#pragma once
#include <cstdint>
namespace environment {
struct Key {uintptr_t camera{};int32_t scene{};uint64_t gameplayCamera{};bool operator==(const Key&)const=default;};
// Prime the actual native camera after loading/node changes before omitting its
// world render. Count completed stereo/native/UI frames, never elapsed time.
class Warmup {
    Key key{};bool initialized{};unsigned requested=3,remaining{};uint64_t completedFrame=UINT64_MAX;
public:
    explicit Warmup(unsigned frames=3):requested(frames){}
    bool Observe(Key next){if(!next.camera)return false;if(initialized&&key==next)return false;key=next;initialized=true;remaining=requested;completedFrame=UINT64_MAX;return true;}
    bool NeedsNative()const{return initialized&&remaining>0;}
    unsigned Remaining()const{return remaining;}
    void Invalidate(){initialized=false;remaining=0;completedFrame=UINT64_MAX;}
    bool Complete(Key current,uint64_t frame,bool nativeRendered,bool pairComplete,bool uiReady){
        if(!initialized||key!=current||!remaining||completedFrame==frame||!nativeRendered||!pairComplete||!uiReady)return false;
        completedFrame=frame;return --remaining==0;
    }
};
}
