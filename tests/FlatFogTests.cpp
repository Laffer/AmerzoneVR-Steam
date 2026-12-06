#include "FlatFogPolicy.h"
#include <cassert>
#include <cstdio>
int main(){
    using namespace flatfog;
    for(auto material:{"FX_Smoke03","FX_Smoke05","FX_Smoke05 (Instance)"})assert(FogMaterial("Shader Graphs/SG_FogFX",material));
    for(auto material:{"FX_GodRays01","FX_GodRays03","FX_PointGlow01","FX_SpotGlow01","LightMatWindows01","FX_HeadLight_Hydraflot","FX_Smoke03_suffix"})assert(!FogMaterial("Shader Graphs/SG_FogFX",material));
    assert(!FogMaterial("HDRP/Lit","FX_Smoke05"));
    for(auto asset:{"FX_ExteriorSmokeWind01FadeCam","FX_EggAreaSmokeFadeCam","FX_EggAreaSmokeFadeCamUnlit","FX_UnderwaterSmokeFadeCam","FX_ExteriorSmokeWind01FadeCam (Instance)"})assert(FogEffect(asset));
    for(auto asset:{"FX_SmokeSteam01","FX_SmokeSteam02Unlit","FX_SmokeRocket01","FX_BreakWallFall","FX_Fire01","FX_ExteriorSmokeWind01FadeCamExtra"})assert(!FogEffect(asset));
    puts("PASS exact fog-card and camera-fade mist selection; god rays, glows, headlight, water, steam, fire and impact effects are excluded.");
}
