// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file engine.h
/// @brief Central engine class that owns and orchestrates all subsystems.
#pragma once

#include "accessibility/photosensitive_safety.h"
#include "audio/audio_device_question.h"
#include "audio/audio_mixer.h"
#include "core/event_bus.h"
#include "core/window.h"
#include "core/timer.h"
#include "core/input_manager.h"
#include "core/first_person_controller.h"
#include "core/settings.h"
#include "core/settings_apply.h"
#include "core/settings_editor.h"
#include "input/input_bindings.h"
#include "renderer/renderer.h"
#include "renderer/camera.h"
#include "scene/scene_manager.h"
#include "resource/resource_manager.h"
#include "editor/editor.h"
#include "editor/play_camera.h"
#include "editor/play_session.h"
#include "renderer/debug_draw.h"
#include "navigation/nav_mesh_overlay_cache.h"
#include "formula/quality_manager.h"
#include "profiler/performance_profiler.h"
#include "profiler/frame_ledger_log.h"
#include "profiler/profile_log.h"
#include "core/world_clock.h"
#include "physics/physics_world.h"
#include "physics/physics_debug.h"
#include "physics/collider_sync.h"
#include "physics/static_collider_bodies.h"
#include "physics/terrain_height_field.h"
#include "testing/demo_flythrough.h"
#include "testing/stills_file.h"
#include "testing/visual_test_runner.h"
#include "core/system_registry.h"
#include "core/job_system.h"
#include "ui/caption_map.h"
#include "ui/game_screen.h"
#include "ui/menu_gamepad.h"
#include "ui/subtitle.h"

