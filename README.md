# Vestige

**A modern C++17 / OpenGL 4.5 3D engine, focused on first-person exploration
and (eventually) game development.**

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)

### In plain English

Vestige is a program for **walking around 3D spaces on your computer** —
you move with the keyboard and mouse, in first person, the way you would
in a video game. It was built to explore reconstructions of historical
buildings (the Tabernacle and Solomon's Temple were the first targets),
and it has grown into a general-purpose toolkit for building 3D scenes.

It comes in one piece: an **editor** for arranging a scene, and a
**walkthrough mode** (also called play mode) for stepping inside it in first
person. You do not need to write any
code to look around — see [Just want to look around?](#just-want-to-look-around)
below.

### See it running

[![The built-in meadow scene in walkthrough mode: tall grass in the foreground, a pond, and pine trees against a hazy evening sky. Click to play the 15-second video.](docs/media/vestige-meadow-poster.jpg)](docs/media/vestige-meadow.mp4)

*The built-in meadow scene in walkthrough mode, with grass moving in the
wind. Click the picture for the 15-second video.*

![The Vestige editor: a scene hierarchy on the left, the meadow in the centre viewport with a move gizmo on a selected prop, and its position, rotation and scale on the right.](docs/screenshots/editor-meadow.png)

More pictures: [`docs/screenshots/`](docs/screenshots/).

If you are a developer: it is a solo-maintained, open-source 3D engine
built around a subsystem + event-bus architecture, prioritising a clear
codebase, a sustainable single-maintainer cadence, and a hard **60 FPS
minimum** on mid-range hardware (reference: AMD RX 6600 / Ryzen 5 5600).

> **Project status — early-stage.** API is unstable until 1.0. Expect
> breaking changes between 0.x minor versions. Contributions and issues
> are welcome; response time is variable (one pass per week is the
> intended cadence). See [`ROADMAP.md`](ROADMAP.md) for current direction
> and `docs/` for design notes.

---

## What Vestige is

- A **C++17 engine** targeting Linux and Windows, with OpenGL 4.5 today and
  Vulkan on the long-term roadmap.
- Built for **first-person architectural walkthroughs** first (biblical
  structures such as the Tabernacle and Solomon's Temple were the initial
  target), with a general-purpose feature set that extends to game
  development as the roadmap matures.
- **Opinionated:** Allman-brace C++, `snake_case.cpp` / `PascalCase`
  types / `m_camelCase` members, one class per file, tests mandatory for
  new features, and a strict "no workarounds without root-cause
  investigation" rule. See [`CODING_STANDARDS.md`](CODING_STANDARDS.md)
  and [`CLAUDE.md`](CLAUDE.md).
- **Transparently AI-assisted:** developed in collaboration with
  Anthropic's Claude Code. Contributors must disclose AI assistance in
  PRs but are otherwise unrestricted. See
  [`CONTRIBUTING.md`](CONTRIBUTING.md#ai-assisted-contributions-welcome-must-be-disclosed).

## What Vestige is not (yet)

- Not a game engine in the Unity/Unreal sense — no scripting language,
  no editor store, no asset marketplace.
- Not production-stable — APIs shift regularly during 0.x.
- Not Vulkan-backed yet — the renderer is OpenGL 4.5.
- Not a closed / dual-licensed product. Vestige is MIT and will not be
  relicensed. See [`ROADMAP.md`](ROADMAP.md) *§ Open-Source Release*.

---

## Feature status

**Short version:** the engine works and you can walk around in it today.
The parts that make a scene look and sound right — lighting, shadows,
audio, weather, vegetation — are built. What is still missing is most of
the *game*-making layer, such as networking and multiplayer.

The roadmap groups the work into numbered *phases*, and each task in it has
an id that starts `3D_E-`. In those terms, core subsystems are complete through **Phase 9**
(domain-driven systems + visual scripting, including the Phase 9E-3
node-graph editor). **Phase 10** is in active, multi-track development:
localization, accessibility, settings, UI/HUD and audio have shipped, and
recent work has concentrated on rendering (volumetric fog, screen-space GI,
GPU grass), multi-threading, and performance on weaker hardware. See
[`ROADMAP.md`](ROADMAP.md) for the detailed phase plan and current slice
numbering.

| Area                     | Status        | Notes                                                                 |
|--------------------------|---------------|-----------------------------------------------------------------------|
| Window / context / input | Complete      | GLFW, OpenGL 4.5, keyboard/mouse/gamepad                              |
| Scene graph / ECS        | Complete      | Entity + component system, parent-child transforms                    |
| Rendering (forward + PBR)| Complete      | PBR materials, IBL, POM, SSAO, bloom, tone mapping                    |
| Shadows                  | Complete      | Cascaded shadow maps + point / spot shadows                           |
| Global illumination      | Core complete | Baked SH probe grid + radiosity, plus real-time screen-space GI (SSGI) with froxel colour injection. World-space dynamic GI is next (`docs/research/gi_roadmap.md`) |
| Editor (Phase 5)         | Complete      | Dockable ImGui editor, gizmos, undo/redo, console, Add Component      |
| Particles / effects      | Complete      | GPU-instanced particle system                                         |
| Animation                | Core complete | Skeletal animation, two-bone and look-at IK, state machines (exit-time transitions), morph targets, facial expressions, eyes and lip sync live; motion matching live |
| Physics                  | Core complete | Jolt rigid bodies, character controller, joints, XPBD cloth (CPU + GPU) live; grabbing, throwing and freezing objects live; breakable objects live; characters that fall, get up and lose limbs live |
| Audio                    | Complete      | OpenAL Soft 3D audio + streaming music, geometry-driven occlusion (sound is muffled by real walls) and convolution reverb with baked per-room acoustics on placed audio sources, procedural footsteps/impacts, loudness normalisation |
| UI / HUD                 | Complete      | Menus, HUD, notifications, theme tokens, in-game screen state machine |
| Navigation / pathfinding | Foundation    | Recast navmesh + Detour A*; AI state / editor tooling in follow-ons   |
| Localization             | Complete      | UTF-8 text, multi-language string table, English, German, Greek, Spanish, French, Hebrew (right to left), Italian, Latin and Portuguese (Brazil); language picker in the editor's Settings |
| Accessibility            | Complete      | Colour-blind modes, subtitles, remappable input bindings, photosensitive safety for bloom and particle flicker, reduce-motion |
| Visual scripting         | Editor shell  | Node-graph editor (imgui-node-editor); authoring and runtime planned (3D_E-S0042) |
| Formula Pipeline         | Complete      | Expression trees, workbench, C++/GLSL codegen, quality tiers          |
| Terrain                  | Core complete | Heightmap terrain with PBR ground texturing; chunking + streaming pending |
| Vegetation               | Core complete | GPU-generated grass (Bézier blades, ~1M blades, casts shadows), tree LOD/impostors; procedural plant growth planned |
| Atmosphere / fog          | Complete      | Distance + height fog, sun inscatter, screen-space god rays, and volumetric (froxel) fog on the High preset |
| Performance scaling       | Core complete | Low/Medium/High/Ultra quality presets (Ultra renders at 1.25× for faster cards), render-scale, FXAA + CAS, and a perf-regression gate. Weak-hardware tiers still being widened |
| AI assistance in editor  | Planned       | Phase 23 — design doc pending                                         |
| Structural / attachments | Planned       | Phase 24 — design doc drafted                                         |
| Networking / multiplayer | Planned       | Phase 20                                                              |
| Vulkan backend           | Planned       | Long-term                                                             |

---

## Just want to look around?

**You do not need to build anything.** Every
[GitHub Release](https://github.com/milnet01/Vestige/releases) has ready-to-run
downloads attached. Grab the one for your system, then:

| Your system | What to download | How to run it |
|---|---|---|
| **Windows 10/11 (64-bit)** | `vestige-<version>-windows-x86_64.zip` | unzip it anywhere, then run `vestige.exe` (or `vestige-editor.cmd`) |
| **Linux (easiest)** | `Vestige-<version>-x86_64.AppImage` | right-click → Properties → tick "allow executing as a program", then double-click it |
| **Linux (plain archive)** | `vestige-<version>-linux-x86_64.tar.gz` | extract it, then run `./vestige-editor` from inside the extracted folder |

Both are 64-bit Intel/AMD builds. ARM machines (including Raspberry Pi and
Windows-on-ARM) are not built yet.

**Windows will warn you the first time.** The build is not code-signed — a
certificate costs money this pre-1.0 project has not spent — so SmartScreen
shows "Windows protected your PC". Click *More info* → *Run anyway*.
[`TESTING.md`](TESTING.md) documents this.

Then press **Esc** to drop into the walkthrough and move with **W A S D** and
the mouse. Press **Esc** again to come back out to the editor. The
[Controls](#controls) table lists the rest.

**If it will not start**, the usual cause is a graphics driver older than
OpenGL 4.5. Updating your graphics driver fixes almost every case. If it
still will not run, please [open an issue](https://github.com/milnet01/Vestige/issues)
and say what machine and graphics card you have — those reports are genuinely
useful, see [Testing wanted](#testing-wanted).

macOS is **not** supported: Apple caps OpenGL at 4.1 and Vestige needs 4.5.

---

## Quick start

*(This section is for building from source. If you only want to run it, use
[Just want to look around?](#just-want-to-look-around) above.)*

### Requirements

- **Compiler:** GCC 13+, Clang 18+, or MSVC 19.36+ (Visual Studio 2022 17.6+)
- **CMake:** 3.21 or newer
- **GPU:** OpenGL 4.5-capable driver
- **Linux system packages:** OpenGL, X11, Wayland and ALSA development
  files. On Debian/Ubuntu (on other distributions, install the equivalents;
  `ninja-build` is optional):

  ```bash
  sudo apt install build-essential cmake ninja-build pkg-config \
      libgl1-mesa-dev libglu1-mesa-dev \
      libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev \
      libxxf86vm-dev libwayland-dev libxkbcommon-dev libasound2-dev
  ```

- **Windows:** Visual Studio 2022 17.6+ with the C++ workload.

### Build

```bash
git clone https://github.com/milnet01/Vestige.git
cd Vestige
cmake -B build -S . -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

On Windows, run these in a *Developer PowerShell for VS 2022* and use
`cmake --build build --config Release -j` for the build step. The programs
then land in `build\bin\Release\`.

The first configure pulls third-party dependencies via CMake
`FetchContent` (GLFW, GLM, ImGui, Jolt, OpenAL Soft, FreeType, and
others — see [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md)). Plan
for several minutes on a cold build; warm builds are incremental.

The engine ships with a small set of CC0 demo assets in `assets/`
(Kenney Nature Kit models and a 1K Poly Haven sky for the meadow, Poly
Haven 2K textures, glTF sample models, fonts) — no extra asset download
is required for the demo scenes. `ASSET_LICENSES.md` lists each one. A larger separate
pack of 4K CC0 textures and blend files will land in a sibling repo
(`milnet01/VestigeAssets`) closer to the v1.0.0 release, once every
asset has been re-audited for full redistributability. Until then
`VESTIGE_FETCH_ASSETS` in `external/CMakeLists.txt` defaults to OFF
and can be ignored.

### Run the tests

```bash
ctest --test-dir build --output-on-failure
```

### Launching the editor

Vestige is a single binary that hosts both the editor and the
first-person runtime. After a build, run it directly from the build
tree:

```bash
./build/bin/vestige-editor          # editor, meadow demo scene (default)
./build/bin/vestige-editor --play   # start in walkthrough (play) mode; Esc returns to the editor
./build/bin/vestige-editor --player # play mode as a game: Esc opens the pause menu
./build/bin/vestige-editor --scene path/to/my.scene
./build/bin/vestige-editor --material-demo     # the older material-test scene
./build/bin/vestige-editor --profile-log=run.csv  # log per-pass timings once a second
./build/bin/vestige --demo-flythrough --frame-log=run.csv  # log every frame, for the frameledger tool
./build/bin/vestige-editor --help   # full CLI reference
```

`vestige-editor` is a thin wrapper around the `vestige` binary; you
can invoke either. The wrapper exists so desktop launchers and
menu shortcuts have a stable, obviously-editor-named entry point.

A Linux `.desktop` entry ships in `packaging/vestige-editor.desktop`
and is installed to `${prefix}/share/applications/` when you run
`cmake --install build` — menu integration then picks it up
automatically. Icons are pulled from the system theme by name
(`vestige`), so providing one is optional until we ship a branded
asset.

### Controls

| Key              | Action                                             |
|------------------|----------------------------------------------------|
| **Esc**          | Toggle between editor and play (walkthrough) mode  |
| **WASD** + mouse | Move (play mode); left Ctrl to sprint              |
| **Space** / left **Shift** | Move up or jump / down or crouch (play mode) |
| **Ctrl+Shift+F** | Fill the window with the 3D view (editor)          |
| **R**            | Grab the object looked at; drop it (play mode)     |
| **T**            | Throw the held object (play mode)                  |
| **X**            | Freeze or unfreeze the object looked at (play mode)|
| **F1**           | Toggle wireframe                                   |
| **F2**           | Cycle tonemapper (Reinhard → ACES → linear clamp)  |
| **F3**           | HDR false-color luminance overlay                  |
| **F4**           | Toggle Parallax Occlusion Mapping                  |
| **[** / **]**    | Decrease / increase manual exposure                |
| **F10**          | Toggle automatic exposure                          |
| **F11**          | Capture screenshot + frame diagnostics             |
| **F12**          | Toggle performance panel                           |
| **O**            | Switch to the new sound output, when asked (play mode) |

Gamepad input (Xbox / PlayStation) is supported via GLFW.

---

## Repository layout

```
engine/            Engine source (subsystems, each under its own dir)
tests/             Google Test suites, one per subsystem
tools/             Developer tools, such as audit/ and formula_workbench/
assets/            Shipped shaders, default font, sample models, demo textures
external/          Third-party sources (vendored) + FetchContent glue
docs/              Design notes, research documents, automated audit reports
.github/workflows/ CI definitions
```

---

## Documentation

- [`ROADMAP.md`](ROADMAP.md) — phased development plan and open-source
  release policy
- [`ARCHITECTURE.md`](ARCHITECTURE.md) — subsystem + event-bus design
- [`CODING_STANDARDS.md`](CODING_STANDARDS.md) — C++ naming, formatting,
  structural rules
- [`SECURITY.md`](SECURITY.md) — engine security standards and the
  vulnerability disclosure process
- [`CONTRIBUTING.md`](CONTRIBUTING.md) — how to participate, DCO
  sign-off, AI-assistance disclosure
- [`CODE_OF_CONDUCT.md`](CODE_OF_CONDUCT.md) — Contributor Covenant 2.1
- [`ASSET_LICENSES.md`](ASSET_LICENSES.md) — per-asset licensing and
  attribution
- [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) — dependency
  licensing and attribution
- [`CHANGELOG.md`](CHANGELOG.md) — engine changelog
- `docs/` — design and research documents per subsystem

## Tooling

- **Audit tool** (`tools/audit/`) — static analysis, pattern scans, CVE
  lookups, subsystem coverage, grouped into numbered
  [tiers](tools/audit/README.md#audit-tiers). Runs in CI at Tier 1. Use locally before
  opening a PR:
  ```bash
  python3 tools/audit/audit.py -t 1 2 3     # quick pass
  python3 tools/audit/audit.py               # full audit
  ```
- **Formula Workbench** (`tools/formula_workbench/`) — interactive
  notebook for authoring, fitting, and exporting numerical formulas
  (physics curves, lighting attenuation, animation easings) as JSON
  the engine loads at asset time. Per project rules, numerical design
  goes through the Workbench rather than hand-coded magic constants.
- **Performance-regression gate** (`external/frameledger/frameledger.pyz`) —
  [frameledger](https://github.com/milnet01/frameledger) `compare` judges fresh
  frame logs (captured with the engine's `--frame-log=PATH`) against a saved
  baseline and names each measure that got slower. It needs Python 3.10 or
  newer. Run it on real GPU hardware (timings are meaningless on CI's software
  renderer).
  **No baseline is committed** — GPU timings are meaningless across
  different hardware, so the first step on any machine is to record your
  own, then compare later runs against it:
  ```bash
  # 1. record three or more reference runs on YOUR hardware (do this once)
  ./build/bin/vestige --demo-flythrough --no-vsync --frame-log=base_1.csv
  ./build/bin/vestige --demo-flythrough --no-vsync --frame-log=base_2.csv
  ./build/bin/vestige --demo-flythrough --no-vsync --frame-log=base_3.csv
  printf '# frameledger-baseline {"schema":1}\nbase_1.csv\nbase_2.csv\nbase_3.csv\n' > baseline.txt

  # 2. after a change, capture three runs again and check them against it
  python3 -I external/frameledger/frameledger.pyz compare --baseline baseline.txt \
      --new run_1.csv run_2.csv run_3.csv
  ```
  The baseline file lists its runs by path, relative to itself, so keep them
  together. Exit 0 means nothing got slower, 1 means something did, and 2
  means the runs cannot be judged — for one, when another program was using
  the machine during a run. Exit 3 means the runs are not comparable: for
  one, when a texture, model or shader the run read has changed since the
  baseline was recorded. Each run file lists what it read, hashed by asset
  folder, and compare refuses two runs whose lists differ.
  Use `--demo-flythrough --no-vsync`, not `--visual-test`: the visual-test
  harness reads pixels and writes PNGs and a report inside its frames, so its
  timings are not the engine's. Use a Release build. Discard the first capture
  of a session — it runs cold and reads slow.
  A check over small committed run files (`tests/fixtures/perf_compare/`) runs
  as part of `ctest`, so the gate itself is covered even on CI's software
  renderer.

---

## Contributing

Short version: discuss in an issue before big changes, follow the
coding standards, add tests, run the audit tool, sign your commits
(`git commit -s`). Full details in
[`CONTRIBUTING.md`](CONTRIBUTING.md).

AI-assisted contributions are welcome and must be disclosed in the PR
description. "The AI wrote it" is never an excuse for an unreviewed
change — the committer owns the outcome.

## Testing wanted

**You don't need to write C++ to help.** The maintainer develops on
AMD RDNA2 / Linux, so reports from NVIDIA, Intel, older AMD, Windows,
and non-openSUSE Linux are especially valuable. Pre-built binaries are
attached to every [GitHub Release](https://github.com/milnet01/Vestige/releases);
what to try and how to report lives in
[`TESTING.md`](TESTING.md).

## Reporting security issues

Do not open a public issue. See [`SECURITY.md`](SECURITY.md) *§
Vulnerability disclosure* for the private disclosure process.

---

## License

MIT © 2026 Anthony Schemel. See [`LICENSE`](LICENSE).

Shipped dependencies and assets carry their own licenses; see
[`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) and
[`ASSET_LICENSES.md`](ASSET_LICENSES.md).
