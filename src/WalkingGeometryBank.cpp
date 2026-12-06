#include "WalkingGeometryBank.h"
#include <algorithm>

namespace gameplay {
std::string WalkingGeometryBank::SceneKey(std::string_view path){
    std::string key(path);std::replace(key.begin(),key.end(),'\\','/');
    if(auto slash=key.find_last_of('/');slash!=std::string::npos)key.erase(0,slash+1);
    if(key.ends_with(".unity"))key.resize(key.size()-6);
    constexpr std::string_view chapters[]{"Chapter01_Lighthouse","Chapter02_Island","Chapter03_Puebla","Chapter04_River","Chapter05_Village","Chapter06_Swamps","Chapter07_Volcano"};
    for(auto scene:chapters)if(key==scene)return key;
    return {};
}
void WalkingGeometryBank::Configure(std::filesystem::path folder,Loader load){
    root=std::move(folder);loader=std::move(load);
    if(!loader)loader=[](const std::filesystem::path& path){WalkingGeometry result;result.Load(path);return result;};
}
const WalkingGeometryBank::Entry* WalkingGeometryBank::Current()const{
    if(requested.empty())return nullptr;
    for(const auto& entry:cache)if(entry.key==requested&&entry.mesh.Ready())return &entry;
    return nullptr;
}
bool WalkingGeometryBank::Ready()const{return Current()!=nullptr;}
const WalkingGeometry& WalkingGeometryBank::Geometry()const{
    if(auto entry=Current())return entry->mesh;
    static const WalkingGeometry empty;return empty;
}
void WalkingGeometryBank::Select(std::string_view scene){
    auto key=SceneKey(scene);if(key==requested)return;
    requested=std::move(key);
    for(auto& entry:cache)if(entry.key==requested)entry.used=++clock;
    Start();
}
void WalkingGeometryBank::Start(){
    if(requested.empty()||Ready()||pending.valid()||Failed()||!loader)return;
    const auto key=requested;const auto folder=root;const auto load=loader;pendingFor=key;
    try {pending=std::async(std::launch::async,[key,folder,load]{
        auto file=folder/L"Walking"/(key+".azwalk");auto mesh=load(file);
        // Keep old local installations usable while the chapter pack is absent.
        if(!mesh.Ready()&&key=="Chapter01_Lighthouse")mesh=load(folder/L"Chapter01_Lighthouse.azwalk");
        return Loaded{key,std::move(mesh)};
    });}catch(...){failed=requested;}
}
bool WalkingGeometryBank::Poll(){
    bool changed=false;
    if(pending.valid()&&pending.wait_for(std::chrono::seconds(0))==std::future_status::ready){
        try{
            auto result=pending.get();
            if(result.mesh.Ready()){
                auto slot=std::min_element(cache.begin(),cache.end(),[](const auto& a,const auto& b){return a.used<b.used;});
                // A stale load must not evict the scene being used now.
                if(result.key!=requested&&slot->key==requested)slot=cache.begin()+(slot==cache.begin()?1:0);
                *slot={std::move(result.key),std::move(result.mesh),++clock};changed=slot->key==requested;
            }else failed=std::move(result.key);
        }catch(...){failed=pendingFor;}
        pendingFor.clear();
    }
    Start();return changed;
}
}
