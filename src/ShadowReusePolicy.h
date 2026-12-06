#pragma once
#include <array>
#include <cmath>
#include <cstdint>

namespace shadowreuse {
struct CascadeKey {
    std::array<float,16> view{},projection{};
    std::array<float,4> viewport{};
    std::array<float,24> planes{};
    std::array<uint8_t,252> split{};
    int light{},index{},projectionType{};
    float slope{}; bool zClip{};
};
struct AtlasKey {
    uintptr_t atlas{},graph{}; uint64_t pair{},frame{},output{};
    std::array<uintptr_t,2> culling{};
    std::array<uint8_t,64> settings{};
    std::array<uint8_t,128> timeAndTaa{};
    uint32_t lightLayers{};
    std::array<float,3> position{};
    int width{},height{},count{};
    std::array<CascadeKey,4> cascades{};
};
enum class Match { Yes, Identity, Settings, Requests, Matrix, Planes };
inline bool Near(double a,double b) {return std::isfinite(a)&&std::isfinite(b)&&std::abs(a-b)<=0.0001;}
inline bool WorldViewEqual(const CascadeKey& a,const CascadeKey& b,const AtlasKey& x,const AtlasKey& y) {
    // Unity Matrix4x4 is column-major. V_relative = V_world * T(camera).
    for(unsigned i=0;i<12;++i)if(!std::isfinite(a.view[i])||a.view[i]!=b.view[i])return false;
    for(unsigned row=0;row<4;++row) {
        double u=a.view[12+row],v=b.view[12+row];
        for(unsigned column=0;column<3;++column) {u-=double(a.view[4*column+row])*x.position[column];v-=double(b.view[4*column+row])*y.position[column];}
        if(!Near(u,v))return false;
    }
    return true;
}
inline Match Compare(const AtlasKey& a,const AtlasKey& b,bool firstEyeComplete) {
    if(!firstEyeComplete||!a.atlas||!a.output||a.atlas!=b.atlas||a.graph!=b.graph||!a.pair||a.pair!=b.pair||a.frame!=b.frame||a.output!=b.output||a.culling!=b.culling||a.width!=b.width||a.height!=b.height)return Match::Identity;
    if(a.settings!=b.settings||a.timeAndTaa!=b.timeAndTaa||a.lightLayers!=b.lightLayers)return Match::Settings;
    if(a.count<1||a.count>4||a.count!=b.count)return Match::Requests;
    for(int i=0;i<a.count;++i) {
        auto& x=a.cascades[i];auto& y=b.cascades[i];
        if(x.light!=y.light||x.index!=y.index||x.projectionType!=y.projectionType||x.viewport!=y.viewport||x.split!=y.split||x.slope!=y.slope||x.zClip!=y.zClip)return Match::Requests;
        for(unsigned j=0;j<16;++j)if(!std::isfinite(x.projection[j])||x.projection[j]!=y.projection[j])return Match::Matrix;
        if(!WorldViewEqual(x,y,a,b))return Match::Matrix;
        // Planes are supplied to the shadow shader in camera-relative space.
        // Reconstruct world-space distance before comparing the two origins.
        for(unsigned p=0;p<6;++p) {
            double u=x.planes[p*4+3],v=y.planes[p*4+3];
            for(unsigned j=0;j<3;++j) {
                auto normal=x.planes[p*4+j];if(!std::isfinite(normal)||normal!=y.planes[p*4+j])return Match::Planes;
                u-=double(normal)*a.position[j];v-=double(normal)*b.position[j];
            }
            if(!Near(u,v))return Match::Planes;
        }
    }
    return Match::Yes;
}
}
