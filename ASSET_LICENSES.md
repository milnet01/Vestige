# Asset Licenses

This document inventories every asset that ships in the public Vestige
engine repository and records its source, license, and redistribution
status. Keep it up to date when adding or removing assets.

The engine code itself is MIT-licensed (see [LICENSE](LICENSE)). Assets
shipped in this repo carry their own licenses, listed below.

> **Status as of 2026-05-18** (re-checked; situation unchanged since 2026-04-15):
> the non-redistributable Texturelabs textures, the everytexture.com
> rocks, and the biblical-project tabernacle content remain removed
> from the public repo (see `.gitignore`). The large CC0 assets
> (Poly Haven 4K textures, `.blend.zip` files, extracted blend dirs)
> live in the **separate `VestigeAssets` repo**, which stays private
> until ~v1.0.0 pending a final redistributability audit of every
> asset. The engine's `external/CMakeLists.txt` exposes
> `VESTIGE_FETCH_ASSETS` (default OFF) to opt in when available.
> Fresh public clones build cleanly without it.

---

## Shaders — `assets/shaders/`

| Files | Source | License |
|-------|--------|---------|
| `*.glsl` | Engine-authored | MIT (matches engine LICENSE) |

---

## Models — `assets/models/`

| File | Source | License | Attribution required |
|------|--------|---------|----------------------|
| `CesiumMan.glb` | [Khronos glTF Sample Assets](https://github.com/KhronosGroup/glTF-Sample-Assets/tree/main/Models/CesiumMan) | **CC-BY 4.0** with Trademark Limitations | © 2017 Cesium |
| `Fox.glb` | [Khronos glTF Sample Assets](https://github.com/KhronosGroup/glTF-Sample-Assets/tree/main/Models/Fox) | Mesh: **CC0 1.0**; rigging/animation/conversion: **CC-BY 4.0** (composite) | tomkranis, @AsoboStudio, @scurest |
| `RiggedFigure.glb` | [Khronos glTF Sample Assets](https://github.com/KhronosGroup/glTF-Sample-Assets/tree/main/Models/RiggedFigure) | **CC-BY 4.0** | © 2017 Cesium |
| `bonedry_biped.glb` | The sample character of BoneDry, a rigging tool (built at its commit `80abf38`), from no outside material | **MIT** | © 2026 wrong-nebula |
| `talking_head.glb` | Made for Vestige by `tools/asset_prep/make_talking_head.py`, from no outside material | **MIT**, as the engine | None |

Full attribution lines reproduced in
[`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) for licence-compliance
scanners.

### Nature props — `assets/models/nature/`

| Files | Source | License | Attribution required |
|-------|--------|---------|----------------------|
| `tree_{oak,default,detailed,fat}.glb`, `tree_pineDefault{A,B}.glb`, `rock_large{A,B}.glb`, `rock_small{A,B,C}.glb`, `stone_tallA.glb`, `flower_{purple,red,yellow}A.glb`, `plant_bush.glb`, `grass.glb`, `plant_flatTall.glb`, `lily_{small,large}.glb`, `log.glb`, `mushroom_red.glb` (22 files) | [Kenney Nature Kit 2.1](https://kenney.nl/assets/nature-kit) | **CC0 1.0** | Optional (credit "Kenney" as courtesy) |

Curated low-poly, vertex-coloured subset (each a few KB, no external
textures; ~244 KB total) for the meadow benchmark scene
(`Engine::setupDemoScene()` — see
`docs/phases/phase_10_meadow_benchmark_scene_design.md`). The realistic
models in the `gameready/` sections below sit in the same folder. A file
of the same name under the git-ignored `assets/models/nature_local/`
overrides any of them on a maintainer's machine.

### Realistic trees — `assets/models/nature/gameready/{pine,fir,maple,birch}/`

| Files | Source | License | Attribution required |
|-------|--------|---------|----------------------|
| `gameready/{pine,fir,maple,birch}/*_{lod0,lod2,billboard}.gltf` — game-ready tree packs with artist LOD0–2 meshes + billboards (birch ships `birch_birch_4` only: LOD0, LOD2, no billboard) | LOLIPOP on Sketchfab ([birch](https://sketchfab.com/3d-models/five-birch-trees-pack-lowpoly-lods-08fe5117138e4fdaa7ca440ef1201e07), [pine](https://sketchfab.com/3d-models/pine-trees-pack-lowpoly-game-ready-lods-e1e9c07b8e2e445c943fec660beefba2), [fir](https://sketchfab.com/3d-models/realistic-fir-trees-pack-lods-gameready-f58e8b6d733e4b0586e5b7db847b89e7), [maple](https://sketchfab.com/3d-models/maple-trees-pack-lowpoly-game-ready-lods-b5d2833c258f4054a01ee2b4ef85adf0)) | **CC-BY 4.0** | **Yes** — "3D tree models by LOLIPOP (sketchfab.com/lolipop_1707), licensed under CC BY 4.0." |

### Pond plants — `assets/models/nature/gameready/water/`

| Files | Source | License | Attribution required |
|-------|--------|---------|----------------------|
| `gameready/water/lily_{pads,flowers}_*.gltf`, `water_lily_{albedo,normal}.png` — water-lily clusters on the meadow pond | This project: `tools/asset_prep/make_water_lilies.py` builds them in Blender from nothing but the script (3D_E-0804) | **MIT** (see [LICENSE](LICENSE)) | No |

Attribution for the trees is **required**. Unlike every
CC0 row above, it is a licence condition, not a courtesy.

### Meadow plants, rocks and logs — `assets/models/nature/gameready/{plants,rocks,logs}/`

| Files | Source | License | Attribution required |
|-------|--------|---------|----------------------|
| `gameready/plants/{dandelion_01,fern_02,nettle_plant,shrub_02,shrub_03,shrub_sorrel_01,weed_plant_02}*`, `gameready/rocks/{boulder_01,rock_moss_set_01}*`, `gameready/logs/{dead_tree_trunk,tree_stump_01}*` (the `_lod1` to `_lod3` files are simplified copies made by `tools/asset_prep/make_scatter_lods.py`) | [Poly Haven](https://polyhaven.com/models) | **CC0 1.0** | None |

---

## HDRIs — `assets/hdri/`

| File | Source | License | Attribution required |
|------|--------|---------|----------------------|
| `kloofendal_48d_partly_cloudy_puresky_1k.hdr` | [Poly Haven](https://polyhaven.com/a/kloofendal_48d_partly_cloudy_puresky) — 1K equirectangular, partly cloudy midday, sky only | **CC0 1.0** | None |

The repo's **first committed HDRI**, added for the meadow benchmark
scene's image-based lighting + pond reflections. `AtmosphereSystem`
manages only environment *forces* (wind) and does not render a sky
cubemap for IBL, so a committed sky source is required. 1K (~1.5 MB) is
the smallest size that lights the scene believably; higher-res sky
variants (2K `.hdr` is ~4–6 MB) are **not** committed. Consistent with
the repo's existing >1 MB CC0 assets (see "How to add a new asset",
point 5).

---

## Audio — `assets/audio/ambience/`

| File | Source | License | Attribution required |
|------|--------|---------|----------------------|
| `meadow_wind_loop.ogg` | [Freesound 139337](https://freesound.org/s/139337/) — wind in the grass of a Patagonian plain (felix.blume) | **CC0 1.0** | None |
| `meadow_birds_loop.ogg` | [Freesound 416607](https://freesound.org/s/416607/) — song thrush singing (naturenotesuk) | **CC0 1.0** | None |
| `meadow_insects_loop.ogg` | [Freesound 164656](https://freesound.org/s/164656/) — meadow insects, sunny afternoon (DanGasior) | **CC0 1.0** | None |

The meadow's ambient beds (3D_E-0036). Each is a 90-second cut of
Freesound's high-quality OGG preview. Its end is crossfaded into its start
so it loops without a seam. One fixed gain sets it to -20 LUFS.
`tools/audio/make_ambient_loop.sh` does both.

## Audio — `assets/audio/speech/`

| File | Source | License | Attribution required |
|------|--------|---------|----------------------|
| `talking_head.ogg`, `talking_head.json` | Made for Vestige by `tools/asset_prep/make_talking_head_speech.py`: a synthetic voice, with no recording or voice model behind it | **MIT**, as the engine | None |

---

## Fonts — `assets/fonts/`

| File | Source | License | Attribution |
|------|--------|---------|-------------|
| `arimo.ttf`              | Arimo by Steve Matteson                  | **SIL Open Font License 1.1** (OFL) | "Digitized data © 2010 Google Corporation; © 2012 Red Hat, Inc., with Reserved Font Name 'Arimo'" |
| `inter_tight.ttf`        | Inter Tight (variable) by Rasmus Andersson + The Inter Project Authors | **OFL 1.1** | "Copyright 2022 The Inter Project Authors (https://github.com/rsms/inter-tight)" — Reserved Font Name "Inter Tight" |
| `cormorant_garamond.ttf` | Cormorant Garamond (variable) by Catharsis Fonts / The Cormorant Project Authors | **OFL 1.1** | "Copyright 2015 the Cormorant Project Authors (github.com/CatharsisFonts/Cormorant)" — Reserved Font Name "Cormorant Garamond" |
| `jetbrains_mono.ttf`     | JetBrains Mono (variable) by The JetBrains Mono Project Authors | **OFL 1.1** | "Copyright 2020 The JetBrains Mono Project Authors (https://github.com/JetBrains/JetBrainsMono)" — Reserved Font Name "JetBrains Mono" |
| `frank_ruhl_libre.ttf`   | Frank Ruhl Libre (variable) by Yanek Iontef (Fontef) | **OFL 1.1** | "Copyright 2016 The Frank Ruhl Libre Project Authors (https://github.com/google/fonts/tree/main/ofl/frankruhllibre)" — Reserved Font Name "Frank Ruhl Libre" |
| `OFL.txt`                | Accompanying license text                | OFL preamble + per-font copyright headers + license body | n/a |

The OFL permits free use, modification, bundling, and redistribution,
including in commercial software, provided the license text is included
alongside the font files (which the consolidated `OFL.txt` satisfies)
and the Reserved Font Names listed above are not used for derivative
works. Distributing the engine's `assets/fonts/*.ttf` files unmodified
preserves the original Reserved Font Names.

**Why three new fonts?** The Phase 9C UI/HUD design hand-off
(`vestige-ui-hud-inworld`) specifies a typography pairing:
**Cormorant Garamond** for the wordmark + modal titles (display),
**Inter Tight** for body / button / label text (UI — replaces Arimo as
the canonical default; rasterises cleaner at small sizes through
FreeType), and **JetBrains Mono** for captions / micro labels /
key-caps / numeric readouts (mono). Arimo is retained for
backwards-compatibility with code paths that still reference the
historical default.

**Why Frank Ruhl Libre?** Added in Phase 10 Localization (slice L2) as a
dedicated biblical-Hebrew serif for the multi-script `FontStack`. The
default text stack pairs Arimo (Latin + Greek) with Frank Ruhl Libre
(Hebrew range U+0590–U+05FF) so Hebrew plaque/UI text renders in a
proper serif rather than Arimo's workmanlike sans-serif Hebrew. It is
the OFL-1.1 open-source revival of the classic Frank Rühl typeface —
chosen over the GPLv2 Culmus "Frank-Ruehl CLM" (no font-embedding
exception, unsafe for a commercially-bound engine). See
`docs/phases/phase_10_localization_design.md` § 7.

---

## Textures — `assets/textures/`

### Top-level (mixed sources)

| Pattern | Source | License | Notes |
|---------|--------|---------|-------|
| `red_brick_diff_2k.jpg` (+ `_nor_gl_2k`, `_disp_2k`, `_rough_2k`) | Poly Haven `red_brick_4k` | **CC0** | 2K variants used by demo scene |
| `brick_wall_005_diff_2k.jpg` (+ siblings) | Poly Haven `brick_wall_005_4k` | **CC0** | 2K variants used by demo scene |
| `plank_flooring_04_diff_2k.jpg` (+ siblings) | Poly Haven `plank_flooring_04_4k` | **CC0** | 2K variants used by demo scene |
| `label_[1-4].png` | Engine-authored block labels | MIT | Used in demo scene |
| ~~`everytexture-com-stock-rocks-*`~~ | ~~everytexture.com~~ | **Excluded — see below** | Was used as ground texture; license forbids redistribution |
| ~~`*_4k.jpg`, `*_4k.blend.zip`, `*_4k.blend/`~~ | Poly Haven CC0 4K variants | **Moved to VestigeAssets repo** | Pulled in at configure time via CMake `FetchContent`; engine clones stay small |

### 2D template shapes — `assets/textures/template_2d/`

| Files | Source | License | Attribution required |
|-------|--------|---------|----------------------|
| `shapes.{png,json}` | Drawn for Vestige by `tools/asset_prep/make_2d_template_shapes.py`, from no outside material | **MIT**, as the engine | None |

### Terrain ground layers — `assets/textures/terrain/`

PBR ground materials for the terrain renderer (Phase 10 / 3D_E-0031). Each layer
ships an albedo (JPG, sRGB), a tangent-space normal (PNG, OpenGL `NormalGL`
convention), and a repacked material map (PNG, **R=AO, G=Roughness, B=Height**)
generated at asset-prep from the source ambientCG maps. Committed at **512×512**
(≈4.5 MB total): the ground tiles densely (~6.7 m per repeat), so 512 is visually
equivalent to 1K here while staying near the design's size target; higher-res 1K/4K
variants drop in via the git-ignored `assets/textures/terrain_local/` override.

| Pattern | Source | License | Notes |
|---------|--------|---------|-------|
| `grass_{albedo,normal,material}.{jpg,png}` | [ambientCG `Grass001`](https://ambientcg.com/view?id=Grass001) | **CC0 1.0** | Lush lawn — layer 0 (grass) |
| `rock_{albedo,normal,material}.{jpg,png}` | [ambientCG `Rock035`](https://ambientcg.com/view?id=Rock035) | **CC0 1.0** | Grey rock — layer 1 (rock/slopes) |
| `dirt_{albedo,normal,material}.{jpg,png}` | [ambientCG `Ground068`](https://ambientcg.com/view?id=Ground068) | **CC0 1.0** | Brown soil — layer 2 (dirt) |
| `sand_{albedo,normal,material}.{jpg,png}` | [ambientCG `Ground037`](https://ambientcg.com/view?id=Ground037) | **CC0 1.0** | Pale tan — layer 3 (sand/shore) |

### Foliage blades — `assets/textures/foliage/`

Real grass-blade alpha texture for the foliage renderer (Realism B / 3D_E-0038),
wired through `FoliageTypeConfig.texturePath` with the engine's procedural blade
as the fallback. Committed at **256×256 RGBA PNG** (~99 KB): a portrait tuft
cropped at asset-prep from the CC0 source card (a 1024×256 side-view strip); alpha
is the blade mask the foliage shader alpha-tests. A higher-res drop-in wins via the
git-ignored `assets/textures/foliage_local/` override.

| Pattern | Source | License | Notes |
|---------|--------|---------|-------|
| `grass_blades.png` | [OpenGameArt "grass blades alpha card texture (side view)"](https://opengameart.org/content/grass-blades-alpha-card-texture-side-view) (`vegetation_grass_card_03.png`) | **CC0 1.0** | Cropped to a portrait tuft; foliage type 0 (grass) |
| `flower_{yellow,white,purple}.png` | Engine-authored (procedural flower cards, 3D_E-0038 C3) | **MIT** (matches engine LICENSE) | Clustered billboard wildflowers; foliage types 1/2/3 |

### Excluded (not in public repo, kept locally via `.gitignore`)

| Pattern | Source | Reason for exclusion |
|---------|--------|----------------------|
| `Texturelabs_*.jpg` (46 files) | texturelabs.org | License permits free *use* but **forbids redistribution** in other asset packs / repos |
| `everytexture-com-stock-rocks-*` (4 files) | everytexture.com | License permits free personal/commercial use but **forbids redistribution** in other repositories. Per the site's Terms and Conditions: "You will not redistribute any of the content from everytexture.com unless this content is specifically made for redistribution." |
| `tabernacle/*` (29 files) | Mixed Poly Haven + project-specific | Destined for the separate private biblical-project repo (commercial Steam release) |

The local maintainer keeps these files on disk so the Tabernacle scene
renders normally during development. They are not present in the public
repo.

**Default-scene policy (as of 2026-04-22):** a fresh public clone opens
`Engine::setupDemoScene()` — the neutral CC0 demo with four textured
blocks (Red Brick, Gold, Wood, Rough Brick) on a grey ground and a solid
sky-blue clear colour. The Tabernacle scene in `Engine::setupTabernacleScene()`
is gated behind the `--biblical-demo` CLI flag (`EngineConfig::biblicalDemo`)
and is reachable only when the maintainer's private texture set is on
disk. Public users who enable the flag will see placeholder fallbacks
for every tabernacle-prefixed texture.

Neither demo scene now references Texturelabs or everytexture files:
the **Gold** block renders as pure PBR (metallic/roughness albedo, no
diffuse texture), the **Wood** block uses the CC0 Poly Haven
`plank_flooring_04` set already shipped in the repo, and the **ground**
renders untextured grey until a CC0 ground material lands via
`VestigeAssets` (which goes public closer to v1.0.0 — see the status
box at the top).

---

## Open redistribution gaps (TODO before first public push)

1. ~~**`default.ttf`**: identify and document, or replace.~~ ✅ Done — Arimo OFL 1.1, `OFL.txt` shipped alongside.
2. ~~**`everytexture-com-stock-rocks-*`**: confirm license.~~ ✅ Done — license forbids redistribution; files untracked.
3. ~~**glTF model attribution**: collect the per-model CC-BY notices into
   `THIRD_PARTY_NOTICES.md`.~~ ✅ Done — verified each model's exact
   license at the Khronos glTF Sample Assets repo and reproduced the
   required attribution lines in both this file and
   `THIRD_PARTY_NOTICES.md`.
4. ~~**Demo-scene texture replacements**: swap the *three* references in
   `engine/core/engine.cpp` that point to non-redistributable files
   (Texturelabs_Metal_124M for the Gold block at :1621,
   Texturelabs_Glass_120M for the Wood block at :1629, and the
   everytexture rocks for the ground at :1595/:1597/:1645) for Poly
   Haven CC0 alternatives so the public-repo clone renders the demo
   correctly.~~ ✅ Done — Gold is now pure PBR (no diffuse texture
   needed, metallic=1.0 / roughness=0.25 render convincingly on their
   own); Wood switched to the CC0 Poly Haven `plank_flooring_04` set
   already shipped in the repo (now with proper normal + roughness
   maps it lacked before); ground renders untextured grey pending a
   CC0 rock material via the `VestigeAssets` repo. The demo scene in
   the public repo now configures and renders correctly from a clean
   clone — the maintainer's local Texturelabs / everytexture files
   remain untracked for offline development only.
5. ~~**Separate public assets repo**: migrate the large Poly Haven
   `.blend.zip` archives and 4K texture variants out of the engine
   repo to keep clone size manageable.~~ ✅ Done — created
   `milnet01/VestigeAssets`, pulled in via CMake `FetchContent` when
   `VESTIGE_FETCH_ASSETS=ON`. The engine's `external/CMakeLists.txt`
   pins `GIT_TAG v0.1.0`.

   **Assets-repo visibility status:** still private as of the
   engine's public launch. The final redistributability audit for
   every 4K texture / `.blend.zip` archive happens closer to v1.0.0;
   the engine's public fallback (the in-engine 2K CC0 set) keeps
   fresh clones building and the demo rendering correctly without
   the asset pack. Flip to public when the audit is complete and the
   pin to update in lockstep with the tag.

---

## How to add a new asset

1. Verify the license **explicitly permits redistribution** under MIT
   or a compatible permissive license. "Free to download and use" is
   *not* sufficient — the license must allow third parties to obtain
   the asset by cloning this repo.
2. Add the file to `assets/<category>/` and reference it from code.
3. Add a row to the appropriate table above with source URL and
   license.
4. If the license requires attribution (CC-BY, OFL, etc.), add the
   attribution line to `THIRD_PARTY_NOTICES.md`.
5. If the asset is large (>1 MB), consider whether it belongs in the
   future public assets repo rather than in the engine repo.
