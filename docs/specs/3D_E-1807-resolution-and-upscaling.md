<!-- ants-spec-format: 1 -->
# 3D_E-1807 — Let players choose their resolution and how the picture is upscaled

**Status:** accepted (2026-12-28).
**Kind:** feature.
**Source:** ROADMAP 3D_E-1807 (user-request-2026-12-28).
**Pairs with:** 3D_E-0659 (temporal method), 3D_E-S0562 (FSR 2/3), 3D_E-S0563 (own simple method), 3D_E-1812 (play resolution is remembered), 3D_E-1809 (other makers' cards).
**Blocker for:** 3D_E-1808 (Vestige's own upscaler).

Layman: in the settings you pick the resolution you want on your screen and
whether Vestige may draw a smaller picture and enlarge it. That runs faster
and, with a good method, looks almost the same.

Words used here: the **draw size** is the size the 3D scene is drawn at. The
**output size** is the resolution the player chose. The **window size** is the
window's real pixels, which in fullscreen is the screen. *Spatial* methods
enlarge one finished picture. *Temporal* methods also use earlier frames.

## 1. Goal

A player picks an output resolution, an upscaling method and a quality level.
The choice shows at once, survives a restart, and falls back with a message on
a computer that cannot run it. The page states the size really drawn. A new
method is added in one place, without touching the settings or the frame loop.

## 2. Problem

1. **The output resolution is not the player's.** `Engine::run` sizes play
   mode from `Editor::getPlayModeWidth` times `renderScale`. That is
   1920x1080 at every start, whatever the screen, and is not saved. The
   `Editor` is always created, so a shipped game (`--player`) does the same.
2. **There is one enlarging filter.** `Renderer::blitToScreen` stretches
   `m_outputFbo` to the window with `GL_LINEAR`. Sharpening
   (`cas.frag.glsl`) runs only with FXAA, and before the stretch.
3. **Drawing smaller costs more quality than it must.** TAA resolves at the
   draw size, so what it gathers over many frames is never used to add detail.
4. **Nothing tells the player the size drawn**, on the page or elsewhere.

## 3. Scope decisions (agreed with the user)

The user, 2026-12-28, as recorded in the roadmap: the player chooses the target
resolution and whether to upscale; offer all upscalers we are allowed to ship;
let them be combined where that makes sense; our own comes after 1.0.0; the
engine must also run on other makers' cards.

Claude decided the rest; each can be changed in one place.

- **The first method built is FSR 1, not the temporal one** the roadmap names
  first. It needs one finished picture, so it is small and helps every Low or
  Medium player and every screen above 1080p at once.
- **Combining is two fixed steps, not a free chain** (§ 4.4).
- **Resolution, method and sharpness are not part of a quality preset.** They
  belong to the screen and to taste, as vertical sync does. The quality level
  is part of it, as render scale is today.
- **Named presets keep their speed on big screens** by drawing a smaller share
  of them (§ 4.5). § 15 puts this to the user.

## 4. Design

### 4.1 Methods

Licence texts marked *read* were opened in the maker's repository on
2026-12-28. "Compiles" means `glslangValidator` 16.7.0 accepted the shader as
`#version 450 core` that day, with the edits named; nothing has been run on a
graphics card.

| Method, id | Kind | Licence | State on OpenGL 4.5 |
|---|---|---|---|
| Simple, `simple` | spatial | ours | today's linear stretch; always works |
| AMD FSR 1, `fsr1` | spatial | MIT, *read* [L1] | compiles unchanged once its two headers are pasted in |
| NVIDIA Image Scaling, `nis` | spatial | MIT, *read* [L2] | its GLSL uses Vulkan-style separate samplers; needs a small port, not tried |
| Snapdragon GSR 1, `sgsr1` | spatial | BSD-3-Clause, *read* [L3] | compiles after small edits for desktop GLSL |
| Snapdragon GSR 2, `sgsr2` | temporal | BSD-3-Clause, *read* [L3] | two-pass fragment form compiles after removing `set = 0`; it expects depth 0 at the near plane and its own motion encoding, so our depth and motion are converted first |
| AMD FSR 2.2, `fsr2` | temporal | MIT, *read* [L4] | through the community OpenGL port [L5]; 3D_E-0659 found it needs `GL_KHR_shader_subgroup` and OpenGL 4.6 (it loads SPIR-V; our window asks for 4.5), so it is offered only where the context is 4.6 and the port's own check passes |

All six may ship: MIT and BSD-3 ask for the notice, which goes in
`THIRD_PARTY_NOTICES.md`. FSR 3.1 can replace FSR 2.2 under the same id
family later: AMD's current SDK is binary-only by default [L6] and lists
exceptions by file, so each file is checked against that list first.

**Waiting, not promised.** None of these has an OpenGL version that we found.
They are not shown to players until they work.

| Method | Waits for | Also open |
|---|---|---|
| AMD FSR 4.1 (machine learning) | Vulkan backend (3D_E-S0527); Windows only | binary-only licence, *read* [L6] |
| Intel XeSS | Vulkan backend; Windows only | binary-only licence, *read* [L7] |
| NVIDIA DLSS | Vulkan backend; RTX cards only | licence, *read* [L8], asks for NVIDIA's marks on splash screens, the about box and credits, and forbids use that would put the SDK under an open source licence |
| Arm Neural Super Sampling | Vulkan with machine-learning extensions | model licence not read |

Their platform and card limits come from the makers' pages as recorded on
2026-12-28 in 3D_E-1807; they were not opened again here.

### 4.2 One interface

New `engine/renderer/upscaler.h`:

```cpp
enum class UpscalerKind { Spatial, Temporal };

struct UpscalerInfo
{
    const char*  id;           // in the settings file; never renamed or reused
    const char*  nameKey;      // localisation key
    UpscalerKind kind;
    bool         sharpens;     // does its own sharpening from UpscaleInputs::sharpness
};

struct UpscaleInputs
{
    GLuint     colour;         // spatial: tone-mapped, gamma-encoded. temporal: linear HDR
    glm::ivec2 from;
    glm::ivec2 to;
    float      sharpness;      // 0..1
    // Temporal only:
    GLuint     depth;          // reverse-Z, infinite far plane, size `from`
    GLuint     motion;         // UV space, current minus previous, without jitter
    glm::vec2  jitter;         // Taa::getJitterOffset(): the picture moves by minus this, in pixels of `from`, y up
    float      exposure;       // the value tone mapping will use
    float      deltaSeconds;
    float      nearPlane;
    float      verticalFov;    // radians
    bool       reset;          // drop all history
};

class IUpscaler
{
public:
    virtual ~IUpscaler() = default;
    virtual const UpscalerInfo& info() const = 0;
    /// Asks the driver for the features needed, then compiles the shaders.
    /// False leaves a plain-English reason for the log.
    virtual bool initialize(const std::string& assetPath, std::string& reason) = 0;
    /// Draws `to` pixels at `offset` of a framebuffer (0 is the window).
    /// Touches nothing outside that rectangle.
    /// False when it could not draw, such as a texture it could not allocate.
    virtual bool render(const UpscaleInputs& in, GLuint targetFramebuffer,
                        glm::ivec2 offset) = 0;
};

/// Every method compiled in, in the order Automatic prefers them.
std::vector<std::unique_ptr<IUpscaler>> createUpscalers();
```

- What is offered depends on `initialize`, never on the maker's name.
- Only methods in use hold textures. History is dropped on the events that set
  `Renderer::dropTemporalHistory` today, on a camera cut (`isCameraCut`), and
  on a change of size or method.
- The handles are OpenGL ones. The Vulkan backend changes the handle type here
  as it does in the rest of the renderer.
- Each shader follows `.claude/rules/shaders.md`: vendored files stay
  unchanged under `external/<name>/`, and a test compares our pasted copy with
  them, as `tests/test_smaa.cpp` does for SMAA.

### 4.3 Place in the frame

Today's order was read in `Renderer::endFrame` and `Engine::run`. With a
**spatial** method only the last step changes:

1. Scene, effects, anti-aliasing, bloom, exposure, tone mapping, colour
   grading: at the draw size, into `m_outputFbo`.
2. 2D sprites onto `m_outputFbo`.
3. **Enlarge, then sharpen**, to the window, or to the output when that is
   larger, which is then shrunk to the window. This replaces the stretch in
   `blitToScreen` and keeps its black bars.
4. Game UI, then the editor's frame: already at the window size, so text stays
   sharp whatever is chosen.

FSR 1 asks for this place: after tone mapping and anti-aliasing, before film
grain and UI (comments in [L1]'s `ffx_fsr1.h`).

With a **temporal** method, `endFrame` splits at the point where TAA resolves:

1. At the draw size: scene, motion vectors, ambient occlusion, contact shadows,
   fog, auto-exposure, as now.
2. The upscaler takes the TAA resolve's place: the HDR picture with
   the scene effects on it goes in, an HDR picture at the output size comes out.
3. At the output size: bloom, exposure, tone mapping, colour grading, then
   sprites. `COMPOSITE_DISPLAY` already reads no depth, so it can run there.
4. Enlarge to the window if the output is smaller, sharpen, UI.

| Topic | Rule |
|---|---|
| Jitter | The one shift `Renderer::getSceneProjection` gives every pass. A temporal method needs a sequence of at least `ceil(8 * n * n)` steps, where `n` is output over draw size [L4]; `Taa` has a fixed 16, enough for 1.4 times. |
| Motion vectors | Today's combined buffer, already without jitter. Terrain, grass, foliage, trees, water and particles write none of their own and get the camera's motion, so swaying leaves are a ghosting risk to check in slice 3. |
| Exposure | `m_exposure`, unchanged; it lags a few frames and is already the value the composite uses. |
| Anti-aliasing | A temporal method does it. The saved choice stays in the file and is not run. |
| Texture detail | With a temporal method, material textures in passes using `getSceneProjection` are read with a mip bias of `log2(draw / output) - 1` [L4]. None is set today. Spatial methods leave it at 0. |
| Sharpening | Once, after the last enlarging and at the size it made: by that step itself if it `sharpens`, else with `cas.frag.glsl`. An earlier step gets sharpness 0. When something is enlarged, FXAA's early sharpening is skipped. When nothing is, it is the only one, and the Sharpness setting drives it. |
| Screenshots | `FrameDiagnostics` reads the window's picture, so F11, `--stills` and `--demo-capture` show the upscaled result. The F11 report gains draw size, output size and method. |
| Editor viewport | Drawn at the panel's size with no upscaling, so picking and lines stay exact. The settings act in play mode. |

### 4.4 Which method runs: one pure function

New `engine/renderer/frame_plan.{h,cpp}`, free of OpenGL. The engine, both
settings pages, the frame log and the tests all read its answer.

```cpp
struct FramePlan
{
    glm::ivec2    draw;
    glm::ivec2    output;
    glm::ivec2    window;
    std::string   upscaler;     // enlarges `draw`; empty: none
    std::string   fit;          // output -> window; empty: plain copy or shrink
    AntiAliasMode antiAlias;    // for the scene pass; TAA with a temporal upscaler
    bool          sharpen;      // the cas pass runs after the last enlarging
    std::string   missing;      // the saved method this computer cannot run, or empty
};

FramePlan planFrame(const DisplaySettings& effective, glm::ivec2 window,
                    const std::vector<UpscalerInfo>& usable);

/// The § 4.8 flags; empty: not given.
struct DisplayOverrides
{
    std::optional<glm::ivec2>  outputSize;
    std::optional<float>       renderScale;
    std::optional<std::string> upscaler;
};

/// What every caller passes to planFrame, never the saved settings: a saved
/// output larger than the screen becomes native, then the flags are laid over.
DisplaySettings effectiveDisplay(const DisplaySettings& saved,
                                 const DisplayOverrides& flags, glm::ivec2 screen);

/// The scale § 4.5 chooses, before "Method off" raises it. The pages show it.
/// Leaving a named preset stores the one worked out without the flags.
float chosenScale(const DisplaySettings& effective, glm::ivec2 output);
```

| Situation | Result | Why |
|---|---|---|
| Draw equals output equals window, whatever the method | nothing runs; a plain copy; the saved anti-aliasing runs | choosing nothing must cost nothing |
| Draw equal to or above output (Ultra, or a slider above 100 %) | `upscaler` empty; a linear shrink to the output if draw is larger; then `fit` if the window is larger | an upscaler has nothing to enlarge |
| Output larger than the window | the method draws the whole output, which is then shrunk | a timed run must do the work of the size it names |
| Spatial method, with any anti-aliasing or none | allowed | with none, the page warns: jagged edges are enlarged too |
| Temporal method, draw below output, any saved anti-aliasing | method runs, saved anti-aliasing does not; `antiAlias` is TAA, so jitter, motion vectors and dynamic lighting (GI) run as with TAA and only its resolve is replaced | two temporal passes blur; the others would be paid for twice |
| Temporal to the output, then spatial to the window | allowed | each does its own job; this is the combination worth having |
| Spatial to the output, then spatial to the window | refused: one step, draw to window; `upscaler` names the method, `fit` is empty | the second pass enlarges the first one's mistakes |
| Temporal, then temporal | refused | the second needs jitter that the first has used up; reasoned, not measured |
| Method off, output smaller than the window | `fit` still runs | something must fill the screen |

*Automatic* takes the first usable entry in `createUpscalers()` order; for
`fit`, the first usable spatial one. With a spatial method, any
`fit` step uses that method and the saved `fit` is not read. `simple` is last
and always usable. A method moves ahead of another only on the measurements in § 7.

### 4.5 Sizes

- **Output.** *Native* is the window's framebuffer size. A fixed size is used
  as written, letterboxed as now.
- **Fullscreen** always takes the screen's current mode; `applyDisplay` stops
  passing `windowWidth` and `windowHeight` to it. UI then stays at full
  resolution and the screen never changes mode. The two fields keep the size
  of a window.
- **Draw.** Output times scale, each side rounded, at least 1.
- **Method off.** Scale is never below 100 %.
- **Custom preset.** Scale is the stored `renderScale`.
- **Named preset.** Scale is the row's `renderScale` times the largest of
  1, 1/1.5, 1/1.7, 1/2 and 1/3 that keeps output pixels times its square
  within 1.1 x 1920 x 1080, or 1/3 if none does, and never below 0.25, the
  load clamp of `renderScale`. So a preset draws about as many pixels on every
  screen.
- **Leaving a named preset**, by any option, first writes `chosenScale`,
  without the § 4.8 flags, into `renderScale`, also while the method is off.
  Otherwise turning bloom off on a 4K screen would quadruple the pixels drawn.

| Card | Preset (default) | On 1920x1080 | On 2560x1440 | On 3840x2160 |
|---|---|---|---|---|
| Weak or handheld | Low, row 66 % | 1267x713 | 1126x634 | 1267x713 |
| RX 6600 class | High, row 100 % | 1920x1080, no upscaling | 1707x960 | 1920x1080 |
| Faster | Ultra, row 125 % | 2400x1350, shrunk | 2133x1200 | 2400x1350 |

High stays every player's default, as today; Vestige does not guess the card's
class. The factors 1.5, 1.7, 2 and 3 and their names are AMD's advice to all
games, so players meet the same words everywhere [L4].

### 4.6 What the player sees

On the player's Display page (`graphics_settings_page.cpp`) and in the
editor's Display tab. All text is a `ui.settings.graphics.*` key in all nine
tables, keyboard-adjustable, readable at 2x text.

| Row | Choices | Default |
|---|---|---|
| Resolution | Native first, then smaller sizes: the screen's own modes, plus the screen's shape at 2160, 1440, 1080, 900 and 720 lines | Native |
| Upscaling | Automatic, Off, then each usable method by name | Automatic |
| Upscaling quality | Quality 67 %, Balanced 59 %, Performance 50 %, Ultra performance 33 %, Custom | from the preset |
| Render scale | today's slider, from 33 % instead of 50 % | from the preset |
| Sharpness | 0 to 100 %; at 0 the pass does not run | 50 %, today's fixed value |
| Fill the screen with | Automatic, then each usable spatial method; shown only when the output is smaller than the window and the method is not spatial | Automatic |
| (text line) | "Draws 1920 x 1080, shows 3840 x 2160" and the method running | |

The quality level is not saved: it is the name of the scale, *Custom* when none
matches within 0.005. It and the slider show `chosenScale`. Picking one writes
1/1.5, 1/1.7, 1/2 or 1/3 to `renderScale` and sets the preset to Custom. Under
Anti-aliasing, a temporal method shows "Done by <method>". Methods that cannot
run are not listed; the log gives each reason once.

The editor's *Render > Play Mode Resolution* menu goes; its choice becomes
Resolution.

### 4.7 Saved settings

```json
"display": {
  "outputResolution": "native",
  "renderScale": 0.5,
  "upscaling": { "method": "auto", "fit": "auto", "sharpness": 0.5 }
}
```

`outputResolution` is `"native"` or `"<width>x<height>"`. `method` is
`"auto"`, `"off"` or an id; `fit` is `"auto"` or a spatial id. These are
C++ fields of the same names on `DisplaySettings`. The keys are additive, so
`kCurrentSchemaVersion` stays. A file without them loads with the values shown
above, `renderScale` apart, with one exception: a Custom file without
`outputResolution` loads as `1920x1080`, the size it was tuned at.
`SettingsEditor::restoreGraphicsDefaults` resets the new fields too.

### 4.8 Measuring

New flags, for one run and never saved: `--output-size=WxH`,
`--render-scale=F`, `--upscaler=ID`. A fixed output size keeps timed runs
independent of the window, which a compositor may resize. `--render-scale`
sets the preset to Custom for that run; the other two keep it.

In the frame log, `resolution` is the output size and `render_scale` the
effective scale, as now. `tier` gains ` upscaler=<id>` (and ` fit=<id>`)
when one ran. `frameledger compare` refuses runs whose `tier` differs, so two
methods are compared only on purpose, with `--override tier=<reason>`. The
temporal step gets its own `Upscale` GPU pass, outside `PostProcess` because
`GpuTimer` passes cannot nest. The last step stays under `Blit`.

### 4.9 Slices

1. **Better enlarging.** `IUpscaler`, `planFrame`, `simple` and `fsr1` for
   the step to the window, sharpening last, the Upscaling, quality and
   Sharpness rows, the size line, the three flags. The output is still the
   play resolution. Useful alone: every enlarged picture looks better.
2. **Resolution.** Native and the list, saved; fullscreen at the screen's own
   mode; the preset rule of § 4.5; the old menu goes. Delivers 3D_E-1812.
3. **Temporal.** The split of `endFrame`, jitter length, mip bias, `sgsr2`,
   the *Fill the screen with* row. Delivers 3D_E-0659.
4. **More spatial methods:** `nis`, `sgsr1`, and our own from 3D_E-S0563.
5. **FSR 2** as the heavier temporal choice. Delivers 3D_E-S0562.

## 5. Invariants

- **INV-1** — `planFrame` gives the result § 4.4 names for every row of its table.
  *Test:* `tests/test_frame_plan.cpp`, one case per row.
  *Breaks when:* a second temporal or spatial pass is planned, or a method runs at equal sizes.
- **INV-2** — A saved method that is unknown or not usable gives what `auto` gives, names itself in `missing`, and stays in the file until the player picks another.
  *Test:* `tests/test_frame_plan.cpp` with a made-up id; `tests/test_settings.cpp` saves and reloads that id.
  *Breaks when:* loading replaces an unknown id with `auto`.
- **INV-3** — With a method on, for every named preset and every output from 1280x720 to 3840x2160 the drawn pixels stay within 1.1 x 1920 x 1080 times the row's scale squared, apart from rounding. For Custom the scale is `renderScale` exactly, and going from a named preset to Custom keeps the draw size.
  *Test:* `tests/test_frame_plan.cpp` over a list of sizes, 3440x1440 included; `tests/test_graphics_settings_page.cpp` switches bloom off at 3840x2160.
  *Breaks when:* a preset's row is applied to the output size directly, or Custom inherits the row's scale.
- **INV-4** — The new fields survive save and load. A file without them loads as § 4.7 says. A malformed or non-positive `outputResolution` loads as native, and sharpness is held to 0..1.
  *Test:* `tests/test_settings.cpp`.
  *Breaks when:* a field is missing from the JSON code or `validate`.
- **INV-5** — Resolution, method, sharpness and fit leave `qualityPreset` alone; quality level and render scale set it to Custom.
  *Test:* `tests/test_graphics_settings_page.cpp`, one case per row.
  *Breaks when:* a new row goes through the page's `setOption`, which always writes Custom.
- **INV-6** — Every method from `createUpscalers()` that initialises turns a flat colour into the same flat colour within 2/255, fills exactly its rectangle, and writes no NaN.
  *Test:* `tests/test_upscalers.cpp` (OpenGL test), looping over the list, so a new method is covered without a new test.
  *Breaks when:* a pass samples outside the picture, or mishandles the black bars.
- **INV-7** — With draw, output and window equal, the window gets `m_outputFbo`'s bytes unchanged.
  *Test:* `tests/test_upscalers.cpp`.
  *Breaks when:* the sharpening or an enlarging pass runs at equal sizes.
- **INV-8** — Sharpening runs at most once a frame, after the last enlarging.
  *Test:* `tests/test_upscalers.cpp`: with FXAA and an enlarged picture, sharpness 0 and 1 differ in the window and give the same `m_outputFbo`; a stand-in method that `sharpens`, followed by a `fit`, is given sharpness 0.
  *Breaks when:* FXAA's early sharpening still runs when the picture is enlarged.
- **INV-9** — The size line shows the plan the frame was drawn with.
  *Test:* `tests/test_graphics_settings_page.cpp` compares the text with `planFrame`; by hand, it equals `extra.drawn_size` in a frame log of the same settings.
  *Breaks when:* the page works the size out by itself.
- **INV-10** — The three flags never reach the settings file.
  *Test:* `tests/test_cli_args.cpp` for parsing; `tests/test_settings.cpp` applies them, saves, and compares the file, then again after leaving a named preset.
  *Breaks when:* a flag is written into the settings editor's pending copy.
- **INV-11** — With a temporal method the jitter sequence has at least `ceil(8 * n * n)` steps.
  *Test:* `tests/test_taa.cpp` at each quality level.
  *Breaks when:* the fixed 16 is used at 2x.

## 6. Failure modes

- **A method will not start** (missing feature, shader refused): it is not
  usable, the log says why, Automatic takes the next. A saved choice for it
  shows one message per start: "<method> cannot run on this computer. Using
  <other>."
- **The saved resolution is larger than the screen** (file from another
  computer): it acts as Native, with a message, and stays in the file.
  `--output-size` is exempt, because measurements may exceed the window.
- **The window is resized or moved to another screen:** the plan is made anew
  each frame; textures are rebuilt only when a size changes.
- **The window has no size** (minimised): the last plan is kept.
- **A texture cannot be allocated:** the method becomes unusable for this run,
  as above.
- **A camera cut, a loaded scene or a changed method:** `reset` is set, and
  that one frame is less smooth.

## 7. Tests

INV-1 to INV-11 as named above, each seen failing first. INV-6 to INV-8 run on
software OpenGL in CI, so they prove correctness, not speed or beauty.

**Speed**, on the RX 6600, Release build, idle card, per method:

- The 60 FPS floor of `CLAUDE.md` must pass at the default settings with a
  1920x1080 output. This is the gate for every slice.
- `--demo-flythrough --no-vsync` with a `--frame-log`, three runs each, at
  1920x1080 with scale 1.0 and 0.5, and at the default for 2560x1440 and
  3840x2160. A method may lead Automatic only if its 0.5 run is faster than
  scale 1.0 by the median. The larger outputs are reported, and the preset
  rule of § 4.5 is lowered if the floor fails there.

**Quality**, same machine: `--stills` at fixed spots, trees and grass
included, at scale 0.5, against a reference at scale 2.0 with MSAA. Slice 3
makes `VisualTestRunner` wait one full jitter sequence per spot; its
`SETTLE_FRAMES` is shorter. A small new
script, `scripts/picture_error.py`, gives the mean difference on the
reference's edges. For motion, `--demo-capture` steps time evenly; the same
script gives the share of pixels changing by more than 10 of 255 between
frames of a still camera, the measure 3D_E-1801 used. A method is shipped if
it beats `simple`, and leads Automatic if it beats the current leader without
more flicker. A person also looks at swaying trees and water. Numbers go in
`docs/archive/measurements/`.

**Other cards:** the NVIDIA GTX 1050 by `scripts/wintest.sh`. Intel is
untested until 3D_E-1809 finds a card, and the README says so.

## 8. Alternatives considered (and rejected)

- **Any upscaler after any other.** Most orders are worse than one step, and a
  player cannot tell which; § 4.4 allows the useful one.
- **Changing the screen's mode in fullscreen.** It makes the UI blurry, is slow
  to switch, and leaves the enlarging to the monitor.
- **A saved quality level beside `renderScale`.** Two fields for one number
  can disagree.
- **Spatial enlarging before tone mapping.** FSR 1 needs a display-like curve.
- **Choosing defaults by the card's name.** The list is never complete and is
  wrong for every new card.
- **OpenGL and Vulkan sharing memory, to reach the machine-learning methods.**
  On Linux it adds nothing for an RX 6600, and it is a second graphics API to
  keep alive for one feature. The Vulkan backend brings the same.
- **AMD's own sharpening pass (RCAS) for FSR 1.** Our CAS exists and serves all
  methods. Reopen if the quality test favours RCAS.

## 9. Out of scope

- Our own trained upscaler — tracked by 3D_E-1808.
- Frame generation — tracked by 3D_E-S0564.
- The Vulkan backend, and with it FSR 4, XeSS and DLSS — tracked by 3D_E-S0527.
- Lowering the scale by itself when frames get slow — deferred; not yet queued.
- Motion vectors for swaying plants and water — deferred; not yet queued. File
  it if slice 3 shows ghosting.
- Upscaling in the editor viewport — deferred; not yet queued.
- Models taken out of the makers' libraries: their licences forbid it.

## 10. What checks this

| Rule | What catches a breach |
|------|----------------------|
| INV-1, INV-3 | `tests/test_frame_plan.cpp` |
| INV-2 | `tests/test_frame_plan.cpp`, `tests/test_settings.cpp` |
| INV-4 | `tests/test_settings.cpp` |
| INV-5 | `tests/test_graphics_settings_page.cpp` |
| INV-6, INV-7, INV-8 | `tests/test_upscalers.cpp` |
| INV-9 | **`Partial:`** `tests/test_graphics_settings_page.cpp`; the match with the frame really drawn is by hand |
| INV-10 | `tests/test_cli_args.cpp`, `tests/test_settings.cpp` |
| INV-11 | `tests/test_taa.cpp` |
| New page text in all nine languages | `tests/test_localization_tables.cpp` (3D_E-0035 INV-10) |
| 60 FPS floor, and the order of Automatic | **nothing** automatic — the runs in § 7, by hand |
| Ghosting on plants and water | **nothing** automatic — the look in § 7 |
| Licence notices shipped | **nothing** automatic — checked at each slice's review |

## 11. Cross-doc impact

- `docs/specs/3D_E-0035-graphics-settings-menu.md`: slice 1 adds the method and
  sharpness rows to § 4.4 and to INV-2's exceptions and widens the slider;
  slice 2 adds the resolution row and amends § 4.2 and § 4.4: a named preset's
  `renderScale` is then scaled by § 4.5 here, and picking Custom writes
  `chosenScale` instead of only the label. Its INV-1 still holds.
- `docs/phases/phase_10_tier1_render_scale_and_presets_design.md` §§ 3.1 and
  3.2: each slice notes that this spec replaces the matching clause.
- `CLAUDE.md` § Performance: from slice 2 the 60 FPS command adds
  `--output-size=1920x1080`; today its size is the fixed play resolution, and
  Native would follow the window.
- `README.md`: the new flags, the methods, the untested Intel card.
- `THIRD_PARTY_NOTICES.md` and `external/`: one entry per vendored method,
  with a pin reason where there is no release (`.claude/rules/dependency-pins.md`).
- `CHANGELOG.md`: one line per slice.

## 12. Cold-eyes loop log

Rows live in `../reviews/3D_E-1807-resolution-and-upscaling-loop-log.md`.

## 13. CPU / GPU placement

By `CODING_STANDARDS.md` § 17:

| Work | Where | Why |
|---|---|---|
| Enlarging, sharpening, history | GPU, full-screen passes | per pixel |
| `planFrame`, fallback, settings | CPU | a few decisions a frame |

No CPU copy of any upscaler is kept, so no parity test is needed.

## 14. Resource cost

Only the methods in use hold memory. A spatial method needs one RGBA8 picture
at the window size, or the output size when larger (about 32 MB at 3840x2160). A temporal one adds HDR pictures
at the output size: history, result, bloom and the composite. AMD gives 90 to
115 MB for FSR 2 at 1920x1080 in Quality mode [L4]; ours are not measured.
Everything is freed when the method changes. Only shader sources are
added, except for FSR 2, whose port brings C++ code that is compiled in.

## 15. Open questions

For the user, recommendation first:

1. **On a screen above 1080p, should the default stay fast or be sharpest?**
   Recommended: stay fast. A 4K screen gets a 4K picture made from a 1080p
   drawing, at close to today's speed (not measured). The other choice draws all of 4K, four times
   the pixels, which an RX 6600 is unlikely to hold at 60 FPS (not measured).
2. **May closed files from AMD, Intel and NVIDIA sit beside Vestige once Vulkan
   exists?** Recommended: decide then, per maker; AMD's and Intel's terms look
   workable as separate files with their notices, NVIDIA's asks for its logo
   on the splash screen. This is our reading, not a lawyer's.

## 16. Sources

Opened 2026-12-28.

- [L1] <https://github.com/GPUOpen-Effects/FidelityFX-FSR> — `license.txt`, `ffx-fsr/ffx_fsr1.h`
- [L2] <https://github.com/NVIDIAGameWorks/NVIDIAImageScaling> — `licence.txt`, `NIS/NIS_Main.glsl`
- [L3] <https://github.com/SnapdragonGameStudios/snapdragon-gsr> — `LICENSE`, `sgsr/v1`, `sgsr/v2`
- [L4] <https://github.com/GPUOpen-Effects/FidelityFX-FSR2> — `LICENSE.txt`, `README.md`
- [L5] <https://github.com/JuanDiegoMontoya/FidelityFX-FSR2-OpenGL> — `LICENSE.txt`
- [L6] <https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK> — `docs/license.md`
- [L7] <https://github.com/intel/xess> — `LICENSE.txt`
- [L8] <https://github.com/NVIDIA/DLSS> — `LICENSE.txt`
