#pragma once
#include "WalkingGeometry.h"
#include <array>
#include <future>
#include <string>
#include <string_view>
#include <functional>

namespace gameplay {
// Owner-thread scene selection; only the disk/BVH build runs on the worker.
class WalkingGeometryBank {
public:
    using Loader=std::function<WalkingGeometry(const std::filesystem::path&)>;
    static std::string SceneKey(std::string_view path);
    void Configure(std::filesystem::path root,Loader loader={});
    void Select(std::string_view scene);
    bool Poll(); // true when the requested scene gains a ready mesh.
    bool Ready()const;
    const WalkingGeometry& Geometry()const;
    const std::string& Requested()const{return requested;}
    bool Pending()const{return pending.valid();}
    bool Failed()const{return failed==requested&&!requested.empty();}
private:
    struct Entry {std::string key;WalkingGeometry mesh;uint64_t used{};};
    struct Loaded {std::string key;WalkingGeometry mesh;};
    std::array<Entry,2> cache;
    std::filesystem::path root;
    Loader loader;
    std::string requested,failed,pendingFor;
    std::future<Loaded> pending;
    uint64_t clock{};
    const Entry* Current()const;
    void Start();
};
}
