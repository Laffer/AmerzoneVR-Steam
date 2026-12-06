#include "WalkingPhysics.h"
#include "Il2Cpp.h"
namespace walkingphysics {
bool Queries::Initialize(bool enabled) {
    available=false;
    if(!enabled)return false;
    auto volume=il::Class("UnityEngine.Rendering","Volume");
    auto hit=il::Class("UnityEngine","RaycastHit");uint32_t alignment{};
    if(!volume||!hit||il::class_value_size(hit,&alignment)!=sizeof(NativeHit))return false;
    auto fieldMatches=[&](const char* name,size_t offset,const char* type) {
        auto field=il::class_get_field_from_name(hit,name);
        return field&&il::field_get_offset(field)==sizeof(il::Object)+offset&&
            il::Type(il::field_get_type(field))==type;
    };
    if(!fieldMatches("m_Point",offsetof(NativeHit,point),"UnityEngine.Vector3")||
       !fieldMatches("m_Normal",offsetof(NativeHit,normal),"UnityEngine.Vector3")||
       !fieldMatches("m_Distance",offsetof(NativeHit,distance),"System.Single")||
       !fieldMatches("m_Collider",offsetof(NativeHit,colliderId),"System.Int32"))return false;
    volumeType=il::type_get_object(il::class_get_type(volume));
    findById=il::Exact("UnityEngine","Object","FindObjectFromInstanceID",{"System.Int32"});
    getComponent=il::Exact("UnityEngine","Component","GetComponent",{"System.Type"});
    sphereCastNonAlloc=il::Exact("UnityEngine","Physics","SphereCastNonAlloc",{
        "UnityEngine.Vector3","System.Single","UnityEngine.Vector3","UnityEngine.RaycastHit[]","System.Single",
        "System.Int32","UnityEngine.QueryTriggerInteraction"});
    auto allocate=reinterpret_cast<il::Array*(*)(void*,uintptr_t)>(GetProcAddress(GetModuleHandleW(L"GameAssembly.dll"),"il2cpp_array_new"));
    if(!volumeType||!il::Pointer(findById)||!il::Pointer(getComponent)||!il::Pointer(sphereCastNonAlloc)||
        il::Type(il::method_get_return_type(sphereCastNonAlloc))!="System.Int32"||!allocate)return false;
    // One rooted scratch array for synchronous queries on the camera thread.
    // This game retains SphereCastNonAlloc but strips SphereCastAll.
    auto hits=allocate(hit,256);
    if(!hits||hits->length!=256)return false;
    hitsRoot=il::gchandle_new(hits,false);
    available=hitsRoot!=0;
    return available;
}
bool Queries::IsPostProcessCollider(int id) {
    if(!available)return false;
    return cache.IsPostProcess(id,[&](int instance) {
        const bool previousFailure=il::failed;
        bool ok=false;void* findArgs[]{&instance};
        auto collider=il::Invoke(findById,nullptr,findArgs,&ok);
        if(!ok||!collider){il::failed=previousFailure;return Purpose::Unknown;}
        void* args[]{volumeType};auto volume=il::Invoke(getComponent,collider,args,&ok);
        il::failed=previousFailure;
        return !ok?Purpose::Unknown:volume?Purpose::PostProcess:Purpose::Physical;
    });
}
bool Queries::FilterSphereHit(Vec3 start,float radius,Vec3 direction,float distance,
                              int mask,int triggers,bool found,NativeHit& hit) {
    if(!found||!IsPostProcessCollider(hit.colliderId))return found;
    const bool previousFailure=il::failed;
    auto hits=static_cast<il::Array*>(il::gchandle_get_target(hitsRoot));
    if(!hits||hits->length!=256)return found;
    bool ok=false;void* args[]{&start,&radius,&direction,hits,&distance,&mask,&triggers};
    auto result=il::Invoke(sphereCastNonAlloc,nullptr,args,&ok);
    const int count=result?il::Value<int>(result):-1;
    il::failed=previousFailure;
    // An unavailable or implausible result retains the original blocking hit.
    // It must never turn an incomplete query into permission to cross a wall.
    if(!ok||count<0||count>=256)return found;
    const auto data=reinterpret_cast<const NativeHit*>(reinterpret_cast<const uint8_t*>(hits)+offsetof(il::Array,items));
    NativeHit nearest{};
    const bool physical=NearestPhysical(std::span(data,size_t(count)),distance,
        [&](int id){return IsPostProcessCollider(id);},nearest);
    if(physical)hit=nearest;
    return physical;
}
}
