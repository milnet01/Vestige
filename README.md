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

The public download opens on a built-in meadow. The Tabernacle scene is not
in it, because its pictures are kept private.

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
  Vulkan planned.
- Built for **first-person architectural walkthroughs** first (biblical
  structures such as the Tabernacle and Solomon's Temple were the initial
  target), with a general-purpose feature set that extends to game
  development as the roadmap matures.
- **Opinionated:** Allman-brace C++, `snake_case.cpp` / `PascalCase`
  types / `m_camelCase` members, one class per file, tests mandatory for
  new features, and a strict "no workarounds without root-cause
  investigation" rule. See [`CODING_STANDARDS.md`](CODING_STANDARDS.md)
  and [`CONTRIBUTING.md`](CONTRIBUTING.md#coding-standards).
- **Transparently AI-assisted:** developed in collaboration with
  Anthropic's Claude Code. Contributors must disclose AI assistance in
  PRs but are otherwise unrestricted. See
  [`CONTRIBUTING.md`](CONTRIBUTING.md#ai-assisted-contributions-welcome-must-be-disclosed).

## What Vestige is not (yet)

- Not a game engine in the Unity/Unreal sense — no scripting yet (the
  editor can open node scripts, but they do not run), no editor store, no
  asset marketplace.
- Not production-stable — APIs shift regularly during 0.x.
- Not Vulkan-backed yet — the renderer is OpenGL 4.5.
- Not a closed / dual-licensed product. Vestige is MIT and will not be
  relicensed. See [*Open-Source Release* in the roadmap](ROADMAP.md#open-source-release).

---

## Feature status

**Short version:** the engine works and you can walk around in it today.
The parts that make a scene look and sound right — lighting, shadows,
audio, weather, vegetation — are built. What is still missing is most of
the *game*-making layer, such as networking and multiplayer.

Open work is grouped by the release that will finish it: first finishing
what is already started, then an easier editor (0.3.0), larger and better
looking scenes (0.4.0) and scripting (0.5.0). Version 1.0.0 is a finished
Tabernacle walkthrough. See [`ROADMAP.md`](ROADMAP.md) for the full plan.
Each task there has an id that starts `3D_E-`.

What the status words mean:

- **Complete** — works today; what is left is fixes and polish.
- **Core complete** — the main parts work today, and more is planned.
- **Foundation** — some parts exist, but not enough to rely on yet.
- **Planned** — not built yet. The number is the release it is planned for.

| Area                     | Status        | Notes                                                                 |
|--------------------------|---------------|-----------------------------------------------------------------------|
| Window / context / input | Complete      | GLFW, OpenGL 4.5, keyboard/mouse/gamepad                              |
| Scene graph / ECS        | Complete      | Entity + component system, parent-child transforms                    |
| Rendering                | Complete      | Physically based materials, image-based lighting, parallax occlusion mapping (surface depth from a height picture), ambient occlusion, bloom, tone mapping |
| Shadows                  | Complete      | Cascaded shadow maps + point / spot shadows                           |
| Global illumination      | Core complete | Light bouncing off surfaces: a baked grid of light probes, plus a real-time screen-space version. A real-time version that also covers what is off screen is planned ([design](docs/phases/phase_13_worldspace_gi_design.md)) |
| Editor                   | Complete      | Dockable panels, move / rotate / scale handles, undo and redo, wall, roof and stair tools, glTF and OBJ model import |
| Particles / effects      | Complete      | GPU-instanced particle system                                         |
| Animation                | Core complete | Skeletal animation, two-bone and look-at IK, state machines (exit-time transitions), morph targets, facial expressions, eyes and lip sync live; motion matching live |
| Physics                  | Core complete | Jolt rigid bodies, character controller, joints, XPBD cloth (CPU + GPU) live; grabbing, throwing and freezing objects live; breakable objects live; characters that fall, get up and lose limbs live |
| Audio                    | Complete      | OpenAL Soft 3D audio + streaming music, geometry-driven occlusion (sound is muffled by real walls) and convolution reverb with baked per-room acoustics on placed audio sources, procedural footsteps/impacts, loudness normalisation |
| UI / HUD                 | Complete      | Menus, HUD, notifications, theme tokens, in-game screen state machine |
| Navigation / pathfinding | Foundation    | The editor can bake a walkable-area map (Recast), and code can ask it for a path (Detour); nothing moves a character along one yet |
| Localization             | Complete      | UTF-8 text, multi-language string table, English, German, Greek, Spanish, French, Hebrew (right to left), Italian, Latin and Portuguese (Brazil); language picker in the editor's Settings |
| Accessibility            | Complete      | Colour-blind modes, subtitles, remappable input bindings, photosensitive safety for bloom and particle flicker, reduce-motion |
| Visual scripting         | Foundation    | The Script Editor opens, arranges and saves node graphs and has starter templates. Running scripts is planned (3D_E-S0042, 0.5.0), and so is adding nodes by hand |
| Formula Pipeline         | Complete      | Expression trees, workbench, C++/GLSL codegen, quality tiers          |
| Terrain                  | Core complete | Height-map ground with sculpting and textured painting; splitting very large terrains into streamed pieces is planned |
| Water                    | Complete      | Water surfaces with reflection, refraction and waves |
| Vegetation               | Core complete | GPU-generated grass (Bézier blades, ~1M blades, casts shadows), tree LOD/impostors; procedural plant growth planned |
| Atmosphere / fog         | Complete      | Distance and height fog, sun glow, screen-space god rays, and volumetric fog on the High and Ultra presets |
| Performance scaling      | Core complete | Low / Medium / High / Ultra quality presets and a render-scale slider. A choice of output resolution and of upscaling method is planned (3D_E-1807, 0.4.0) |
| 2D games                 | Foundation    | Sprites, tile maps, 2D physics and starter templates; more is planned (1.7.0) |
| Updates                  | Complete      | The editor can check GitHub for a newer version, and asks before it does so by itself |
| AI assistance in editor  | Planned       | 1.3.0 |
| Structural / attachments | Planned       | 0.5.0 ([design](docs/phases/phase_24_structural_physics_design.md)) |
| Networking / multiplayer | Planned       | 1.4.0 |
| Vulkan backend           | Planned       | 0.4.0 |

---

## Just want to look around?

**You do not need to build anything.** Ready-to-run downloads are attached to
the [newest release](https://github.com/milnet01/Vestige/releases/latest). Grab
the one for your system, then:

| Your system | What to download | How to run it |
|---|---|---|
| **Windows 10/11 (easiest)** | `vestige-<version>-windows-x86_64-setup.exe` | double-click it and follow the steps; no administrator rights needed. Then start Vestige from the Start menu |
| **Windows 10/11 (as an `.msi`)** | `vestige-<version>-windows-x86_64.msi` | as the setup `.exe`, in English only. It does not update itself: Vestige tells you of a new version, and you download and run that |
| **Windows 10/11 (nothing to install)** | `vestige-<version>-windows-x86_64.zip` | unzip it anywhere, then run `vestige.exe` (or `vestige-editor.cmd`) |
| **Linux (easiest)** | `Vestige-<version>-x86_64.AppImage` | right-click → Properties → tick "allow executing as a program", then double-click it |
| **Linux (plain archive)** | `vestige-<version>-linux-x86_64.tar.gz` | extract it, then run `./vestige-editor` from inside the extracted folder |

All are 64-bit Intel/AMD builds. ARM machines (including Raspberry Pi and
Windows-on-ARM) are not built yet.

**Windows will warn you the first time.** The build is not code-signed — a
certificate costs money this pre-1.0 project has not spent — so SmartScreen
shows "Windows protected your PC". Click *More info* → *Run anyway*.
[`TESTING.md`](TESTING.md) documents this.

**Removing it from Windows, or changing to the setup version.** Uninstall Vestige
in *Settings → Apps*. The scenes, prefabs and other files you made or changed
stay in the folder Vestige was in, and a message says where that is. Install
again in the same folder and they are back in Vestige. Your settings stay too,
in `%LOCALAPPDATA%\Vestige`. If you used the zip before, the setup does not touch
that folder: copy the files you saved in it, such as those in its `assets`
folder, to the same place in the `app` folder of the new one. On a computer that
several people use, keep the folder that the setup suggests: other accounts may be
able to change files in a folder directly below `C:\`.

**The first time it starts**, a window asks how you want to begin. Choose
*Skip for now* to keep the meadow. It may then ask whether to look for new
versions by itself. Either answer is fine.

Then press **Esc** to step into the walkthrough. Move with **W A S D** and look
around with the mouse. You start out flying: **Space** goes up and left
**Shift** goes down. Press **G** to walk on the ground instead.

Press **Esc** again to come back out to the editor. The [Controls](#controls)
section lists the rest.

**If it runs slowly**, open *Help → Settings...* in the editor, set *Quality
preset* to Medium or Low, and press *Apply*.

**If you have a 4K or other large screen**: at the usual High quality, the
walkthrough is drawn at 1920×1080 and stretched to fit your window. For a
sharper picture, open the *Render* menu and pick a larger *Play Mode
Resolution*. It needs a faster graphics card, and Vestige goes back to
1920×1080 the next time it starts.

**If it will not start**, the usual cause is a graphics driver older than
OpenGL 4.5. Updating your graphics driver fixes almost every case. If it
still will not run, please [open an issue](https://github.com/milnet01/Vestige/issues)
and say what machine and graphics card you have — those reports are genuinely
useful, see [Testing wanted](#testing-wanted).

### Which graphics cards work?

Any card whose driver supports OpenGL 4.5 should work. These are the ones
tried so far:

| Maker | What was tried |
|---|---|
| **AMD** | Radeon RX 6600 on Linux. Vestige is developed on this card. |
| **NVIDIA** | GeForce GTX 1050 on Windows 10, with the automated tests. |
| **Intel** | **Not tried yet.** If you have one, [please tell us how it goes](#testing-wanted). |

macOS is **not** supported: Apple caps OpenGL at 4.1 and Vestige needs 4.5.

---

## Quick start

*(This section is for building from source. If you only want to run it, use
[Just want to look around?](#just-want-to-look-around) above.)*

### Requirements

- **Git**, to download the source and its dependencies
- **Compiler:** GCC 13+, Clang 18+, or MSVC 19.36+ (Visual Studio 2022 17.6+)
- **CMake:** 3.21 or newer
- **GPU:** OpenGL 4.5-capable driver
- **Linux system packages:** OpenGL, X11, Wayland and ALSA development
  files, and libcurl 8 or newer. The project's own checks build on Ubuntu
  24.04, whose packages are new enough. On Debian/Ubuntu (on other
  distributions, install the equivalents; `ninja-build` is optional):

  ```bash
  sudo apt install git build-essential cmake ninja-build pkg-config \
      libgl1-mesa-dev libglu1-mesa-dev \
      libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev \
      libxxf86vm-dev libwayland-dev libxkbcommon-dev libasound2-dev \
      libcurl4-openssl-dev
  ```

- **Windows:** Visual Studio 2022 17.6+ with the C++ workload.
- **Python 3**, only for the [tools](#tooling)

### Build

```bash
git clone https://github.com/milnet01/Vestige.git
cd Vestige
cmake -B build -S . -DCMAKE_BUILD_TYPE=Release
cmake --build build -j 4
```

The `4` is how many files are compiled at once. Raise it only if you have
memory to spare: in a Debug build each one can need about 1.5 GB.

On Windows, run these in a *Developer PowerShell for VS 2022* and use
`cmake --build build --config Release -j 4` for the build step. The programs
then land in `build\bin\Release\`.

The first configure pulls third-party dependencies via CMake
`FetchContent` (GLFW, GLM, ImGui, Jolt, OpenAL Soft, FreeType, and
others — see [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md)). Plan
for several minutes on a cold build; warm builds are incremental.

The demo scenes need no extra download. Their models, textures, sky and
fonts are in `assets/`. Most are CC0 (free for any use), but some, such as
the trees, require you to credit their author.
[`ASSET_LICENSES.md`](ASSET_LICENSES.md) lists each one.

A larger pack of 4K textures is planned for a separate repository around
version 1.0.0. Until then, leave the `VESTIGE_FETCH_ASSETS` build option off,
which is its default.

### Run the tests

```bash
ctest --test-dir build --output-on-failure
```

On Windows, add `-C Release`.

### Launching the editor

Vestige is a single binary that hosts both the editor and the
first-person runtime. After a build, run it directly from the build
tree:

```bash
./build/bin/vestige-editor          # editor, meadow demo scene (default)
./build/bin/vestige-editor --play   # start in walkthrough (play) mode; Esc returns to the editor
./build/bin/vestige-editor --player # play mode as a game: Esc opens the pause menu
./build/bin/vestige-editor --scene path/to/my.scene  # a scene you saved from the File menu
./build/bin/vestige-editor --material-demo     # the older material-test scene
./build/bin/vestige-editor --street-demo --play  # a market street with 20 walking figures
./build/bin/vestige-editor --profile-log=run.csv  # log per-pass timings once a second
./build/bin/vestige --demo-flythrough --frame-log=run.csv  # log every frame (see Tooling)
./build/bin/vestige-editor --help   # full CLI reference
```

`vestige-editor` is a small Linux script that starts the `vestige` program;
you can use either.

On Windows, start the program from the `build\bin` folder, so that it finds
its `assets` folder:

```powershell
cd build\bin
.\Release\vestige.exe
```

On Linux, `cmake --install build --prefix ~/.local` installs the program for
your user alone, with a menu entry, an icon and the `.scene` file type. Leave
out `--prefix` to install it for everyone under `/usr/local`; that needs
administrator rights (`sudo`).

### Controls

In the editor, *Help → Controls Reference* shows the keys too. The movement,
grab, throw and freeze keys, F1, F2, F11, F12 and O can be changed under
*Help → Settings...*, on the Controls tab.

**Walkthrough (play mode)**

| Key              | Action                                             |
|------------------|----------------------------------------------------|
| **Esc**          | Go back to the editor. With `--player`, open the pause menu |
| **W A S D** + mouse | Move and look around                            |
| left **Ctrl**    | Hold to move faster                                |
| **Space** / left **Shift** | Fly up / down                            |
| **G**            | Switch between flying and walking on the ground    |
| **P**            | Switch between the simple movement you start with and movement that uses the physics engine |
| **E**            | Push the object you look at                        |
| **R**            | Grab the object you look at; press again to drop it |
| **T**            | Throw the object you hold                          |
| **X**            | Freeze or unfreeze the object you look at          |
| Mouse wheel      | Zoom in or out                                     |
| **O**            | When you plug in headphones or speakers and Vestige asks: move the sound to them. Works in a menu too |

**Gamepad (Xbox or PlayStation), in play mode**

| Control (Xbox names) | Action                                         |
|------------------|----------------------------------------------------|
| Left stick / right stick | Move / look around                         |
| Triggers         | Fly up or down                                     |
| Left bumper      | Hold to move faster                                |
| X, right bumper, Y | Grab or drop, throw, freeze or unfreeze          |

**Editor**

| Key              | Action                                             |
|------------------|----------------------------------------------------|
| **Esc**          | Step into the walkthrough                          |
| **Alt** + left-drag | Turn the view around                            |
| Middle-drag / mouse wheel | Slide the view / zoom                     |
| **F**            | Look at the selected object                        |
| Numpad **1** / **3** / **7** | Front / right / top view               |
| **W** / **E** / **R** | Move / rotate / scale the selected object     |
| Hold **Ctrl** while dragging | Snap to steps                          |
| **L**            | Switch between world and object directions         |
| **G** / **H**    | Show or hide the grid / the selected object        |
| **Ctrl+D** / **Delete** / **Ctrl+G** | Duplicate / delete / group     |
| **Ctrl+Z** / **Ctrl+Y** | Undo / redo                                 |
| **Ctrl+N** / **Ctrl+O** / **Ctrl+S** | New / open / save scene        |
| **Ctrl+I**       | Import a 3D model                                  |
| **Ctrl+Shift+F** | Fill the window with the 3D view                   |
| **Ctrl+Q**       | Quit                                               |

To add something to a scene, use the *Create* menu.

**Picture and testing keys (both modes)**

| Key              | Action                                             |
|------------------|----------------------------------------------------|
| **F1**           | Wireframe                                          |
| **F2**           | Next tone mapper (Reinhard, ACES, none)            |
| **F3**           | Show brightness as false colours                   |
| **F4**, **-** / **=** | Parallax occlusion mapping on or off, less / more depth |
| **F5** / **F6**  | Bloom / ambient occlusion on or off                |
| **F7** / **F8**  | Next anti-aliasing method / next colour look (**Render > Load Color Grade** adds one from a `.cube` file, which the scene saves) |
| **F9**           | Show the shadow map zones                          |
| **F10**, **[** / **]** | Automatic exposure on or off, darker / brighter by hand |
| **F11**          | Save a screenshot and a diagnostics file           |
| **F12**          | Performance panel                                  |
| **V**            | Next frame-rate limit: none, 60 FPS, or the screen's own rate |

---

## Repository layout

```
app/               The `vestige` program: start-up and command-line options
engine/            Engine source (subsystems, each under its own dir)
tests/             Google Test suites
tools/             Developer tools, such as audit/ and formula_workbench/
scripts/           Local copy of the CI checks, release and Windows test scripts
packaging/         Linux launcher, menu entry, icon and AppImage start script
assets/            Shipped shaders, fonts, models, textures and translations
external/          Third-party sources (vendored) + FetchContent glue
docs/              Design notes, specs, standards, research and review records
.github/workflows/ CI definitions
```

---

## Documentation

- [`ROADMAP.md`](ROADMAP.md) — the plan, by release, and the open-source
  release policy
- [`ARCHITECTURE.md`](ARCHITECTURE.md) — subsystem + event-bus design
- [`CODING_STANDARDS.md`](CODING_STANDARDS.md) — C++ naming, formatting,
  structural rules
- [`SECURITY.md`](SECURITY.md) — engine security standards and the
  vulnerability disclosure process
- [`CONTRIBUTING.md`](CONTRIBUTING.md) — how to participate, DCO
  sign-off, AI-assistance disclosure
- [`TESTING.md`](TESTING.md) — what to try and how to report it, no
  programming needed
- [`CODE_OF_CONDUCT.md`](CODE_OF_CONDUCT.md) — Contributor Covenant 2.1
- [`ASSET_LICENSES.md`](ASSET_LICENSES.md) — per-asset licensing and
  attribution
- [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) — dependency
  licensing and attribution
- [`CHANGELOG.md`](CHANGELOG.md) — engine changelog
- [`docs/`](docs/README.md) — design and research documents per subsystem

## Tooling

- **Audit tool** (`tools/audit/`) — static analysis, pattern scans, CVE
  lookups, subsystem coverage, grouped into numbered
  [tiers](tools/audit/README.md#audit-tiers). Runs in CI at Tier 1. Use locally before
  opening a PR. It needs PyYAML (the `python3-yaml` package):
  ```bash
  python3 tools/audit/audit.py -t 1 2 3     # quick pass
  python3 tools/audit/audit.py               # full audit
  ```
- **Formula Workbench** ([`tools/formula_workbench/`](tools/formula_workbench/README.md)) —
  a desktop program for fitting numerical formulas to data (physics curves,
  lighting, sound) and exporting them as C++ or shader code, or as JSON. A
  normal build makes it; run `./build/bin/formula_workbench`. Per project
  rules, numerical design goes through the Workbench rather than hand-coded
  magic constants.
- **Performance-regression gate** (`external/frameledger/frameledger.pyz`) —
  [frameledger](https://github.com/milnet01/frameledger) `compare` judges fresh
  frame logs (captured with the engine's `--frame-log=PATH`) against a saved
  baseline and names each measure that got slower. It needs Python 3.10 or
  newer. Run it on real GPU hardware (timings are meaningless on CI's software
  renderer).
  **No baseline is committed** — GPU timings are meaningless across
  different hardware, so the first step on any machine is to record your
  own, then compare later runs against it. Use a Release build. The first
  run of a session reads slow, so make one run and throw it away before you
  start:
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
  The commands are for a Linux shell. On Windows, make `baseline.txt` in a
  text editor instead of with `printf`: the `#` line first, then one file
  name per line.
  The baseline file lists its runs by path, relative to itself, so keep them
  together. Exit 0 means nothing got slower, 1 means something did, and 2
  means the runs cannot be judged — for one, when another program was using
  the machine during a run. Exit 3 means the runs are not comparable: for
  one, when a texture, model or shader the run read has changed since the
  baseline was recorded. Each run file lists what it read, hashed by asset
  folder, and compare refuses two runs whose lists differ.
  Each file records the size the scene was drawn at, and the window's size
  apart from it: play mode and the fly-through draw at the play resolution and
  stretch the finished picture to the window. A run that starts drawing at
  another size after its first second is marked as having no known size, and
  compare refuses it.
  Use `--demo-flythrough --no-vsync`, not `--visual-test`: the visual-test
  harness reads pixels and writes PNGs and a report inside its frames, so its
  timings are not the engine's.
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
AMD RDNA2 / Linux, so reports from Intel, NVIDIA, older AMD, Windows,
and non-openSUSE Linux are especially valuable. Intel graphics have not been
tried at all. Pre-built binaries are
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
