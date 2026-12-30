# Third-Party Notices

Vestige is licensed under the MIT License (see [LICENSE](LICENSE)). This file
lists the third-party software and assets shipped with or pulled into the
build, along with their licenses and source URLs. Update this file whenever a
dependency is added, removed, or version-bumped.

For asset attributions (textures, models, fonts), see [ASSET_LICENSES.md](ASSET_LICENSES.md).

---

## Dependencies fetched at configure time (`external/CMakeLists.txt`)

These are pulled in via CMake `FetchContent` and built from source. Each
`GIT_TAG` / version is pinned in `external/CMakeLists.txt`. Update both
this file and the audit tool's NVD dependency list when bumping a pin.
Most rows below pin a release; imgui-filebrowser pins an exact commit on a
branch because upstream publishes no release tag — see "Branch-commit pins"
below.
`nlohmann/json` is fetched via URL tarball, not git tag.

| Dependency       | Version                                         | License                                           | Source |
|------------------|-------------------------------------------------|---------------------------------------------------|--------|
| GLFW             | 3.4 (held; see DEPENDENCY_STANDARDS §4)         | zlib                                              | <https://github.com/glfw/glfw> |
| GLM              | 1.0.3                                           | MIT (modified)                                    | <https://github.com/g-truc/glm> |
| Dear ImGui       | v1.93.1-docking (commit `144727fa`)             | MIT                                               | <https://github.com/ocornut/imgui> |
| ImGuizmo         | `1.10`                                          | MIT                                               | <https://github.com/CedricGuillemet/ImGuizmo> |
| imgui-filebrowser| commit `47a18845` (master branch, see below)    | MIT                                               | <https://github.com/AirGuanZ/imgui-filebrowser> |
| imgui-node-editor| v0.9.4                                          | MIT                                               | <https://github.com/thedmd/imgui-node-editor> |
| ImPlot           | v1.1 (commit `819f2006`)                        | MIT                                               | <https://github.com/epezent/implot> |
| FreeType         | VER-2-15-0                                      | FreeType Project License (BSD-style) — chosen over GPLv2 | <https://github.com/freetype/freetype> (official mirror; build fetches this) |
| tinyexr          | v3.4.0                                          | BSD 3-Clause                                      | <https://github.com/syoyo/tinyexr> |
| tinygltf         | v3.0.0 (held; see DEPENDENCY_STANDARDS §4)      | MIT                                               | <https://github.com/syoyo/tinygltf> |
| nlohmann/json    | v3.12.0 (URL tarball; see `external/CMakeLists.txt`)     | MIT                                      | <https://github.com/nlohmann/json> |
| Jolt Physics     | v5.7.0                                          | MIT                                               | <https://github.com/jrouwe/JoltPhysics> |
| OpenAL Soft      | 1.25.2                                          | LGPL v2 or later (dynamic linking)                | <https://github.com/kcat/openal-soft> |
| libebur128       | v1.2.6                                          | MIT (© Jan Kokemüller; static link)               | <https://github.com/jiixyj/libebur128> |
| Recast Navigation| v1.6.0                                          | zlib                                              | <https://github.com/recastnavigation/recastnavigation> |
| enkiTS           | v1.12                                           | zlib (© Doug Binks; static link)                  | <https://github.com/dougbinks/enkiTS> |
| GoogleTest       | v1.18.0                                         | BSD 3-Clause                                      | <https://github.com/google/googletest> |

### Branch-commit pins

A dependency here pins an **exact commit on a branch** rather than a release
tag, because upstream publishes no suitable tag. Such a pin is reproducible
(byte-stable builds), not a moving-branch reference — the distinction
SECURITY.md §5 ("Pin versions — no latest") cares about. Per project
rule 8 (`CLAUDE.md`), each non-tag pin carries a written reason:

- **imgui-filebrowser — `47a18845` (master, 2025-09-24):** upstream publishes
  no tags. Bump deliberately at audit-cycle entry.

### Notes on the LGPL dependency

