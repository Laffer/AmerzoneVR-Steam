#pragma once
namespace graphics72 {
enum class SlotRestore {Foreign,Restored,Failed};
// QualitySettings.renderPipeline belongs to the CURRENT quality slot. Restore
// an owned slot before native SetQualityLevel leaves it; never replace a
// foreign pipeline selected by the game in the meantime.
template<class Set> SlotRestore RestoreOwnedSlot(void* current,void* custom,void* original,Set set){
    if(!custom||current!=custom)return SlotRestore::Foreign;
    if(!original||!set(original))return SlotRestore::Failed;
    return SlotRestore::Restored;
}
}
