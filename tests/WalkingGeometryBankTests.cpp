#include "WalkingGeometryBank.h"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
namespace {
struct Triangle{Vec3 a,b,c;unsigned flags;};
void Mesh(const std::filesystem::path& path,float y){
    std::filesystem::create_directories(path.parent_path());std::ofstream f(path,std::ios::binary);
    f.write("AZWALK1\0",8);unsigned count=2;f.write(reinterpret_cast<char*>(&count),4);
    const Triangle data[]{{{-4,y,-4},{-4,y,4},{4,y,4},1},{{-4,y,-4},{4,y,4},{4,y,-4},1}};
    f.write(reinterpret_cast<const char*>(data),sizeof(data));
}
void Settle(gameplay::WalkingGeometryBank& bank){
    const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(5);
    do{bank.Poll();if(!bank.Pending())return;std::this_thread::yield();}while(std::chrono::steady_clock::now()<until);
    assert(false&&"Background loader did not finish");
}
float Floor(gameplay::WalkingGeometryBank& bank){gameplaymath::Hit h{};assert(bank.Geometry().Floor({0,5,0},10,{-5,5},.64f,h));return h.point.y;}
}
int main(){
    using gameplay::WalkingGeometryBank;
    assert(WalkingGeometryBank::SceneKey("Assets/Scenes/Chapter03_Puebla.unity")=="Chapter03_Puebla");
    assert(WalkingGeometryBank::SceneKey("Assets\\Scenes\\Chapter06_Swamps.unity")=="Chapter06_Swamps");
    assert(WalkingGeometryBank::SceneKey("Chapter07_Volcano")=="Chapter07_Volcano");
    assert(WalkingGeometryBank::SceneKey("EndGame").empty()&&WalkingGeometryBank::SceneKey("Chapter08_fake").empty());
    auto root=std::filesystem::temp_directory_path()/("AmerzoneWalkingBank-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Mesh(root/"Walking/Chapter01_Lighthouse.azwalk",0);Mesh(root/"Walking/Chapter02_Island.azwalk",1);Mesh(root/"Walking/Chapter03_Puebla.azwalk",2);
    std::atomic<unsigned> loads{};WalkingGeometryBank bank;
    bank.Configure(root,[&](const auto& file){++loads;gameplay::WalkingGeometry g;g.Load(file);return g;});
    bank.Select("Assets/Scenes/Chapter01_Lighthouse.unity");assert(!bank.Ready());Settle(bank);assert(bank.Ready()&&Floor(bank)==0&&loads==1);
    bank.Select("Chapter02_Island");assert(!bank.Ready());Settle(bank);assert(Floor(bank)==1&&loads==2);
    bank.Select("Chapter01_Lighthouse");assert(bank.Ready()&&Floor(bank)==0&&loads==2);
    bank.Select("Chapter03_Puebla");Settle(bank);assert(Floor(bank)==2&&loads==3);
    bank.Select("Chapter01_Lighthouse");assert(bank.Ready()&&Floor(bank)==0);
    bank.Select("Chapter02_Island");Settle(bank);assert(Floor(bank)==1&&loads==4);
    bank.Select("EndGame");assert(!bank.Ready()&&bank.Requested().empty());
    bank.Select("Chapter04_River");Settle(bank);assert(!bank.Ready()&&bank.Failed());auto failures=loads.load();bank.Poll();assert(loads==failures);
    Mesh(root/"Legacy/Chapter01_Lighthouse.azwalk",3);WalkingGeometryBank legacy;legacy.Configure(root/"Legacy");legacy.Select("Chapter01_Lighthouse");Settle(legacy);assert(Floor(legacy)==3);
    WalkingGeometryBank pending;std::mutex mutex;std::condition_variable cv;bool entered=false,release=false;
    pending.Configure(root,[&](const auto& file){
        if(file.stem()=="Chapter01_Lighthouse"){
            std::unique_lock lock(mutex);entered=true;cv.notify_one();cv.wait(lock,[&]{return release;});
        }
        gameplay::WalkingGeometry g;g.Load(file);return g;
    });
    pending.Select("Chapter01_Lighthouse");{std::unique_lock lock(mutex);assert(cv.wait_for(lock,std::chrono::seconds(2),[&]{return entered;}));}
    pending.Select("Chapter02_Island");assert(!pending.Ready());
    const auto start=std::chrono::steady_clock::now();assert(!pending.Poll());assert(std::chrono::steady_clock::now()-start<std::chrono::milliseconds(20));
    {std::lock_guard lock(mutex);release=true;}cv.notify_one();Settle(pending);assert(pending.Ready()&&Floor(pending)==1);
    WalkingGeometryBank throwing;entered=false;release=false;
    throwing.Configure(root,[&](const auto& file){
        if(file.stem()=="Chapter04_River"){
            std::unique_lock lock(mutex);entered=true;cv.notify_one();cv.wait(lock,[&]{return release;});throw 1;
        }
        gameplay::WalkingGeometry g;g.Load(file);return g;
    });
    throwing.Select("Chapter04_River");{std::unique_lock lock(mutex);assert(cv.wait_for(lock,std::chrono::seconds(2),[&]{return entered;}));}
    throwing.Select("Chapter03_Puebla");{std::lock_guard lock(mutex);release=true;}cv.notify_one();Settle(throwing);assert(throwing.Ready()&&Floor(throwing)==2);
    puts("PASS real asynchronous chapter loads: exact scene selection, no cross-scene queries, nonblocking pending loads, stale success/failure, two-scene cache, backtracking/eviction, native fallback on missing files and legacy lighthouse data.");
}
