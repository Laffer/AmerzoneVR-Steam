#pragma once
#include "GameplayMath.h"
#include <limits>
#include <string>

namespace walkingcontext {
struct RoutePermissions {
    bool validBranch{}, enabled{}, startsAtCurrent{}, destinationAvailable{};
    bool panoramic{}, sameScene{}, nativeContinuation{};
    bool Allowed() const {
        return validBranch && enabled && startsAtCurrent && destinationAvailable &&
            panoramic && sameScene && nativeContinuation;
    }
};

enum class Continuation { Destination, Script, Condition, Other };
inline bool AllowsNativeContinuation(Continuation next, bool destinationAvailable) {
    return destinationAvailable && next != Continuation::Other;
}

// A native route can legitimately hand control to a script or an authored
// transition. Back off that route briefly, without disabling other areas.
struct RouteRetry {
    std::string source, route;
    uint64_t until{};
    bool Allowed(const std::string& currentSource, const std::string& currentRoute, uint64_t now) const {
        return currentSource!=source || currentRoute!=route || now>=until;
    }
    void Defer(std::string currentSource, std::string currentRoute, uint64_t now) {
        source=std::move(currentSource); route=std::move(currentRoute); until=now+3000;
    }
};

inline float NodeDistance(Vec3 position, Vec3 origin, Vec3 target, float scale) {
    constexpr float Reject = std::numeric_limits<float>::infinity();
    if (!gameplaymath::Finite(position) || !gameplaymath::Finite(origin) ||
        !gameplaymath::Finite(target) || !std::isfinite(scale) || scale <= 0) return Reject;
    // Authored cameras can sit above uneven terrain. This tolerance accepts the
    // recorded beach slope but keeps a different storey out of consideration.
    if (std::abs(position.y - target.y) > 1.25f * scale) return Reject;
    const auto horizontal = [](Vec3 a, Vec3 b) {
        a.y = b.y = 0;
        return gameplaymath::Length(a - b);
    };
    const float targetDistance = horizontal(position, target);
    if (targetDistance > 2.5f * scale ||
        targetDistance + .5f * scale >= horizontal(position, origin)) return Reject;
    return targetDistance;
}

struct HandoffPose {
    Vec3 position;
    Quat rotation;
    void Rebase(Vec3 nativePosition, Quat nativeRotation, Vec3& offset, Quat& bias) const {
        offset = position - nativePosition;
        bias = Mul(rotation, Inv(nativeRotation));
    }
};

enum class HandoffNode { Source, Destination, Other };
enum class HandoffStep { Hold, Complete, Cancel };
inline HandoffStep NextHandoffStep(HandoffNode node, bool nativeReady,
                                  Vec3 nativePosition, Vec3 destinationPosition, float scale) {
    if (node == HandoffNode::Other) return HandoffStep::Cancel;
    if (node != HandoffNode::Destination || !nativeReady ||
        !gameplaymath::Finite(nativePosition) || !gameplaymath::Finite(destinationPosition) ||
        !std::isfinite(scale) || scale <= 0) return HandoffStep::Hold;
    // A newly active camera can still contain the previous node's cached pose.
    // Never release the preserved walking pose onto that stale state.
    return gameplaymath::Length(nativePosition-destinationPosition) <= .25f*scale
        ? HandoffStep::Complete : HandoffStep::Hold;
}
}
