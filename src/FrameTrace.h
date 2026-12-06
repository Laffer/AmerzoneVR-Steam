#pragma once
#include <cstdint>
namespace frametrace {
enum class Stage:unsigned {MainBegin,BarrierDone,WaitDone,BeginDone,SetupDone,HdrpDone,UiDone,MainDone,QueueMarker,DeliveryBegin,EndFrameBegin,EndFrameDone,PresentBegin,PresentDone,PrewaitGcDone,Count};
enum Flag:unsigned {Focused=1,ShouldRender=2,StereoSubmitted=4,Menu=8,Dlss=16,Mirror=32};
enum class ShadowDecision:unsigned {Unobserved,Reused,Identity,Settings,Requests,Matrix,Planes,NoFirstEye,Ineligible};
bool Initialize();
void Request();
void Mark(uint64_t pair,Stage stage);
void Metadata(uint64_t pair,uint64_t frame,int64_t period,unsigned flags);
void Shadow(uint64_t pair,ShadowDecision decision);
class MainScope {
    uint64_t pair_{};
public:
    MainScope(uint64_t pair,uint64_t frame,bool dlss):pair_(pair){Metadata(pair,frame,0,dlss?Dlss:0);Mark(pair,Stage::MainBegin);}
    ~MainScope(){Mark(pair_,Stage::MainDone);}
};
}
