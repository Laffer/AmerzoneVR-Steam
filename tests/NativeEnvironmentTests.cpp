#include "NativeEnvironment.h"
#include <cassert>
#include <cstdio>
int main(){
    using namespace environment;Warmup gate;Key menu{1,10,0},game{2,20,1};
    assert(!gate.NeedsNative());assert(!gate.Observe({}));assert(gate.Observe(menu)&&gate.NeedsNative());
    assert(!gate.Complete(menu,1,false,true,true));assert(!gate.Complete(menu,1,true,false,true));assert(!gate.Complete(menu,1,true,true,false));assert(gate.Remaining()==3);
    assert(!gate.Complete(menu,2,true,true,true)&&gate.Remaining()==2);assert(!gate.Complete(menu,2,true,true,true)&&gate.Remaining()==2);
    assert(!gate.Complete(menu,3,true,true,true));assert(gate.Complete(menu,4,true,true,true)&&!gate.NeedsNative());assert(!gate.Observe(menu));
    assert(gate.Observe(game)&&gate.Remaining()==3);assert(!gate.Complete(menu,5,true,true,true)&&gate.Remaining()==3);
    gate.Complete(game,6,true,true,true);gate.Complete(game,7,true,true,true);assert(gate.Complete(game,8,true,true,true));
    // The observed regression: the same persistent camera and ready UI pass
    // through different authored nodes. A new node must receive native renders.
    auto newNode=game;++newNode.gameplayCamera;assert(gate.Observe(newNode)&&gate.NeedsNative());assert(!gate.Observe(newNode));assert(gate.Remaining()==3);
    gate.Complete(newNode,9,true,true,true);gate.Complete(newNode,10,true,true,true);assert(gate.Complete(newNode,11,true,true,true));
    auto newScene=newNode;++newScene.scene;assert(gate.Observe(newScene)&&gate.NeedsNative());
    for(uint64_t frame=12;frame<100;++frame)gate.Complete(newScene,frame,false,true,true);assert(gate.Remaining()==3);
    Warmup legacy(0);assert(legacy.Observe(game)&&!legacy.NeedsNative());
    Warmup configured(5);configured.Observe(game);configured.Complete(game,1,true,true,true);assert(configured.Remaining()==4);
    configured.Invalidate();assert(!configured.NeedsNative());assert(configured.Observe(game)&&configured.Remaining()==5);
    legacy.Invalidate();assert(legacy.Observe(game)&&!legacy.NeedsNative());
    puts("Native environment priming waits for actual native/paired/UI completion, excludes duplicate/stale frames, and rearms for persistent-camera node/scene transitions.");
}
