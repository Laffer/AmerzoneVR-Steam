#include "WalkingPhysics.h"
#include "Il2Cpp.h"
#include <cassert>
#include <cstdio>

namespace walkingphysics {
struct QueriesTestAccess {
    static void Bind(Queries& q) {
        q.available=true;q.findById=reinterpret_cast<void*>(1);q.getComponent=reinterpret_cast<void*>(2);
        q.sphereCastNonAlloc=reinterpret_cast<void*>(3);q.volumeType=reinterpret_cast<void*>(4);q.hitsRoot=5;
    }
};
}
namespace {
using namespace walkingphysics;
alignas(16) std::array<uint8_t,sizeof(il::Array)-sizeof(void*)+256*sizeof(NativeHit)> buffer{};
struct Box {il::Object header{};int value{};} boxed;
struct Collider {il::Object header{};int id{};} collider;
il::Object volume;
unsigned nonAllocCalls{},lookups{};
bool missingResult{},missingArray{},missingCollider{};
int resultCount=2;
il::Array* Array(){return reinterpret_cast<il::Array*>(buffer.data());}
NativeHit* Hits(){return reinterpret_cast<NativeHit*>(buffer.data()+offsetof(il::Array,items));}
NativeHit Hit(int id,float distance){return {{1,2,3},{0,0,-1},0,distance,{},id};}
void* Runtime(void* method,void* self,void** args,void** exception) {
    *exception=nullptr;
    if(method==reinterpret_cast<void*>(1)) {
        ++lookups;collider.id=*static_cast<int*>(args[0]);return missingCollider?nullptr:&collider;
    }
    if(method==reinterpret_cast<void*>(2)) {
        assert(self==&collider&&args[0]==reinterpret_cast<void*>(4));
        return collider.id==17?&volume:nullptr;
    }
    assert(method==reinterpret_cast<void*>(3));++nonAllocCalls;
    const auto start=*static_cast<Vec3*>(args[0]),direction=*static_cast<Vec3*>(args[2]);
    assert(start.x==1&&start.y==2&&start.z==3&&*static_cast<float*>(args[1])==.2f);
    assert(direction.x==0&&direction.y==0&&direction.z==1&&args[3]==Array());
    assert(*static_cast<float*>(args[4])==.07f&&*static_cast<int*>(args[5])==1281&&*static_cast<int*>(args[6])==1);
    boxed.value=resultCount;return missingResult?nullptr:&boxed;
}
bool Filter(Queries& q,NativeHit& hit,bool found=true){return q.FilterSphereHit({1,2,3},.2f,{0,0,1},.07f,1281,1,found,hit);}
}
int main() {
    il::runtime_invoke=Runtime;
    il::object_unbox=[](void* value)->void*{return &static_cast<Box*>(value)->value;};
    il::gchandle_get_target=[](uint32_t root)->void*{assert(root==5);return missingArray?nullptr:Array();};
    Array()->length=256;Hits()[0]=Hit(17,.02f);Hits()[1]=Hit(7,.04f);
    Queries q;QueriesTestAccess::Bind(q);q.SelectScene("Chapter01_Lighthouse");
    NativeHit hit=Hit(17,.02f);
    assert(Filter(q,hit)&&hit.colliderId==7&&hit.distance==.04f&&nonAllocCalls==1);
    const unsigned cachedLookups=lookups;
    hit=Hit(17,.02f);assert(Filter(q,hit));assert(lookups==cachedLookups&&nonAllocCalls==2);
    // A native wall in front and any native miss must bypass the extra query.
    hit=Hit(7,.01f);assert(Filter(q,hit)&&hit.colliderId==7&&nonAllocCalls==2);
    assert(!Filter(q,hit,false)&&nonAllocCalls==2);
    resultCount=1;hit=Hit(17,.02f);assert(!Filter(q,hit));
    resultCount=0;hit=Hit(17,.02f);assert(!Filter(q,hit));
    // Incomplete, unavailable and invalid query results retain the original wall.
    for(int count:{256,257,-1}) {
        resultCount=count;hit=Hit(17,.02f);assert(Filter(q,hit)&&hit.colliderId==17&&hit.distance==.02f);
    }
    resultCount=2;missingResult=true;hit=Hit(17,.02f);assert(Filter(q,hit)&&hit.colliderId==17);missingResult=false;
    missingArray=true;hit=Hit(17,.02f);assert(Filter(q,hit)&&hit.colliderId==17);missingArray=false;
    missingCollider=true;q.SelectScene("Chapter02_Island");
    hit=Hit(17,.02f);assert(Filter(q,hit)&&hit.colliderId==17);
    missingCollider=false;assert(Filter(q,hit)&&hit.colliderId==7);
    Queries off;assert(!off.Initialize(false));
    const auto callsBefore=nonAllocCalls;hit=Hit(17,.02f);assert(Filter(off,hit)&&hit.colliderId==17&&nonAllocCalls==callsBefore);
    puts("PASS actual walking query code: native argument/array forwarding, rooted scratch reuse, semantic Volume classification/cache, wall behind Volume retained, misses and native walls bypass, zero results clear, saturated/invalid/missing queries and unknown collider fail closed, INI-off bypass.");
}
