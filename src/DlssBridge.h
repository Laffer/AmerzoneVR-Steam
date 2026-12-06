#pragma once
#include <d3d11.h>
#include <cstdint>
#include <array>
namespace dlss {
bool Install();
void QueueInitialize(ID3D11Texture2D* target,uint32_t width,uint32_t height);
bool Active();
void CycleMode();
int MenuMode();
void SetMenuMode(int mode);
void ToggleNativeCache();
void ToggleStateGuard();
void Invalidate();
void ConfigureEye(void* camera,void* hd);
void Report();
bool PairSucceeded(uint32_t pair);
class Scope {
    void* pipeline{};void* asset{};void* previousPass{};uint32_t previousRoot{};
    bool previousPassEnabled{},previousDetected{},applied{};char* settings{};
    bool pairComplete=true;
    std::array<unsigned char,60> previousSettings{};
public:
    Scope(void* pipeline,void* leftCamera,void* rightCamera,uint32_t pair);
    void End();
    bool PairComplete()const{return pairComplete;}
    ~Scope(){End();}
    Scope(const Scope&)=delete;Scope& operator=(const Scope&)=delete;
};
}
