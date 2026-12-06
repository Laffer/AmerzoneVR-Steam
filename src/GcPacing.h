#pragma once
#include <cstdint>
namespace gcpacing {
bool Install();
void Context(bool allowed);
void BeforeWait(bool focused);
void ObserveWait(uint64_t startTicks,uint64_t endTicks,int64_t displayTime,int64_t period,bool renderable);
void EyeRendering(bool active);
class EyeScope {
public:
    EyeScope(){EyeRendering(true);}
    ~EyeScope(){EyeRendering(false);}
    EyeScope(const EyeScope&)=delete;
    EyeScope& operator=(const EyeScope&)=delete;
};
void Toggle();
void Report();
}
