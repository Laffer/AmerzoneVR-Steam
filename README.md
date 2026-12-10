# AmerzoneVR

A Windows OpenXR mod for **Amerzone - The Explorer's Legacy** (2025 remake). Both eyes render through the game's HDRP renderer in the same game frame, with headset tracking and independent eye projections.

- Native headset resolution, corrected stereo shadows, native zoom and interaction UI depth.
- Free walking with WASD or a gamepad's left stick, including a choice of headset or game forward.
- A VR settings panel with 65 controls, individual graphics settings, optional body hiding and mouse/stick pitch locking.
- FPS, frame interval and separate CPU/GPU render times while the settings panel is open.
- Optional DLSS presets, fog removal and rendering optimizations.

**v0.1.1 fixes the missing old-computer display in stereo VR**, including the plane-computer puzzle. World-space UI geometry is now prepared for both eye cameras before scene culling. The fix is enabled for existing INIs as well as fresh installs.

## Download and start

1. Download the latest Windows package from [Releases](https://github.com/farmerarmor/AmerzoneVR/releases) and extract the complete folder to a writable location. Allow about 2 GB free space.
2. Connect your headset and start its OpenXR runtime. Install the [Microsoft Visual C++ x64 Redistributable](https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist?view=msvc-170) if needed.
3. Close Amerzone. Run **Launch Amerzone VR.cmd**. The control panel searches Steam and GOG installs; use **Browse** if it does not find yours. The first run prepares VR files, and **Launch in VR** starts the game through its store.
4. First-time setup downloads a portable helper and generates walking data from your installed game. This needs internet access and can take several minutes. Completed chapters are retained if setup is interrupted. Later launches reuse the data.
5. Wait for the mod to load, then load your save. Press **F2** while looking forward to recenter.

The mod runs from its extracted folder. Game binaries and game meshes are not included in the download. Setup reads your game and writes its data/settings beside the mod. Ordinary desktop play still uses your usual game-library launch.

Compatibility targets the supported **GOG and Steam x64 builds**, Direct3D11 and Windows x64. Oculus OpenXR was tested. The launcher checks the executable, UnityPlayer, GameAssembly and IL2CPP metadata before loading. The supported game executable SHA-256 is `FB2540CE79AC9114CD89A46E69A79E3FCA6618B23C1A3BD3706397332F50350D`.

### Steam build status

Steam and GOG are fingerprinted as separate builds by the launcher and walking-data setup. The Steam build shares the GOG `Amerzone.exe` and `UnityPlayer.dll`, but has different `GameAssembly.dll` and `Amerzone_Data/il2cpp_data/Metadata/global-metadata.dat` hashes: `8E9068FE58564314DA5E30E727420BB6C7457A3B284962E7FA0A2DC17D3914CB` and `21009A6CB7B1B35B2427C491488398BB72A71869800630D406E95E342766BDFF`. The Steam port is **experimental and not runtime-validated**. GOG launch support is included by known file signatures, but this control panel's GOG detection and launch path have not been tested with a GOG installation. Native bindings use runtime signature and layout guards; confirm stereo rendering, interaction, walking and transitions in game before treating either store build as fully validated.

## Controls

| Input | Action |
| --- | --- |
| F2 | Recenter the headset |
| F3 | Toggle the game's desktop view on a virtual screen |
| Home | Open/close VR settings |
| Arrows / D-pad | Select a setting and change its draft value |
| Tab / gamepad shoulders | Change settings category |
| Enter / A | Apply and save settings |
| Esc / B | Close settings and discard draft edits |
| R, while settings are open | Restore default graphics choices in the draft |
| WASD / left stick | Free walking |
| Shift, while walking | Sprint |
| Hold Ctrl, while walking | Temporarily pass through blocking collision at the current height |
| F9 | Return to the authored camera node |
| F6 | Cycle DLSS Off, Quality, Balanced, Performance, Ultra Performance |

Use the game's normal mouse/keyboard or gamepad controls for interactions and zoom. Free walking starts ON and is toggled under **Home > Walking > Free walking**; plain F8 no longer changes it. Walking direction is also under Walking. **VR rendering** contains body hiding and pitch lock. Pitch lock preserves horizontal turning and lets vertical input move the interaction cursor.

## Settings and performance

The panel exposes the game's individual Low/Medium/High graphics differences, reflections, ambient occlusion, fog, post effects and VR options. Enter/A applies and saves; closing without applying discards edits. A setting displays Unavailable if its exact native binding cannot be verified.

Fresh installs create `AmerzoneVR.ini` from `AmerzoneVR.default.ini`. Existing settings are preserved. DLSS starts OFF; on some hardware/scenes its reconstruction cost outweighs the reduced scene rendering. NVIDIA RTX hardware is required for DLSS.

World-space computer UI uses `[UI] WorldSpaceGeometry=1`, which is also the default when the key is absent from an older INI. Set it to `0` and restart only if you need to compare the previous rendering behavior. F3 also provides a virtual-screen workaround for the affected computer in v0.1.0.

Depth of field and the other listed post effects, decals and the selected 2D fog/mist family are disabled initially. They remain optional through the panel or INI. Retained eye history and the accepted CPU reuse features start ON. These optimizations can have visual tradeoffs in some scenes; choose the appearance you prefer.

The panel's CPU value covers the main-thread render calls after XR waiting. GPU timing covers native rendering and delivery copies before presentation. FPS counts submitted app frames. These are app-render measurements with different boundaries from ODT/compositor timings.

## Limits and removal

This is an early release. Some walking paths can still snag or lack useful surfaces; held Ctrl provides a momentary bypass, and F9 returns to the authored node. Authored interactions and area transitions can still have edge cases. Turning-related frame dips are not fully resolved.

For updates, close the game and copy the contents of the new archive's `AmerzoneVR-0.1.1` folder into your existing mod folder, replacing the supplied files. The package provides a default template rather than overwriting your personal INI. Setup reuses matching walking files. For an existing v0.1.0 installation, replacing only `AmerzoneVR.dll` also applies this computer-screen fix. To remove the mod, close the game and delete the extracted mod folder.

## Build from source

Use Visual Studio with Desktop development with C++, a Windows SDK, CMake 3.24 or newer, and .NET 8 SDK. Obtain the pinned OpenXR-SDK and NVIDIA DLSS SDK described in [THIRD-PARTY.md](THIRD-PARTY.md).

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DOPENXR_SDK_SOURCE="C:/SDKs/OpenXR-SDK" -DAMERZONEVR_DLSS_SDK_DIR="C:/SDKs/DLSS"
cmake --build build --config Release
dotnet publish installer/AmerzoneVR.Control.csproj -c Release -r win-x64 --self-contained true -p:PublishSingleFile=true -p:IncludeAllContentForSelfExtract=true -p:DebugType=None -p:DebugSymbols=false -o build/bin/Release
ctest --test-dir build -C Release --output-on-failure
python scripts/package.py --binary-dir build/bin/Release
```

The source build includes 27 CPU tests. Optional local D3D11 panel/timestamp fixtures are separate targets. The release uses the headset-tested runtime; compiled code and initialized data from 33 mod/launcher/MinHook objects were checked against the clean source build. Only its embedded debug-symbol filename was shortened for distribution. No debug symbols, captures, personal settings or extracted game data are published.