#include <array>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Vestige
{

// Forward declarations for domain system-owned types (accessed via cached pointers)
class EnvironmentForces;
class ParticleRenderer;
class WaterRenderer;
class WaterFbo;
class FoliageManager;
class FoliageRenderer;
class TreeRenderer;
class Terrain;
class TerrainRenderer;
class SceneEnvironmentReset;
class PhysicsCharacterController;
class UISystem;
class AudioMusicPlayer;
namespace Update { class UpdateCleanup; }

/// @brief Configuration for the engine.
struct EngineConfig
{
    WindowConfig window;
    std::string assetPath = "assets";
    bool visualTestMode = false;  ///< Run automated visual test and exit
    bool demoFlythroughMode = false;  ///< Fly a built-in camera path, then exit
    std::string demoCaptureDir;       ///< --demo-capture: write each fly-through frame here
    std::vector<StillSpot> stills;    ///< --stills: one picture per spot (sets visualTestMode)

    /// @brief Diagnostic feature isolation (CLI: --isolate-feature=NAME).
    /// Disables one feature so visual-test runs can mechanically bisect
    /// regressions. The parser accepts only ISOLATE_FEATURE_NAMES; each
    /// one is handled in Engine::initialize(). Empty string = no override.
    std::string isolateFeature;

    /// @brief Every name --isolate-feature accepts. The --help text and the
    /// parser read this list; add a name here and handle it in
    /// Engine::initialize().
    static constexpr std::array<const char*, 12> ISOLATE_FEATURE_NAMES = {
        "motion-overlay", "bloom", "ssao", "ibl", "ibl-diffuse",
        "ibl-specular", "sh-grid", "grass-shadow", "tree-shadow",
        "foliage-shadow", "terrain-shadow", "scatter",
    };

    /// @brief Optional .scene file to load at startup (CLI: --scene PATH).
    /// When set, replaces the built-in demo scene. Resolved against CWD
    /// then `assetPath` + "scenes/". Empty string = use built-in demo.
    std::string startupScene;

    /// @brief Test-only: initialize() throws once the window is open, so a
    /// process test can prove a fatal error reaches the log file
    /// (CLI: --test-fail-after-window, left out of --help).
    bool testFailAfterWindow = false;

    /// @brief If true, start directly in first-person PLAY mode with the
    /// editor UI hidden (CLI: --play). Default is EDIT mode with the
    /// editor visible.
    bool startInPlayMode = false;

    /// @brief AX3 B5 — if true, after `initialize()` bake the loaded scene's
    /// acoustics (offline IR pre-bake) and exit without entering the main loop
    /// (CLI: --bake-acoustics PATH, which also sets `startupScene` to PATH).
    /// For asset pipelines / a maintainer re-bake; needs a display (or xvfb)
    /// like --visual-test, since the engine brings up a GL context on init.
    bool bakeAcousticsAndExit = false;

    /// @brief True for a run nobody is watching (--visual-test, --stills,
    ///        --demo-flythrough, --bake-acoustics): it must never wait on a
    ///        dialog, such as the asset folder picker (C-196).
    bool isUnattended() const
    {
        return visualTestMode || demoFlythroughMode || bakeAcousticsAndExit || !stills.empty();
    }

    /// @brief Phase 10 slice 12.2 — enables the GameScreen state machine.
    ///
    /// When true, Engine opens `GameScreen::MainMenu` at cold-start (for
    /// headless game builds) and routes ESC through `UISystem::applyIntent`
    /// so buttons, pause, and settings operate on the pure state machine.
    /// Defaults to false so the editor / `--play` flow is unchanged; game
    /// projects opt in explicitly. With the editor present (CLI `--player`)
    /// the root screen starts at `Playing`, so ESC opens the pause menu.
    bool enableGameScreens = false;

    /// @brief Opt-in to the Tabernacle built-in demo (CLI: --biblical-demo).
    ///
    /// Default `false` — a fresh public clone opens `setupDemoScene()`
    /// which uses only the CC0 textures shipped in the public repo.
    /// Setting this to `true` calls `setupTabernacleScene()` instead,
    /// which references assets under `assets/textures/tabernacle/`. Those
    /// textures live in a separate private repo (commercial Steam release)
    /// and are not present in public clones — the flag exists for the
    /// maintainer's local development environment. Public users who enable
    /// it will see the tabernacle scene render with missing-texture
    /// fallbacks.
    bool biblicalDemo = false;

    /// @brief Opt into the legacy material-test-cube demo (CLI: --material-demo).
    ///
    /// Default `false` — a fresh clone opens `setupDemoScene()` (the natural
    /// meadow benchmark scene, ROADMAP 3D_E-0027). Setting this to `true` calls
    /// `setupMaterialDemoScene()` instead, which builds the older row of numbered
    /// PBR test cubes (materials / glass / emissive / skeletal-animation bench).
    /// Kept so the material test bench is not lost when the default became the
    /// meadow. `--biblical-demo` takes precedence over this flag.
    bool materialDemo = false;

    /// @brief The people in the market street demo, 0 to MAX_STREET_PEOPLE (CLI:
    ///        --street-demo[=COUNT]). Unset: another scene. --biblical-demo and
    ///        --material-demo go before it.
    std::optional<int> streetDemoPeople;

    static constexpr int DEFAULT_STREET_PEOPLE = 20;
    static constexpr int MAX_STREET_PEOPLE = 200;

    /// @brief Optional profiler CSV log path (CLI: --profile-log[=PATH]).
    ///
    /// Empty = no logging (default). When non-empty, `initialize()` enables the
    /// profiler and opens a `ProfileLog` that appends ~1 Hz interval-averaged
    /// per-pass CPU/GPU timings to this path, for off-panel bottleneck analysis
    /// (see docs/phases/phase_10_meadow_benchmark_scene_design.md §8.1). The
    /// sentinel used by the bare `--profile-log` form resolves to a
    /// `vestige_profile_<unix_ts>.csv` default at open time.
    std::string profileLogPath;

    /// @brief Optional per-frame run file path (CLI: --frame-log=PATH), in
    ///        frameledger's format. Empty = off (3D_E-0786).
    std::string frameLogPath;

    /// @brief Sentinel value of `profileLogPath` for the bare `--profile-log`
    ///        form (no `=PATH`). `Engine::initialize()` resolves it to a
    ///        timestamped `vestige_profile_<unix_ts>.csv` path at open time.
    ///        Shared with the CLI parser so there is a single source of truth.
    static constexpr const char* PROFILE_LOG_DEFAULT_SENTINEL = "\x01" "default";
};

/// @brief The central engine — owns all subsystems and runs the main loop.
class Engine
{
public:
    Engine();
    ~Engine();

    // Non-copyable, non-movable
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    /// @brief Initializes all subsystems.
    /// @param config Engine configuration.
    /// @return True if initialization succeeded.
    bool initialize(const EngineConfig& config);

    /// @brief Runs the main engine loop until the window is closed.
    /// @return False when a --visual-test, --stills or --demo-capture run could
    ///         not save all its pictures.
    bool run();

    /// @brief AX3 B5 — bakes the active scene's acoustics (offline image-source
    ///        IR pre-bake) via `ReverbSystem`, then returns without entering the
    ///        main loop. Drives the `--bake-acoustics PATH` CLI path: call after
    ///        `initialize()` (which has loaded the scene; the bake creates its
    ///        RigidBody bodies). Returns true when the sidecar was written or
    ///        already matched the scene.
    bool bakeActiveSceneAcoustics();

    /// @brief True while the editor is open in edit mode — not in play mode
    ///        and not in a game without the editor.
    bool isEditorEditing() const;

    /// @brief Whether the physics walker (developer key P) moves the camera.
    ///        Not in Edit mode, where the editor's camera does.
    bool isPhysicsWalkerDriving() const;

    /// @brief Stands the physics walker where the camera is.
    void movePhysicsWalkerToCamera();

    /// @brief Registers every action the engine binds by default (movement,
    ///        interaction, hotkeys). GLFW must be initialised (keys are
    ///        scancodes).
    static void addDefaultInputActions(InputActionMap& map);

    /// @brief Lays the active scene's fixed colliders and the ground plane
    ///        under it. initialize() calls it; does nothing before the physics
    ///        world and a scene are there.
    void createPhysicsStaticBodies();

    /// @brief Shuts down all subsystems and releases resources.
    void shutdown();

    /// @brief Opens the --frame-log run file, once settings are applied.
    void openFrameLog();

    /// @brief Puts this frame's drawn and window size in the run file, and warns
    ///        once when --window-size was not honoured.
    void checkFrameSize();

    /// @brief True while a new window may still be getting its size. A window
    ///        manager answers some frames after it is asked, and the editor lays
    ///        its panels out in its first frames, so a slow first frame alone
    ///        must not end this.
    /// @param seconds Since the first frame started.
    /// @param frames  Frames finished before this one.
    static constexpr bool isWindowOpening(double seconds, int frames)
    {
        constexpr double OPENING_SECONDS = 1.0;
        constexpr int OPENING_FRAMES = 10;
        return seconds < OPENING_SECONDS || frames < OPENING_FRAMES;
    }

private:
    /// Runs the button handling below with a stand-in gamepad and no window
    /// loop (tests/test_engine_gamepad.cpp).
    friend class EngineGamepadTest;

    /// @brief True while a game menu takes the keyboard and mouse: the root
    ///        screen is a menu (MainMenu / Paused / Settings) or a modal is open.
    bool isMenuScreenActive() const;

    /// @brief Runs one of the rebindable engine hotkey actions by id
    ///        (ToggleWireframe, CycleTonemap, Screenshot,
    ///        TogglePerformancePanel, SwitchAudioDevice). Unknown ids do
    ///        nothing.
    void runEngineHotkey(const std::string& actionId);

    /// @brief Runs the engine hotkeys whose mouse or gamepad button was pressed
    ///        this frame. Those bound to a key come through key events.
    void runHotkeysFromButtons();

    /// @brief Works the open menu with the gamepad's D-pad, A and B, and opens
    ///        and closes the pause menu with Start.
    void runMenuGamepad(float deltaTime);

    /// @brief What Escape does on the game screen shown now.
    void runEscapeOnGameScreen();

    /// @brief Applies what Escape, B or Start asks for, unless one of them
    ///        changed the screen less than SAME_MENU_PRESS_SECONDS ago: a
    ///        controller program may send Escape for the same press of Start.
    void applyMenuPress(GameScreenIntent intent);

    /// @brief True for a gamepad button that a menu, or opening one, takes now.
    bool isTakenByMenu(int gamepadButton) const;

    /// @brief Saves the screenshot asked for by hotkey or menu, if one was.
    ///        Call once the frame is drawn and not yet shown.
    void saveAskedScreenshot();

    /// @brief 3D_E-0746 — under game screens, shows the cursor and stops the
    ///        movement controller while a menu screen is up, and captures the
    ///        cursor again on Playing. Leaves the cursor alone at `None`,
    ///        where the editor owns it.
    void syncCursorToGameScreen();

    /// @brief Acts on the game screen once per frame: ends the main loop when
    ///        the screen is `Exiting` (3D_E-1046) and sends the follow-up
    ///        intent a screen asks for, so `Loading` reaches `Playing`
    ///        (3D_E-1047). Does nothing without game screens.
    void tickGameScreens();

    void setupDemoScene();          ///< Default: natural meadow benchmark scene (3D_E-0027).
    /// @brief Reshapes the terrain into rolling meadow hills + carves the pond.
    ///        Split out of setupDemoScene() because the terrain heightmap is only
    ///        allocated + filled by TerrainSystem in initializeAll(), long after
    ///        scene setup runs — so this is called from the post-init block once
    ///        m_terrain->isInitialized() is true. Grass/props hook in here too.
    void finalizeMeadowTerrain();

    /// @brief Rebuilds the meadow's ground, pond and props after a later
    ///        `setupDemoScene` emptied them (3D_E-1067).
    void rebuildMeadowAfterReplacement();
    void setupMaterialDemoScene();  ///< Legacy PBR material-test cubes (CLI: --material-demo).
    void setupStreetDemoScene(int peopleCount);  ///< Market street (CLI: --street-demo).
    void setupTabernacleScene();

    /// @brief Bakes the SH probe grid and radiosity bounces for @p scene
    /// (editor Tools menu; 3D_E-1062).
    void bakeGlobalIllumination(Scene& scene);
    void setupVisualTestViewpoints();
    /// @brief Registers the --stills spots in place of the built-in viewpoints.
    /// @param groundHeight Terrain height at (x, z), for spots written "~h".
    void addStillsViewpoints(const std::function<float(float, float)>& groundHeight);
    void drawLightGizmos(Scene& scene, const Selection& selection,
                         bool showAll = false);

    /// @brief Switches the editor between Edit and Play (Escape), with the
    ///        cursor and camera controller to match.
    void toggleEditorMode();

    /// @brief Asks the File menu to quit, returning to Edit first: the
    ///        unsaved-changes dialog is drawn only in Edit, and it must save
    ///        the scene as built, not as played. Cancelling it leaves the
    ///        editor in Edit.
    void requestEditorQuit();
    /// @brief The scene's blocking-prop boxes plus the tree trunks: what both
    ///        walkers collide with.
    void gatherStaticColliders(const Scene& scene, std::vector<AABB>& colliders,
                               std::vector<BodyTag>& tags) const;
    /// @brief Gives Jolt a height-field collider matching the terrain, so the
    ///        physics walker (P key) stands on the ground (3D_E-0757). Called
    ///        from the post-init block, after the meadow reshapes the heightmap.
    void createTerrainCollider();
    /// @brief The terrain on show, which the editor's tools place things on;
    ///        nullptr in a scene without one.
    Terrain* shownTerrain() const;
    /// @brief Hands the renderer the terrain on show as a sun shadow caster.
    void syncTerrainShadowCaster();

    EventBus m_eventBus;

    /// MT2 CPU job system. Declared early so it is constructed before the
    /// systems that cache a pointer to it and destroyed AFTER them (its dtor
    /// WaitforAllAndShutdown drains outstanding work). Captures this (main)
    /// thread as its reference thread. See docs/phases/phase_10_6_design.md.
    JobSystem m_jobSystem;
    std::unique_ptr<Window> m_window;
    std::unique_ptr<Timer> m_timer;
    std::unique_ptr<InputManager> m_inputManager;
    std::unique_ptr<Renderer> m_renderer;
    std::unique_ptr<Camera> m_camera;
    std::unique_ptr<FirstPersonController> m_controller;
    std::unique_ptr<SceneManager> m_sceneManager;
    std::unique_ptr<ResourceManager> m_resourceManager;
    std::unique_ptr<Editor> m_editor;

    /// @brief Asks whether sound should move to another output device
    ///        (3D_E-1465).
    AudioDeviceQuestion m_audioDeviceQuestion;

    /// @brief Streaming-music player (W8 part 2/2). Owned by the engine;
    ///        borrows AudioSystem's AudioEngine. MusicSystem (registry-owned)
    ///        ticks it. Constructed after AudioSystem is registered so the
    ///        borrowed AudioEngine reference is stable.
    std::unique_ptr<AudioMusicPlayer> m_musicPlayer;

    DebugDraw m_debugDraw;
    NavMeshOverlayCache m_navOverlayCache;  ///< Navmesh overlay edges, kept between frames (3D_E-1202)
    FormulaQualityManager m_formulaQuality;
    PerformanceProfiler m_profiler;
    ProfileLog m_profileLog;             ///< Off unless --profile-log opened it.
    FrameLedgerLog m_frameLedgerLog;     ///< Off unless --frame-log opened it.
    std::string m_frameLogPath;          ///< Opened by run(), once settings are applied.
    std::string m_frameLogScene;         ///< The scene name the run file records.
    FrameLedgerRunInfo m_frameLogInfo;   ///< Kept so shutdown can finish the header.
    MachineLoadSampler m_machineLoad;    ///< Idle unless --frame-log is given.
    FrameLedgerSize m_frameSize;         ///< This frame's, set where the render target is sized.
    int m_askedWindowWidth = 0;          ///< --window-size, until it has been checked; or 0.
    int m_askedWindowHeight = 0;
    bool m_isWindowSizeFromCommandLine = false;  ///< --window-size: not kept for the next run.
    bool m_isScreenshotAsked = false;    ///< The Screenshot hotkey ran; saveAskedScreenshot() clears it.
    double m_firstFrameSec = -1.0;       ///< When the first frame started; negative before it.
    int m_openingFrames = 0;             ///< Frames checked while isWindowOpening().
    double m_profileElapsedSec = 0.0;    ///< Cumulative time_s passed to sample().
    PhysicsWorld m_physicsWorld;
    WorldClock m_worldClock;  ///< Stops the world behind a pause menu.
    /// Pauses physics in Edit mode and restores the scene after Play
    /// (3D_E-1367); editor only. Declared after the bus and the world it
    /// uses, so it is destroyed first.
    std::unique_ptr<PlaySession> m_playSession;
    PlayCamera m_playCamera;
    PhysicsDebugDraw m_physicsDebugDraw;
    JPH::BodyID m_terrainBodyId;                 ///< The terrain height-field body, if any.
    ColliderSync m_terrainColliderSync;   ///< When to rebuild it (3D_E-0780).
    TerrainSurfaceTag m_terrainSurfaceTag;  ///< Re-tags it when the paint changes.
    StaticColliderBodies m_staticBodies;         ///< Prop and trunk boxes (3D_E-0796).

    /// Canonicalised asset roots installed into every path sandbox
    /// (ResourceManager, CubeLoader, AudioEngine). Empty means the sandbox
    /// could not be resolved and loads are unrestricted -- initialize() warns.
    std::vector<std::filesystem::path> m_sandboxRoots;
    VisualTestRunner m_visualTestRunner;
    bool m_visualTestMode = false;
    std::vector<StillSpot> m_stills;     ///< --stills spots; empty = built-in viewpoints.
    DemoFlythrough m_demoFlythrough;     ///< Path is built by the scene setup.
    bool m_demoFlythroughMode = false;

    /// @brief Self-update startup step (3D_E-0729): a few seconds after the
    ///        first frame, start cleaning up after an update, then ask the
    ///        one-time question or run the automatic check. Once per launch.
    void tickUpdateStartup(float deltaTime);
    std::unique_ptr<Update::UpdateCleanup> m_updateCleanup;  ///< Set once started.
    float m_updateStartupTimer = 0.0f;
    bool m_updateStartupDone = false;
    static constexpr double DEMO_CAPTURE_FPS = 30.0;  ///< --demo-capture frame rate
    std::string m_demoCaptureDir;        ///< Empty = no frame capture.
    int m_demoCaptureFrame = 0;
    bool m_isMissingDemoFrames = false;  ///< A frame could not be saved.
    std::string m_assetPath;

    /// @brief Persistent user settings loaded from
    ///        `ConfigPath::getConfigFile("settings.json")` during
    ///        `initialize()`. Saved atomically whenever the
    ///        first-run wizard closes with completion flipped
    ///        (slice 14.4) or on explicit user Apply (later slices).
    Settings m_settings;

    /// @brief Orchestrator behind the Settings UI panel (slice
    ///        13.5a). Owned here so its lifetime matches the engine;
    ///        the Editor receives a non-owning pointer for its panel.
    std::unique_ptr<SettingsEditor> m_settingsEditor;
    /// Empties terrain, foliage, trees and grass when the scene is replaced (3D_E-1067).
    std::unique_ptr<SceneEnvironmentReset> m_sceneEnvironmentReset;

    /// @brief Engine-owned stores (slice 13.5e) for subsystems that
    ///        didn't previously have a central source-of-truth for
    ///        Settings-driven values:
    ///
    /// - `m_audioMixer` holds authoritative bus gains; AudioSystem
    ///   and AudioOcclusionSystem read them through getAudioMixer().
    ///
    /// - `m_subtitleQueue` is the central caption queue. run() ticks
    ///   it each frame and UISystem draws it. Settings routes
    ///   `enabled` + `sizePreset` to it.
    ///
    /// - `m_photosensitiveLimits` + `m_photosensitiveEnabled` are the
    ///   central caps store. Bloom (`limitBloomIntensity`) and particle
    ///   strobes (`clampStrobeHz`) apply them. The flash and shake caps
    ///   have helpers (`clampFlashAlpha`, `clampShakeAmplitude`) but no
    ///   effect uses them yet (3D_E-S0651, 3D_E-S0645).
    AudioMixer              m_audioMixer;
    DuckingState            m_duckingState;      ///< Phase 10.9 P3
    DuckingParams           m_duckingParams;     ///< Phase 10.9 P3
    SubtitleQueue           m_subtitleQueue;
    CaptionMap              m_captionMap;
    PhotosensitiveLimits    m_photosensitiveLimits;
    bool                    m_photosensitiveEnabled = false;

    /// @brief Concrete apply-sink instances wrapping live engine
    ///        subsystems (slices 13.5d and 13.5e). Held here so their
    ///        lifetime matches the subsystems they forward to.
    ///        Construction order matters — each must be built after
    ///        its target subsystem is constructed and before the
    ///        SettingsEditor binds to them.
    ///
    /// Full coverage: display (Window), renderer accessibility
    /// (Renderer), UI accessibility (UISystem), audio bus gains
    /// (AudioMixer), subtitles (SubtitleQueue), HRTF (AudioEngine via
    /// AudioSystem), photosensitive caps (engine-owned store).
    std::unique_ptr<WindowDisplaySink>                   m_displaySink;
    std::unique_ptr<RendererAccessibilityApplySinkImpl>  m_rendererAccessSink;
    std::unique_ptr<RendererQualityApplySinkImpl>        m_rendererQualitySink;
    std::unique_ptr<UISystemAccessibilityApplySink>      m_uiAccessSink;
    std::unique_ptr<AudioMixerApplySink>                 m_audioSink;
    std::unique_ptr<SubtitleQueueApplySink>              m_subtitleSink;
    std::unique_ptr<AudioEngineHrtfApplySink>            m_hrtfSink;
    std::unique_ptr<AudioEngineOutputApplySink>          m_outputLayoutSink;  // AX8
    std::unique_ptr<AudioEngineAirAbsorptionApplySink>   m_airAbsorptionSink; // AX6
    std::unique_ptr<AudioEngineLodApplySink>             m_lodSink;           // AX5
    std::unique_ptr<AudioEngineDeviceHotSwapApplySink>   m_deviceHotSwapSink; // AX11
    std::unique_ptr<AudioEngineLoudnessApplySink>        m_loudnessSink;      // AX9
    std::unique_ptr<AudioEngineProceduralAudioApplySink> m_proceduralAudioSink; // AX4 S9
    std::unique_ptr<AudioEngineOcclusionApplySink>       m_occlusionSink;       // AX1
    std::unique_ptr<AudioEngineReverbApplySink>          m_reverbSink;          // AX2 R4
    std::unique_ptr<PhotosensitiveStoreApplySink>        m_photosensitiveSink;
    std::unique_ptr<LocalizationServiceApplySink>        m_localizationSink;
    std::unique_ptr<ControllerControlsApplySink>         m_controlsSink;        // 3D_E-0628a

    /// @brief Engine-owned input action map. Game code pushes its
    ///        action definitions here before `initialize()` returns
    ///        so the Settings editor's Controls tab can present the
    ///        three-column rebind UI. Engine pre-registers a small
    ///        demo set of actions (wireframe / tonemap / screenshot
    ///        / fullscreen) that mirror the hardcoded F-key
    ///        shortcuts — useful for exercising the rebind UI
    ///        without a game project.
    InputActionMap m_inputActionMap;
    ButtonPressWatcher m_hotkeyButtons;  ///< Engine hotkeys on a mouse or gamepad button.
    MenuGamepad m_menuGamepad;
    static constexpr float SAME_MENU_PRESS_SECONDS = 0.1f;
    float m_secondsSinceMenuPress = SAME_MENU_PRESS_SECONDS;  ///< Since applyMenuPress() changed the screen.

    // Cached pointers to domain system-owned subsystems (set during registration)
    EnvironmentForces* m_environmentForces = nullptr;
    ParticleRenderer* m_particleRenderer = nullptr;
    WaterRenderer* m_waterRenderer = nullptr;
    WaterFbo* m_waterFbo = nullptr;
    FoliageManager* m_foliageManager = nullptr;
    FoliageRenderer* m_foliageRenderer = nullptr;
    class GrassRenderer* m_grassRenderer = nullptr;
    // Scratch vector for per-frame visible-foliage-chunk list — keeps its
    // capacity across frames so the hot path doesn't heap-alloc. (AUDIT H9.)
    std::vector<const class FoliageChunk*> m_scratchVisibleChunks;
    TreeRenderer* m_treeRenderer = nullptr;
    Terrain* m_terrain = nullptr;
    TerrainRenderer* m_terrainRenderer = nullptr;
    PhysicsCharacterController* m_physicsCharController = nullptr;
    bool m_usePhysicsController = false;  ///< Toggle between AABB and physics controller
    bool m_terrainEnabled = true;         ///< Set false for indoor scenes
    bool m_drawsScatter = true;           ///< False only under --isolate-feature=scatter
    bool m_terrainCastsShadow = true;     ///< False only under --isolate-feature=terrain-shadow
    bool m_meadowSceneActive = false;     ///< Default meadow scene: finalize terrain+pond post-init (3D_E-0027)
    UISystem* m_uiSystem = nullptr;       ///< Cached pointer for render loop
    bool m_enableGameScreens = false;     ///< Slice 12.2 opt-in flag
    class SpriteSystem* m_spriteSystem = nullptr;  ///< Phase 9F 2D sprite pass
    class Physics2DSystem* m_physics2DSystem = nullptr;  ///< Phase 9F 2D physics
    bool m_wasJump2DHeld = false;  ///< Edge detector for the 2D jump key

    SystemRegistry m_systemRegistry;

    bool m_isRunning;
    bool m_stopSignalSeen = false;  ///< The run loop acts on a stop signal once.
    bool m_isCursorCaptured;

    // Reusable per-frame data (avoids heap allocation every frame)
    SceneRenderData m_renderData;
    std::vector<AABB> m_colliders;
    std::vector<BodyTag> m_colliderTags;  ///< Entity + material of each static box.

public:
    /// @brief Access the system registry (for domain system registration/lookup).
    SystemRegistry& getSystemRegistry() { return m_systemRegistry; }
    const SystemRegistry& getSystemRegistry() const { return m_systemRegistry; }

    /// @brief Access the event bus (for cross-system communication).
    EventBus& getEventBus() { return m_eventBus; }

    /// @brief Access shared infrastructure for domain systems.
    const std::string& getAssetPath() const { return m_assetPath; }
    Window& getWindow() { return *m_window; }
    Camera& getCamera() { return *m_camera; }
    ResourceManager& getResourceManager() { return *m_resourceManager; }
    Renderer& getRenderer() { return *m_renderer; }
    SceneManager& getSceneManager() { return *m_sceneManager; }
    PhysicsWorld& getPhysicsWorld() { return m_physicsWorld; }
    /// @brief The physics boxes of the scene's fixed meshes and trees.
    StaticColliderBodies& getStaticColliderBodies() { return m_staticBodies; }
    /// @brief Gives @p scene's new rigid bodies, joints and blocking meshes
    ///        their physics bodies. run() calls it each frame, before the
    ///        physics step.
    void syncPhysicsToScene(Scene& scene);
    PerformanceProfiler& getProfiler() { return m_profiler; }

    /// @brief The MT2 CPU job system (submit / parallelFor / runOnMainThread).
    /// Systems cache this in initialize() like getPhysicsWorld().
    JobSystem& getJobSystem() { return m_jobSystem; }

    /// @brief Access domain system-owned subsystems (via cached pointers).
    EnvironmentForces& getEnvironmentForces() { return *m_environmentForces; }
    /// @brief The forces, or null before initialize() (a bare test engine).
    EnvironmentForces* findEnvironmentForces() { return m_environmentForces; }
    Terrain& getTerrain() { return *m_terrain; }

    /// @brief Engine-owned audio bus-gain table (slice 13.5e).
    ///        Settings writes through `m_audioSink`; downstream audio
    ///        playback will consult this once the OpenAL gain path is
    ///        refitted (Phase 10.7 follow-on).
    AudioMixer&         getAudioMixer()        { return m_audioMixer; }
    const AudioMixer&   getAudioMixer() const  { return m_audioMixer; }

    /// @brief Engine-owned ducking state (Phase 10.9 P3). Authoritative
    ///        source of truth for the ducking slew: `AudioSystem::update`
    ///        calls `updateDucking` on it each frame and publishes the
    ///        resulting `currentGain` to `AudioEngine::setDuckingSnapshot`
    ///        so every live source's `AL_GAIN` composition includes the
    ///        duck.
    DuckingState&        getDuckingState()        { return m_duckingState; }
    const DuckingState&  getDuckingState() const  { return m_duckingState; }
    DuckingParams&       getDuckingParams()       { return m_duckingParams; }
    const DuckingParams& getDuckingParams() const { return m_duckingParams; }

    /// @brief Engine-owned caption queue (slice 13.5e). Game code
    ///        enqueues captions; the not-yet-wired HUD render pass
    ///        will tick + draw. Settings controls `enabled` via the
    ///        subtitle sink and size preset via `setSizePreset`.
    SubtitleQueue&       getSubtitleQueue()       { return m_subtitleQueue; }
    const SubtitleQueue& getSubtitleQueue() const { return m_subtitleQueue; }

    /// @brief Engine-owned caption map (slice B3). Loaded from
    ///        `assets/captions.json` at engine init; missing file
    ///        means the project has no captions (empty map). Game
    ///        code and subsystems call `enqueueFor(clipPath, queue)`
    ///        to auto-fire a caption when a mapped clip plays.
    CaptionMap&       getCaptionMap()       { return m_captionMap; }
    const CaptionMap& getCaptionMap() const { return m_captionMap; }

    /// @brief Engine-owned photosensitive-safety state (slice 13.5e).
    ///        Consumers read via these accessors and pass to the
    ///        `clampFlashAlpha` / `clampShakeAmplitude` /
    ///        `clampStrobeHz` / `limitBloomIntensity` helpers.
    bool photosensitiveEnabled() const { return m_photosensitiveEnabled; }
    const PhotosensitiveLimits& photosensitiveLimits() const
    {
        return m_photosensitiveLimits;
    }
};

} // namespace Vestige
