#pragma once
#include "GameplayMath.h"
#include <array>
namespace playeroptions {
inline bool CameraLookScope(bool enabled,bool immersive,bool current,int mode){return enabled&&immersive&&current&&mode>=0&&mode<=2;}
// The exact game uses manager speed when its serialized overrideSpeed flag is
// true, and the per-box speed when false (confirmed in BoxUpdate's native code).
template<class Write> class PitchSpeedScope {
    bool previousFlag;gameplaymath::Axis previousSpeed;Write write;
public:
    PitchSpeedScope(bool flag,gameplaymath::Axis local,gameplaymath::Axis effective,Write update):previousFlag(flag),previousSpeed(local),write(update){write(false,{effective.x,0});}
    ~PitchSpeedScope(){write(previousFlag,previousSpeed);}
    PitchSpeedScope(const PitchSpeedScope&)=delete;
};
inline gameplaymath::Axis BorderPitch(gameplaymath::Axis previous,gameplaymath::Axis next,bool locked){if(locked)next.y=previous.y;return next;}
// Render-scoped visibility override. Keep the renderer's enabled/animation
// state and restore its precise pre-existing forceRenderingOff value.
template<size_t Capacity> class VisibilityScope {
    std::array<void*,Capacity> renderers{};std::array<uint8_t,Capacity> previous{};
    size_t count{};uint8_t(*get)(void*){};void(*set)(void*,uint8_t){};
public:
    VisibilityScope(uint8_t(*read)(void*),void(*write)(void*,uint8_t)):get(read),set(write){}
    void Add(void* renderer){if(!renderer||!get||!set||count>=Capacity)return;
        for(size_t i=0;i<count;++i)if(renderers[i]==renderer)return;
        renderers[count]=renderer;previous[count]=get(renderer);if(!previous[count])set(renderer,1);++count;
    }
    ~VisibilityScope(){while(count){--count;if(!previous[count])set(renderers[count],previous[count]);}}
    VisibilityScope(const VisibilityScope&)=delete;
};
}
