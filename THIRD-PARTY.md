# Third-party components

- [MinHook](https://github.com/TsudaKageyu/minhook) source is included under its [BSD license](vendor/minhook/LICENSE.txt).
- The static OpenXR loader uses [Khronos OpenXR-SDK](https://github.com/KhronosGroup/OpenXR-SDK/tree/64f2b37c8c6da3d83c9b4d11865ba1fb752cb8ec), revision `64f2b37c8c6da3d83c9b4d11865ba1fb752cb8ec` (OpenXR 1.1.60). See its [license](vendor/openxr/LICENSE) and [copying notices](vendor/openxr/COPYING.adoc). Obtain that source separately for a build.
- NVIDIA DLSS uses the NVIDIA RTX SDK under its [license](vendor/dlss/LICENSE.txt). The external SDK revision is recorded in [provenance.json](vendor/dlss/provenance.json). Obtain [NVIDIA/DLSS](https://github.com/NVIDIA/DLSS/tree/9981c6350dc58c0ce21f024fd65e31e851c31689) at that revision for the build headers/library. The release includes the matching DLSS runtime 310.9.16, SHA-256 `D00B5B0AB29C3CA101B70C3A5ECB3A01B7EF33766A3383A28A18623083E6123E`. NVIDIA's terms govern those components; they are not relicensed by this project.
- The walking-data helper downloads an official [CPython 3.13.17 Windows embeddable runtime](https://www.python.org/downloads/release/python-31317/) and pinned Python packages. Downloads are hash verified. They stay local under `.runtime`; their original license notices remain with them.
- Setup uses [UnityPy](https://github.com/K0lb3/UnityPy), NumPy and their dependencies to read the player's game files. Their pinned artifact URLs/hashes are in [requirements.lock](scripts/requirements.lock).
- The pure-Python `tpk_ar` dependency is bundled as a wheel built from its unmodified 0.2.4 source distribution because upstream supplies source only. Its [MIT license](vendor/python-wheels/tpk_ar-LICENSE.txt) and [source/wheel provenance](vendor/python-wheels/provenance.json) are included.

This software contains source code provided by NVIDIA Corporation.

Amerzone game binaries, meshes, textures, saves and extracted walking data are not distributed. Setup generates the walking fallback locally from the supported installation.
