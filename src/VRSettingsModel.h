#pragma once
#include "GraphicsSchema.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
namespace settingsmodel {
inline constexpr int Assets=int(graphics72::AssetOptions.size()),Quality=Assets,SSR=Quality+4,Features=SSR+2,Effects=Features+8,Walking=Effects+8,Dlss=Walking+4,HideBody=Dlss+1,LockPitch=HideBody+1,WalkDirection=LockPitch+1,RemoveFog=WalkDirection+1,WalkEnabled=RemoveFog+1,Count=WalkEnabled+1;
inline constexpr std::array<float,9> Diameters{20,24,28,32,36,40,50,60,100};
inline constexpr std::array<float,8> Steps{10,20,25,30,35,40,45,50};
inline constexpr std::array<int,4> Slides{2,4,6,8};
inline constexpr std::array<const char*,9> Categories{"Textures and detail","Shadows","Lighting","Reflections","Ambient occlusion","Fog","Post effects","VR rendering","Walking"};
inline constexpr std::array<int,8> FeatureBits{20,22,23,94,24,46,12,28};
inline constexpr std::array<const char*,8> FeatureLabels{"Shadow maps","Shadow masks","Reflections","Transparent reflections","Ambient occlusion","Subsurface scattering","Decals","Volumetric fog"};
inline constexpr std::array<const char*,8> EffectLabels{"Depth of field","Motion blur","Bloom","Lens flare","Chromatic aberration","Lens distortion","Vignette","Film grain"};
struct Model {
    std::array<int,Count> values;
    Model(){values.fill(-1);for(int i=Effects;i<Count;++i)values[i]=0;values[WalkEnabled]=1;}
    bool operator==(const Model&)const=default;
};
inline int Minimum(int index){return index<Effects?-1:0;}
inline int Maximum(int index){
    if(index<SSR)return 2;if(index==SSR)return 2;if(index==SSR+1)return 1;
    if(index<Walking)return 1;if(index==Walking)return int(Diameters.size())-1;
    if(index==Walking+1)return int(Steps.size())-1;if(index==Walking+2)return 3;
    return index==Dlss?4:1;
}
inline int Change(int index,int value,int delta){int lo=Minimum(index),hi=Maximum(index);return value+delta<lo?hi:value+delta>hi?lo:value+delta;}
inline bool Valid(const Model& m){for(int i=0;i<Count;++i)if(m.values[i]<Minimum(i)||m.values[i]>Maximum(i))return false;return true;}
template<class T,size_t N>int Closest(const std::array<T,N>& choices,float value){int best{};for(int i=1;i<N;++i)if(std::abs(float(choices[i])-value)<std::abs(float(choices[best])-value))best=i;return best;}
inline int Category(int i){
    if(i==WalkDirection||i==WalkEnabled)return 8;if(i==RemoveFog)return 5;
    if(i<Assets)return graphics72::AssetOptions[i].group;if(i<SSR)return 0;if(i<Features)return 3;
    if(i<Effects){int f=i-Features;return f<2?1:f==2||f==3?3:f==4?4:f==7?5:2;}
    if(i<Walking)return 6;return i>=Dlss?7:8;
}
inline std::string Label(int i){
    if(i<Assets)return graphics72::AssetOptions[i].label;
    if(i<SSR)return std::array<const char*,4>{"Texture detail","Anisotropic filtering","Global detail bias","Global maximum LOD"}[i-Quality];
    if(i<Features)return i==SSR?"Reflection quality level":"Transparent reflection rays";
    if(i<Effects)return FeatureLabels[i-Features];if(i<Walking)return EffectLabels[i-Effects];
    if(i==Dlss)return "DLSS preset";
    if(i==HideBody)return "Hide player body";
    if(i==LockPitch)return "Lock mouse / stick pitch";
    if(i==WalkDirection)return "Walking forward direction";
    if(i==RemoveFog)return "Remove 2D fog / mist";
    if(i==WalkEnabled)return "Free walking";
    return std::array<const char*,4>{"Body width","Step height","Wall sliding passes","Floor seam assistance"}[i-Walking];
}
inline std::vector<int> Rows(int category){std::vector<int> rows;for(int i=0;i<Count;++i)if(Category(i)==category)rows.push_back(i);return rows;}
inline std::string Value(int i,int v){
    if(v<0)return "Default";char number[80];
    if(i<Assets){std::string value=std::array<const char*,3>{"Low  ","Medium  ","High  "}[v];const auto& a=graphics72::AssetOptions[i];
        if(std::string_view(a.path).ends_with("colorBufferFormat"))return a.values[v][0]==74?"Packed HDR":"16-bit HDR";
        if(std::string_view(a.path).ends_with("shadowFilteringQuality"))return a.values[v][0]==0?"Low":"Medium";
        for(int n=0;n<a.count;++n){const float numberValue=a.values[v][n];const char* format=std::floor(numberValue)==numberValue?"%s%.0f":"%s%.3g";
            std::snprintf(number,sizeof(number),format,n?" / ":"",numberValue);value+=number;}return value;}
    if(i<SSR){const int n=i-Quality;
        if(n==0)return v==0?"Half resolution":"Full resolution";
        if(n==1)return std::array<const char*,3>{"Off","Per texture","Forced on"}[v];
        return n==2?(v==2?"2.0":"1.0"):(v==0?"Skip finest LOD":"Full detail");}
    if(i==SSR)return std::array<const char*,3>{"Low","Medium","High"}[v];
    if(i<Effects)return v?"On":"Off";
    if(i<Walking)return v?"Game default":"Off";
    if(i==Dlss)return std::array<const char*,5>{"Off","Quality","Balanced","Performance","Ultra Performance"}[v];
    if(i==WalkDirection)return v?"Game forward":"Headset forward";
    if(i==Walking||i==Walking+1){std::snprintf(number,sizeof(number),"%.0f cm",i==Walking?Diameters[v]:Steps[v]);return number;}
    if(i==Walking+2)return std::to_string(Slides[v]);return v?"On":"Off";
}
}
