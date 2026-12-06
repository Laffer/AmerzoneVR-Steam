#include "VRSettingsModel.h"
#include <cassert>
#include <cstdio>
using namespace settingsmodel;
int main(){
    Model model;assert(Valid(model)&&model.values[WalkEnabled]==1);std::array<int,Count> visited{};
    for(int category=0;category<Categories.size();++category){auto rows=Rows(category);assert(!rows.empty());for(int i:rows){assert(i>=0&&i<Count);++visited[i];assert(!Label(i).empty());}}
    for(int i=0;i<Count;++i){assert(visited[i]==1);assert(Change(i,Minimum(i),-1)==Maximum(i));assert(Change(i,Maximum(i),1)==Minimum(i));
        for(int v=Minimum(i);v<=Maximum(i);++v){assert(!Value(i,v).empty());model.values[i]=v;assert(Valid(model));}model.values[i]=Minimum(i);}
    auto invalid=model;invalid.values[0]=3;assert(!Valid(invalid));assert(!(invalid==model));
    for(const auto& row:graphics72::AssetOptions){assert(row.count>0&&row.count<=4);for(auto& values:row.values)for(int n=0;n<row.count;++n)assert(std::isfinite(values[n]));}
    assert(Closest(Diameters,28)==2&&Closest(Steps,35)==4&&Closest(Slides,6)==2);
    assert(Assets==33&&Dlss==59&&HideBody==60&&LockPitch==61&&WalkDirection==62&&RemoveFog==63&&WalkEnabled==64&&Count==65);
    assert(Category(HideBody)==7&&Category(LockPitch)==7&&Minimum(HideBody)==0&&Maximum(LockPitch)==1);
    assert(Value(HideBody,0)=="Off"&&Value(LockPitch,1)=="On");
    assert(Category(WalkDirection)==8&&Category(RemoveFog)==5&&Value(WalkDirection,0)=="Headset forward"&&Value(WalkDirection,1)=="Game forward");
    assert(Category(WalkEnabled)==8&&Value(WalkEnabled,0)=="Off"&&Value(WalkEnabled,1)=="On");
    puts("PASS all65 controls assigned once across9 categories, existing indices retained, default-on free walking, body/pitch, walking basis/fog, bounded input cycling and exact33-field preset schema.");
}