OpenAL Soft is LGPL v2 or later, which is **compatible with MIT distribution
when linked dynamically**. The Vestige build links OpenAL dynamically
(default CMake target) so the engine's MIT licensing is preserved.
The build changes one of its files, `alc/effects/convolution.cpp`, to
prepare impulse responses faster. The change is in
<https://github.com/milnet01/Vestige/blob/main/external/openal_fast_ir.cmake>
and stays under OpenAL Soft's LGPL; the source of the rest is at the URL in the
table above. Every release package holds the licence text, and those of the code
OpenAL Soft is built from, in `licenses/openal-soft/`.
Static linking would propagate LGPL constraints to consumers; do not
change the link mode without a license review.

---

## Vendored sources (`external/`)

These are committed to the repository directly (single-header or
small-payload libraries that don't warrant a `FetchContent` pull).

| Library     | Path             | License            | Source |
|-------------|------------------|--------------------|--------|
| glad (OpenGL loader) | `external/glad/` | MIT (generator) + Public Domain (output) | <https://github.com/Dav1dde/glad> |
| stb (stb_image, stb_image_write, etc.) | `external/stb/` | MIT or Public Domain (dual) | <https://github.com/nothings/stb> |
| dr_libs (dr_wav 0.14.6, dr_flac 0.13.4, dr_mp3 0.7.4) | `external/dr_libs/` | MIT-0 or Public Domain (dual) | <https://github.com/mackron/dr_libs> |
| tl::expected (v1.3.1) | `external/tl_expected/tl/expected.hpp` | CC0 1.0 (public domain) | <https://github.com/TartanLlama/expected> |
| tinyfiledialogs (v3.21.3) | `external/tinyfiledialogs/` | Zlib | <https://sourceforge.net/projects/tinyfiledialogs/> |
| Monocypher (4.0.3) | `external/monocypher/` | BSD-2-Clause or CC0-1.0 | <https://monocypher.org/> |
| libcurl (8.23.0 on Windows; the system library on Linux) | FetchContent (Windows) | curl (MIT/X derivative) | <https://curl.se/> |
| frameledger (v0.9.0: the header and the `frameledger.pyz` analyser, both from the release zip) | `external/frameledger/` | MIT | <https://github.com/milnet01/frameledger> |
| SMAA (commit `71c806a8`, master) | `external/smaa/` | MIT | <https://github.com/iryoku/smaa> |

Each vendored source carries its own license header in the file. See
the individual files for the canonical license text.

**Why SMAA is vendored, and at a commit:** the SMAA anti-aliasing mode needs
the reference lookup tables (`AreaTex.h`, `SearchTex.h`), and its shaders copy
functions from the reference `SMAA.hlsl`. The four files are byte-identical to
upstream; `tests/test_smaa.cpp` compares the shader copies with `SMAA.hlsl`.
The pin is `71c806a8`, the head of `master` (2013-11-06), not the newest
release tag, `v2.8`: `master` has the MIT licence and changed lookup tables
after it. Project rule 8 case (B): re-evaluate if upstream tags a release that
contains this commit, or a newer commit changes `SMAA.hlsl` or the tables.
`LICENSE.txt` is the upstream licence; it waives the notice in binaries.

**Why `tl::expected` is vendored:** the engine compiles at the C++17
baseline (`CMAKE_CXX_STANDARD 17`), but `std::expected` is a C++23 *library*
feature — `<expected>` is unreachable under `-std=c++17`. `engine/utils/result.h`
aliases `Result<T, E>` to `std::expected` when a C++23 toolchain is detected,
and to this vendored `tl::expected` otherwise. `tl::expected` is the reference
implementation `std::expected` was standardised from, so the fallback matches
the standard's semantics; the alias switches to the standard type with no
caller changes once the project moves to C++23. Pinned to the latest release
(v1.3.1) per the dependency-currency rule in `CLAUDE.md`.

---

## In the Windows downloads

| What | Where | License | Source |
|------|-------|---------|--------|
| Microsoft Visual C++ runtime (the `Microsoft.VC143.CRT` DLLs) | beside `vestige.exe`, copied from the build computer's Visual Studio 2022 by `release.yml` | Microsoft's Visual Studio 2022 licence terms; its list of files that may be shipped names this folder | <https://learn.microsoft.com/en-us/visualstudio/releases/2022/redistribution> |
| Inno Setup 7.1.1 | the setup and uninstall program in the setup `.exe`; pinned in `scripts/get_inno_setup.sh` | Inno Setup License (free, also for commercial use); © 1997-2026 Jordan Russell, portions © 2000-2026 Martijn Laan | <https://jrsoftware.org/isinfo.php> |
| Greek texts for Inno Setup | `packaging/windows/Greek.isl`, unchanged from Inno Setup's `is-7_1_1` tag | as Inno Setup; its translators are named in the file | <https://github.com/jrsoftware/issrc/tree/is-7_1_1/Files/Languages/Unofficial> |
| WiX Toolset 7.0.1, the pages of the `.msi`'s wizard | in the `.msi` only: see below | Microsoft Reciprocal License (MS-RL); copyright (c) .NET Foundation and contributors | <https://github.com/wixtoolset/wix/tree/v7.0.1> |

**What of WiX is in the `.msi`:** the pages of its wizard, with their English texts
(`src/ext/UI/wixlib`: `WixUI_FeatureTree.wxs`, `Common.wxs` and the pages they use, and
`WixUI_en-us.wxl`), and four pictures from `Bitmaps` there: `exclamic.ico`, `info.ico`,
`New.ico` and `Up.ico`. No program of WiX is in it, and nothing of WiX is installed.
`scripts/write_msi_files.py` changes those pages, and lists them. The source of all of it is
WiX's own at the address above, with that script, `packaging/windows/vestige.wxs` and
`packaging/windows/msi_texts.wxl` in Vestige's repository at the release's tag,
<https://github.com/milnet01/Vestige>. These parts are under the MS-RL, whose text is in
`packaging/windows/wix/LICENSE-MS-RL.txt` there and here:

```text
Copyright (c) .NET Foundation and contributors.
This software is released under the Microsoft Reciprocal License (MS-RL) (the "License"); you may not use the software except in compliance with the License.

The text of the Microsoft Reciprocal License (MS-RL) can be found online at:
 http://opensource.org/licenses/ms-rl


Microsoft Reciprocal License (MS-RL)

This license governs use of the accompanying software. If you use the software, you accept this license. If you do not accept the license, do not use the software.

1. Definitions
 The terms "reproduce," "reproduction," "derivative works," and "distribution" have the same meaning here as under U.S. copyright law.
 A "contribution" is the original software, or any additions or changes to the software.
 A "contributor" is any person that distributes its contribution under this license.
 "Licensed patents" are a contributor's patent claims that read directly on its contribution.

2. Grant of Rights
 (A) Copyright Grant- Subject to the terms of this license, including the license conditions and limitations in section 3, each contributor grants you a non-exclusive, worldwide, royalty-free copyright license to reproduce its contribution, prepare derivative works of its contribution, and distribute its contribution or any derivative works that you create.
 (B) Patent Grant- Subject to the terms of this license, including the license conditions and limitations in section 3, each contributor grants you a non-exclusive, worldwide, royalty-free license under its licensed patents to make, have made, use, sell, offer for sale, import, and/or otherwise dispose of its contribution in the software or derivative works of the contribution in the software.

3. Conditions and Limitations
 (A) Reciprocal Grants- For any file you distribute that contains code from the software (in source code or binary format), you must provide recipients the source code to that file along with a copy of this license, which license will govern that file. You may license other files that are entirely your own work and do not contain code from the software under any terms you choose.
 (B) No Trademark License- This license does not grant you rights to use any contributors' name, logo, or trademarks.
 (C) If you bring a patent claim against any contributor over patents that you claim are infringed by the software, your patent license from such contributor to the software ends automatically.
 (D) If you distribute any portion of the software, you must retain all copyright, patent, trademark, and attribution notices that are present in the software.
 (E) If you distribute any portion of the software in source code form, you may do so only under this license by including a complete copy of this license with your distribution. If you distribute any portion of the software in compiled or object code form, you may only do so under a license that complies with this license.
 (F) The software is licensed "as-is." You bear the risk of using it. The contributors give no express warranties, guarantees or conditions. You may have additional consumer rights under your local laws which this license cannot change. To the extent permitted under your local laws, the contributors exclude the implied warranties of merchantability, fitness for a particular purpose and non-infringement.
```

WiX is built from its source for this (`scripts/build_wix.py`), with Microsoft's .NET SDK,
which is not shipped.

---

## Asset attributions

Per-asset licenses, sources, and attributions live in
[ASSET_LICENSES.md](ASSET_LICENSES.md). The required attributions for
shipped assets that demand them under their license terms are
reproduced here so this file is self-contained for downstream
licence-compliance scanning.

### glTF sample models — `assets/models/`

Source: <https://github.com/KhronosGroup/glTF-Sample-Assets>

- **`CesiumMan.glb`** — © 2017 Cesium. Licensed under
  **CC-BY 4.0 International with Trademark Limitations**. The Cesium
  trademark/logo is non-copyrightable but separately reserved.
- **`Fox.glb`** — composite work under three licenses:
  - Mesh (PixelMannen): **CC0 1.0 Universal** (no attribution required)
  - Rigging & animation (tomkranis): **CC-BY 4.0 International**
  - glTF conversion (AsoboStudio and scurest): **CC-BY 4.0 International**
  Required attribution: tomkranis, @AsoboStudio, @scurest.
- **`RiggedFigure.glb`** — © 2017 Cesium. Licensed under
  **CC-BY 4.0 International**.

### Ragdoll demo character — `assets/models/bonedry_biped.glb`

- **BoneDry sample biped** — Copyright (c) 2026 wrong-nebula. Licensed under
  the **MIT License**.

### Nature props — `assets/models/nature/`

Source: <https://kenney.nl/assets/nature-kit> (Nature Kit 2.1)

- **Kenney Nature Kit 2.1** — a curated 22-file subset of low-poly,
  vertex-coloured `.glb` models (trees, rocks, flowers, grass, reeds,
  lily pads, a log, and a mushroom) used by the meadow benchmark scene.
  Licensed under **CC0 1.0 Universal** (public domain dedication) — free
  for personal, educational, and commercial use with no attribution
  required. Created/distributed by Kenney (<https://www.kenney.nl>);
  the credit above is included as a courtesy, not an obligation.

### Realistic trees — `assets/models/nature/gameready/{pine,fir,maple,birch}/`

Source: <https://sketchfab.com/lolipop_1707>

- **LOLIPOP game-ready tree packs** (pine, fir, maple, birch) — the
  realistic meadow treeline (3D_E-0033). Each pack ships the artist's
  LOD0–2 meshes plus a billboard impostor, PBR-textured at a game
  triangle budget. Licensed under **CC-BY 4.0 International**.
  Required attribution, reproduced verbatim:

  > 3D tree models by **LOLIPOP** (sketchfab.com/lolipop_1707),
  > licensed under CC BY 4.0.

  Attribution here is a **licence condition**, not a courtesy — this
  line must appear wherever the built application credits its assets.

### Meadow plants, rocks and logs — `assets/models/nature/gameready/{plants,rocks,logs}/`

Source: <https://polyhaven.com/models>

- **Poly Haven models** (dandelion, fern, nettle, shrubs, sorrel, weed,
  boulder, mossy rocks, dead tree trunk, tree stump) scattered across the
  meadow. Licensed under **CC0 1.0 Universal** (public domain dedication);
  no attribution required.

### HDRIs — `assets/hdri/`

Source: <https://polyhaven.com/a/kloofendal_48d_partly_cloudy_puresky>

- **`kloofendal_48d_partly_cloudy_puresky_1k.hdr`** — 1K equirectangular
  partly cloudy sky HDRI from Poly Haven (Greg Zaal; sky edits by Jarod
  Guest). Licensed under **CC0 1.0 Universal** — no attribution required.
  Provides the sky, image-based lighting and pond reflections for the
  meadow benchmark scene (3D_E-0034).

### Audio — `assets/audio/ambience/`

Source: <https://freesound.org>

- **`meadow_wind_loop.ogg`** — wind in grass, Tierra del Fuego
  (felix.blume, <https://freesound.org/s/139337/>).
- **`meadow_birds_loop.ogg`** — song thrush singing
  (naturenotesuk, <https://freesound.org/s/416607/>).
- **`meadow_insects_loop.ogg`** — meadow insects on a sunny afternoon
  (DanGasior, <https://freesound.org/s/164656/>).

Each is licensed under **CC0 1.0 Universal** — no attribution required.
Trimmed to a seamless 90-second loop. Provides the meadow's ambient
soundscape (3D_E-0036).

### Fonts — `assets/fonts/`

All five bundled font files are licensed under the
**SIL Open Font License 1.1**. Consolidated license text + per-font
copyright headers in `assets/fonts/OFL.txt`.

- **`arimo.ttf`** — Arimo by Steve Matteson. Digitized data
  © 2010 Google Corporation; © 2012 Red Hat, Inc. Reserved Font Name
  "Arimo". Kept as backwards-compatibility fallback after the
  Inter Tight swap.
- **`inter_tight.ttf`** — Inter Tight (variable weight).
  © 2022 The Inter Project Authors. Reserved Font Name "Inter Tight".
  Default UI font as of Vestige 0.6.2.
- **`cormorant_garamond.ttf`** — Cormorant Garamond (variable weight).
  © 2015 the Cormorant Project Authors / Catharsis Fonts.
  Reserved Font Name "Cormorant Garamond". Display face for the
  wordmark + modal titles per the Phase 9C design hand-off.
- **`jetbrains_mono.ttf`** — JetBrains Mono (variable weight).
  © 2020 The JetBrains Mono Project Authors. Reserved Font Name
  "JetBrains Mono". Mono face for captions / numerics / key-caps.
- **`frank_ruhl_libre.ttf`** — Frank Ruhl Libre (variable weight) by
  Yanek Iontef (Fontef). © 2016 The Frank Ruhl Libre Project Authors.
  Reserved Font Name "Frank Ruhl Libre". Dedicated biblical-Hebrew serif
  for the multi-script text stack (Phase 10 Localization L2).

### Textures — `assets/textures/` (in-engine subset)

- All `*_2k.jpg` files derived from Poly Haven CC0 sets
  (`red_brick_4k`, `brick_wall_005_4k`, `plank_flooring_04_4k`).
  **CC0** — no attribution required.
- `terrain/{grass,rock,dirt,sand}_*` — terrain ground layers repacked from
  ambientCG CC0 sets (`Grass001`, `Rock035`, `Ground068`, `Ground037`;
  <https://ambientcg.com>). **CC0 1.0** — no attribution required; ambientCG
  (Lennart Demes) credited as courtesy.
- `foliage/grass_blades.png` — grass-blade alpha texture for the foliage renderer
  (Realism B / 3D_E-0038), a portrait tuft cropped from the CC0 OpenGameArt "grass
  blades alpha card texture (side view)" (`vegetation_grass_card_03.png`;
  <https://opengameart.org/content/grass-blades-alpha-card-texture-side-view>).
  **CC0 1.0** — no attribution required.
- `foliage/flower_{yellow,white,purple}.png` — engine-authored procedural
  wildflower billboard cards (Realism C3 / 3D_E-0038). **MIT** (matches engine
  LICENSE).
- `label_[1-4].png` — engine-authored. **MIT** (matches engine LICENSE).

The larger 4K Poly Haven assets that will eventually ship in the
separate `VestigeAssets` repo are also CC0; per-asset attribution will
live in `VestigeAssets/ASSET_LICENSES.md`. That repo is private at
launch time and is expected to go public closer to v1.0.0 after a
final redistributability audit — the engine builds and runs cleanly
without it (see `VESTIGE_FETCH_ASSETS` in `external/CMakeLists.txt`).

---

## How to update this file

1. Bump the pin in `external/CMakeLists.txt` (or update the vendored copy).
2. Update the corresponding row above with the new version.
3. If the upstream license changed, audit compatibility with MIT
   distribution before merging.
4. Update the audit tool's NVD dependency list
   (`tools/audit/audit_config.yaml` → `research.nvd.dependencies`) so
   CVE scans track the new version.
5. Note the bump in `CHANGELOG.md` (if the engine has user-visible
   changes) or `tools/audit/CHANGELOG.md` (if only the audit tool is
   affected).