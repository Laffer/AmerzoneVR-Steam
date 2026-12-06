#include "WalkingContext.h"
#include "WalkingContextPolicy.h"
#include "Il2Cpp.h"
#include <vector>

namespace walkingcontext { namespace {
void* findObjects{}; void* coreBox{}; void* nextObject{}; void* startOn{};
void* navFragmentClass{}; void* camFragmentClass{}; void* jumpClass{};
void* instructionClass{}; void* conditionClass{}; void* currentCamField{};
void* navBoxClass{}; void* camBoxClass{};
void* articyManager{}; void* interactions{}; void* navigation{}; void* cameraManager{};
uint32_t managerRoots[4]{};
void* setCutNextBlend{}; void* forceCameraPosition{}; void* updateCameraState{}; void* defaultWorldUp{};
void* transitionsField{};
// Exact-build unboxed CinemachineVirtualCameraBase.TransitionParams.
struct TransitionParams { int hint; bool inheritPosition; uint8_t padding[3]; void* onLive; };
static_assert(sizeof(TransitionParams)==16 && offsetof(TransitionParams,inheritPosition)==4);
void* transitionCamera{};
bool restoreInherit{}, inheritedPosition{}, cutRequested{}, previousCut{};
Vec3 expectedNativePosition{};
float worldScale = 1;
bool enabled{};
uint64_t discoverAt{}, scanAt{}, cooldownUntil{}, handoffStarted{}, reportHoldAt{};
void* sourceBox{}; void* destinationBox{};
uint32_t sourceRoot{}, destinationRoot{};
HandoffPose handoff{};
RouteRetry routeRetry;

void* Field(void* object, const char* name) {
    if (!object) return nullptr;
    for (auto c = static_cast<il::Object*>(object)->klass; c; c = il::class_get_parent(c))
        if (auto field = il::class_get_field_from_name(c, name)) return field;
    return nullptr;
}
template<class T> T Read(void* object, const char* name) {
    T value{};
    if (auto field = Field(object, name)) il::field_get_value(object, field, &value);
    return value;
}
bool Is(void* object, void* klass) {
    return object && static_cast<il::Object*>(object)->klass == klass;
}
bool Alive(void* object) {
    if (!object) return false;
    static auto alive = il::Exact("UnityEngine", "Object", "IsNativeObjectAlive", {"UnityEngine.Object"});
    void* args[]{object};
    return il::Value<bool>(il::Invoke(alive, nullptr, args));
}
Vec3 Position(void* component) {
    return il::Value<Vec3>(il::Call(il::Call(component, "get_transform"), "get_position"));
}
int Scene(void* component) {
    return il::Value<int>(il::Call(il::Call(component, "get_gameObject"), "get_scene"));
}
void* Box(void* name) {
    if (!name) return nullptr;
    void* args[]{name};
    return il::Invoke(coreBox, nullptr, args);
}
bool SameName(void* a, void* b) { return a && b && il::Text(a) == il::Text(b); }

struct List {
    il::Array* items{}; int count{}; uint32_t root{}; bool valid{};
    explicit List(void* object, int limit = 128) {
        count = Read<int>(object, "_size");
        auto array = Read<il::Array*>(object, "_items");
        if (array && count >= 0 && count <= limit && count <= array->length) {
            root = il::gchandle_new(array, false);
            if (root) { items = array; valid = true; }
        }
        if (!items) count = 0;
    }
    ~List() { if (root) il::gchandle_free(root); }
    bool Contains(void* object) const {
        for (int i = 0; i < count; ++i) if (items->items[i] == object) return true;
        return false;
    }
};

void Discover() {
    if (GetTickCount64() < discoverAt) return;
    discoverAt = GetTickCount64() + 2000;
    void** objects[]{&articyManager, &interactions, &navigation, &cameraManager};
    const char* names[]{"ArticyManager", "InteractionManager", "NavigationManager", "CameraManager"};
    for (int i = 0; i < 4; ++i) {
        if (Alive(*objects[i])) continue;
        if (managerRoots[i]) il::gchandle_free(managerRoots[i]);
        *objects[i] = nullptr; managerRoots[i] = 0;
        auto cls = il::Class("", names[i]);
        if (!cls) continue;
        void* args[]{il::type_get_object(il::class_get_type(cls))};
        auto array = static_cast<il::Array*>(il::Invoke(findObjects, nullptr, args));
        if (array && array->length == 1) {
            *objects[i] = array->items[0];
            managerRoots[i] = il::gchandle_new(*objects[i], false);
        }
    }
}

void RequestNativeCut() {
    if (!cutRequested) {
        previousCut = Read<bool>(cameraManager,"cutNextBlend");
        cutRequested = true;
    }
    bool yes = true;
    void* args[]{&yes};
    il::Invoke(setCutNextBlend,cameraManager,args);
}

void RestoreTransitionSettings() {
    const bool previousFailure = il::failed;
    il::failed = false;
    if (restoreInherit && Alive(transitionCamera)) {
        TransitionParams value{};
        il::field_get_value(transitionCamera,transitionsField,&value);
        value.inheritPosition = inheritedPosition;
        il::field_set_value(transitionCamera,transitionsField,&value);
    }
    // The native blend callback normally consumes the one-shot flag. If it did
    // not, remove our request before an unrelated authored transition can use it.
    if (cutRequested && Alive(cameraManager) && Read<bool>(cameraManager,"cutNextBlend")) {
        void* args[]{&previousCut};
        il::Invoke(setCutNextBlend,cameraManager,args);
    }
    if (il::failed) Log("Walking cut settings could not all be restored after native state change");
    transitionCamera = nullptr; restoreInherit = cutRequested = false;
    il::failed = previousFailure;
}

bool PrimeDestination(void* target, void* brain) {
    auto camera = Read<void*>(target,"vcam");
    if (!Alive(camera) || !Alive(brain)) return false;
    transitionCamera = camera;
    TransitionParams value{};
    il::field_get_value(camera,transitionsField,&value);
    inheritedPosition = value.inheritPosition;
    restoreInherit = true;
    value.inheritPosition = false;
    il::field_set_value(camera,transitionsField,&value);
    const auto transform = il::Call(camera,"get_transform");
    auto position = il::Value<Vec3>(il::Call(transform,"get_position"));
    auto rotation = il::Value<Quat>(il::Call(transform,"get_rotation"));
    auto up = il::Value<Vec3>(il::Invoke(defaultWorldUp,brain));
    if (!gameplaymath::Finite(position) || !gameplaymath::Finite(up)) return false;
    expectedNativePosition = position;
    void* force[]{&position,&rotation};
    il::Invoke(forceCameraPosition,camera,force);
    // Negative delta resets the native component pipeline's damping/history.
    float resetDelta = -1.f;
    void* update[]{&up,&resetDelta};
    il::Invoke(updateCameraState,camera,update);
    RequestNativeCut();
    return !il::failed;
}

bool EnabledInteraction(void* nav) {
    auto set = Read<void*>(interactions, "enabledInteractions");
    void* args[]{nav};
    return set && il::Value<bool>(il::Call(set, "Contains", {"IInteraction"}, args));
}
bool NativeContinuation(void* navFragment, void* targetFragment, bool destinationAvailable) {
    void* args[]{navFragment};
    auto next = il::Invoke(nextObject, nullptr, args);
    for (int depth = 0; depth < 8 && Is(next, jumpClass); ++depth) {
        next = il::Call(next, "get_Target");
    }
    Continuation kind = Continuation::Other;
    if (next==targetFragment && Is(next,camFragmentClass)) kind=Continuation::Destination;
    else if (Is(next,instructionClass)) kind=Continuation::Script;
    else if (Is(next,conditionClass)) kind=Continuation::Condition;
    // The game's completion delegate executes these steps and their conditions.
    // Inspection never calls a script, or starts its destination directly.
    return AllowsNativeContinuation(kind,destinationAvailable);
}

bool AdoptDestination(void* source, void* expectedFragment, Vec3 expectedPosition) {
    auto state=Read<void*>(articyManager,"currentState");
    void* active{};
    il::field_static_get_value(currentCamField,&active);
    if (!Is(state,camFragmentClass) || !Is(active,camBoxClass) || !Alive(active) ||
        Read<int>(active,"cameraType")!=0 || Scene(active)!=Scene(source) ||
        !SameName(il::Call(state,"get_TechnicalName"),il::Call(expectedFragment,"get_TechnicalName")) ||
        !SameName(il::Call(active,"get_Techname"),il::Call(state,"get_TechnicalName"))) return false;
    const auto actualPosition=Position(Read<void*>(active,"vcam"));
    if (!gameplaymath::Finite(actualPosition) ||
        gameplaymath::Length(actualPosition-expectedPosition)>1.25f*worldScale) return false;
    const auto root=il::gchandle_new(active,false);
    if (!root) return false;
    if (destinationRoot) il::gchandle_free(destinationRoot);
    destinationRoot=root; destinationBox=active;
    return true;
}

bool SupportedNav(void* nav) {
    if (!Is(nav, navBoxClass) || !Alive(nav)) return false;
    struct Layout { const char* name; const char* type; size_t offset; };
    constexpr Layout fields[]{
        {"vcam", "Cinemachine.CinemachineVirtualCamera", 0xc8},
        {"originTechname", "System.String", 0xd0},
        {"targetTechname", "System.String", 0xe0},
        {"targetTransform", "UnityEngine.Transform", 0xe8},
        {"OnPathEnded", "System.Action", 0x100},
        {"<Navigating>k__BackingField", "System.Boolean", 0x108},
        {"triggersToActivateOnSkip", "System.Collections.Generic.List<TriggerCollider>", 0x138}
    };
    for (const auto& layout : fields) {
        auto field = Field(nav, layout.name);
        if (!field || il::field_get_offset(field) != layout.offset ||
            il::Type(il::field_get_type(field)) != layout.type) return false;
    }
    return true;
}

bool Transition(void* current, void* nav, void* fragment, void* target, void* targetFragment,
                Vec3 position, Quat rotation, void* brain) {
    if (!brain || !cameraManager) return false;
    auto navRoot = il::gchandle_new(nav, false);
    auto vcam = Read<void*>(nav, "vcam");
    auto vcamRoot = vcam ? il::gchandle_new(vcam, false) : 0;
    if (!navRoot || !vcamRoot) {
        if (navRoot) il::gchandle_free(navRoot);
        if (vcamRoot) il::gchandle_free(vcamRoot);
        return false;
    }
    sourceRoot = il::gchandle_new(current, false);
    destinationRoot = il::gchandle_new(target, false);
    if (!sourceRoot || !destinationRoot) {
        Reset(); il::gchandle_free(navRoot); il::gchandle_free(vcamRoot); return false;
    }
    sourceBox = current; destinationBox = target;
    const auto sourceName=il::Text(il::Call(current,"get_Techname"));
    const auto routeName=il::Text(il::Call(nav,"get_Techname"));
    auto end=Position(Read<void*>(nav,"targetTransform"));
    handoff = {position, rotation};
    handoffStarted = GetTickCount64(); reportHoldAt = handoffStarted+1000;
    Log("Walking area transition route=%s from=%s to=%s position=(%.4f %.4f %.4f)",
        il::Text(il::Call(nav, "get_Techname")).c_str(),
        il::Text(il::Call(current, "get_Techname")).c_str(),
        il::Text(il::Call(target, "get_Techname")).c_str(), position.x, position.y, position.z);

    // Enter the same already-valid branch as a native click. Its modules and
    // scripts run normally before completing its movement at the arrived node.
    bool checkBranches = true;
    void* args[]{fragment, &checkBranches};
    RequestNativeCut();
    il::Invoke(startOn, articyManager, args);
    auto callback = Read<void*>(nav, "OnPathEnded");
    const bool ownsCompletion = !il::failed && Read<void*>(navigation, "currentNavBox") == nav &&
        Read<bool>(nav, "<Navigating>k__BackingField") && callback;
    if (ownsCompletion) {
        auto transform = il::Call(vcam, "get_transform");
        void* setPosition[]{&end};
        il::Call(transform, "set_position", {"UnityEngine.Vector3"}, setPosition);
        bool no = false;
        il::field_set_value(nav, Field(nav, "<Navigating>k__BackingField"), &no);
        auto callbackRoot = il::gchandle_new(callback, false);
        il::Call(callback, "Invoke");
        if (callbackRoot) il::gchandle_free(callbackRoot);
        auto gameObject = il::Call(vcam, "get_gameObject");
        void* deactivate[]{&no};
        il::Call(gameObject, "SetActive", {"System.Boolean"}, deactivate);
    }
    // Native instructions may have already completed navigation or activated a
    // different scene instance of the expected camera. Use the native result.
    bool complete = !il::failed && !Read<void*>(navigation,"currentNavBox") &&
        AdoptDestination(current,targetFragment,end);
    if (complete) complete=PrimeDestination(destinationBox,brain);
    if (!complete) {
        auto state=Read<void*>(articyManager,"currentState");
        Log("Walking area transition yielded route=%s state=%s ownedCompletion=%d navigating=%d skipped=%d activeNav=%d apiFailure=%d; later area updates remain available",
            routeName.c_str(),il::Text(il::Call(state,"get_TechnicalName")).c_str(),ownsCompletion,
            Read<bool>(nav,"<Navigating>k__BackingField"),Read<bool>(nav,"skipped"),
            Read<void*>(navigation,"currentNavBox")!=nullptr,il::failed);
        Reset();
        routeRetry.Defer(sourceName,routeName,GetTickCount64());
    }
    il::gchandle_free(navRoot); il::gchandle_free(vcamRoot);
    cooldownUntil = GetTickCount64() + 750;
    return complete;
}
} // namespace

void Reset() {
    RestoreTransitionSettings();
    if (sourceRoot) il::gchandle_free(sourceRoot);
    if (destinationRoot) il::gchandle_free(destinationRoot);
    sourceRoot = destinationRoot = 0;
    sourceBox = destinationBox = nullptr;
}
bool Waiting() { return destinationBox != nullptr; }

bool Continue(void* box, Vec3 nativePosition, Quat nativeRotation, bool nativeReady,
              Vec3& offset, Quat& bias) {
    if (!Waiting()) return false;
    const auto node = box==destinationBox ? HandoffNode::Destination :
                      box==sourceBox ? HandoffNode::Source : HandoffNode::Other;
    const auto step = NextHandoffStep(node,nativeReady,nativePosition,expectedNativePosition,worldScale);
    if (step==HandoffStep::Cancel) {
        Log("Walking area handoff yielded to a different native state");
        Reset(); return false;
    }
    handoff.Rebase(nativePosition, nativeRotation, offset, bias);
    if (step==HandoffStep::Complete) {
        Log("Walking area cut handoff completed in %llums; world position retained offset=(%.4f %.4f %.4f)",
            GetTickCount64()-handoffStarted,offset.x, offset.y, offset.z);
        Reset();
    } else if (GetTickCount64()>=reportHoldAt) {
        reportHoldAt=GetTickCount64()+5000;
        Log("Walking area cut holding pose elapsed=%llums ready=%d destination=%d nativeDistance=%.4f cutPending=%d",
            GetTickCount64()-handoffStarted,nativeReady,node==HandoffNode::Destination,
            gameplaymath::Length(nativePosition-expectedNativePosition),Read<bool>(cameraManager,"cutNextBlend"));
    }
    return true;
}

void Install(float scale) {
    worldScale = scale;
    enabled = GetPrivateProfileIntW(L"Locomotion", L"SyncInteractionArea", 1,
        (modulePath.parent_path() / L"AmerzoneVR.ini").c_str()) != 0;
    findObjects = il::Exact("UnityEngine", "Resources", "FindObjectsOfTypeAll", {"System.Type"});
    coreBox = il::Exact("", "Core", "GetBox", {"System.String"});
    nextObject = il::Exact("", "ArticyExtensions", "GetNextArticyObject", {"Articy.Unity.ArticyObject"});
    startOn = il::Exact("", "ArticyManager", "StartOn", {"Articy.Unity.ArticyObject", "System.Boolean"});
    navFragmentClass = il::Class("Articy.AmerzoneRemake", "InputNav_Interaction");
    camFragmentClass = il::Class("Articy.AmerzoneRemake", "GameplayCam_State");
    jumpClass = il::Class("Articy.AmerzoneRemake", "Jump");
    instructionClass=il::Class("Articy.AmerzoneRemake","Instruction");
    conditionClass=il::Class("Articy.AmerzoneRemake","Condition");
    auto gameplayManagerClass=il::Class("","GameplayCamManager");
    currentCamField=gameplayManagerClass ? il::class_get_field_from_name(gameplayManagerClass,"currentCam") : nullptr;
    navBoxClass = il::Class("", "NavigationBox"); camBoxClass = il::Class("", "GameplayCamBox");
    const auto cameraClass = il::Class("", "CameraManager");
    const auto vcamClass = il::Class("Cinemachine","CinemachineVirtualCamera");
    auto cutField = cameraClass ? il::class_get_field_from_name(cameraClass,"cutNextBlend") : nullptr;
    setCutNextBlend = il::Exact(cameraClass,"set_CutNextBlend",{"System.Boolean"});
    forceCameraPosition = il::Exact(vcamClass,"ForceCameraPosition",{"UnityEngine.Vector3","UnityEngine.Quaternion"});
    updateCameraState = il::Exact(vcamClass,"InternalUpdateCameraState",{"UnityEngine.Vector3","System.Single"});
    defaultWorldUp = il::Exact("Cinemachine","CinemachineBrain","get_DefaultWorldUp");
    transitionsField = vcamClass ? il::class_get_field_from_name(vcamClass,"m_Transitions") : nullptr;
    const auto classFromType = reinterpret_cast<void*(*)(void*)>(GetProcAddress(GetModuleHandleW(L"GameAssembly.dll"),"il2cpp_class_from_type"));
    auto paramsClass = classFromType && transitionsField ? classFromType(il::field_get_type(transitionsField)) : nullptr;
    uint32_t alignment{};
    auto inheritField = paramsClass ? il::class_get_field_from_name(paramsClass,"m_InheritPosition") : nullptr;
    const bool cutLayout = cutField && il::Type(il::field_get_type(cutField))=="System.Boolean" &&
        il::field_get_offset(cutField)==0xec && transitionsField &&
        il::field_get_offset(transitionsField)==0x110 && paramsClass &&
        il::class_value_size(paramsClass,&alignment)==sizeof(TransitionParams) && inheritField &&
        il::Type(il::field_get_type(inheritField))=="System.Boolean" &&
        il::field_get_offset(inheritField)==sizeof(il::Object)+offsetof(TransitionParams,inheritPosition);
    const auto assembly = reinterpret_cast<uintptr_t>(GetModuleHandleW(L"GameAssembly.dll"));
    enabled = enabled && findObjects && coreBox && nextObject && navFragmentClass && camFragmentClass &&
        jumpClass && navBoxClass && camBoxClass &&
        instructionClass && conditionClass && currentCamField &&
        il::Type(il::field_get_type(currentCamField))=="GameplayCamBox" &&
        reinterpret_cast<uintptr_t>(il::Pointer(startOn)) == assembly + 0x7b1ea0 && cutLayout && defaultWorldUp &&
        reinterpret_cast<uintptr_t>(il::Pointer(setCutNextBlend))==assembly+0x7b9e00 &&
        reinterpret_cast<uintptr_t>(il::Pointer(forceCameraPosition))==assembly+0x8ac270 &&
        reinterpret_cast<uintptr_t>(il::Pointer(updateCameraState))==assembly+0x8a8f00;
    Log("Walking native interaction-area synchronization available=%d nativeCutLayout=%d", enabled,cutLayout);
}

void Update(void* current, Vec3 position, Quat rotation, bool (*clearPath)(Vec3, Vec3), void* brain) {
    const auto now = GetTickCount64();
    if (!enabled || Waiting() || now < scanAt || now < cooldownUntil) return;
    scanAt = now + 150;
    const bool previousFailure = il::failed;
    il::failed = false;
    Discover();
    auto currentFragment = Read<void*>(articyManager, "currentState");
    const auto currentName = il::Call(current, "get_Techname");
    if (articyManager && interactions && navigation && Is(currentFragment, camFragmentClass) &&
        SameName(il::Call(currentFragment, "get_TechnicalName"), currentName) &&
        !Read<void*>(navigation, "currentNavBox")) {
        auto nativeBox = il::Call(articyManager, "get_Box");
        List branches(Read<void*>(nativeBox, "branches"), 64);
        List destinations(Read<void*>(articyManager, "availableBranches"));
        const auto origin = Position(Read<void*>(current, "vcam"));
        const int currentScene = Scene(current);
        float nearest = std::numeric_limits<float>::infinity();
        void* chosen{}; void* chosenFragment{}; void* chosenTarget{}; void* chosenDestination{};
        for (int i = 0; i < branches.count; ++i) {
            auto branch = branches.items->items[i];
            auto fragment = Read<void*>(branch, "<Target>k__BackingField");
            if (!Is(fragment, navFragmentClass) || !Read<bool>(branch, "<IsValid>k__BackingField")) continue;
            List path(Read<void*>(branch, "<Path>k__BackingField"));
            if (!path.count || path.items->items[0] != currentFragment ||
                path.items->items[path.count - 1] != fragment) continue;
            auto nav = Box(il::Call(fragment, "get_TechnicalName"));
            if (!SupportedNav(nav) || !SameName(Read<void*>(nav, "originTechname"), currentName)) continue;
            if (!routeRetry.Allowed(il::Text(currentName),il::Text(il::Call(nav,"get_Techname")),now)) continue;
            auto target = Box(Read<void*>(nav, "targetTechname"));
            if (!Is(target, camBoxClass) || !Alive(target) || target == current) continue;
            auto endTransform = Read<void*>(nav, "targetTransform");
            if (!Alive(endTransform)) continue;
            const auto end = Position(endTransform);
            const float distance = NodeDistance(position, origin, end, worldScale);
            if (distance >= nearest || !std::isfinite(distance)) continue;
            void* targetFragment{};
            for (int d = 0; d < destinations.count; ++d) {
                auto available = destinations.items->items[d];
                if (Is(available, camFragmentClass) && SameName(il::Call(available, "get_TechnicalName"),
                        Read<void*>(nav, "targetTechname"))) {
                    targetFragment = available; break;
                }
            }
            const bool available=targetFragment && destinations.Contains(targetFragment);
            RoutePermissions permissions{true, EnabledInteraction(nav), true,
                available, Read<int>(target, "cameraType") == 0,
                currentScene != 0 && currentScene == Scene(target), NativeContinuation(fragment,targetFragment,available)};
            if (!permissions.Allowed() || il::failed) continue;
            // Skip-only triggers can represent authored events along a route.
            // Keep those routes native until their walking trigger path is known.
            auto triggerList = Read<void*>(nav, "triggersToActivateOnSkip");
            List triggers(triggerList);
            if ((triggerList && !triggers.valid) || triggers.count ||
                !clearPath || !clearPath(position, end)) continue;
            nearest = distance; chosen = nav; chosenFragment = fragment; chosenTarget = target;
            chosenDestination = targetFragment;
        }
#if defined(AMERZONEVR_CONTEXT_READ_ONLY)
        Log("Walking area read-only selector source=%s branches=%d destinations=%d selected=%s distance=%.4f nativeFailure=%d",
            il::Text(currentName).c_str(), branches.count, destinations.count,
            chosen ? il::Text(il::Call(chosen,"get_Techname")).c_str() : "none", nearest, il::failed);
#else
        if (chosen && !il::failed) Transition(current, chosen, chosenFragment, chosenTarget, chosenDestination, position, rotation,brain);
#endif
    }
    if (il::failed) {
        enabled = false;
        Log("Walking area synchronization disabled after optional API failure; free walking remains available");
    }
    il::failed = previousFailure;
}
}
