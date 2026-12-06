#include "PlayerOptionsPolicy.h"
#include <cassert>
#include <cstdio>
using namespace playeroptions;
using Axis=gameplaymath::Axis;
namespace {
struct Renderer {uint8_t hidden;bool enabled,animated,item;unsigned writes{};};
uint8_t Hidden(void* p){return static_cast<Renderer*>(p)->hidden;}
void SetHidden(void* p,uint8_t value){auto& r=*static_cast<Renderer*>(p);r.hidden=value;++r.writes;}
}
int main(){
    for(int mode=0;mode<5;++mode){
        assert(CameraLookScope(true,true,true,mode)==(mode<=2));
        assert(!CameraLookScope(false,true,true,mode)&&!CameraLookScope(true,false,true,mode)&&!CameraLookScope(true,true,false,mode));
    }
    assert(!CameraLookScope(true,true,true,-1));
    for(bool useManager:{false,true}){
        bool flag=useManager;Axis local{1.5f,3.5f};const Axis effective=flag?Axis{2.25f,4.5f}:local;
        const auto initial=local;Axis rotation{23,-17};
        auto write=[&](bool updated,Axis speed){flag=updated;local=speed;};
        {
            PitchSpeedScope scope(flag,local,effective,write);assert(!flag&&local.y==0&&local.x==effective.x);
            for(Axis input:{Axis{.5f,10},Axis{-.75f,-20}}){rotation.x+=local.x*input.x;rotation.y+=local.y*input.y;}
            assert(rotation.y==-17);
            const auto border=BorderPitch(rotation,{rotation.x+2,0},true);assert(border.y==-17&&border.x==rotation.x+2);
            auto nestedFlag=flag;auto nestedSpeed=local;
            {PitchSpeedScope nested(flag,local,local,write);assert(local.y==0);}
            assert(flag==nestedFlag&&local.x==nestedSpeed.x&&local.y==nestedSpeed.y);
        }
        assert(flag==useManager&&local.x==initial.x&&local.y==initial.y);
        const auto borderOff=BorderPitch(rotation,{30,4},false);assert(borderOff.x==30&&borderOff.y==4);
        try{PitchSpeedScope exceptionScope(flag,local,effective,write);throw 7;}catch(int){}
        assert(flag==useManager&&local.x==initial.x&&local.y==initial.y);
    }
    Renderer visible{0,true,true,false},preHidden{1,true,true,false},disabled{0,false,true,false},item{0,true,false,true};
    {
        VisibilityScope<8> hidden(Hidden,SetHidden);hidden.Add(&visible);hidden.Add(&visible);hidden.Add(&preHidden);hidden.Add(&disabled);
        assert(visible.hidden==1&&preHidden.hidden==1&&disabled.hidden==1&&!item.hidden);
        assert(visible.enabled&&visible.animated&&!disabled.enabled&&disabled.animated&&visible.writes==1&&preHidden.writes==0);
        {VisibilityScope<8> nested(Hidden,SetHidden);nested.Add(&visible);}assert(visible.hidden==1&&visible.writes==1);
    }
    assert(!visible.hidden&&preHidden.hidden&&!disabled.hidden&&!item.hidden&&visible.writes==2&&preHidden.writes==0);
    assert(visible.enabled&&visible.animated&&!disabled.enabled&&item.enabled&&item.writes==0);
    try{VisibilityScope<8> hidden(Hidden,SetHidden);hidden.Add(&visible);throw 3;}catch(int){}assert(!visible.hidden);
    puts("PASS pitch scope preserves yaw, native fields/restoration and border Y across mouse/pad, off/F3/noncurrent bypass and nested/exception cases; renderer overrides restore pre-hidden/disabled state and leave items/animation untouched.");
}
