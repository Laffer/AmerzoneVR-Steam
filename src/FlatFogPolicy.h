#pragma once
#include <string_view>
namespace flatfog {
inline std::string_view OriginalName(std::string_view name){
    constexpr std::string_view suffix=" (Instance)";
    return name.ends_with(suffix)?name.substr(0,name.size()-suffix.size()):name;
}
inline bool FogMaterial(std::string_view shader,std::string_view material){
    material=OriginalName(material);
    return shader=="Shader Graphs/SG_FogFX"&&(material=="FX_Smoke03"||material=="FX_Smoke05");
}
inline bool FogEffect(std::string_view asset){
    asset=OriginalName(asset);
    return asset=="FX_ExteriorSmokeWind01FadeCam"||asset=="FX_EggAreaSmokeFadeCam"||
        asset=="FX_EggAreaSmokeFadeCamUnlit"||asset=="FX_UnderwaterSmokeFadeCam";
}
}
