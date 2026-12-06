#include "WalkingContextPolicy.h"
#include <cassert>
#include <cstdio>

int main() {
    using namespace walkingcontext;
    const Vec3 player{15.5115f,-9.1213f,164.1895f};
    const Vec3 origin{-4.16f,-8.481f,164.1321f};
    const Vec3 arrived{14.706f,-8.217f,164.737f};
    const Vec3 other{-5.675f,-8.144f,182.424f};
    assert(NodeDistance(player,origin,arrived,1) < 1.f);
    assert(!std::isfinite(NodeDistance(player,origin,other,1)));
    assert(!std::isfinite(NodeDistance(origin,origin,arrived,1)));
    auto upstairs = arrived; upstairs.y += 3.f;
    assert(!std::isfinite(NodeDistance(player,origin,upstairs,1)));
    // Hysteresis prevents switching back to the previous node while stationary
    // near the boundary between two interaction areas.
    assert(!std::isfinite(NodeDistance({1.1f,1.7f,0},{0,1.7f,0},{2,1.7f,0},1)));
    assert(std::isfinite(NodeDistance({1.4f,1.7f,0},{0,1.7f,0},{2,1.7f,0},1)));
    assert(!std::isfinite(NodeDistance(player,origin,arrived,0)));
    auto invalid = player; invalid.x = std::numeric_limits<float>::quiet_NaN();
    assert(!std::isfinite(NodeDistance(invalid,origin,arrived,1)));
    assert(NodeDistance(player*2,origin*2,arrived*2,2) < 2.f);

    RoutePermissions safe{true,true,true,true,true,true,true};
    assert(safe.Allowed());
    auto locked=safe; locked.enabled=false; assert(!locked.Allowed());
    auto invalidBranch=safe; invalidBranch.validBranch=false; assert(!invalidBranch.Allowed());
    auto stale=safe; stale.startsAtCurrent=false; assert(!stale.Allowed());
    auto unavailable=safe; unavailable.destinationAvailable=false; assert(!unavailable.Allowed());
    auto puzzle=safe; puzzle.panoramic=false; assert(!puzzle.Allowed());
    auto unloaded=safe; unloaded.sameScene=false; assert(!unloaded.Allowed());
    auto cutscene=safe; cutscene.nativeContinuation=false; assert(!cutscene.Allowed());
    // Recorded microscope-room return: an enabled walk route ends at an
    // Instruction before the destination camera. The engine must execute it.
    assert(AllowsNativeContinuation(Continuation::Script,true));
    assert(AllowsNativeContinuation(Continuation::Condition,true));
    assert(AllowsNativeContinuation(Continuation::Destination,true));
    assert(!AllowsNativeContinuation(Continuation::Script,false));
    assert(!AllowsNativeContinuation(Continuation::Other,true));
    const Vec3 microscopePlayer{2.9953f,23.1278f,2.3928f};
    const Vec3 microscopeOrigin{2.991f,23.128f,-2.568f};
    const Vec3 microscopeTarget{2.947f,23.105f,1.545f};
    assert(NodeDistance(microscopePlayer,microscopeOrigin,microscopeTarget,1)<.85f);
    RouteRetry retry;
    retry.Defer("FFr_67BBF039","FFr_65949DD3",1000);
    assert(!retry.Allowed("FFr_67BBF039","FFr_65949DD3",1001));
    assert(retry.Allowed("FFr_67BBF039","another-route",1001));
    assert(retry.Allowed("FFr_CEF7CD9F","FFr_2A5554E7",1001));
    assert(retry.Allowed("FFr_67BBF039","FFr_65949DD3",4000));

    const Quat heading{0,std::sin(.7f),0,std::cos(.7f)};
    HandoffPose pose{player,heading};
    for (Vec3 base : {origin, (origin+arrived)*.5f, arrived}) {
        const Quat native{0,std::sin(-.2f),0,std::cos(-.2f)};
        Vec3 offset{}; Quat bias{};
        pose.Rebase(base,native,offset,bias);
        assert(gameplaymath::Length(base+offset-player) < .0001f);
        const auto forward=Rotate(Mul(bias,native),{0,0,1});
        assert(gameplaymath::Length(forward-Rotate(heading,{0,0,1})) < .0001f);
    }
    // Replay a long lighthouse sweep: the old five-second cancellation exposed
    // the native tower-centre camera before it reached the destination.
    const Vec3 towerCentre{0,33.4f,0}, towerNode{2.542f,35.1028f,-6.048f};
    HandoffPose towerPose{{1.2301f,35.0979f,-4.5067f},heading};
    for (int milliseconds=0; milliseconds<=8000; milliseconds+=500) {
        const auto native=towerCentre+(towerNode-towerCentre)*(milliseconds/8000.f);
        const auto step=NextHandoffStep(HandoffNode::Destination,true,native,towerNode,1);
        assert(step==(milliseconds==8000 ? HandoffStep::Complete : HandoffStep::Hold));
        Vec3 offset{}; Quat bias{};
        towerPose.Rebase(native,{},offset,bias);
        assert(gameplaymath::Length(native+offset-towerPose.position) < .0001f);
    }
    assert(NextHandoffStep(HandoffNode::Source,true,towerNode,towerNode,1)==HandoffStep::Hold);
    assert(NextHandoffStep(HandoffNode::Destination,false,towerNode,towerNode,1)==HandoffStep::Hold);
    assert(NextHandoffStep(HandoffNode::Other,false,towerCentre,towerNode,1)==HandoffStep::Cancel);
    assert(NextHandoffStep(HandoffNode::Destination,true,towerNode,towerNode,1)==HandoffStep::Complete);
    puts("Recorded route permissions, node proximity, position/heading rebasing, long tower-centre sweep retention, input-blocker hold, stale destination rejection, and authored-state yield passed.");
}
