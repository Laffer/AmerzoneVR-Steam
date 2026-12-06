#pragma once
#include <d3d11.h>
#include <wrl/client.h>
#include <array>
#include <cstdint>

// Externally synchronized. Entries own their native resources and a managed
// root supplied by the caller. Resolving a cache miss must happen outside the
// cache lock: Unity can wait for another thread or create/release a texture.
template<size_t Capacity>class NativeTextureCache {
public:
    using Resource=Microsoft::WRL::ComPtr<ID3D11Texture2D>;
    struct Counters {uint64_t hits{},misses{},invalidations{},evictions{};} counters;
private:
    struct Entry {void* object{};uintptr_t identity{};Resource resource;uint32_t root{};void(*release)(uint32_t){};uint64_t use{};};
    std::array<Entry,Capacity> entries;uint64_t clock{};
    static void Drop(Entry& entry){if(entry.root&&entry.release)entry.release(entry.root);entry={};}
public:
    Resource Find(void* object,uintptr_t identity){for(auto& e:entries)if(e.object==object&&e.identity==identity&&e.resource){++counters.hits;e.use=++clock;return e.resource;}++counters.misses;return {};}
    void Store(void* object,uintptr_t identity,Resource resource,uint32_t root,void(*release)(uint32_t)){
        if(!object||!identity||!resource){if(root&&release)release(root);return;}
        Entry* slot{};for(auto& e:entries)if(e.object==object){slot=&e;break;}
        if(!slot)for(auto& e:entries)if(!e.object){slot=&e;break;}
        if(!slot){slot=&entries[0];for(auto& e:entries)if(e.use<slot->use)slot=&e;++counters.evictions;}
        Drop(*slot);*slot={object,identity,std::move(resource),root,release,++clock};
    }
    void Invalidate(void* object){for(auto& e:entries)if(e.object==object){Drop(e);++counters.invalidations;}}
    void Clear(){for(auto& e:entries)Drop(e);}
};
