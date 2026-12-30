// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file engine.cpp
/// @brief Engine implementation — main loop and subsystem orchestration.
#include "core/engine.h"
#include "core/demo_breakables.h"
#include "core/demo_characters.h"
#include "physics/physics_scene_sync.h"
#include "core/system_events.h"
#include "utils/config_path.h"
#include "utils/path_sandbox.h"
#include "utils/asset_path.h"
#include "utils/asset_locator.h"
#include "update/update_cleanup.h"
#include "update/update_installer.h"
#include "update/update_version.h"
#include "core/engine_paths.h"
#include "core/demo_interaction.h"
#include "core/demo_talking_head.h"
#include "core/demo_street.h"
#include "core/demo_walker.h"
#include "core/logger.h"
#include "core/stop_signal.h"
#include "physics/cloth_component.h"
#include "systems/animation_event_system.h"
#include "systems/atmosphere_system.h"
#include "systems/particle_system.h"
#include "systems/water_system.h"
#include "systems/vegetation_system.h"
#include "renderer/grass_renderer.h"
#include "systems/terrain_system.h"
#include "systems/cloth_system.h"
#include "systems/destruction_system.h"
#include "systems/dismemberment_system.h"
#include "systems/crowd_system.h"
#include "systems/mind_system.h"
#include "systems/motion_matching_system.h"
#include "systems/ragdoll_system.h"
#include "systems/character_system.h"
#include "systems/facial_animation_system.h"
#include "systems/footstep_system.h"
#include "systems/impact_audio_system.h"
#include "systems/interaction_system.h"
#include "systems/lighting_system.h"
#include "systems/audio_occlusion_system.h"
#include "systems/reverb_system.h"
#include "systems/ambient_system.h"
#include "audio/ambient_zone_component.h"
#include "audio/acoustic_baker.h"
#include "systems/audio_system.h"
#include "systems/music_system.h"
#include "audio/audio_music_player.h"
#include "systems/ui_system.h"
#include "ui/game_screen.h"
#include "ui/graphics_settings_page.h"
#include "ui/menu_prefabs.h"
#include "systems/navigation_system.h"
#include "systems/scene_2d_runtime.h"
#include "systems/sprite_system.h"
#include "systems/physics2d_system.h"
#include "localization/localization_service.h"
#include "renderer/particle_renderer.h"
#include "renderer/water_renderer.h"
#include "renderer/water_fbo.h"
#include "renderer/foliage_renderer.h"
#include "renderer/tree_renderer.h"
#include "renderer/terrain_renderer.h"
#include "environment/grass_placement.h"
#include "environment/environment_forces.h"
#include "environment/foliage_manager.h"
#include "environment/scene_environment_reset.h"
#include "environment/terrain.h"
#include "environment/meadow_terrain.h"
#include "physics/physics_character_controller.h"
#include "physics/terrain_height_field.h"

#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include "renderer/radiosity_baker.h"
#include "renderer/gi_bake_setup.h"
#include "scene/mesh_renderer.h"
#include "scene/light_component.h"
#include "scene/water_surface.h"
#include "scene/particle_emitter.h"
#include "scene/particle_presets.h"
#include "resource/model.h"
#include "renderer/frame_diagnostics.h"
#include "renderer/debug_draw.h"
#include "renderer/light_utils.h"
#include "utils/frustum.h"
#include "editor/tools/brush_tool.h"
#include "editor/imgui_key_filter.h"
#include "editor/scene_serializer.h"
#include "profiler/build_stamp.h"
#include "profiler/cpu_profiler.h"
#include "utils/cube_loader.h"

#include <imgui.h>
#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <ctime>
#include <random>
#include <cstring>
#include <cstdlib>
#include <cstdio>
#include <filesystem>
#include <stdexcept>

namespace Vestige
{

namespace
{
/// How far along the surface normal SH grid sampling is offset, in metres,
/// so probes behind a wall do not leak light through it.
constexpr float kSHNormalBiasMetres = 0.3f;

/// The key that moves sound to the system's current output outside the editor,
/// asked for by AudioDeviceQuestion or not.
constexpr const char* kSwitchAudioDeviceAction = "SwitchAudioDevice";

/// Shows a toast that a screenshot was written (3D_E-1059). Nothing shows when
/// the capture failed (an empty path).
void notifyScreenshotSaved(UISystem* ui, const std::string& path)
{
    if (ui == nullptr || path.empty())
    {
        return;
    }
    Notification toast;
    toast.title = std::string(tr("ui.notification.screenshot_saved"));
    toast.body = std::filesystem::path(path).filename().string();
    toast.severity = NotificationSeverity::Success;
    ui->getNotifications().push(toast);
}

/// Shows a toast about the sound output: what happened to it, or how a switch
/// went. One that asks something names the key that switches to the current
/// output, and stays longer than most.
void notifyAudioDevice(UISystem* ui, const InputActionMap& bindings, AudioDeviceNotice notice,
                       bool canTryAgain)
{
    const InputAction* action = bindings.findAction(kSwitchAudioDeviceAction);
    if (ui == nullptr || action == nullptr)
    {
        return;
    }
    const std::string key = bindingDisplayLabel(action->primary);
    constexpr float QUESTION_SECONDS = 10.0f;
    Notification toast;
    switch (notice)
    {
        case AudioDeviceNotice::AskNewDefault:
        case AudioDeviceNotice::AskLost:
            toast.title = std::string(tr(notice == AudioDeviceNotice::AskLost
                ? "ui.notification.sound_output_lost" : "ui.notification.sound_output_changed"));
            toast.body = trf("ui.notification.sound_output_switch", {{"key", key}});
            toast.severity = NotificationSeverity::Warning;
            toast.durationSeconds = QUESTION_SECONDS;
            break;
        case AudioDeviceNotice::NoDevice:
            toast.title = std::string(tr("ui.notification.sound_output_none"));
            toast.body = canTryAgain
                ? trf("ui.notification.sound_output_none_retry", {{"key", key}})
                : std::string(tr("ui.notification.sound_output_none_restart"));
            toast.severity = NotificationSeverity::Warning;
            toast.durationSeconds = QUESTION_SECONDS;
            break;
        case AudioDeviceNotice::Switching:
            toast.title = std::string(tr("ui.notification.sound_output_switching"));
            toast.body = std::string(tr("ui.notification.please_wait"));
            break;
        case AudioDeviceNotice::Switched:
            toast.title = std::string(tr("ui.notification.sound_output_switched"));
            toast.severity = NotificationSeverity::Success;
            break;
        case AudioDeviceNotice::AlreadyCurrent:
            toast.title = std::string(tr("ui.notification.sound_output_current"));
            toast.body = std::string(tr("ui.notification.sound_output_current_body"));
            break;
    }
    ui->getNotifications().push(toast);
}

/// The rebindable engine hotkeys: one row each, read by the action-map
/// registration and the key filter. Engine::runEngineHotkey holds the
/// handlers and logs an id it does not handle.
struct EngineHotkey
{
    const char* id;
    const char* label;
    int defaultKey;
};
constexpr std::array<EngineHotkey, 5> kEngineHotkeys = {{
    {"ToggleWireframe",        "Toggle wireframe",         GLFW_KEY_F1},
    {"CycleTonemap",           "Cycle tonemapper",         GLFW_KEY_F2},
    {"Screenshot",             "Screenshot + diagnostics", GLFW_KEY_F11},
    {"TogglePerformancePanel", "Toggle performance panel", GLFW_KEY_F12},
    {kSwitchAudioDeviceAction, "Switch sound output",      GLFW_KEY_O},
}};

const std::vector<std::string>& engineHotkeyIds()
{
    static const std::vector<std::string> kIds = []
    {
        std::vector<std::string> ids;
        for (const EngineHotkey& hotkey : kEngineHotkeys)
        {
            ids.emplace_back(hotkey.id);
        }
        return ids;
    }();
    return kIds;
}

/// Tree trunk collider at unit scale: trees are foliage, not scene entities,
/// so both walkers get these boxes from FoliageManager::appendTreeTrunkColliders.
/// TODO: revisit via Formula Workbench — art-directed trunk size.
constexpr float kTreeTrunkRadius = 0.3f;
constexpr float kTreeTrunkHeight = 6.0f;

/// Sets what every mesh in an instantiated model (a hierarchy) is made of.
void setSurfaceMaterialRecursive(Entity& entity, SurfaceMaterial material)
{
    if (auto* mr = entity.getComponent<MeshRenderer>())
    {
        mr->setSurfaceMaterial(material);
    }
    for (const auto& child : entity.getChildren())
    {
        setSurfaceMaterialRecursive(*child, material);
    }
}

/// Marks every mesh in an instantiated model (a hierarchy) as blocking or not.
void setBlocksMovementRecursive(Entity& entity, bool blocks)
{
    if (auto* mr = entity.getComponent<MeshRenderer>())
    {
        mr->setBlocksMovement(blocks);
    }
    for (const auto& child : entity.getChildren())
    {
        setBlocksMovementRecursive(*child, blocks);
    }
}

/// The asset at `<folder>_local/<file>` when that git-ignored drop-in exists,
/// else `<folder>/<file>`; both under @a assetRoot. An unreadable drop-in
/// folder falls back rather than throwing out of scene setup.
std::string localOverridePath(const std::string& assetRoot,
                              const std::string& folder, const std::string& file)
{
    std::error_code unreadable;
    const std::filesystem::path local =
        AssetPath::resolve(assetRoot, folder + "_local/" + file);
    if (std::filesystem::exists(local, unreadable))
    {
        return local.string();
    }
    return AssetPath::resolve(assetRoot, folder + "/" + file).string();
}
} // namespace

// The scene manager and camera need no window or GL context, so they exist
// from construction: a test can hand a bare Engine to a system (3D_E-0874).
Engine::Engine()
    : m_camera(std::make_unique<Camera>(glm::vec3(0.0f, 1.7f, 5.0f)))  // slightly above the ground
    , m_sceneManager(std::make_unique<SceneManager>())
    , m_isRunning(false)
    , m_isCursorCaptured(true)
{
}

Engine::~Engine()
{
    shutdown();
}

bool Engine::initialize(const EngineConfig& config)
{
    Logger::openLogFile(ConfigPath::getLogDir(ConfigPath::getRunFilesDir(VESTIGE_PACKAGE)));
    Logger::info(std::string("=== Vestige Engine v") + VESTIGE_ENGINE_VERSION + " ===");
    Logger::info("Initializing engine...");

    m_assetPath = config.assetPath;
    // A cloth given the GPU solver, with no shader path of its own, loads
    // the solver's shaders from here; without it large cloths never reach
    // the GPU.
    ClothComponent::setDefaultShaderPath(config.assetPath + "/shaders");

    // Ctrl-C, SIGTERM and Ctrl-Break stop the main loop, so shutdown() runs
    // and a frame log gets its close line (3D_E-0969).
    installStopSignalHandlers();

    // The frame log's header records how busy the machine was before the
    // engine loaded anything, so this comes ahead of the window (3D_E-0968).
    if (!config.frameLogPath.empty())
    {
        m_machineLoad.start();
    }

    // Create window (also initializes GLFW and OpenGL context)
    m_window = std::make_unique<Window>(config.window, m_eventBus);

    // Create timer
    m_timer = std::make_unique<Timer>();

    // Create input manager
    m_inputManager = std::make_unique<InputManager>(m_window->getHandle(), m_eventBus);

    // Create renderer
    m_renderer = std::make_unique<Renderer>(m_eventBus);

    // 3D_E-0044: renderScene emits its own "Shadow" / "Scene" GPU-timer scopes.
    // Lifetime: m_profiler is a direct member declared AFTER m_renderer in
    // engine.h, so it is destroyed FIRST and this pointer dangles during
    // ~Renderer. That is safe only because Renderer dereferences it nowhere but
    // renderScene, which cannot run during teardown. Do not add a m_gpuTimer use
    // to ~Renderer or to anything it calls.
    m_renderer->setGpuTimer(&m_profiler.getGpuTimer());

    // Load shaders
    if (!m_renderer->loadShaders(config.assetPath))
    {
        Logger::fatal("Failed to load shaders — cannot continue");
        return false;
    }

    // Initialize framebuffer pipeline (4x MSAA)
    m_renderer->initFramebuffers(m_window->getWidth(), m_window->getHeight(), 4);

    // Initialize text rendering (optional — continues without it)
    if (!m_renderer->initTextRenderer(config.assetPath + "/fonts/inter_tight.ttf", config.assetPath))
    {
        Logger::warning("Text rendering unavailable (font not found)");
    }

    // Create resource manager
    m_resourceManager = std::make_unique<ResourceManager>();

    // Install the path sandbox. Every validatePath() early-returns the raw path
    // when the roots list is empty, so until this call the sandbox that
    // docs/engine/resource/spec.md calls "the choke-point every public load runs
    // through" was inert in production -- it had no caller outside the tests.
    // A scene or model file is attacker-controllable in the threat model that
    // matters for a downloadable engine, so this is what stops an asset
    // reference escaping the asset root.
    {
        // A folder linked into the asset tree (assets/models/nature_local/*)
        // is part of it; without its target every linked tree and prop is refused.
        const std::vector<std::filesystem::path> assetRoots =
            PathSandbox::assetSandboxRoots(config.assetPath);

        if (assetRoots.empty())
        {
            Logger::warning("Path sandbox NOT installed — no resolvable asset root; "
                            "asset loads will be unrestricted");
        }
        else
        {
            m_resourceManager->setSandboxRoots(assetRoots);
            CubeLoader::setSandboxRoots(assetRoots);
            LipSyncPlayer::setSandboxRoots(assetRoots);
            m_sandboxRoots = assetRoots;  // AudioEngine is wired once AudioSystem exists
        }
    }

    // A relative asset path names a file under the asset root, sandbox or not
    // (docs/specs/3D_E-0874-asset-relative-paths.md).
    m_resourceManager->setAssetRoot(config.assetPath);

    // Create first-person controller
    ControllerConfig ctrlConfig;
    ctrlConfig.playerHeight = 1.7f;
    ctrlConfig.moveSpeed = 3.0f;
    m_controller = std::make_unique<FirstPersonController>(*m_camera, *m_inputManager, ctrlConfig);

    // Initialize editor (ImGui + docking) — must come after InputManager for callback chaining
    m_editor = std::make_unique<Editor>();
    if (!m_editor->initialize(m_window->getHandle(), config.assetPath))
    {
        Logger::warning("Editor initialization failed — continuing without editor");
        m_editor.reset();
    }

    // Sync editor camera with the scene's initial camera position
    if (m_editor && m_editor->getEditorCamera())
    {
        m_editor->getEditorCamera()->syncFromCamera(*m_camera);
    }

    // Initialize debug draw system for editor overlays (light gizmos, etc.)
    if (!m_debugDraw.initialize(config.assetPath))
    {
        Logger::warning("DebugDraw initialization failed — gizmos will be unavailable");
    }

    // Initialize physics world (shared infrastructure — used by multiple domain systems)
    if (!m_physicsWorld.initialize())
    {
        Logger::warning("PhysicsWorld initialization failed — physics will be unavailable");
    }
    // Route collision events (AX4 S3) onto the engine event bus so the
    // procedural-audio impact path (S7) and scripting collision nodes (S8)
    // receive them.
    m_physicsWorld.setEventBus(m_eventBus);

    // Initialize performance profiler
    m_profiler.init();

    // Profiler CSV logging (--profile-log[=PATH]). Enabling the profiler turns on
    // GPU timestamp queries, hence gated behind the flag — zero cost otherwise.
    if (!config.profileLogPath.empty())
    {
        std::string logPath = config.profileLogPath;
        if (logPath == EngineConfig::PROFILE_LOG_DEFAULT_SENTINEL)
        {
            logPath = "vestige_profile_" +
                      std::to_string(static_cast<long long>(std::time(nullptr))) +
                      ".csv";
        }
        m_profiler.setKeptOn(true);  // the panel must not switch it off
        if (m_profileLog.open(logPath))
        {
            Logger::info("Profiler CSV log opened: " + logPath);
        }
        else
        {
            Logger::warning("Failed to open profiler CSV log: " + logPath);
        }
    }

    // Per-frame run file (--frame-log=PATH). run() opens it, because the header
    // records the resolution and vsync that settings may still change.
    if (!config.frameLogPath.empty())
    {
        m_profiler.setKeptOn(true);  // the panel must not switch it off
        m_frameLogPath = config.frameLogPath;
        m_frameLogScene = !config.startupScene.empty()
                              ? std::filesystem::path(config.startupScene).stem().string()
                          : config.biblicalDemo ? "tabernacle"
                          : config.materialDemo ? "material-demo"
                          : config.streetDemoPeople
                              ? "street-" + std::to_string(*config.streetDemoPeople)
                                                : "meadow";
        if (config.demoFlythroughMode)
        {
            m_frameLogScene += "-flythrough";
        }
    }

    // Register domain systems (order = update order)
    // Localization first — a foundational, no-per-frame-work service that UI /
    // menu / plaque systems resolve strings through via the free tr() (Phase 10
    // Localization L4). Its initialize() captures the engine pointer tr() uses.
    // Translations live under the asset root, not the working directory
    // (3D_E-0874). Set before settings are live-applied, which loads a table.
    m_systemRegistry.registerSystem<LocalizationService>()->setLocalizationDir(
        config.assetPath + "/localization");
    auto* atmoSys    = m_systemRegistry.registerSystem<AtmosphereSystem>();
    auto* particleSys = m_systemRegistry.registerSystem<ParticleVfxSystem>();
    auto* waterSys   = m_systemRegistry.registerSystem<WaterSystem>();
    auto* vegSys     = m_systemRegistry.registerSystem<VegetationSystem>();
    auto* terrainSys = m_systemRegistry.registerSystem<TerrainSystem>();
    m_systemRegistry.registerSystem<ClothSystem>();
    m_systemRegistry.registerSystem<DestructionSystem>();
    // Before the crowd: who decides to walk sets out in the same frame.
    m_systemRegistry.registerSystem<MindSystem>();
    // Before motion matching, which takes the steps it works out.
    m_systemRegistry.registerSystem<CrowdSystem>();
    // Motion matching first: a ragdoll's limbs follow the pose it corrects.
    m_systemRegistry.registerSystem<MotionMatchingSystem>();
    // Ragdolls before limbs: a hit that knocks a character over and takes a limb off
    // gives the limb the speed of the fall.
    m_systemRegistry.registerSystem<RagdollSystem>();
    m_systemRegistry.registerSystem<DismembermentSystem>();
    // After what decides whether, and mirrored or not, an animation is shown.
    m_systemRegistry.registerSystem<AnimationEventSystem>();
    auto* charSys    = m_systemRegistry.registerSystem<CharacterSystem>();
    m_systemRegistry.registerSystem<LightingSystem>();

    // Phase 9C: new domain systems
    // AX1: geometric audio occlusion. Registered BEFORE AudioSystem so the
    // PostCamera stable-sort runs it first — it writes each source's
    // occlusionFraction/occlusionMaterial from scene geometry, which
    // AudioSystem's compose loop then reads the same frame.
    m_systemRegistry.registerSystem<AudioOcclusionSystem>();

    // AX2 R3: reverb zone selection. Same PostCamera phase as AudioSystem and
    // registered BEFORE it, so the stable-sort runs it first — it picks the
    // winning ReverbZoneComponent from the listener position, drives the aux
    // slot (parametric params or convolution IR swap), and writes each source's
    // reverbSend, which AudioSystem's compose loop reads the same frame.
    m_systemRegistry.registerSystem<ReverbSystem>();

    // 3D_E-S0016: ambient zone beds + one-shots. Same PostCamera phase,
    // registered BEFORE AudioSystem so the volumes it sets are uploaded by
    // AudioSystem's updateGains in the same frame.
    m_systemRegistry.registerSystem<AmbientSystem>();
    auto* audioSys = m_systemRegistry.registerSystem<AudioSystem>();

    // W8 part 2/2: streaming-music player + its ISystem wrapper. The player
    // borrows AudioSystem's AudioEngine (a stable member reference — the
    // device itself comes up later in AudioSystem::initialize; the player
    // checks isAvailable() lazily). MusicSystem is registered here, before
    // initializeAll() runs the phase sort, so it ticks each frame.
    // Second half of the path-sandbox install: AudioEngine is owned by
    // AudioSystem, so it can only be wired once that system exists.
    if (!m_sandboxRoots.empty())
    {
        audioSys->getAudioEngine().setSandboxRoots(m_sandboxRoots);
    }
    audioSys->getAudioEngine().setAssetRoot(config.assetPath);

    // 3D_E-1249, 3D_E-1250: faces. Same PostCamera phase, registered AFTER
    // AudioSystem so lip sync reads where each sound is in this frame.
    m_systemRegistry.registerSystem<FacialAnimationSystem>();

    m_musicPlayer = std::make_unique<AudioMusicPlayer>(audioSys->getAudioEngine());
    m_systemRegistry.registerSystem<MusicSystem>(*m_musicPlayer);

    // AX4 S6: procedural footsteps. Reads CharacterSystem's controller + the
    // physics world for the surface under the foot, plays via AudioSystem's
    // engine. Resolves those at initialize() time, so registration order here
    // is irrelevant (all systems are registered before initializeAll()).
    m_systemRegistry.registerSystem<FootstepSystem>();

    // AX4 S7: procedural collision impacts. Subscribes to the S3 CollisionEvent
    // bus at initialize() time and synthesises material-aware strikes via
    // AudioSystem's engine in its update, which runs after the physics step;
    // registration order is irrelevant here.
    m_systemRegistry.registerSystem<ImpactAudioSystem>();

    // 3D_E-1252, 3D_E-1253: grab, throw and freeze, from the player's input.
    m_systemRegistry.registerSystem<InteractionSystem>();

    auto* uiSys = m_systemRegistry.registerSystem<UISystem>();
    m_systemRegistry.registerSystem<NavigationSystem>();
    auto* spriteSys = m_systemRegistry.registerSystem<SpriteSystem>();
    auto* physics2DSys = m_systemRegistry.registerSystem<Physics2DSystem>();
    m_uiSystem = uiSys;
    m_spriteSystem = spriteSys;
    m_physics2DSystem = physics2DSys;

    // Slice 12.2 — surface the GameScreen state machine via UISystem.
    // Inject the text renderer here so screen-builder prefabs (main menu,
    // pause, settings) can rasterize labels. Opt-in via config flag.
    m_enableGameScreens = config.enableGameScreens;
    if (m_uiSystem && m_renderer)
    {
        m_uiSystem->setTextRenderer(m_renderer->getTextRenderer());
    }

    // Cache raw pointers for hot-path render loop access
    m_environmentForces    = &atmoSys->getEnvironmentForces();
    m_particleRenderer     = &particleSys->getParticleRenderer();
    m_waterRenderer        = &waterSys->getWaterRenderer();
    m_waterFbo             = &waterSys->getWaterFbo();
    m_foliageManager       = &vegSys->getFoliageManager();
    m_foliageRenderer      = &vegSys->getFoliageRenderer();
    m_grassRenderer        = &vegSys->getGrassRenderer();
    m_treeRenderer         = &vegSys->getTreeRenderer();
    m_terrain              = &terrainSys->getTerrain();
    m_terrainRenderer      = &terrainSys->getTerrainRenderer();
    m_physicsCharController = &charSys->getPhysicsCharController();

    // Set up the scene (after cached pointers are set — scene setup uses
    // m_environmentForces etc.). Default is the neutral CC0 demo scene
    // that ships in the public repo; maintainers opt into the Tabernacle
    // scene with --biblical-demo, which references assets that live in a
    // separate private repo (see EngineConfig::biblicalDemo doxygen).
    if (config.biblicalDemo)
    {
        setupTabernacleScene();
    }
    else if (config.materialDemo)
    {
        setupMaterialDemoScene();
    }
    else if (config.streetDemoPeople)
    {
        setupStreetDemoScene(*config.streetDemoPeople);
    }
    else
    {
        setupDemoScene();
    }

    if (config.testFailAfterWindow)
    {
        throw std::runtime_error("--test-fail-after-window: failing on purpose, for a test");
    }

    // Optional CLI-driven scene replacement (`--scene PATH`). Resolves the
    // path against the CWD first, then `<assetPath>/scenes/`. Loading
    // replaces the built-in demo entities; terrain and foliage managers
    // are fed into the load so a scene with environment data round-trips.
    if (!config.startupScene.empty())
    {
        namespace fs = std::filesystem;
        // The error_code overload: a path in a folder we may not read must
        // keep the demo scene, not throw out of initialize() (3D_E-1002).
        std::error_code unreadable;
        fs::path resolved = config.startupScene;
        bool found = fs::exists(resolved, unreadable);
        if (!found && !unreadable)
        {
            const fs::path alt = fs::path(config.assetPath) / "scenes" / config.startupScene;
            found = fs::exists(alt, unreadable);
            if (found || unreadable)
            {
                resolved = alt;
            }
        }

        Scene* activeScene = m_sceneManager->getActiveScene();
        bool isLoaded = false;
        if (unreadable)
        {
            Logger::error("--scene path cannot be read: " + resolved.string()
                + " (" + unreadable.message() + ") — keeping built-in demo");
        }
        else if (activeScene && found)
        {
            MusicSceneSettings music;
            FogSceneSettings fog;
            auto result = SceneSerializer::loadScene(
                *activeScene, resolved, *m_resourceManager,
                m_foliageManager, m_terrain, &music, &fog);
            if (m_editor)
            {
                m_editor->getFileMenu().reportLoad(resolved, result);
            }
            isLoaded = result.success;
            if (result.success)
            {
                applyFogSettings(fog, *m_renderer);  // the scene's own fog (3D_E-1063)
                if (m_musicPlayer)
                {
                    applyMusicSceneSettings(*m_musicPlayer, music);
                }
                if (m_editor)
                {
                    m_editor->getFileMenu().sceneOpened(*activeScene, resolved, music);
                }
                // The terrain system starts later and would refill the terrain
                // the file supplied, or left out (3D_E-1475).
                if (auto* terrainSystem = m_systemRegistry.getSystem<TerrainSystem>())
                {
                    terrainSystem->keepLoadedField();
                }
                // The loaded scene is not the meadow: no pond, props or meadow
                // terrain shape after init (3D_E-1067, C-019).
                m_meadowSceneActive = false;
                Logger::info("Loaded startup scene: " + resolved.string()
                    + " (" + std::to_string(result.entityCount) + " entities)");
            }
            else
            {
                Logger::error("Failed to load --scene " + resolved.string()
                    + ": " + result.errorMessage + " — keeping built-in demo");
            }
        }
        else
        {
            Logger::error("--scene path not found: " + config.startupScene);
        }
        // Nobody is watching to see that the demo is on screen instead.
        if (!isLoaded && config.isUnattended())
        {
            Logger::error("This unattended run needs its --scene, so it stops here");
            return false;
        }
    }

    // Wire up foliage shadow casting into the renderer's shadow pass
    m_renderer->setFoliageShadowCaster(m_foliageRenderer, m_foliageManager);
    // Trees cast too (T4, 3D_E-0033) — reuses the foliage manager's chunk store.
    m_renderer->setTreeShadowCaster(m_treeRenderer);
    // GPU grass casts into cascade 0 (3D_E-0042) — its own chunk store, so no manager.
    m_renderer->setGrassShadowCaster(m_grassRenderer);
    // The ground casts into every cascade. Again every frame: a scene can turn
    // the terrain off.
    syncTerrainShadowCaster();

    // Give the editor access to the resource manager and foliage manager
    if (m_editor)
    {
        m_editor->setResourceManager(m_resourceManager.get());
        m_editor->setFoliageManager(m_foliageManager);
        m_editor->setTerrain(m_terrain);
        m_editor->setMusicPlayer(m_musicPlayer.get());
        m_editor->setRenderer(m_renderer.get());
        m_editor->setProfiler(&m_profiler);
        m_editor->setNavigationSystem(m_systemRegistry.getSystem<NavigationSystem>());
        m_editor->setMindSystem(m_systemRegistry.getSystem<MindSystem>());
        m_editor->setAudioSystem(m_systemRegistry.getSystem<AudioSystem>());
        m_editor->setUISystem(m_systemRegistry.getSystem<UISystem>());
        m_editor->setLocalizationService(
            m_systemRegistry.getSystem<LocalizationService>());
        m_editor->getBrushPreview().init(config.assetPath);
    }

    // Phase 10.5 slice 14.4: load persistent Settings + wire the
    // first-run wizard into the editor. The wizard auto-opens when
    // `onboarding.hasCompletedFirstRun` is false (i.e. a fresh
    // user); upgraders from pre-v2 builds get the legacy
    // `welcome_shown` flag promoted by Settings::loadFromDisk so
    // they are treated as already-onboarded.
    {
        auto [loaded, status] = Settings::loadFromDisk(Settings::defaultPath());
        if (status == Vestige::LoadStatus::Ok ||
            status == Vestige::LoadStatus::FileMissing)
        {
            m_settings = std::move(loaded);
        }
        else
        {
            Logger::warning("Settings: falling back to defaults after "
                            "load failure (ParseError or MigrationError).");
            m_settings = Settings{};
        }

        if (m_editor)
        {
            m_editor->wireFirstRunWizard(
                &m_settings.onboarding,
                config.assetPath,
                [this]()
                {
                    this->setupDemoScene();
                    this->rebuildMeadowAfterReplacement();
                });
        }

        // Construct the Settings orchestrator from the loaded state.
        // Apply targets are null for now — the panel ships with
        // persistence + per-category restore + Apply/Revert wired
        // end-to-end, but live-apply-to-subsystems plumbing lands
        // in a focused follow-on (sinks need live refs to the
        // renderer / mixer / ui system / input map, some of which
        // finish construction later in this function).
        // Give the Settings editor's Controls tab something to bind against
        // without a game project. Projects that build on Vestige
        // can add, override, or clear these before their first
        // Settings apply.
        addDefaultInputActions(m_inputActionMap);

        // Apply persisted keybindings from Settings (if any) on top
        // of the freshly-registered defaults.
        applyInputBindings(m_settings.controls.bindings, m_inputActionMap);

        // The player acts on objects only while they control the movement
        // controller: not in a menu, nor in the editor's Edit mode.
        m_systemRegistry.getSystem<InteractionSystem>()->setPlayer(
            {m_camera.get(), &m_inputActionMap,
             [this](const InputBinding& b) { return m_inputManager->isBindingDown(b); },
             [this]() { return m_controller->isEnabled(); }});

        // Slice 13.5d: concrete apply-sink instances wrapping live
        // subsystems. Each forwarder is trivial (no state, just a
        // reference) so they're cheap to construct. Held on Engine
        // so their lifetime matches their targets.
        SettingsEditor::ApplyTargets targets{};
        if (m_window)
        {
            m_displaySink = std::make_unique<WindowDisplaySink>(*m_window);
            targets.display = m_displaySink.get();
        }
        if (m_renderer)
        {
            m_rendererAccessSink =
                std::make_unique<RendererAccessibilityApplySinkImpl>(*m_renderer);
            targets.rendererAccess = m_rendererAccessSink.get();

            // Tier-1 quality preset → AA/SSAO/bloom/heavy-post toggles + the PBR
            // terrain ground-texture tier (A5, on the TerrainRenderer) + the grass
            // distance/shadow tier (B3, on the FoliageRenderer) + the tree LOD
            // switch-distance tier (T7, on the TreeRenderer). renderScale is
            // reconciled into the pending DisplaySettings, which the play-mode
            // resize reads per frame.
            m_rendererQualitySink =
                std::make_unique<RendererQualityApplySinkImpl>(
                    *m_renderer, *m_terrainRenderer, *m_foliageRenderer,
                    m_grassRenderer, m_treeRenderer);
            targets.rendererQuality = m_rendererQualitySink.get();
        }
        if (UISystem* ui = m_systemRegistry.getSystem<UISystem>())
        {
            m_uiAccessSink = std::make_unique<UISystemAccessibilityApplySink>(*ui);
            targets.uiAccessibility = m_uiAccessSink.get();
        }

        // Slice 13.5e: remaining four sinks — audio bus gains (into
        // the engine-owned AudioMixer), subtitles (into the
        // engine-owned SubtitleQueue), HRTF (into AudioEngine via
        // AudioSystem), and photosensitive caps (into the
        // engine-owned enabled/limits pair). HRTF is conditional on
        // AudioSystem being present; the others always exist now
        // that the engine owns its own stores.
        m_audioSink = std::make_unique<AudioMixerApplySink>(m_audioMixer);
        targets.audio = m_audioSink.get();

        m_subtitleSink = std::make_unique<SubtitleQueueApplySink>(m_subtitleQueue);
        targets.subtitle = m_subtitleSink.get();

        m_photosensitiveSink = std::make_unique<PhotosensitiveStoreApplySink>(
            &m_photosensitiveEnabled, &m_photosensitiveLimits);
        targets.photosensitive = m_photosensitiveSink.get();

        if (AudioSystem* audio = m_systemRegistry.getSystem<AudioSystem>())
        {
            m_hrtfSink = std::make_unique<AudioEngineHrtfApplySink>(
                audio->getAudioEngine());
            targets.audioHrtf = m_hrtfSink.get();

            // AX8 — speaker layout rides the same AudioEngine reset path.
            m_outputLayoutSink = std::make_unique<AudioEngineOutputApplySink>(
                audio->getAudioEngine());
            targets.audioOutput = m_outputLayoutSink.get();

            // AX6 — air-absorption toggle (a stored flag the AudioSystem
            // reads each frame; no device reset).
            m_airAbsorptionSink =
                std::make_unique<AudioEngineAirAbsorptionApplySink>(
                    audio->getAudioEngine());
            targets.audioAirAbsorb = m_airAbsorptionSink.get();

            // AX5 — audio LOD-ladder toggle (likewise a stored flag).
            m_lodSink = std::make_unique<AudioEngineLodApplySink>(
                audio->getAudioEngine());
            targets.audioLod = m_lodSink.get();

            // AX11 — device hot-swap policy (a stored enum the per-frame
            // device-change poll reads; no device reset on apply).
            m_deviceHotSwapSink =
                std::make_unique<AudioEngineDeviceHotSwapApplySink>(
                    audio->getAudioEngine());
            targets.audioDeviceHotSwap = m_deviceHotSwapSink.get();

            // AX9 — loudness normalisation (stored toggle + target LUFS;
            // makeup is measured per clip at load, recomputed per lookup).
            m_loudnessSink = std::make_unique<AudioEngineLoudnessApplySink>(
                audio->getAudioEngine());
            targets.audioLoudness = m_loudnessSink.get();

            // AX4 S9 — procedural-audio master toggle + untagged-collision
            // gate (stored flags read by playSynth / ImpactAudioSystem).
            m_proceduralAudioSink =
                std::make_unique<AudioEngineProceduralAudioApplySink>(
                    audio->getAudioEngine());
            targets.proceduralAudio = m_proceduralAudioSink.get();

            // AX1 — geometric occlusion settings (stored flags read each frame
            // by AudioOcclusionSystem; no device reset on apply).
            m_occlusionSink =
                std::make_unique<AudioEngineOcclusionApplySink>(
                    audio->getAudioEngine());
            targets.audioOcclusion = m_occlusionSink.get();

            // AX2 R4 — reverb master toggle + wet cap (read each frame by
            // ReverbSystem) + convolution-backend gate (read once at
            // AudioEngine init; forceLiveApply below runs before initializeAll).
            m_reverbSink = std::make_unique<AudioEngineReverbApplySink>(
                audio->getAudioEngine());
            targets.audioReverb = m_reverbSink.get();
        }

        targets.inputMap = &m_inputActionMap;

        // 3D_E-0628 — point the controller at the action map so movement
        // is rebindable, and give the Controls tab's sensitivity /
        // invert-Y / deadzone widgets somewhere to land. forceLiveApply()
        // below pushes the persisted values in at boot.
        if (m_controller)
        {
            m_controller->setActionMap(&m_inputActionMap);
            m_controlsSink =
                std::make_unique<ControllerControlsApplySink>(*m_controller);
            targets.controls = m_controlsSink.get();
        }

        // Slice L5: language picker routes through the registered
        // LocalizationService. forceLiveApply() below then hot-applies
        // any persisted non-default language at boot (the sink no-ops
        // when the requested code already matches the active one).
        if (LocalizationService* loc =
                m_systemRegistry.getSystem<LocalizationService>())
        {
            m_localizationSink =
                std::make_unique<LocalizationServiceApplySink>(*loc);
            targets.localization = m_localizationSink.get();
        }

        m_settingsEditor = std::make_unique<SettingsEditor>(
            m_settings, targets);

        // Force an initial live-apply so subsystems pick up any
        // persisted state (e.g. a user who saved reducedMotion=true
        // and relaunched — without this, UI would ignore the setting
        // until the first manual toggle).
        m_settingsEditor->forceLiveApply();

        // --no-vsync is a per-run benchmarking switch; the live-apply above
        // just re-enabled vsync from the saved display settings. Override the
        // window only, so the saved preference is left as it was.
        if (!config.window.isVsyncEnabled)
        {
            m_window->setVsync(false);
        }

        // --window-size is per-run in the same way: the live-apply above put
        // the saved window size back. A windowed mode of the asked-for size.
        if (config.window.isSizeFromCommandLine)
        {
            m_window->setVideoMode(config.window.width, config.window.height,
                                   /*fullscreen=*/false, m_window->isVsyncEnabled());
            m_askedWindowWidth = config.window.width;
            m_askedWindowHeight = config.window.height;
            m_isWindowSizeFromCommandLine = true;
        }

        // Self-update UI (3D_E-0729). A developer build parses as 0.0.0 only if
        // its stamp is malformed; detectInstall() then decides what it may do.
        if (m_editor)
        {
            UpdateDialog::Hooks hooks;
            hooks.runOnMainThread = [this](std::function<void()> work) {
                m_jobSystem.runOnMainThread(std::move(work));
            };
            hooks.loadPreferences = [this]() { return m_settingsEditor->applied().updates; };
            hooks.savePreferences = [this](const UpdateSettings& updates) {
                if (m_settingsEditor->commitUpdatePreferences(updates, Settings::defaultPath())
                    != SaveStatus::Ok)
                {
                    Logger::warning("Settings: could not save the update preference.");
                }
            };
            hooks.afterUnsavedCheck = [this](std::function<void()> action) {
                m_editor->getFileMenu().runAfterUnsavedCheck(std::move(action));
            };
            hooks.giveUpWork = [this](std::function<bool()> restart) {
                if (m_editor->getMode() == EditorMode::PLAY)
                {
                    toggleEditorMode();  // Play draws no question
                }
                m_editor->getFileMenu().giveUpWork(m_sceneManager->getActiveScene(),
                                                   std::move(restart));
            };
            hooks.requestExit = [this]() { m_editor->getFileMenu().quitForUpdate(); };
            hooks.openUrl = [](const std::string& url) { Update::openInBrowser(url); };
            m_editor->getUpdateDialog().initialize(
                std::move(hooks),
                Update::parseVersion(VESTIGE_ENGINE_VERSION).value_or(Update::Version{}),
                Update::detectInstall());
        }

        if (m_editor)
        {
            m_editor->wireSettingsEditorPanel(
                m_settingsEditor.get(),
                &m_inputActionMap,
                Settings::defaultPath());

            // Phase 10.7 slice A3 — point the AudioPanel at the
            // engine-owned mixer so it displays the authoritative
            // bus gains, and give it a SettingsEditor handle so
            // bus-slider edits route through Settings persistence
            // instead of mutating a panel-local mixer.
            m_editor->getAudioPanel().wireEngineMixer(
                &m_audioMixer, m_settingsEditor.get());

            // Phase 10.9 P3 — point the AudioPanel at the engine-owned
            // DuckingState / DuckingParams so the Debug-tab preview,
            // the trigger checkbox, and the attack/release/floor
            // sliders mutate the same state AudioSystem advances each
            // frame. Previously the panel owned a local copy that
            // never reached AL_GAIN.
            m_editor->getAudioPanel().wireEngineDucking(
                &m_duckingState, &m_duckingParams);

            // AX2 R4 — point the AudioPanel Debug tab at the live
            // ReverbSystem so it can show the current winning zone + slot
            // wet gain (the system pointer is stable post-registration).
            m_editor->getAudioPanel().wireReverbSystem(
                m_systemRegistry.getSystem<ReverbSystem>());
            m_editor->getAudioPanel().wireAmbientSystem(
                m_systemRegistry.getSystem<AmbientSystem>());

            // 3D_E-0874 — the Sources tab's Mute / Solo write the state
            // AudioSystem applies to each source's output gain.
            if (auto* audioSystem = m_systemRegistry.getSystem<AudioSystem>())
            {
                m_editor->getAudioPanel().wireSourceMuteSolo(
                    &audioSystem->sourceMuteSolo());
            }
        }
    }

    // Phase 10.7 slice B3 — load the declarative caption map so any
    // clip with a mapped entry fires its caption automatically when
    // game code calls `CaptionMap::enqueueFor(clipPath, queue)`. The
    // file is optional; a project that ships no captions simply has
    // an empty map.
    m_captionMap.loadFromFile(captionMapPath(m_assetPath));

    // Phase 10.9 Slice 2 P4 — wire the caption announcer on the
    // AudioEngine so every playSound* call routes through the
    // CaptionMap into the SubtitleQueue. Fires at source-acquire,
    // not every frame. The captured `this` is stable for the engine
    // lifetime (AudioSystem is owned by m_systemRegistry, which
    // outlives this wiring).
    if (AudioSystem* audio = m_systemRegistry.getSystem<AudioSystem>())
    {
        audio->getAudioEngine().setCaptionAnnouncer(
            [this](const std::string& clipPath)
            {
                m_captionMap.enqueueFor(clipPath, m_subtitleQueue);
            });

        // AX4 S5 — load the procedural-audio material bank. Absent / malformed
        // is non-fatal: the engine keeps its built-in dull-thud fallback.
        audio->getAudioEngine().loadSynthBank(synthBankPath(m_assetPath));

        // Another sound output: the editor's dialog asks while editing, a
        // toast with a key to press asks otherwise.
        m_audioDeviceQuestion.attach(audio->getAudioEngine(),
            [this, audio](AudioDeviceNotice notice)
            {
                if (!isEditorEditing())
                {
                    notifyAudioDevice(m_uiSystem, m_inputActionMap, notice,
                                      audio->getAudioEngine().isDeviceOpen());
                }
            });
        if (m_editor)
        {
            m_editor->getAudioDeviceDialog().setQuestion(&m_audioDeviceQuestion);
        }
    }

    // Startup mode — editor (default) or play (CLI `--play`).
    if (m_editor && !config.startInPlayMode)
    {
        m_inputManager->setCursorEnabled(true);
        m_isCursorCaptured = false;
        m_controller->setEnabled(false);
    }
    else
    {
        // Play mode: hide cursor, enable FPS controller, flip the editor
        // to PLAY so the UI hides. Matches the Esc-toggle code path.
        if (m_editor)
        {
            m_editor->setMode(EditorMode::PLAY);
        }
        m_inputManager->setCursorEnabled(false);
        m_isCursorCaptured = true;
        m_controller->setEnabled(true);
    }

    // A newly loaded scene brings objects no frame has drawn yet (3D_E-0795),
    // and its own camera.
    m_eventBus.subscribe<SceneLoadedEvent>([this](const SceneLoadedEvent&)
    {
        m_playCamera.sceneLoaded();
        if (m_renderer)
        {
            m_renderer->requestWarmup();
            m_renderer->dropTemporalHistory();
        }
    });

    // Subscribe to window close event
    m_eventBus.subscribe<WindowCloseEvent>([this](const WindowCloseEvent&)
    {
        if (m_editor)
        {
            requestEditorQuit();
        }
        else
        {
            m_isRunning = false;
        }
    });

    // 3D_E-0746 — the mouse half of the menu routing below: a left press on
    // a menu screen goes to the widget under the cursor, and a held press
    // drags (a slider).
    m_eventBus.subscribe<MouseButtonPressedEvent>([this](const MouseButtonPressedEvent& event)
    {
        if (event.button == GLFW_MOUSE_BUTTON_LEFT && isMenuScreenActive())
        {
            m_uiSystem->handleMousePress(m_inputManager->getMousePosition(),
                                         m_window->getWidth(), m_window->getHeight());
        }
    });
    m_eventBus.subscribe<MouseButtonReleasedEvent>([this](const MouseButtonReleasedEvent& event)
    {
        if (event.button == GLFW_MOUSE_BUTTON_LEFT && m_uiSystem)
        {
            m_uiSystem->handleMouseRelease();
        }
    });
    m_eventBus.subscribe<MouseMovedEvent>([this](const MouseMovedEvent& event)
    {
        if (isMenuScreenActive())
        {
            m_uiSystem->handleMouseMove({static_cast<float>(event.xPosition),
                                         static_cast<float>(event.yPosition)});
        }
    });

    // Subscribe to key events for engine controls
    m_eventBus.subscribe<KeyPressedEvent>([this](const KeyPressedEvent& event)
    {
        // Phase 10.9 Slice 3 S4 — route keyboard nav to the menu UI
        // first. When the root screen is a menu (MainMenu / Paused) or
        // a modal is on top (Settings, dialogs), Tab / arrow / Enter /
        // Space should drive focus traversal + activation, NOT fall
        // through to game bindings. `handleKey` returns true iff it
        // consumed the key; unhandled keys (letters, F-keys, etc.)
        // continue to the switch below as before. Repeats are allowed
        // here so a held arrow auto-scrolls the focused row.
        if (isMenuScreenActive() && m_uiSystem->handleKey(event.keyCode, event.mods, event.isRepeat))
        {
            return;
        }

        if (event.isRepeat)
        {
            return;
        }

        // Typing in a box or a popup: Escape closes it and letters stay in it.
        if (m_editor && imguiTakesViewKey(event.keyCode))
        {
            return;
        }

        // When ImGui wants keyboard input, only let Escape, F-keys, and
        // editor camera keys (numpad presets, F for focus) through
        if (m_editor && m_editor->wantCaptureKeyboard()
            && event.keyCode != GLFW_KEY_ESCAPE
            && !(event.keyCode >= GLFW_KEY_F1 && event.keyCode <= GLFW_KEY_F12)
            && event.keyCode != GLFW_KEY_KP_1
            && event.keyCode != GLFW_KEY_KP_3
            && event.keyCode != GLFW_KEY_KP_7
            && event.keyCode != GLFW_KEY_F)
        {
            return;
        }

        // The rebindable engine hotkeys go by action, not by key code, so a
        // rebind in Settings takes effect (3D_E-0874).
        if (const InputAction* hotkey = m_inputActionMap.findActionAmong(
                engineHotkeyIds(), InputBinding::scancode(glfwGetKeyScancode(event.keyCode))))
        {
            runEngineHotkey(hotkey->id);
            return;
        }

        switch (event.keyCode)
        {
            case GLFW_KEY_ESCAPE:
                // Slice 12.2 — when the game-screen state machine is active,
                // ESC routes through UISystem::applyIntent. The pure state
                // machine decides what ESC means in the current screen
                // (Playing → Pause, Paused → Resume, Settings → CloseSettings,
                // MainMenu → QuitToDesktop). Editor/--play paths keep the
                // legacy behaviour when the flag is off.
                if (m_enableGameScreens && m_uiSystem)
                {
                    runEscapeOnGameScreen();
                }
                else if (m_editor)
                {
                    // Escape first turns off the tool in hand; the next one plays.
                    if (m_editor->getMode() == EditorMode::PLAY
                        || !m_editor->cancelPlacementTool())
                    {
                        toggleEditorMode();
                    }
                }
                else
                {
                    // No editor: toggle cursor capture as before
                    m_isCursorCaptured = !m_isCursorCaptured;
                    m_inputManager->setCursorEnabled(!m_isCursorCaptured);
                    m_controller->setEnabled(m_isCursorCaptured);
                }
                break;

            case GLFW_KEY_F3:
            {
                int nextDebug = (m_renderer->getDebugMode() == 0) ? 1 : 0;
                m_renderer->setDebugMode(nextDebug);
                Logger::info(std::string("HDR debug: ") + (nextDebug ? "false-color luminance" : "off"));
                break;
            }

            case GLFW_KEY_LEFT_BRACKET:
            {
                m_renderer->setAutoExposure(false);  // Manual override disables auto
                float newExposure = m_renderer->getExposure() - 0.1f;
                if (newExposure < 0.1f)
                {
                    newExposure = 0.1f;
                }
                m_renderer->setExposure(newExposure);
                Logger::info("Exposure: " + std::to_string(newExposure) + " (manual)");
                break;
            }

            case GLFW_KEY_RIGHT_BRACKET:
            {
                m_renderer->setAutoExposure(false);  // Manual override disables auto
                float newExposure = m_renderer->getExposure() + 0.1f;
                if (newExposure > 10.0f)
                {
                    newExposure = 10.0f;
                }
                m_renderer->setExposure(newExposure);
                Logger::info("Exposure: " + std::to_string(newExposure) + " (manual)");
                break;
            }

            case GLFW_KEY_F4:
                m_renderer->setPomEnabled(!m_renderer->isPomEnabled());
                Logger::info(std::string("POM: ") + (m_renderer->isPomEnabled() ? "ON" : "OFF"));
                break;

            case GLFW_KEY_MINUS:
            {
                float newMult = m_renderer->getPomHeightMultiplier() - 0.1f;
                if (newMult < 0.0f)
                {
                    newMult = 0.0f;
                }
                m_renderer->setPomHeightMultiplier(newMult);
                Logger::info("POM height multiplier: " + std::to_string(newMult));
                break;
            }

            case GLFW_KEY_EQUAL:
            {
                float newMult = m_renderer->getPomHeightMultiplier() + 0.1f;
                if (newMult > 3.0f)
                {
                    newMult = 3.0f;
                }
                m_renderer->setPomHeightMultiplier(newMult);
                Logger::info("POM height multiplier: " + std::to_string(newMult));
                break;
            }

            case GLFW_KEY_F5:
                m_renderer->setBloomEnabled(!m_renderer->isBloomEnabled());
                Logger::info(std::string("Bloom: ") + (m_renderer->isBloomEnabled() ? "ON" : "OFF"));
                if (m_editor) m_editor->showNotification(std::string("Bloom: ") + (m_renderer->isBloomEnabled() ? "ON" : "OFF"));
                break;

            case GLFW_KEY_F6:
                m_renderer->setSsaoEnabled(!m_renderer->isSsaoEnabled());
                Logger::info(std::string("SSAO: ") + (m_renderer->isSsaoEnabled() ? "ON" : "OFF"));
                if (m_editor) m_editor->showNotification(std::string("SSAO: ") + (m_renderer->isSsaoEnabled() ? "ON" : "OFF"));
                break;

            case GLFW_KEY_F7:
            {
                int current = static_cast<int>(m_renderer->getAntiAliasMode());
                // Cycle every mode; the count comes from the enum so a new
                // mode cannot be skipped (a bare count once hid FXAA).
                int next = (current + 1) % kAntiAliasModeCount;
                m_renderer->setAntiAliasMode(static_cast<AntiAliasMode>(next));
                break;
            }

            case GLFW_KEY_F8:
            {
                if (!m_renderer->isColorGradingEnabled())
                {
                    m_renderer->setColorGradingEnabled(true);
                    // Skip neutral (index 0) — start at first visual preset
                    m_renderer->nextColorGradingPreset();
                    Logger::info("Color grading: " + m_renderer->getColorGradingPresetName());
                }
                else
                {
                    m_renderer->nextColorGradingPreset();
                    // If we cycled back to Neutral (index 0), turn off
                    if (m_renderer->getColorGradingPresetName() == "Neutral")
                    {
                        m_renderer->setColorGradingEnabled(false);
                        Logger::info("Color grading: OFF");
                    }
                    else
                    {
                        Logger::info("Color grading: " + m_renderer->getColorGradingPresetName());
                    }
                }
                break;
            }

            case GLFW_KEY_F9:
            {
                bool debug = !m_renderer->isCascadeDebug();
                m_renderer->setCascadeDebug(debug);
                Logger::info(std::string("CSM debug: ") + (debug ? "ON" : "OFF"));
                if (m_editor) m_editor->showNotification(std::string("CSM debug: ") + (debug ? "ON" : "OFF"));
                break;
            }

            case GLFW_KEY_F10:
                m_renderer->setAutoExposure(!m_renderer->isAutoExposure());
                Logger::info(std::string("Auto-exposure: ") + (m_renderer->isAutoExposure() ? "ON" : "OFF"));
                if (m_editor) m_editor->showNotification(std::string("Auto-exposure: ") + (m_renderer->isAutoExposure() ? "ON" : "OFF"));
                break;

            // Q key: quit is now Ctrl+Q, handled by FileMenu via ImGui shortcuts.
            // Plain Q is no longer a quit shortcut.

            // --- Editor camera view presets (only active in EDIT mode) ---
            case GLFW_KEY_KP_1:
                if (m_editor && m_editor->getMode() == EditorMode::EDIT)
                {
                    m_editor->getEditorCamera()->setFrontView();
                    Logger::info("Editor camera: Front view");
                }
                break;

            case GLFW_KEY_KP_3:
                if (m_editor && m_editor->getMode() == EditorMode::EDIT)
                {
                    m_editor->getEditorCamera()->setRightView();
                    Logger::info("Editor camera: Right view");
                }
                break;

            case GLFW_KEY_KP_7:
                if (m_editor && m_editor->getMode() == EditorMode::EDIT)
                {
                    m_editor->getEditorCamera()->setTopView();
                    Logger::info("Editor camera: Top view");
                }
                break;

            case GLFW_KEY_F:
                // Ctrl+Shift+F is the editor's fullscreen viewport.
                if ((event.mods & (GLFW_MOD_CONTROL | GLFW_MOD_SHIFT | GLFW_MOD_ALT)) == 0
                    && m_editor && m_editor->getMode() == EditorMode::EDIT)
                {
                    const Entity* selected =
                        m_editor->focusSelection(m_sceneManager->getActiveScene());
                    if (selected)
                    {
                        Logger::info("Editor camera: Focus on '" + selected->getName() + "'");
                    }
                    else
                    {
                        Logger::info("Editor camera: Focus on scene center");
                    }
                }
                break;

            case GLFW_KEY_G:
            {
                bool walk = !m_controller->isWalkMode();
                m_controller->setWalkMode(walk);
                if (m_physicsCharController->isInitialized())
                {
                    m_physicsCharController->setFlyMode(!walk);
                }
                Logger::info(std::string("Movement: ") + (walk ? "Walk" : "Fly"));
                if (m_editor) m_editor->showNotification(
                    std::string("Movement: ") + (walk ? "Walk" : "Fly"));
                break;
            }

            case GLFW_KEY_P:
            {
                if (m_physicsCharController->isInitialized())
                {
                    m_usePhysicsController = !m_usePhysicsController;
                    m_systemRegistry.getSystem<FootstepSystem>()->setWalker(
                        m_usePhysicsController ? nullptr : m_controller.get());
                    m_systemRegistry.getSystem<CrowdSystem>()->setPlayerController(
                        m_usePhysicsController ? nullptr : m_controller.get());
                    if (m_usePhysicsController)
                    {
                        movePhysicsWalkerToCamera();
                    }
                    std::string mode = m_usePhysicsController ? "Physics (Jolt)" : "Legacy (AABB)";
                    Logger::info("Controller: " + mode);
                    if (m_editor) m_editor->showNotification("Controller: " + mode);
                }
                break;
            }

            case GLFW_KEY_E:
            {
                // Interact with physics objects — raycast + impulse.
                // Phase 10.9 Ph2: use the (dir, maxDistance) overload so
                // `interactRange` only appears once on the input side
                // and `hitDistance` comes back in world units —
                // eliminating the `dir * range` then `fraction * range`
                // double-scaling pattern.
                if (m_physicsWorld.isInitialized() && m_isCursorCaptured)
                {
                    const glm::vec3 origin = m_camera->getPosition();
                    const glm::vec3 dir = m_camera->getFront();
                    const float interactRange = 3.0f;
                    const float interactForce = 5.0f;

                    JPH::BodyID hitBody;
                    float hitDistance = 0.0f;
                    if (m_physicsWorld.rayCast(origin, dir, interactRange, hitBody, hitDistance))
                    {
                        if (m_physicsWorld.getBodyMotionType(hitBody) == JPH::EMotionType::Dynamic)
                        {
                            const glm::vec3 hitPoint = origin + dir * hitDistance;
                            m_physicsWorld.applyImpulseAtPoint(hitBody, dir * interactForce, hitPoint);
                        }
                    }
                }
                break;
            }

            case GLFW_KEY_V:
            {
                // Cycle frame cap: Uncapped → 60 → VSync → Uncapped
                int currentCap = m_timer->getFrameRateCap();
                if (currentCap == 0 && !m_window->isVsyncEnabled())
                {
                    m_timer->setFrameRateCap(60);
                    m_window->setVsync(false);
                    Logger::info("Frame rate: capped at 60 FPS");
                    if (m_editor) m_editor->showNotification("Frame rate: 60 FPS cap");
                }
                else if (currentCap == 60)
                {
                    m_timer->setFrameRateCap(0);
                    m_window->setVsync(true);
                    Logger::info("Frame rate: VSync ON");
                    if (m_editor) m_editor->showNotification("Frame rate: VSync");
                }
                else
                {
                    m_timer->setFrameRateCap(0);
                    m_window->setVsync(false);
                    Logger::info("Frame rate: uncapped");
                    if (m_editor) m_editor->showNotification("Frame rate: Uncapped");
                }
                break;
            }

            // Every key this switch does not handle lands here. The explicit
            // default satisfies clang-tidy's bugprone-switch-missing-default-case.
            default:
                break;
        }
    });

    // Subscribe to scroll for FOV zoom (gated by ImGui in edit mode). On a
    // menu screen with rows to scroll, the wheel scrolls them instead.
    m_eventBus.subscribe<MouseScrollEvent>([this](const MouseScrollEvent& event)
    {
        if (m_editor && m_editor->wantCaptureMouse())
        {
            return;
        }
        if (isMenuScreenActive() && m_uiSystem->handleMouseScroll(event.yOffset))
        {
            return;
        }
        m_camera->adjustFov(static_cast<float>(event.yOffset));
    });

    m_visualTestMode = config.visualTestMode;
    m_stills = config.stills;
    m_demoFlythroughMode = config.demoFlythroughMode && !m_visualTestMode;
    if (m_demoFlythroughMode)
    {
        m_demoCaptureDir = config.demoCaptureDir;
    }
    if (m_visualTestMode)
    {
        setupVisualTestViewpoints();
        Logger::info("Visual test mode enabled: "
                     + std::to_string(m_visualTestRunner.viewpointCount()) + " viewpoints");
    }

    // Initialize all registered domain systems
    if (!m_systemRegistry.initializeAll(*this))
    {
        Logger::error("Failed to initialize domain systems");
        return false;
    }

    // 3D_E-0730: systems subscribe first, then the manager starts announcing,
    // so the scene built above is announced once and reaches every system.
    // The other order announces it to nobody.
    m_systemRegistry.subscribeSceneEvents(m_eventBus);
    m_sceneManager->attachEventBus(m_eventBus);

    // The editor announces Edit or Play now that the sound systems listen, so
    // the scene stays silent in Edit mode. No editor: sound plays as before.
    if (m_editor)
    {
        // Physics pauses in Edit mode, and leaving Play restores the scene
        // (3D_E-1367). Attached first so it hears the editor's first word; a
        // start in Play announces no change, so the scene is copied below, once
        // it is finished.
        m_playSession = std::make_unique<PlaySession>(
            *m_sceneManager, *m_resourceManager, m_physicsWorld);
        m_playSession->setOnRestored([this]()
        {
            if (Scene* scene = m_sceneManager->getActiveScene())
            {
                m_editor->getSelection().retainExisting(*scene);
            }
        });
        m_playSession->attach(m_eventBus);
        m_editor->setEventBus(&m_eventBus);
    }

    // 3D_E-1067: terrain, foliage, trees and grass belong to the renderer, not
    // the scene, so a replaced scene must empty them itself. Subscribed only now:
    // the start-up meadow is built before any scene announces anything.
    m_sceneEnvironmentReset = std::make_unique<SceneEnvironmentReset>(
        m_eventBus, m_foliageManager, m_terrain, m_grassRenderer, &m_physicsWorld,
        &m_terrainBodyId);

    // Post-init wiring: give the controller terrain reference for walk-mode
    // collision. A startup scene without terrain may be followed by one with it.
    m_controller->setTerrain(m_terrain);
    m_systemRegistry.getSystem<FootstepSystem>()->setWalker(m_controller.get());
    m_systemRegistry.getSystem<CrowdSystem>()->setPlayerController(m_controller.get());
    if (m_terrain && m_terrain->isInitialized())
    {
        // The default meadow scene reshapes the freshly-initialized terrain and
        // carves its pond here — the heightmap does not exist at scene-setup time
        // (see setupDemoScene → finalizeMeadowTerrain).
        if (m_meadowSceneActive)
        {
            finalizeMeadowTerrain();
        }
        createTerrainCollider();
    }

    // Static physics bodies for the physics walker. After the meadow is
    // finalized, which places its rocks, logs and trees (3D_E-0779).
    createPhysicsStaticBodies();

    // The Play copy, of the finished scene: taken earlier it would lack the
    // meadow's pond and props, and leaving Play would remove them (3D_E-1462).
    if (m_playSession)
    {
        m_playSession->captureIfPlaying();
    }

    // Apply --isolate-feature CLI override (visual-regression bisection).
    // Logged loudly so accompanying frame reports are easy to attribute.
    if (!config.isolateFeature.empty())
    {
        const std::string& f = config.isolateFeature;
        Logger::info("=== --isolate-feature=" + f + " ===");
        if (f == "motion-overlay")
        {
            m_renderer->setObjectMotionOverlayEnabled(false);
        }
        else if (f == "bloom")
        {
            m_renderer->setBloomEnabled(false);
        }
        else if (f == "ssao")
        {
            m_renderer->setSsaoEnabled(false);
        }
        else if (f == "ibl")
        {
            m_renderer->setIblMultiplierOverride(0.0f);
        }
        else if (f == "ibl-diffuse")
        {
            m_renderer->setIblSubScales(0.0f, 1.0f);
        }
        else if (f == "ibl-specular")
        {
            m_renderer->setIblSubScales(1.0f, 0.0f);
        }
        else if (f == "sh-grid")
        {
            m_renderer->setShGridForceDisabled(true);
        }
        else if (f == "grass-shadow")
        {
            // 3D_E-0042 — the A/B baseline for the grass shadow cast. Grass still
            // RECEIVES shadows with this off; only its contribution to cascade 0
            // goes away, which is exactly the pixel delta the feature is worth.
            m_renderer->setGrassShadowCaster(nullptr);
        }
        else if (f == "tree-shadow")
        {
            // 3D_E-0658 step 1: the trees' share of the shadow pass.
            m_renderer->setTreeShadowCaster(nullptr);
        }
        else if (f == "foliage-shadow")
        {
            // 3D_E-0658 step 1: the bushes' and plants' share of the shadow pass.
            // Keep the manager: the tree caster reads the same chunk store.
            m_renderer->setFoliageShadowCaster(nullptr, m_foliageManager);
        }
        else if (f == "scatter")
        {
            // 3D_E-1554: the painted rocks and debris, in every pass.
            m_drawsScatter = false;
        }
        else if (f == "terrain-shadow")
        {
            // 3D_E-1630: the ground's share of the shadow pass. It still
            // receives shadows.
            m_terrainCastsShadow = false;
            syncTerrainShadowCaster();
        }
        else
        {
            // parseArgs only lets EngineConfig::ISOLATE_FEATURE_NAMES
            // through, so reaching here means a listed name has no branch.
            Logger::warning("--isolate-feature=" + f +
                " is listed in EngineConfig::ISOLATE_FEATURE_NAMES but not handled");
        }
    }

    // Slice 12.2 — cold-start screen for headless game builds. The editor's
    // own EDIT/PLAY mode is orthogonal; when the editor is present we leave
    // the root screen at None so the editor-viewport path owns the frame.
    if (m_enableGameScreens && m_uiSystem)
    {
        // 3D_E-0746 — the cursor follows the screen: free in menus, captured
        // in play.
        m_uiSystem->onRootScreenChanged.connect([this](GameScreen) { syncCursorToGameScreen(); });
        m_uiSystem->onModalPushed.connect([this](GameScreen) { syncCursorToGameScreen(); });
        m_uiSystem->onModalPopped.connect([this](GameScreen) { syncCursorToGameScreen(); });

        // 3D_E-0035: the player's Settings screen gets its graphics page and
        // working Apply / Revert / Restore Defaults.
        if (m_settingsEditor)
        {
            wireSettingsScreen(*m_uiSystem, *m_settingsEditor, Settings::defaultPath());
        }

        if (!m_editor)
        {
            m_uiSystem->setRootScreen(GameScreen::MainMenu);
        }
        else if (config.startInPlayMode)
        {
            // `--player`: the editor stays in PLAY mode and the game's own
            // screens own ESC, as in a shipped game.
            m_uiSystem->setRootScreen(GameScreen::Playing);
            Logger::info("Game screens on (--player): Esc opens the pause menu");
        }
    }
    else if (m_uiSystem)
    {
        // `--play` has no game screens, but the engine still has things to say.
        m_uiSystem->setScreenBuilder(GameScreen::None,
            [](UICanvas& canvas, const UITheme& theme, TextRenderer*, UISystem&)
            {
                buildNotificationStack(canvas, theme);
            });
        m_uiSystem->setRootScreen(GameScreen::None);
    }

    m_isRunning = true;
    Logger::info("Engine initialized successfully");
    Logger::info("Controls: Escape=toggle editor/play, WASD=move (play mode), Mouse=look (play mode), E=interact, R=grab/drop, T=throw, X=freeze, F1=wireframe, F2=tonemapper, F3=HDR debug, F4=POM, F5=bloom, F6=SSAO, F7=AA mode (None/MSAA/TAA/SMAA/FXAA), F8=color grading, F9=CSM debug, F10=auto-exposure, F11=diagnostic capture, V=frame cap cycle, P=toggle physics controller, G=walk/fly, Ctrl+Q=quit");
    Logger::info("Editor camera: Alt+LMB=orbit, MMB=pan, Scroll=zoom, F=focus, Numpad 1/3/7=front/right/top");
    Logger::info("Gamepad: Left stick=move, Right stick=look, LB=sprint, Triggers=up/down, X=grab/drop, RB=throw, Y=freeze");
    return true;
}

void Engine::addDefaultInputActions(InputActionMap& map)
{
    // The player's own actions first, so they head the Controls tab, which
    // lists actions in insertion order.
    addPlayerActions(map);
    addInteractionActions(map);

    // Stored as scancodes so they survive a layout switch (QWERTY to AZERTY).
    const auto add = [&map](const char* category, const char* id, const char* label, int key)
    {
        InputAction action;
        action.id = id;
        action.label = label;
        action.category = category;
        action.primary = InputBinding::scancode(glfwGetKeyScancode(key));
        map.addAction(action);
    };
    for (const EngineHotkey& hotkey : kEngineHotkeys)
    {
        add("Demo", hotkey.id, hotkey.label, hotkey.defaultKey);
    }
}

void Engine::runHotkeysFromButtons()
{
    const std::vector<ButtonPressWatcher::Press> presses = m_hotkeyButtons.poll(
        m_inputActionMap, engineHotkeyIds(),
        [this](const InputBinding& b) { return m_inputManager->isBindingDown(b); });
    // An open popup may be the one asking for a button to bind.
    if (presses.empty() || (m_editor && imguiHasTextFieldOrPopup()))
    {
        return;
    }
    // A click on a menu or an editor panel belongs to that menu or panel, and
    // so does a button that works the menu.
    const bool isMouseTaken = isMenuScreenActive()
        || (m_editor && m_editor->wantCaptureMouse() && !m_editor->isViewportHovered());
    for (const ButtonPressWatcher::Press& press : presses)
    {
        const bool isTaken = press.device == InputDevice::Mouse
            ? isMouseTaken : isTakenByMenu(press.code);
        if (!isTaken)
        {
            runEngineHotkey(press.actionId);
        }
    }
}

bool Engine::isTakenByMenu(int gamepadButton) const
{
    // Start opens the pause menu, so it belongs to the menus while playing too.
    const bool isPauseButton = gamepadButton == GLFW_GAMEPAD_BUTTON_START
        && m_enableGameScreens && m_uiSystem && m_uiSystem->getCurrentScreen() != GameScreen::None;
    return isPauseButton || (isMenuScreenActive() && MenuGamepad::isMenuButton(gamepadButton));
}

void Engine::runEscapeOnGameScreen()
{
    switch (m_uiSystem->getCurrentScreen())
    {
        case GameScreen::Playing:
            applyMenuPress(GameScreenIntent::Pause);
            break;
        case GameScreen::Paused:
            applyMenuPress(GameScreenIntent::Resume);
            break;
        case GameScreen::Settings:
            applyMenuPress(GameScreenIntent::CloseSettings);
            break;
        case GameScreen::MainMenu:
            applyMenuPress(GameScreenIntent::QuitToDesktop);
            break;
        case GameScreen::None:
        case GameScreen::Loading:
        case GameScreen::Exiting:
            // No ESC meaning for these screens — ignore.
            break;
    }
}

void Engine::applyMenuPress(GameScreenIntent intent)
{
    if (m_secondsSinceMenuPress < SAME_MENU_PRESS_SECONDS)
    {
        return;
    }
    const GameScreen before = m_uiSystem->getCurrentScreen();
    m_uiSystem->applyIntent(intent);
    if (m_uiSystem->getCurrentScreen() != before)
    {
        m_secondsSinceMenuPress = 0.0f;
    }
}

void Engine::runMenuGamepad(float deltaTime)
{
    const std::vector<MenuGamepad::Press> presses = m_menuGamepad.poll(
        [this](const InputBinding& b) { return m_inputManager->isBindingDown(b); },
        deltaTime, isMenuScreenActive());
    for (const MenuGamepad::Press& press : presses)
    {
        if (!isTakenByMenu(press.button) || (m_editor && imguiHasTextFieldOrPopup()))
        {
            continue;
        }
        // Asked for each press: the one before may have changed the screen.
        const GameScreen screen = m_uiSystem->getCurrentScreen();
        if (press.button == GLFW_GAMEPAD_BUTTON_START)
        {
            // Neither intent does anything on another screen.
            applyMenuPress(screen == GameScreen::Paused ? GameScreenIntent::Resume
                                                        : GameScreenIntent::Pause);
        }
        // Escape on the main menu ends the game; B, pressed to go back, must not.
        else if (press.key != GLFW_KEY_ESCAPE || screen != GameScreen::MainMenu)
        {
            m_eventBus.publish(KeyPressedEvent(press.key, press.isRepeat));
        }
    }
}

void Engine::runEngineHotkey(const std::string& actionId)
{
    if (actionId == "ToggleWireframe")
    {
        m_renderer->setWireframeMode(!m_renderer->isWireframeMode());
    }
    else if (actionId == "CycleTonemap")
    {
        const auto nextMode = static_cast<TonemapMode>(
            (static_cast<int>(m_renderer->getTonemapMode()) + 1) % TONEMAP_MODE_COUNT);
        m_renderer->setTonemapMode(nextMode);
        Logger::info(std::string("Tonemapper: ") + tonemapModeName(nextMode));
    }
    else if (actionId == "Screenshot")
    {
        // Saved once this frame is drawn (saveAskedScreenshot): between two
        // frames the window's back buffer holds no picture.
        m_isScreenshotAsked = true;
    }
    else if (actionId == "TogglePerformancePanel" && m_editor)
    {
        m_editor->getPerformancePanel().toggleOpen();
        Logger::info(std::string("Performance panel: ")
                     + (m_editor->getPerformancePanel().isOpen() ? "ON" : "OFF"));
    }
    else if (actionId == kSwitchAudioDeviceAction)
    {
        // The editor asks in a dialog, and typing Ctrl+O there is no answer.
        if (!isEditorEditing())
        {
            m_audioDeviceQuestion.switchToDefault();
        }
    }
    else if (actionId != "TogglePerformancePanel")
    {
        Logger::warning("Engine hotkey '" + actionId + "' has no handler");
    }
}

void Engine::saveAskedScreenshot()
{
    const bool isAskedFromMenu = m_editor && m_editor->consumeScreenshotRequest();
    if (!m_isScreenshotAsked && !isAskedFromMenu)
    {
        return;
    }
    m_isScreenshotAsked = false;
    notifyScreenshotSaved(m_uiSystem, FrameDiagnostics::capture(
        *m_renderer, *m_camera,
        m_window->getWidth(), m_window->getHeight(),
        m_timer->getFps(), m_timer->getDeltaTime()));
}

bool Engine::isMenuScreenActive() const
{
    return m_enableGameScreens && m_uiSystem != nullptr && m_uiSystem->isMenuOpen();
}

void Engine::syncCursorToGameScreen()
{
    if (!m_enableGameScreens || m_uiSystem == nullptr ||
        m_uiSystem->getCurrentScreen() == GameScreen::None)
    {
        return;
    }
    const bool menu = suppressesWorldInput(m_uiSystem->getCurrentScreen());
    m_isCursorCaptured = !menu;
    m_inputManager->setCursorEnabled(menu);
    m_controller->setEnabled(!menu);
}

void Engine::tickGameScreens()
{
    if (!m_enableGameScreens || m_uiSystem == nullptr)
    {
        return;
    }
    const GameScreen current = m_uiSystem->getCurrentScreen();
    if (gameScreenEndsRun(current))
    {
        Logger::info("Game screen is Exiting: closing the game");
        m_isRunning = false;
        return;
    }
    if (const auto next = gameScreenAutoIntent(current))
    {
        m_uiSystem->applyIntent(*next);
    }
}

bool Engine::isEditorEditing() const
{
    return m_editor && m_editor->getMode() == EditorMode::EDIT;
}

bool Engine::bakeActiveSceneAcoustics()
{
    ReverbSystem* reverb = m_systemRegistry.getSystem<ReverbSystem>();
    if (reverb == nullptr)
    {
        Logger::error("Bake acoustics: no ReverbSystem registered.");
        return false;
    }
    Scene* scene = m_sceneManager->getActiveScene();
    if (scene == nullptr)
    {
        Logger::error("Bake acoustics: no active scene.");
        return false;
    }

    const AcousticBakeResult result = reverb->bakeAcoustics(*scene);
    if (result.ok && result.upToDate)
    {
        Logger::info("Bake acoustics: the sidecar already matches the scene ("
            + std::to_string(result.probes.size()) + " probe IR(s)); nothing rewritten.");
    }
    else if (result.ok)
    {
        Logger::info("Bake acoustics: wrote " + std::to_string(result.probes.size())
            + " probe IR(s) from " + std::to_string(result.facets.size())
            + " facet(s).");
    }
    else
    {
        Logger::error("Bake acoustics: nothing written (see prior logs — the scene "
            "needs an on-disk path, static geometry, and acoustic probes).");
    }
    return result.ok;
}

void Engine::openFrameLog()
{
    if (m_frameLogPath.empty())
    {
        return;
    }
    const auto glText = [](GLenum name)
    {
        const GLubyte* text = glGetString(name);
        return text ? std::string(reinterpret_cast<const char*>(text)) : std::string("unknown");
    };
    GLint glMajor = 0;
    GLint glMinor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &glMajor);
    glGetIntegerv(GL_MINOR_VERSION, &glMinor);

    const std::time_t now = std::time(nullptr);
    char started[32] = "";
    std::strftime(started, sizeof(started), "%Y-%m-%dT%H:%M:%SZ", std::gmtime(&now));

    FrameLedgerRunInfo info;
    std::random_device random;
    info.runId = "vestige-" + std::to_string(static_cast<long long>(now)) + "-"
                 + std::to_string(random() % 100000);
    info.toolVersion = VESTIGE_ENGINE_VERSION;
    info.buildType = buildStampType();
    info.commit = buildStampCommit();
    info.dirty = buildStampDirty();
    info.renderer = glText(GL_RENDERER);
    info.device = frameLedgerDeviceName(info.renderer);
    info.driver = glText(GL_VENDOR) + " " + glText(GL_VERSION);
    info.api = "opengl-" + std::to_string(glMajor) + "." + std::to_string(glMinor);
    // A stand-in until the first frame has been drawn: see checkFrameSize().
    info.size.width = m_window->getWidth();
    info.size.height = m_window->getHeight();
    info.vsync = m_window->isVsyncEnabled();
    const char* backends = std::getenv("WLR_BACKENDS");
    info.display = (backends && std::strcmp(backends, "headless") == 0) ? "headless" : "onscreen";
    info.scene = m_frameLogScene;
    info.tier = frameLedgerTier(m_settings.display);
    info.startedUtc = started;
#ifdef _WIN32
    info.os = "windows";
#else
    info.os = "linux";
#endif

    // The load fields need the end of the run, so open() keeps room for them
    // and shutdown() writes the finished header.
    m_frameLogInfo = info;
    if (m_frameLedgerLog.open(m_frameLogPath, info.runId, frameLedgerHeaderJson(info),
                              FRAME_LEDGER_HEADER_RESERVE))
    {
        Logger::info("Frame log opened: " + m_frameLogPath);
        m_machineLoad.beginRun(glText(GL_VENDOR) + " " + info.renderer);
    }
    else
    {
        Logger::warning("Failed to open frame log: " + m_frameLogPath);
    }
}

void Engine::checkFrameSize()
{
    const double nowSec = m_timer->getFrameStartSeconds();
    if (m_firstFrameSec < 0.0)
    {
        m_firstFrameSec = nowSec;
    }
    const bool opening = isWindowOpening(nowSec - m_firstFrameSec, m_openingFrames);
    if (opening)
    {
        ++m_openingFrames;
    }

    const int width = m_window->getWidth();
    const int height = m_window->getHeight();
    if (!opening && m_askedWindowWidth > 0)
    {
        if (width != m_askedWindowWidth || height != m_askedWindowHeight)
        {
            Logger::warning("--window-size asked for " + std::to_string(m_askedWindowWidth) + "x"
                            + std::to_string(m_askedWindowHeight) + ", but the window is "
                            + std::to_string(width) + "x" + std::to_string(height));
        }
        m_askedWindowWidth = 0;
    }

    if (!m_frameLedgerLog.isOpen())
    {
        return;
    }
    m_frameSize.drawnWidth = m_renderer->getRenderWidth();
    m_frameSize.drawnHeight = m_renderer->getRenderHeight();
    m_frameSize.windowWidth = width;
    m_frameSize.windowHeight = height;
    if (recordFrameSize(m_frameLogInfo, m_frameSize, opening))
    {
        m_frameLedgerLog.rewriteHeader(frameLedgerHeaderJson(m_frameLogInfo));
    }
}

bool Engine::run()
{
    Logger::info("Entering main loop...");

    // Visual test mode: switch to play mode (full-screen blit) and disable FPC
    if (m_visualTestMode)
    {
        if (m_editor)
        {
            m_editor->setMode(EditorMode::PLAY);
            m_isCursorCaptured = true;
            m_inputManager->setCursorEnabled(false);
        }
        m_controller->setEnabled(false);
        m_visualTestRunner.start("Testing/visual_tests");
    }

    // Demo fly-through: same full-screen play view, camera driven by the path.
    if (m_demoFlythroughMode)
    {
        if (m_demoFlythrough.keyCount() == 0 && shownTerrain())
        {
            // Only the meadow brings a path of its own.
            const TerrainConfig& ground = m_terrain->getConfig();
            const glm::vec2 size(m_terrain->getWorldWidth(), m_terrain->getWorldDepth());
            m_demoFlythrough.addLoop(
                glm::vec2(ground.origin.x, ground.origin.z) + 0.5f * size,
                0.1f * std::min(size.x, size.y),
                [terrain = m_terrain](float x, float z) { return terrain->getHeight(x, z); });
        }
        if (m_demoFlythrough.keyCount() < 2)
        {
            Logger::warning("--demo-flythrough: this scene has no fly-through path; ignoring");
            m_demoFlythroughMode = false;
        }
        else
        {
            if (m_editor)
            {
                m_editor->setMode(EditorMode::PLAY);
                m_isCursorCaptured = true;
                m_inputManager->setCursorEnabled(false);
            }
            m_controller->setEnabled(false);
            Logger::info("Demo fly-through: "
                + std::to_string(m_demoFlythrough.totalSeconds()) + " s");

            // Offline capture: one frame = 1/30 s of simulated time, so the
            // written video is smooth however slowly each frame renders.
            if (!m_demoCaptureDir.empty())
            {
                std::error_code ec;
                std::filesystem::create_directories(m_demoCaptureDir, ec);
                if (ec)
                {
                    Logger::error("--demo-capture: cannot create " + m_demoCaptureDir
                                  + ": " + ec.message());
                    m_demoCaptureDir.clear();
                    m_isMissingDemoFrames = true;
                }
                else
                {
                    m_timer->setFixedStep(1.0 / DEMO_CAPTURE_FPS);
                    Logger::info("Demo capture: "
                        + std::to_string(DEMO_CAPTURE_FPS) + " fps fixed step, frames to "
                        + m_demoCaptureDir);
                }
            }
        }
    }

    openFrameLog();

    while (m_isRunning)
    {
        // Handle window close (X button) — route through FileMenu for unsaved
        // changes check instead of quitting immediately. A stop signal
        // (Ctrl-C, SIGTERM, Ctrl-Break) asks the same thing, once, and so does
        // Ctrl+Q in Play mode.
        const bool stopSignal = !m_stopSignalSeen && stopSignalReceived();
        m_stopSignalSeen = m_stopSignalSeen || stopSignal;
        const bool quitKey = m_editor && m_editor->takeQuitRequest();
        if (m_window->shouldClose() || stopSignal || quitKey)
        {
            // The WindowCloseEvent listener (initialize) asks the File menu, or
            // stops the loop when there is no editor; other systems may listen
            // too (C-172).
            glfwSetWindowShouldClose(m_window->getHandle(), GLFW_FALSE);
            m_eventBus.publish(WindowCloseEvent());
            if (!m_isRunning)
            {
                break;
            }
        }

        // Check if FileMenu confirmed quit (after modal or if scene was clean)
        if (m_editor && m_editor->getFileMenu().shouldQuit())
        {
            m_isRunning = false;
            break;
        }

        // 1. Timer — calculate delta time
        float deltaTime = m_timer->update();

        // Start the profiler's frame here, so the CPU work time includes the
        // job queue, input and editor tools, not only the systems and
        // rendering (3D_E-0789).
        m_profiler.beginFrame();

        // 1b. Job system — run work marshalled back to the main thread from
        // worker threads last frame, then reap completed fire-and-forget tasks
        // (MT2; docs/phases/phase_10_6_design.md §3.4).
        m_jobSystem.drainMainThreadQueue();
        tickUpdateStartup(deltaTime);

        // 2. Window — poll OS events
        m_secondsSinceMenuPress += deltaTime;  // before the events, which may hold one
        m_window->pollEvents();
        m_inputManager->pollGamepads();
        runHotkeysFromButtons();
        runMenuGamepad(deltaTime);

        // A screen asked the game to end, or to move on (Loading → Playing).
        tickGameScreens();

        // The world's share of this frame: nothing while a menu stops it.
        // Sound and the UI keep the real deltaTime.
        const float worldDelta = m_worldClock.tick(
            deltaTime,
            m_enableGameScreens && m_uiSystem ? m_uiSystem->getCurrentScreen() : GameScreen::None,
            m_physicsWorld);
        if (AudioSystem* audio = m_systemRegistry.getSystem<AudioSystem>())
        {
            audio->getAudioEngine().setWorldPaused(m_worldClock.isSuspended());
        }

        // Start ImGui frame early (so editor camera can read ImGui IO state).
        // A minimised window draws nothing further down, so it gets no frame.
        const bool isMinimised = m_window->getHeight() <= 0;
        if (m_editor)
        {
            m_editor->prepareFrame(isMinimised);
        }

        // 3. Resize render FBOs to match the target dimensions:
        // - Editor mode: match the viewport panel size (correct aspect ratio)
        // - Play mode: match the full window size
        bool editorActive = m_editor && m_editor->getMode() == EditorMode::EDIT;
        if (editorActive)
        {
            int vpW = 0;
            int vpH = 0;
            m_editor->getViewportSize(vpW, vpH);
            if (vpW > 0 && vpH > 0)
            {
                m_renderer->resizeRenderTarget(vpW, vpH);
            }
            m_frameSize.width = m_renderer->getRenderWidth();
            m_frameSize.height = m_renderer->getRenderHeight();
            m_frameSize.renderScale = 1.0;
        }
        else
        {
            // Play mode — render at configured play resolution (independent of window),
            // scaled by the user/preset render-scale (Tier 1 T1a: render the scene smaller
            // and let blitToScreen upscale to the window — the biggest FPS lever on a
            // GPU-bound weak part). See docs/phases/phase_10_tier1_render_scale_and_presets_design.md.
            int rw = m_editor ? m_editor->getPlayModeWidth() : m_window->getWidth();
            int rh = m_editor ? m_editor->getPlayModeHeight() : m_window->getHeight();
            // One factor scales both the scene+post chain and the water FBOs
            // coherently (§3.1): the water pass sizes them from the render target. renderScale is already clamped to [0.25, 2.0] at settings
            // load; re-clamp defensively. 1.0 rounds back to the exact size (a no-op).
            // Source the LIVE value from the settings editor's pending state — the
            // preset/slider mutate that copy at runtime; m_settings is only the
            // bootstrap snapshot and never updates after load. Fall back to it before
            // the editor is constructed (headless / early frames).
            const float renderScale = std::clamp(
                m_settingsEditor ? m_settingsEditor->pending().display.renderScale
                                 : m_settings.display.renderScale,
                0.25f, 2.0f);
            m_frameSize.width = rw;
            m_frameSize.height = rh;
            m_frameSize.renderScale = static_cast<double>(renderScale);
            rw = std::max(1, static_cast<int>(std::lround(static_cast<float>(rw) * renderScale)));
            rh = std::max(1, static_cast<int>(std::lround(static_cast<float>(rh) * renderScale)));
            m_renderer->resizeRenderTarget(rw, rh);
        }

        // 3a. Editor viewport interaction and camera update
        if (editorActive)
        {
            // Viewport click processing (uses previous frame's viewport bounds)
            m_editor->processViewportClick(
                m_renderer->getRenderWidth(), m_renderer->getRenderHeight(), shownTerrain());

            m_editor->updateEditorCamera(deltaTime);
            m_editor->applyEditorCamera(*m_camera);

            // 3b. The active brush or placement tool
            m_editor->processTools(*m_camera, m_sceneManager->getActiveScene(),
                                   shownTerrain(), deltaTime);
        }

        // 4. Scene — update entities and components (includes cloth simulation)
        {
            VESTIGE_PROFILE_SCOPE("SceneUpdate");
            m_sceneManager->update(worldDelta);
        }

        // 4b. Physics — step the Jolt simulation
        //
        // Phase 10.9 Slice 7 Ph1: the Jolt-physics path moves the
        // character controller's integration AND the breakable-
        // constraint check inside the fixed-step loop. Velocity is
        // computed once per frame from input (FirstPersonController's
        // computeDesiredVelocity ignores its deltaTime arg — pure input
        // state, no per-frame smoothing), then applied each substep.
        // The breakable check now divides each substep's lambda by
        // `fixedDt` rather than frame dt, so the impulse→force
        // conversion is exact regardless of how many substeps a frame
        // happens to run.
        if (m_physicsWorld.isInitialized())
        {
            VESTIGE_PROFILE_SCOPE("JoltPhysics");

            // A terrain edit (brush stroke, undo, panel) leaves the collider on
            // the old shape until the heights settle; then rebuild (3D_E-0780).
            if (m_terrain && m_terrain->isInitialized()
                && m_terrainColliderSync.shouldRebuild(m_terrain->getHeightRevision()))
            {
                createTerrainCollider();
            }

            // Painting changes what the terrain is made of, not its shape:
            // re-tag its body once a stroke settles.
            if (m_terrain && m_terrain->isInitialized())
            {
                m_terrainSurfaceTag.update(m_physicsWorld, m_terrainBodyId,
                                           m_terrain->getSplatRevision(),
                                           [this]() { return m_terrain->getSplatTotals(); });
            }

            if (Scene* scene = m_sceneManager->getActiveScene())
            {
                syncPhysicsToScene(*scene);
            }

            // Pre-compute look + velocity once per frame for the
            // physics-controller path. Done before the Jolt step so
            // input is settled when the callback fires.
            glm::vec3 desiredVelocity(0.0f);
            const bool useJoltCharacter = isPhysicsWalkerDriving();
            if (useJoltCharacter)
            {
                m_controller->processLookOnly(deltaTime);
                desiredVelocity = m_controller->computeDesiredVelocity(deltaTime);
            }

            m_physicsWorld.update(worldDelta,
                [this, useJoltCharacter, desiredVelocity](float fixedDt)
                {
                    if (useJoltCharacter)
                    {
                        m_physicsCharController->update(fixedDt, desiredVelocity);
                    }
                    m_physicsWorld.checkBreakableConstraints(fixedDt);
                });

            if (useJoltCharacter)
            {
                m_camera->setPosition(m_physicsCharController->getEyePosition());
            }
        }

        // 4c. Domain systems — update all active domain systems
        {
            VESTIGE_PROFILE_SCOPE("DomainSystems");
            m_systemRegistry.updateAll(worldDelta, deltaTime);
        }
        m_audioDeviceQuestion.update(deltaTime);

        // 4c'. 2D runtime (3D_E-1053): platformer controller + 2D camera
        //      follow. Play mode only; the editor viewport shows the pose
        //      the author set. A scene with no 2D entities costs one walk.
        if (!(m_editor && m_editor->getMode() == EditorMode::EDIT)
            && !m_worldClock.isSuspended())
        {
            VESTIGE_PROFILE_SCOPE("Scene2D");
            if (Scene* scene2D = m_sceneManager->getActiveScene())
            {
                CharacterControl2DInput in2D;
                // The same rebindable verbs the first-person controller reads.
                const bool left  = m_inputManager->isActionDown(m_inputActionMap, MovementActions::Left);
                const bool right = m_inputManager->isActionDown(m_inputActionMap, MovementActions::Right);
                in2D.inputX = (right ? 1.0f : 0.0f) - (left ? 1.0f : 0.0f);
                // Up the screen is the way forward for a ship seen from above.
                const bool ahead = m_inputManager->isActionDown(m_inputActionMap, MovementActions::Forward);
                const bool back  = m_inputManager->isActionDown(m_inputActionMap, MovementActions::Backward);
                in2D.inputY = (ahead ? 1.0f : 0.0f) - (back ? 1.0f : 0.0f);
                in2D.jumpHeld = m_inputManager->isActionDown(m_inputActionMap, MovementActions::Up);
                in2D.wantsJump = in2D.jumpHeld && !m_wasJump2DHeld;
                m_wasJump2DHeld = in2D.jumpHeld;
                const int pictureHeight = std::max(m_renderer->getRenderHeight(), 1);
                stepScene2D(*scene2D, m_physics2DSystem, in2D, deltaTime,
                            static_cast<float>(m_renderer->getRenderWidth())
                                / static_cast<float>(pictureHeight));
            }
        }

        // 4d. Accessibility stores — tick the caption queue so captions
        //     count down against real frame dt (UISystem draws them), and
        //     push photosensitive safe-mode state into the renderer each
        //     frame so the bloom composite reads a fresh value after any
        //     Settings toggle.
        {
            VESTIGE_PROFILE_SCOPE("AccessibilityTick");
            m_subtitleQueue.tick(worldDelta);
            if (m_renderer)
            {
                m_renderer->setPhotosensitive(m_photosensitiveEnabled,
                                              m_photosensitiveLimits);
            }
        }

        // 4d. Play looks through the scene's active camera. After the scene and
        //     the physics walker have moved, before the player moves the view.
        //     The visual tests and the fly-through set the view themselves.
        if (!editorActive && !m_visualTestMode && !m_demoFlythroughMode
            && m_playCamera.update(m_sceneManager->getActiveScene(), *m_camera)
            && isPhysicsWalkerDriving())
        {
            movePhysicsWalkerToCamera();
        }

        // 5. Controller — legacy AABB path (the Jolt-character path runs
        //    inside the fixed-step physics callback above; see Ph1).
        Scene* activeScene = m_sceneManager->getActiveScene();
        if (!isPhysicsWalkerDriving())
        {
            // Legacy AABB controller path: integrates at frame rate
            // because it doesn't talk to Jolt. A disabled controller reads
            // no colliders, so gather none for it (3D_E-1201).
            if (!m_controller->isEnabled())
            {
                m_colliders.clear();
            }
            else if (activeScene)
            {
                m_systemRegistry.getSystem<InteractionSystem>()->collectPlayerColliders(
                    *activeScene, m_controller->getPlayerBounds(), m_colliders);
            }
            else
            {
                m_colliders.clear();
            }
            if (m_foliageManager)
            {
                m_foliageManager->appendTreeTrunkColliders(m_colliders, kTreeTrunkRadius,
                                                           kTreeTrunkHeight);
            }
            m_controller->update(deltaTime, m_colliders);
        }

        // 5b. Demo fly-through overrides the camera last, after every other
        //     camera writer this frame. The frame still renders; the loop
        //     exits at the top of the next one.
        if (m_demoFlythroughMode && m_demoFlythrough.update(*m_camera, deltaTime))
        {
            Logger::info("Demo fly-through finished");
            m_isRunning = false;
        }

        // 5c. Reset the per-frame input deltas now that their only reader (the
        //     first-person controller's mouse look, on both movement paths)
        //     has run. Resetting right after pollEvents() zeroed the movement
        //     the poll had just gathered, so the controller read zero
        //     (lane-02 lead). Movement arriving from here to the next read,
        //     including any a platform delivers during buffer swap, counts.
        m_inputManager->update();

        // 6. Renderer — draw the frame
        if (isMinimised)
        {
            // Minimised: nothing to draw, no swap and no frame cap, so a bare
            // poll spun a CPU core at 100% (lane-02 lead). Sleep until an
            // event arrives, at most 0.1 s, so the loop still ticks.
            m_window->waitEvents(0.1);
            continue;  // Skip rendering when minimized
        }

        m_renderer->beginFrame();

        // Use render target dimensions for aspect ratio (matches viewport panel in editor mode,
        // or window dimensions in play mode)
        int renderW = m_renderer->getRenderWidth();
        int renderH = m_renderer->getRenderHeight();
        if (renderH <= 0) renderH = 1;
        float aspectRatio = static_cast<float>(renderW) / static_cast<float>(renderH);

        if (activeScene)
        {
            activeScene->collectRenderData(
                m_renderData,
                m_photosensitiveEnabled,
                m_photosensitiveLimits);

            if (m_drawsScatter)
            {
                m_systemRegistry.getSystem<VegetationSystem>()->collectScatter(
                    m_camera->getPosition(), m_renderData);
            }

            syncTerrainShadowCaster();

            // Sync foliage wind time for shadow pass (must match main foliage pass)
            m_renderer->setFoliageShadowTime(static_cast<float>(m_timer->getElapsedTime()
                - m_worldClock.getSuspendedSeconds()));

            // Same sync for the GPU grass (3D_E-0042): the shadow pass runs BEFORE the
            // visible pass, so the sway that bends a blade cannot be an argument to
            // GrassRenderer::render — both passes read these fields, as foliage and trees
            // already do with their own windDirection/windAmplitude.
            if (m_grassRenderer && m_environmentForces && m_camera)
            {
                const glm::vec3 grassWindDir = m_environmentForces->getBaseWindDirection();
                m_grassRenderer->windDir = glm::vec2(grassWindDir.x, grassWindDir.z);
                m_grassRenderer->windStrength =
                    m_environmentForces->getWindSpeed(m_camera->getPosition())
                    * windSwayScale(m_settingsEditor && m_settingsEditor->pending().accessibility.reducedMotion);
            }

            // Set caustics params if water exists (used by scene + terrain shaders)
            if (!m_renderData.waterSurfaces.empty())
            {
                const auto& waterMatrix = m_renderData.waterSurfaces[0].second;
                float waterY = waterMatrix[3][1];
                float waterX = waterMatrix[3][0];
                float waterZ = waterMatrix[3][2];
                float elapsed = static_cast<float>(m_timer->getElapsedTime()
                - m_worldClock.getSuspendedSeconds());

                // Get water surface dimensions for XZ bounds
                const auto& waterCfg = m_renderData.waterSurfaces[0].first->getConfig();
                glm::vec2 center(waterX, waterZ);
                glm::vec2 halfExtent(waterCfg.width * 0.5f, waterCfg.depth * 0.5f);

                // Quality tier: use per-surface config if set, else FormulaQualityManager
                int waterQuality = waterCfg.qualityTier;
                if (waterQuality == 0 && m_formulaQuality.hasCategoryOverride("water"))
                {
                    waterQuality = static_cast<int>(m_formulaQuality.getEffectiveTier("water"));
                }
                m_waterRenderer->setWaterQualityTier(waterQuality);

                CausticsParams caustics;
                caustics.enabled = waterCfg.causticsEnabled;
                caustics.waterY = waterY;
                caustics.time = elapsed;
                caustics.center = center;
                caustics.halfExtent = halfExtent;
                caustics.intensity = waterCfg.causticsIntensity;
                caustics.scale = waterCfg.causticsScale;
                caustics.quality = waterQuality;
                m_renderer->setCaustics(caustics);

                // Below the surface the whole view is seen through the water,
                // with the murk the surface shows from above (3D_E-0724).
                const bool underwater = isPointUnderwater(
                    m_camera->getPosition(), waterY, center, halfExtent);
                m_renderer->setUnderwater(underwater,
                                          waterAbsorptionCoefficients(waterCfg.turbidity),
                                          glm::vec3(waterCfg.deepColor));
            }
            else
            {
                m_renderer->setUnderwater(false);
                m_renderer->setCaustics(CausticsParams{});
            }
            m_terrainRenderer->setCaustics(m_renderer->getCaustics(),
                                           m_renderer->getCausticsTexture());

            // 3D_E-0044: renderScene now opens its own "Shadow" and "Scene" GPU
            // scopes internally (the shadow pass runs inside it, and GpuTimer cannot
            // nest), so there is deliberately no beginPass wrapper here. The two
            // scopes it emits sum to what the single "Scene" pass reported before.
            {
                VESTIGE_PROFILE_SCOPE("RenderScene");
                m_renderer->renderScene(m_renderData, *m_camera, aspectRatio);
            }

            // Every draw from here to endFrame() goes into the same target, so it takes
            // its projection from the renderer, never from the camera: only the
            // renderer's holds the TAA shift.

            // Render terrain (after opaques, before foliage/water)
            if (m_terrainEnabled && m_terrain->isInitialized())
            {
                m_profiler.getGpuTimer().beginPass("Terrain");
                m_terrainRenderer->render(*m_terrain, *m_camera, aspectRatio,
                                         m_renderer->getSceneProjection(), m_renderData,
                                         m_renderer->getCascadedShadowMap());
                m_profiler.getGpuTimer().endPass();
            }

            // Render foliage (after opaques, before water/particles)
            {
                const glm::mat4& viewProj = m_renderer->getSceneViewProjection();
                // Out-param form reuses m_scratchVisibleChunks' capacity. (AUDIT H9.)
                m_foliageManager->getVisibleChunks(viewProj, m_scratchVisibleChunks);
                auto& visibleChunks = m_scratchVisibleChunks;
                float elapsed = static_cast<float>(m_timer->getElapsedTime()
                - m_worldClock.getSuspendedSeconds());

                // Sync foliage wind with global environment
                m_foliageRenderer->windDirection = m_environmentForces->getBaseWindDirection();
                float envWindSpeed = m_environmentForces->getWindSpeed(m_camera->getPosition());
                const float swayScale = windSwayScale(m_settingsEditor && m_settingsEditor->pending().accessibility.reducedMotion);  // Reduced motion
                m_foliageRenderer->windAmplitude = 0.08f * std::max(0.2f, envWindSpeed) * swayScale;

                if (!visibleChunks.empty())
                {
                    // Pass shadow map and directional light to foliage + trees.
                    CascadedShadowMap* csm = m_renderer->getCascadedShadowMap();
                    const DirectionalLight* dirLight =
                        m_renderData.hasDirectionalLight ? &m_renderData.directionalLight : nullptr;

                    m_profiler.getGpuTimer().beginPass("Foliage");
                    // Grass draw distance is the quality-tier knob (3D_E-0038 B3):
                    // Low shortens the field to hold 60 FPS on weaker GPUs.
                    m_foliageRenderer->render(visibleChunks, *m_camera, viewProj, elapsed,
                                             m_foliageRenderer->renderDistance, csm, dirLight);
                    m_profiler.getGpuTimer().endPass();

                    // Trees — own GPU-timer pass so --profile-log has a "Tree"
                    // number to gate the ≤2 ms budget against (design §4.5).
                    // Wind synced from the shared environment like foliage.
                    m_profiler.getGpuTimer().beginPass("Tree");
                    m_treeRenderer->windDirection = m_environmentForces->getBaseWindDirection();
                    m_treeRenderer->windAmplitude = 0.15f * std::max(0.2f, envWindSpeed) * swayScale;
                    // T10: A2C soft leaf edges only work against a multisample target.
                    m_treeRenderer->msaaActive =
                        (m_renderer->getAntiAliasMode() == AntiAliasMode::MSAA_4X);
                    m_treeRenderer->render(visibleChunks, *m_camera, viewProj, elapsed,
                                           csm, dirLight);
                    m_profiler.getGpuTimer().endPass();
                }

                // GPU grass field (meadow_gpu_grass_design). G2: the real terrain-gated
                // clumped field, built once at meadow finalize (buildField) and drawn
                // per-chunk here, independent of the billboard-foliage chunk list.
                if (m_grassRenderer && m_grassRenderer->hasField())
                {
                    m_profiler.getGpuTimer().beginPass("Grass");
                    // Re-fetch light + shadow map (the foliage block's locals are scoped to
                    // its !visibleChunks.empty() branch above). The shared wind was sampled
                    // into m_grassRenderer->windDir/windStrength before the render call, so
                    // the shadow pass bends each blade exactly as this pass does.
                    CascadedShadowMap* grassCsm = m_renderer->getCascadedShadowMap();
                    const DirectionalLight* grassLight =
                        m_renderData.hasDirectionalLight ? &m_renderData.directionalLight : nullptr;
                    m_grassRenderer->render(viewProj, m_camera->getViewMatrix(),
                                            m_camera->getPosition(), elapsed,
                                            grassLight, grassCsm);
                    m_profiler.getGpuTimer().endPass();
                    // G3 drawn-chunk instrument (§10): confirm frustum + distance cull are
                    // actually trimming the 256-chunk field. Low-volume: visual-test only.
                    if (m_visualTestMode)
                    {
                        Logger::info("Grass LOD: drew "
                            + std::to_string(m_grassRenderer->drawnChunkCount()) + "/"
                            + std::to_string(m_grassRenderer->chunkCount()) + " chunks ("
                            + std::to_string(m_grassRenderer->bladeCount()) + " blades total)");
                    }
                }
            }

            // Render water surfaces (after opaques, before particles)
            if (!m_renderData.waterSurfaces.empty())
            {
                // Reuse vector across frames to avoid per-frame heap allocation
                static std::vector<WaterRenderItem> waterItems;
                waterItems.clear();
                waterItems.reserve(m_renderData.waterSurfaces.size());
                for (const auto& [comp, matrix] : m_renderData.waterSurfaces)
                {
                    // Sample the shared wind at each surface so wind-driven water
                    // (the meadow pond) can gate its ripples on it — flat mirror in
                    // calm air, ripples only when windy. Calm (0) if no atmosphere.
                    const float windSpeed = m_environmentForces
                        ? m_environmentForces->getWindSpeed(glm::vec3(matrix[3]))
                        : 0.0f;
                    waterItems.push_back({comp, matrix, windSpeed});
                }

                // Use the first water surface's world Y as the clip plane height
                float waterY = waterItems[0].worldMatrix[3][1];

                // Get directional light info for specular highlights
                glm::vec3 lightDir(0.0f, -1.0f, 0.0f);
                glm::vec3 lightColor(1.0f);
                if (m_renderData.hasDirectionalLight)
                {
                    lightDir = m_renderData.directionalLight.direction;
                    lightColor = m_renderData.directionalLight.diffuse;
                }

                float elapsed = static_cast<float>(m_timer->getElapsedTime()
                - m_worldClock.getSuspendedSeconds());

                // 3D_E-0028: the refraction and reflection passes each re-render the
                // whole scene into an off-screen FBO, and until now both ran whenever
                // the scene merely *contained* water — not when any was on screen.
                // Measured on the meadow benchmark, uncapped: culling the pair takes
                // the frame from 13.92 to 12.32 ms (72.7 -> 82.6 FPS, +13.6%), so facing
                // away from the pond was paying for textures nothing sampled.
                // Cull the pair against the camera frustum. waterSurfaceWorldBounds is
                // deliberately conservative, so a surface is never culled while it can
                // still rasterise — which is what keeps the shader off a stale texture.
                const FrustumPlanes cameraPlanes =
                    extractFrustumPlanes(m_renderer->getSceneViewProjection());
                bool anyWaterVisible = false;
                for (const auto& item : waterItems)
                {
                    if (isAabbInFrustum(
                            waterSurfaceWorldBounds(item.component->getConfig(), item.worldMatrix),
                            cameraPlanes))
                    {
                        anyWaterVisible = true;
                        break;
                    }
                }

                // Gate instrument (mirrors the Grass LOD one above): the visual-test
                // viewpoints straddle the decision — pond_overview faces the water,
                // open_meadow faces away — so a --visual-test run shows the cull
                // actually firing rather than merely compiling. Visual-test only.
                if (m_visualTestMode)
                {
                    Logger::info(std::string("Water passes: ")
                        + (anyWaterVisible ? "rendered (surface in frustum)"
                                           : "SKIPPED (no surface in frustum)"));
                }

                if (anyWaterVisible)
                {
                    // 3D_E-0805: size the reflection target from the water surfaces'
                    // reflectionResolutionScale (the sharpest one wins — one FBO serves
                    // them all). It was a fixed quarter of the render target, which
                    // turned alpha-cutout leaf edges into 4-pixel stair-steps in the
                    // pond. Refraction stays a quarter: it is blurred by the water.
                    // 3D_E-0814: a re-render runs only if a visible surface wants it.
                    WaterPlanarPasses planarPasses;
                    for (const auto& item : waterItems)
                    {
                        planarPasses.add(item.component->getConfig());
                    }
                    const int targetW = m_renderer->getRenderWidth();
                    const int targetH = m_renderer->getRenderHeight();
                    const glm::ivec2 reflSize = waterReflectionTargetSize(targetW, targetH,
                                                                    planarPasses.reflectionScale);
                    // A failed resize frees both targets: skip the passes, and the
                    // water shader falls back to the cubemap (texture ids are 0).
                    const bool planarTargetsOk = m_waterFbo->resize(reflSize.x, reflSize.y,
                                       std::max(1, targetW / 4), std::max(1, targetH / 4));

                    // Save renderer view state (geometryOnly passes overwrite m_lastProjection etc.)
                    m_renderer->saveViewState();

                    // --- Refraction pass: render scene below water ---
                    if (planarPasses.refraction && planarTargetsOk)
                    {
                        VESTIGE_PROFILE_SCOPE("WaterRefraction");
                        // Flat GPU scope: renderScene's geometryOnly path opens none.
                        m_profiler.getGpuTimer().beginPass("WaterRefraction");
                        glm::vec4 refrClipPlane(0.0f, -1.0f, 0.0f, waterY + 0.1f);
                        glEnable(GL_CLIP_DISTANCE0);

                        m_waterFbo->bindRefraction();
                        m_renderer->renderScene(m_renderData, *m_camera, aspectRatio, refrClipPlane, true);

                        if (m_terrainEnabled && m_terrain->isInitialized())
                        {
                            m_terrainRenderer->setReducedDetail(true);
                            m_terrainRenderer->render(*m_terrain, *m_camera, aspectRatio,
                                                     m_renderer->getSceneProjection(), m_renderData,
                                                     m_renderer->getCascadedShadowMap(), refrClipPlane);
                            m_terrainRenderer->setReducedDetail(false);
                        }

                        glDisable(GL_CLIP_DISTANCE0);
                        m_profiler.getGpuTimer().endPass();
                    }

                    // --- Reflection pass: render scene above water with reflected camera ---
                    if (planarPasses.reflection && planarTargetsOk)
                    {
                        VESTIGE_PROFILE_SCOPE("WaterReflection");
                        m_profiler.getGpuTimer().beginPass("WaterReflection");
                        glm::vec4 reflClipPlane(0.0f, 1.0f, 0.0f, -waterY + 0.1f);

                        // Create reflected camera: mirror position and pitch around water plane
                        Camera reflectedCamera = *m_camera;
                        glm::vec3 camPos = m_camera->getPosition();
                        float reflectedY = 2.0f * waterY - camPos.y;
                        reflectedCamera.setPosition(glm::vec3(camPos.x, reflectedY, camPos.z));
                        reflectedCamera.setPitch(-m_camera->getPitch());

                        glEnable(GL_CLIP_DISTANCE0);

                        m_waterFbo->bindReflection();
                        m_renderer->renderScene(m_renderData, reflectedCamera, aspectRatio, reflClipPlane,
                                                true, glm::mat4(0.0f), glm::mat4(0.0f),
                                                /*isReflection=*/true);

                        if (m_terrainEnabled && m_terrain->isInitialized())
                        {
                            m_terrainRenderer->setReducedDetail(true);
                            m_terrainRenderer->render(*m_terrain, reflectedCamera, aspectRatio,
                                                     m_renderer->getSceneProjection(), m_renderData,
                                                     m_renderer->getCascadedShadowMap(), reflClipPlane);
                            m_terrainRenderer->setReducedDetail(false);
                        }

                        // Trees in the reflection (T5, 3D_E-0033): mirror the treeline into
                        // the pond with the reflected camera + clip plane. Cull against the
                        // reflected frustum — the main tree pass already consumed
                        // m_scratchVisibleChunks this frame, so reusing it here is safe.
                        // msaaActive off: the reflection FBO is single-sample, so leave
                        // A2C soft leaf edges to the main pass.
                        const glm::mat4& reflViewProj = m_renderer->getSceneViewProjection();
                        m_foliageManager->getVisibleChunks(reflViewProj, m_scratchVisibleChunks);
                        if (!m_scratchVisibleChunks.empty())
                        {
                            const DirectionalLight* reflDirLight =
                                m_renderData.hasDirectionalLight ? &m_renderData.directionalLight : nullptr;
                            m_treeRenderer->msaaActive = false;
                            m_treeRenderer->render(m_scratchVisibleChunks, reflectedCamera, reflViewProj,
                                                   elapsed, m_renderer->getCascadedShadowMap(),
                                                   reflDirLight, reflClipPlane);
                        }

                        glDisable(GL_CLIP_DISTANCE0);
                        m_profiler.getGpuTimer().endPass();
                    }

                    // Restore main scene FBO and view state after water passes
                    m_renderer->rebindSceneFbo();
                    m_renderer->restoreViewState();
                }

                // Get reflection/refraction textures from water FBOs
                GLuint reflTex = m_waterFbo->getReflectionTexture();
                GLuint refrTex = m_waterFbo->getRefractionTexture();
                GLuint refrDepthTex = m_waterFbo->getRefractionDepthTexture();
                GLuint skyboxTex = m_renderer->getSkyboxTextureId();

                m_profiler.getGpuTimer().beginPass("Water");
                m_waterRenderer->render(waterItems, *m_camera, aspectRatio,
                                       m_renderer->getSceneProjection(), elapsed, lightDir,
                                       lightColor, skyboxTex, reflTex, refrTex, refrDepthTex);
                m_profiler.getGpuTimer().endPass();
            }

            // Render particles (after scene transparent pass, before post-processing)
            if (!m_renderData.particleEmitters.empty())
            {
                m_profiler.getGpuTimer().beginPass("Particles");
                m_renderer->drawParticles(*m_particleRenderer, m_renderData, *m_camera);
                m_profiler.getGpuTimer().endPass();
            }
        }

        // 7. Resolve MSAA, post-process, composite to output FBO
        m_profiler.getGpuTimer().beginPass("PostProcess");
        m_renderer->endFrame(deltaTime);
        m_profiler.getGpuTimer().endPass();

        // 7a. 2D sprite + tilemap pass (3D_E-1053) onto the LDR output,
        //     after tonemap and before the UI. Only a scene with a
        //     Camera2D draws it.
        if (m_spriteSystem)
        {
            glm::mat4 viewProj2D(1.0f);
            if (Scene* scene2D = m_sceneManager->getActiveScene();
                scene2D && computeCamera2DViewProj(*scene2D, aspectRatio, viewProj2D))
            {
                m_profiler.getGpuTimer().beginPass("Sprites2D");
                m_renderer->bindOutputFbo();
                m_spriteSystem->render(viewProj2D);
                m_profiler.getGpuTimer().endPass();
            }
        }

        // 7b. Selection system: ID buffer picking and outline rendering
        if (editorActive)
        {
            // Process pending pick request (renders ID buffer on demand)
            if (m_editor->isPickRequested())
            {
                m_profiler.getGpuTimer().beginPass("Pick");
                m_renderer->renderIdBuffer(m_renderData, *m_camera, aspectRatio);
                m_profiler.getGpuTimer().endPass();
                int pickX = 0;
                int pickY = 0;
                m_editor->getPickCoords(pickX, pickY);
                uint32_t entityId = m_renderer->pickEntityAt(pickX, pickY);
                m_editor->handlePickResult(entityId);
                if (activeScene)
                {
                    m_editor->getSelection().retainExisting(*activeScene);
                }

                // Log the selection result
                if (entityId != 0 && activeScene)
                {
                    const Entity* picked = activeScene->findEntityById(entityId);
                    if (picked)
                    {
                        Logger::info("Selected: '" + picked->getName() + "' (ID " + std::to_string(entityId) + ")");
                    }
                }
                else if (entityId == 0)
                {
                    Logger::info("Selection cleared (clicked background)");
                }
            }

            // Finish a door/window or ruler click with this frame's picture
            if (m_editor->isToolPickPending() && activeScene)
            {
                m_profiler.getGpuTimer().beginPass("Pick");
                m_editor->resolveToolPick(*m_renderer, m_renderData, *m_camera, *activeScene);
                m_profiler.getGpuTimer().endPass();
            }

            // Process pending box-select request
            int bx0, by0, bx1, by1;
            if (m_editor->consumeBoxSelect(bx0, by0, bx1, by1))
            {
                m_profiler.getGpuTimer().beginPass("Pick");
                m_renderer->renderIdBuffer(m_renderData, *m_camera, aspectRatio);
                m_profiler.getGpuTimer().endPass();
                auto ids = m_renderer->pickEntitiesInRect(bx0, by0, bx1, by1);
                Selection& sel = m_editor->getSelection();
                sel.clearSelection();
                for (uint32_t id : ids)
                {
                    sel.addToSelection(id);
                }
                if (activeScene)
                {
                    sel.retainExisting(*activeScene);
                }
                Logger::info("Box selected " + std::to_string(sel.getSelectedIds().size()) +
                             " entities");
            }

            // Render selection outlines into the output FBO
            if (m_editor->getSelection().hasSelection())
            {
                m_renderer->renderSelectionOutline(
                    m_renderData, m_editor->getSelection().getSelectedIds(),
                    *m_camera, aspectRatio);
            }

            // 7c. Queue ground grid + light gizmos, then flush debug draw
            if (m_editor->isGridVisible())
            {
                // Ground-plane grid centered on camera XZ, snapped to 1m
                glm::vec3 camPos = m_camera->getPosition();
                float cx = std::floor(camPos.x);
                float cz = std::floor(camPos.z);
                const float halfExtent = 50.0f;  // 100m x 100m grid
                const glm::vec3 thinColor(0.15f, 0.15f, 0.15f);  // Dark neutral grey
                const glm::vec3 boldColor(0.30f, 0.30f, 0.30f);  // Brighter for 10m lines
                const float y = 0.03f;  // Well above ground to avoid z-fighting

                for (float x = cx - halfExtent; x <= cx + halfExtent; x += 1.0f)
                {
                    bool isBold = (static_cast<int>(std::round(x)) % 10 == 0);
                    const glm::vec3& color = isBold ? boldColor : thinColor;
                    DebugDraw::line(
                        glm::vec3(x, y, cz - halfExtent),
                        glm::vec3(x, y, cz + halfExtent), color);
                }
                for (float z = cz - halfExtent; z <= cz + halfExtent; z += 1.0f)
                {
                    bool isBold = (static_cast<int>(std::round(z)) % 10 == 0);
                    const glm::vec3& color = isBold ? boldColor : thinColor;
                    DebugDraw::line(
                        glm::vec3(cx - halfExtent, y, z),
                        glm::vec3(cx + halfExtent, y, z), color);
                }
            }
            if (activeScene)
            {
                drawLightGizmos(*activeScene, m_editor->getSelection(),
                                m_editor->isShowAllLightGizmos());
            }

            // Navmesh polygon overlay (editor toggle in the Navigation panel).
            if (m_editor->getNavigationPanel().isVisualizationEnabled())
            {
                if (auto* nav = m_systemRegistry.getSystem<NavigationSystem>();
                    nav && nav->hasNavMesh())
                {
                    const std::vector<glm::vec3>& segs = m_navOverlayCache.segments(
                        nav->getBuilder(), m_editor->getNavigationPanel().getOverlayLift());
                    const glm::vec3& color = m_editor->getNavigationPanel().getOverlayColor();
                    for (size_t i = 0; i + 1 < segs.size(); i += 2)
                    {
                        DebugDraw::line(segs[i], segs[i + 1], color);
                    }
                }
            }

            // Physics collider wireframes (View > Physics Colliders).
            m_physicsDebugDraw.setEnabled(m_editor->isShowPhysicsColliders());
            m_physicsDebugDraw.draw(m_physicsWorld);

            m_renderer->bindOutputFbo();
            glm::mat4 vp = m_camera->getProjectionMatrix(aspectRatio)
                         * m_camera->getViewMatrix();
            m_debugDraw.flush(vp, m_renderer->getResolvedDepthTexture());

            // 7d. Render brush preview circle (foliage brush)
            {
                BrushTool& brush = m_editor->getBrushTool();
                glm::vec3 hitPoint, hitNormal;
                if (brush.getHitPoint(hitPoint, hitNormal))
                {
                    bool isEraser = (brush.mode == BrushTool::Mode::ERASER);
                    m_editor->getBrushPreview().render(
                        hitPoint, hitNormal, brush.radius, vp, isEraser);
                }
            }

            // 7e. Render terrain brush preview circle
            {
                TerrainBrush& tBrush = m_editor->getTerrainBrush();
                glm::vec3 hitPoint, hitNormal;
                if (tBrush.getHitPoint(hitPoint, hitNormal))
                {
                    bool isEraser = (tBrush.mode == TerrainBrushMode::LOWER);
                    m_editor->getBrushPreview().render(
                        hitPoint, hitNormal, tBrush.radius, vp, isEraser);
                }
            }
        }

        // 8. Display the rendered frame
        if (editorActive)
        {
            // Editor mode: clear screen to dark grey, then ImGui draws the scene
            // inside the Viewport panel as a texture. No blit to screen.
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glViewport(0, 0, m_window->getWidth(), m_window->getHeight());
            glClearColor(0.08f, 0.08f, 0.10f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
            // The editor UI is GPU work too: the ImGui draw lists render in
            // m_editor->endFrame() below.
            m_profiler.getGpuTimer().beginPass("UI");
            m_editor->drawPanels(m_renderer.get(), activeScene, m_camera.get(),
                                 m_timer.get(), m_window.get());

            // Tools > Bake Global Illumination (3D_E-1062): size the SH probe
            // grid to the open scene, capture it, then bounce light through
            // it. Runs between frames; the next frame rebinds its own state.
            if (m_editor->consumeBakeGiRequest() && activeScene)
            {
                bakeGlobalIllumination(*activeScene);
            }

            // Slice 14.4: persist settings on the frame the first-run
            // wizard closes (edge-triggered). Saves only when the
            // onboarding state actually changed from opened → closed,
            // so the frame cost is zero in steady state.
            if (m_editor->consumeWizardJustClosed())
            {
                // One owner: SettingsEditor holds the live copy, so the update
                // answer and other applied settings are not overwritten with
                // the boot snapshot (3D_E-1051).
                SaveStatus ss = m_settingsEditor
                    ? m_settingsEditor->commitOnboarding(m_settings.onboarding,
                                                         Settings::defaultPath())
                    : m_settings.saveAtomic(Settings::defaultPath());
                if (ss != SaveStatus::Ok)
                {
                    Logger::warning(
                        "Settings: save after first-run wizard close failed.");
                }
            }

            m_editor->endFrame();
            m_profiler.getGpuTimer().endPass();
        }
        else
        {
            // Play mode: blit render FBO to screen (may scale if resolutions differ)
            m_profiler.getGpuTimer().beginPass("Blit");
            m_renderer->blitToScreen(m_window->getWidth(), m_window->getHeight());
            m_profiler.getGpuTimer().endPass();

            // In-game UI overlay, then the editor's (hidden-panel) ImGui frame.
            m_profiler.getGpuTimer().beginPass("UI");
            if (m_uiSystem && m_uiSystem->isActive())
            {
                m_uiSystem->renderUI(m_window->getWidth(), m_window->getHeight());
            }

            if (m_editor)
            {
                m_editor->drawPanels(nullptr, nullptr, nullptr,
                                     m_timer.get(), m_window.get());
                m_editor->endFrame();
            }
            m_profiler.getGpuTimer().endPass();
        }

        // The window's picture is complete here, in Edit and in Play.
        saveAskedScreenshot();

        // 8.5. Visual test runner — capture screenshots at predefined viewpoints
        if (m_visualTestMode)
        {
            if (m_visualTestRunner.update(*m_camera, *m_renderer,
                                           m_window->getWidth(), m_window->getHeight(),
                                           m_timer->getFps(), m_timer->getDeltaTime()))
            {
                m_isRunning = false;
                break;
            }
        }

        // 8.6. Demo capture — save the finished frame before it is presented.
        if (!m_demoCaptureDir.empty())
        {
            char name[32];
            std::snprintf(name, sizeof(name), "frame_%05d.png", m_demoCaptureFrame++);
            if (!FrameDiagnostics::savePng(
                    (std::filesystem::path(m_demoCaptureDir) / name).string(),
                    m_window->getWidth(), m_window->getHeight()))
            {
                m_isMissingDemoFrames = true;
            }
        }

        // 9. Window — swap buffers (flushes GPU work, making query results available)
        m_profiler.getGpuTimer().markFrameEnd();
        m_profiler.getCpuProfiler().markWorkEnd();
        const bool logFrame = m_frameLedgerLog.isOpen();
        const double preSwapSec = logFrame ? m_timer->getRealTimeSeconds() : 0.0;
        m_window->swapBuffers();
        const double postSwapSec = logFrame ? m_timer->getRealTimeSeconds() : 0.0;

        // 10. Frame rate cap (busy-wait for target frame time if capped)
        m_timer->waitForFrameCap();

        // 11. End profiler frame (collect GPU results after swap ensures queries are complete)
        // Real frame time, not the fixed step of --demo-capture (3D_E-0791).
        const float realDeltaTime = m_timer->getRealDeltaTime();
        m_profiler.endFrame(realDeltaTime);

        // 12. Profiler CSV logging (throttles internally to ~1 Hz; no-op unless
        //     --profile-log opened it). Sampled after endFrame so GPU/CPU/mem
        //     results are from the just-completed frame.
        if (m_profileLog.isOpen())
        {
            m_profileElapsedSec += static_cast<double>(realDeltaTime);
            m_profileLog.sample(m_profiler, m_profileElapsedSec);
        }

        // 13. Per-frame run file (no-op unless --frame-log opened it).
        checkFrameSize();
        if (logFrame)
        {
            const double frameStartSec = m_timer->getFrameStartSeconds();
            m_frameLedgerLog.sample(m_profiler,
                                    {frameStartSec, (preSwapSec - frameStartSec) * 1000.0,
                                     (postSwapSec - preSwapSec) * 1000.0});
        }
    }

    // Before anything is torn down: the GPU drops to its idle clock within
    // moments of the last frame.
    if (m_frameLedgerLog.isOpen())
    {
        m_frameLogInfo.load = m_machineLoad.finish();
    }

    Logger::info("Main loop ended");

    if ((m_visualTestMode && m_visualTestRunner.isMissingPictures()) || m_isMissingDemoFrames)
    {
        Logger::error("Not every picture was saved, so this run failed");
        return false;
    }
    return true;
}

void Engine::toggleEditorMode()
{
    m_editor->toggleMode();
    bool isPlayMode = (m_editor->getMode() == EditorMode::PLAY);
    m_isCursorCaptured = isPlayMode;
    m_inputManager->setCursorEnabled(!isPlayMode);
    m_controller->setEnabled(isPlayMode);

    if (isPlayMode)
    {
        m_playCamera.update(m_sceneManager->getActiveScene(), *m_camera);
    }

    // The camera moved while the physics walker stood still.
    if (isPhysicsWalkerDriving())
    {
        movePhysicsWalkerToCamera();
    }

    // Back in Edit, the editor sees what the player saw last, unless Play
    // looked through a camera of the scene: then the editor keeps its own view.
    if (!isPlayMode && !m_playCamera.end(*m_camera) && m_editor->getEditorCamera())
    {
        m_editor->getEditorCamera()->syncFromCamera(*m_camera);
    }

    Logger::info(isPlayMode ? "Switched to PLAY mode" : "Switched to EDIT mode");
}

bool Engine::isPhysicsWalkerDriving() const
{
    return m_usePhysicsController && m_physicsCharController->isInitialized()
        && !isEditorEditing();
}

void Engine::movePhysicsWalkerToCamera()
{
    glm::vec3 feet = m_camera->getPosition();
    feet.y -= m_physicsCharController->getConfig().eyeHeight;
    m_physicsCharController->setPosition(feet);
}

void Engine::requestEditorQuit()
{
    if (m_editor->getMode() == EditorMode::PLAY)
    {
        toggleEditorMode();
    }
    m_editor->getFileMenu().requestQuit();
}

void Engine::shutdown()
{
    if (!m_isRunning && !m_window)
    {
        return;
    }

    Logger::info("Shutting down engine...");
    m_updateCleanup.reset();  // stops it; the next start finishes the work
    m_sceneEnvironmentReset.reset();

    // Save window position/size before destroying anything. A size asked for
    // with --window-size was for this run only. Without a settings editor the
    // start failed before the settings were read, and the file has to stay as
    // it is: it records the settings' size beside the window's.
    if (m_window && m_settingsEditor && !m_isWindowSizeFromCommandLine)
    {
        const DisplaySettings& display = m_settingsEditor->applied().display;
        m_window->saveWindowState(display.windowWidth, display.windowHeight);
    }

    // Clear foliage, tree + grass shadow pointers before destroying those renderers
    if (m_renderer)
    {
        m_renderer->setFoliageShadowCaster(nullptr, nullptr);
        m_renderer->setTreeShadowCaster(nullptr);
        m_renderer->setGrassShadowCaster(nullptr);
        m_renderer->setTerrainShadowCaster(nullptr, nullptr);
    }

    // Tear down the music player BEFORE the system registry. It borrows
    // AudioSystem's AudioEngine (engine.h m_musicPlayer), and its destructor
    // (clearAllLayers → unloadLayer) calls AudioEngine::isAvailable() +
    // alDeleteBuffers to release its AL voices. Resetting it here — while the
    // AudioEngine is still alive AND available — lets it clean up properly;
    // deferring to ~Engine, which runs AFTER clear() frees AudioSystem, was a
    // use-after-free. MusicSystem only borrows the player and never touches it
    // during shutdown (music_system.h shutdown() is a deliberate no-op), so
    // dropping it ahead of the registry is safe.
    m_musicPlayer.reset();

    // Shut down domain systems (handles terrain, foliage, water, particles, character controller)
    // Must happen before destroying the window (GL context).
    //
    // shutdownAll() invokes each system's shutdown() but does
    // NOT destroy the system instances — the unique_ptrs remain in the
    // registry. Without a follow-up clear(), the systems' destructors only
    // run during ~Engine member cleanup, AFTER m_renderer.reset() and
    // m_window.reset() below have freed the renderer + GL context.
    // clear() forces destruction here while those dependencies are alive.
    m_systemRegistry.shutdownAll();
    m_systemRegistry.clear();

    // Shut down remaining engine-owned subsystems
    m_profileLog.close();  // flushes the final partial interval, if any
    if (m_frameLedgerLog.isOpen())
    {
        // Hashed here, after the last frame, so it costs the run nothing.
        m_frameLogInfo.inputs = hashRunInputs(notedRunInputs(), m_assetPath);
    }
    m_frameLedgerLog.close(m_frameLogInfo.runId.empty()
                               ? std::string()
                               : frameLedgerHeaderJson(m_frameLogInfo));
    m_profiler.shutdown();
    m_physicsWorld.shutdown();
    m_debugDraw.cleanup();
    m_editor.reset();
    m_controller.reset();
    m_camera.reset();
    m_sceneManager.reset();
    m_resourceManager.reset();
    m_renderer.reset();
    m_inputManager.reset();
    m_timer.reset();
    m_window.reset();
    m_eventBus.clearAll();

    m_isRunning = false;
    Logger::info("Engine shutdown complete");
    Logger::closeLogFile();
}

void Engine::gatherStaticColliders(const Scene& scene, std::vector<AABB>& colliders,
                                   std::vector<BodyTag>& tags) const
{
    scene.collectColliders(colliders, tags);
    if (m_foliageManager)
    {
        m_foliageManager->appendTreeTrunkColliders(colliders, tags, kTreeTrunkRadius,
                                                   kTreeTrunkHeight);
    }
}

void Engine::syncPhysicsToScene(Scene& scene)
{
    // Rigid bodies and joints added in the editor get their Jolt bodies and
    // constraints here (3D_E-1054). Before the boxes are gathered, which
    // leaves out the entities that have a moving body.
    PhysicsSceneSync::step(scene, m_physicsWorld, &m_staticBodies);

    // Opening another scene, or adding, moving or deleting a blocking prop,
    // changes the static boxes; they are rebuilt once the edit settles
    // (3D_E-0796).
    gatherStaticColliders(scene, m_colliders, m_colliderTags);
    m_staticBodies.update(m_physicsWorld, m_colliders, m_colliderTags);
}

void Engine::createPhysicsStaticBodies()
{
    if (!m_physicsWorld.isInitialized())
    {
        return;
    }

    Scene* scene = m_sceneManager->getActiveScene();
    if (!scene)
    {
        return;
    }

    // One static Jolt box per scene collider, plus the tree trunks the legacy
    // controller gets each frame. The physics step keeps them in step with
    // later scene loads and prop edits (3D_E-0796).
    std::vector<AABB> colliders;
    std::vector<BodyTag> tags;
    gatherStaticColliders(*scene, colliders, tags);
    m_staticBodies.rebuild(m_physicsWorld, colliders, tags);
    const size_t count = m_staticBodies.bodies().size();

    // A ground plane at Y 0 for scenes with no terrain; where there is one,
    // createTerrainCollider adds the real surface later.
    const JPH::Ref<JPH::BoxShape> ground = new JPH::BoxShape(JPH::Vec3(500, 0.5f, 500));
    // Left untagged (Default) on purpose: it stands in for ground the scene does not have.
    m_physicsWorld.setStandInGround(
        m_physicsWorld.createStaticBody(ground.GetPtr(), glm::vec3(0, -0.5f, 0)));

    Logger::info("Physics: created " + std::to_string(count) +
                 " static bodies from scene + ground plane");
}

Terrain* Engine::shownTerrain() const
{
    return m_terrainEnabled && m_terrain && m_terrain->isInitialized() ? m_terrain : nullptr;
}

void Engine::syncTerrainShadowCaster()
{
    m_renderer->setTerrainShadowCaster(m_terrainCastsShadow ? m_terrainRenderer : nullptr,
                                       shownTerrain());
}

void Engine::createTerrainCollider()
{
    if (!m_physicsWorld.isInitialized() || !m_terrain || !m_terrain->isInitialized())
    {
        return;
    }

    // Replace any earlier collider. Marked built first, so a terrain that
    // cannot get one is not retried every frame.
    m_terrainColliderSync.markBuilt(m_terrain->getHeightRevision());
    m_physicsWorld.destroyBody(m_terrainBodyId);
    m_terrainBodyId = JPH::BodyID();

    const TerrainConfig& tcfg = m_terrain->getConfig();
    const int W = m_terrain->getWidth();
    const int D = m_terrain->getDepth();
    if (W != D)
    {
        // Jolt height fields are square; no Vestige terrain is otherwise yet.
        Logger::warning("Physics: terrain is " + std::to_string(W) + "x" +
                        std::to_string(D) + ", not square; no terrain collider");
        return;
    }

    TerrainHeightFieldDesc desc;
    desc.sampleCount = W;
    desc.origin = tcfg.origin;
    desc.spacingX = tcfg.spacingX;
    desc.spacingZ = tcfg.spacingZ;
    desc.heightScale = tcfg.heightScale;
    desc.heights01.resize(static_cast<size_t>(W) * static_cast<size_t>(D));
    for (int z = 0; z < D; ++z)
    {
        for (int x = 0; x < W; ++x)
        {
            desc.heights01[static_cast<size_t>(z) * static_cast<size_t>(W) +
                           static_cast<size_t>(x)] = m_terrain->getRawHeight(x, z);
        }
    }

    const JPH::ShapeRefC shape = createTerrainHeightFieldShape(desc);
    if (!shape)
    {
        return;
    }
    m_terrainBodyId = m_physicsWorld.createStaticBody(shape.GetPtr(), glm::vec3(0.0f));
    // One material for the whole collider: what most of the terrain is painted with.
    m_terrainSurfaceTag.tag(m_physicsWorld, m_terrainBodyId, m_terrain->getSplatRevision(),
                            m_terrain->getSplatTotals());
    Logger::info("Physics: created terrain collider (" + std::to_string(W) + "x" +
                 std::to_string(D) + " height field)");
}

void Engine::addStillsViewpoints(const std::function<float(float, float)>& groundHeight)
{
    for (const StillSpot& spot : m_stills)
    {
        glm::vec3 eye = spot.position;
        if (spot.aboveGround)
        {
            eye.y += groundHeight(eye.x, eye.z);
        }
        m_visualTestRunner.addViewpoint({spot.name, eye, spot.yaw, spot.pitch, 1, 0.0f});
    }
    Logger::info("Stills viewpoints registered: "
        + std::to_string(m_visualTestRunner.viewpointCount()));
}

void Engine::setupVisualTestViewpoints()
{
    // The meadow's ground is 3–7 m up and the heightmap does not exist yet at
    // this point (it is built in finalizeMeadowTerrain, after initializeAll).
    // Its terrain-relative viewpoints are therefore registered there; these
    // fixed-height Tabernacle viewpoints would sit buried under the meadow.
    if (m_meadowSceneActive)
    {
        return;
    }

    // No terrain here, so a "~h" spot sits h metres above y = 0.
    if (!m_stills.empty())
    {
        addStillsViewpoints([](float, float) { return 0.0f; });
        return;
    }

    // Tabernacle scene coordinates (must match setupTabernacleScene())
    const float C = 0.445f;
    const float tentL = 30.0f * C;              // 13.35m
    const float frontZ = tentL;                  // Tent entrance
    const float veilZ = 10.0f * C;              // 4.45m (Holy of Holies divider)
    const float courtMargin = 5.0f * C;
    const float courtL = 100.0f * C;            // 44.50m
    const float courtWestZ = 0.0f - courtMargin; // -2.225m
    const float courtEastZ = courtWestZ + courtL; // 42.275m
    const float altarZ = courtEastZ - 10.0f * C; // 37.825m

    const float eyeHeight = 1.7f;

    // 1. Outside the eastern gate — full panorama of the desert + courtyard entrance
    m_visualTestRunner.addViewpoint({"gate_exterior",
        glm::vec3(0.0f, 2.0f, courtEastZ + 5.0f), -90.0f, -5.0f, 8, 45.0f});

    // 2. Just inside the gate — looking at the Bronze Altar
    m_visualTestRunner.addViewpoint({"gate_interior",
        glm::vec3(0.0f, eyeHeight, courtEastZ - 2.0f), -90.0f, 0.0f, 8, 45.0f});

    // 3. Near the Bronze Altar — slightly offset to see it
    m_visualTestRunner.addViewpoint({"bronze_altar",
        glm::vec3(2.0f, eyeHeight, altarZ), -135.0f, -5.0f, 8, 45.0f});

    // 4. Courtyard centre — midway between altar and tent
    m_visualTestRunner.addViewpoint({"courtyard_centre",
        glm::vec3(0.0f, eyeHeight, (altarZ + frontZ) / 2.0f), -90.0f, 0.0f, 8, 45.0f});

    // 5. At the tent entrance — looking into the Holy Place
    m_visualTestRunner.addViewpoint({"tent_entrance",
        glm::vec3(0.0f, eyeHeight, frontZ - 0.5f), -90.0f, 0.0f, 8, 45.0f});

    // 6. Centre of the Holy Place — see Menorah, Table, Incense Altar
    m_visualTestRunner.addViewpoint({"holy_place",
        glm::vec3(0.0f, eyeHeight, (frontZ + veilZ) / 2.0f), -90.0f, 0.0f, 8, 45.0f});

    // 7. Near the Menorah (south wall) — looking across
    m_visualTestRunner.addViewpoint({"near_menorah",
        glm::vec3(-1.5f, eyeHeight, 9.0f), 0.0f, 0.0f, 8, 45.0f});

    // 8. Before the Veil — looking toward the Holy of Holies
    m_visualTestRunner.addViewpoint({"before_veil",
        glm::vec3(0.0f, eyeHeight, veilZ + 1.5f), -90.0f, 0.0f, 8, 45.0f});
}

void Engine::drawLightGizmos(Scene& scene, const Selection& selection,
                             bool showAll)
{
    // Helper lambda to draw gizmos for a single entity
    auto drawGizmosForEntity = [&](const Entity* entity, float brightness)
    {
        glm::vec3 worldPos = entity->getWorldPosition();

        // Directional light: five parallel arrows showing direction
        if (const auto* dirComp = entity->getComponent<DirectionalLightComponent>())
        {
            glm::vec3 color = dirComp->light.diffuse * brightness;
            glm::vec3 dir = glm::normalize(dirComp->light.direction);
            float arrowLen = 2.0f;
            float spacing = 0.3f;

            glm::vec3 up = (std::abs(glm::dot(dir, glm::vec3(0.0f, 1.0f, 0.0f))) > 0.99f)
                           ? glm::vec3(1.0f, 0.0f, 0.0f)
                           : glm::vec3(0.0f, 1.0f, 0.0f);
            glm::vec3 right = glm::normalize(glm::cross(dir, up));
            glm::vec3 fwd = glm::cross(right, dir);

            DebugDraw::arrow(worldPos, worldPos + dir * arrowLen, color);
            DebugDraw::arrow(worldPos + right * spacing,
                             worldPos + right * spacing + dir * arrowLen, color);
            DebugDraw::arrow(worldPos - right * spacing,
                             worldPos - right * spacing + dir * arrowLen, color);
            DebugDraw::arrow(worldPos + fwd * spacing,
                             worldPos + fwd * spacing + dir * arrowLen, color);
            DebugDraw::arrow(worldPos - fwd * spacing,
                             worldPos - fwd * spacing + dir * arrowLen, color);
        }

        // Point light: wireframe sphere at effective range
        if (const auto* ptComp = entity->getComponent<PointLightComponent>())
        {
            glm::vec3 color = ptComp->light.diffuse * brightness;
            float range = calculateLightRange(ptComp->light.constant,
                                              ptComp->light.linear,
                                              ptComp->light.quadratic);
            range = std::min(range, 200.0f);
            DebugDraw::wireSphere(worldPos, range, color);
        }

        // Spot light: cone wireframe
        if (const auto* spotComp = entity->getComponent<SpotLightComponent>())
        {
            glm::vec3 color = spotComp->light.diffuse * brightness;
            float range = calculateLightRange(spotComp->light.constant,
                                              spotComp->light.linear,
                                              spotComp->light.quadratic);
            range = std::min(range, 200.0f);

            float outerAngleDeg = glm::degrees(
                std::acos(std::clamp(spotComp->light.outerCutoff, -1.0f, 1.0f)));
            DebugDraw::cone(worldPos, spotComp->light.direction,
                            range, outerAngleDeg, color);

            float innerAngleDeg = glm::degrees(
                std::acos(std::clamp(spotComp->light.innerCutoff, -1.0f, 1.0f)));
            glm::vec3 dimColor = color * 0.4f;
            DebugDraw::cone(worldPos, spotComp->light.direction,
                            range, innerAngleDeg, dimColor, 4);
        }
    };

    // Draw dimmed gizmos for all lights when showAll is enabled
    if (showAll)
    {
        const auto& selectedIds = selection.getSelectedIds();
        scene.forEachEntity([&](Entity& entity)
        {
            // Most entities have no light: test that before searching the
            // selection (C-615).
            const bool hasLight = entity.hasComponent<DirectionalLightComponent>()
                               || entity.hasComponent<PointLightComponent>()
                               || entity.hasComponent<SpotLightComponent>();
            if (!hasLight)
            {
                return;
            }
            const bool isSelected = std::find(selectedIds.begin(), selectedIds.end(),
                                              entity.getId()) != selectedIds.end();
            if (!isSelected)
            {
                drawGizmosForEntity(&entity, 0.3f);
            }
        });
    }

    // Draw full-brightness gizmos for selected lights
    if (selection.hasSelection())
    {
        for (uint32_t id : selection.getSelectedIds())
        {
            const Entity* entity = scene.findEntityById(id);
            if (entity)
            {
                drawGizmosForEntity(entity, 1.0f);
            }
        }
    }
}

void Engine::setupDemoScene()
{
    Logger::info("Setting up meadow benchmark scene...");

    // --- Renderer configuration: bright outdoor meadow with HDRI sky ---
    // Skybox + IBL are on (the material demo disables them). The clear colour is
    // only the fallback shown if the HDRI fails to load.
    m_renderer->setSkyboxEnabled(true);
    m_renderer->setClearColor(glm::vec3(0.53f, 0.68f, 0.86f));
    m_renderer->setAutoExposure(false);
    m_renderer->setExposure(1.0f);
    m_renderer->setBloomEnabled(true);
    m_renderer->setBloomThreshold(1.1f);
    m_renderer->setBloomIntensity(0.10f);
    m_renderer->setSsaoEnabled(true);

    // CC0 1K HDRI (Poly Haven, partly cloudy midday, sky only — 3D_E-0034),
    // resolved against the asset root.
    m_renderer->loadSkyboxHDRI(
        AssetPath::resolve(m_assetPath, "hdri/kloofendal_48d_partly_cloudy_puresky_1k.hdr").string());

    Scene* scene = m_sceneManager->createScene("Meadow");
    // 3D_E-0730: createScene returns the existing scene when this runs again
    // (the first-run wizard can call it), so empty it and announce the refill
    // when this function returns.
    Scene::Replacement replacement(*scene);

    // --- Sun -----------------------------------------------------------------
    // One shadow-casting directional light from where the HDRI's sun is, so
    // shadows agree with the sky (CSM is already active). The direction to the
    // sun is the luminance-weighted centroid of the HDRI's brightest 0.05 %,
    // mapped through Skybox's equirect convention: (0.554, 0.742, 0.378),
    // 47.9 deg up, which the file name's "48d" confirms. Warm-white.
    Entity* sun = scene->createEntity("Sun");
    auto* dirLight = sun->addComponent<DirectionalLightComponent>();
    dirLight->light.direction = glm::vec3(-0.554f, -0.742f, -0.378f);
    dirLight->light.ambient = glm::vec3(0.20f, 0.22f, 0.26f);
    dirLight->light.diffuse = glm::vec3(3.61f, 3.46f, 3.14f);  // 3D_E-0808: 1.15, 1.10, 1.00 x PI; surfaces divide by PI
    dirLight->light.specular = glm::vec3(0.6f);

    // The rolling terrain and carved pond depend on the terrain heightmap, which
    // TerrainSystem only allocates + fills in initializeAll() — long AFTER this
    // scene-setup point. They (and later grass/props) are finalized in
    // finalizeMeadowTerrain(), called from the post-init block once
    // m_terrain->isInitialized() is true.
    m_meadowSceneActive = true;

    // Initial scene update to compute world matrices.
    scene->update(0.0f);

    Logger::info("Meadow base scene ready (HDRI sky + sun; terrain + pond finalize post-init)");
}

void Engine::rebuildMeadowAfterReplacement()
{
    // setupDemoScene replaced the scene, which emptied the terrain, foliage, trees
    // and grass (SceneEnvironmentReset). Start-up builds the meadow's ground, pond
    // and props after initializeAll; a second demo setup must do the same
    // (3D_E-1067, C-020). The biblical demo turned the terrain off: turn it back on.
    m_terrainEnabled = true;
    auto* terrainSystem = m_systemRegistry.getSystem<TerrainSystem>();
    if (!terrainSystem || !m_terrain)
    {
        return;
    }
    terrainSystem->buildDefaultField();
    if (m_terrain->isInitialized())
    {
        finalizeMeadowTerrain();
        createTerrainCollider();
    }
}

void Engine::finalizeMeadowTerrain()
{
    // Precondition (caller-checked): m_terrain->isInitialized() — TerrainSystem
    // has allocated + filled a default heightfield in initializeAll(), which we
    // now overwrite with the meadow shape. Runs with a live GL context.
    Logger::info("Finalizing meadow terrain + pond...");

    // TODO: revisit via Formula Workbench — the octave frequencies/amplitudes and
    // bowl geometry are art-directed (no reference dataset to fit against), so
    // they are hand-authored named values per project Rule 6.
    MeadowShape shape;
    shape.baseHeight01 = 0.14f;          // ~7 m base over the 50 m height scale
    shape.octaves = {                    // gentle rolling relief (fbm value noise)
        {1.3f, 0.045f},
        {2.7f, 0.025f},
        {5.5f, 0.012f},
    };
    shape.pondCenterGrid = {0.5f, 0.44f}; // world XZ ≈ (0, −15)
    shape.pondRadiusGrid = 0.11f;         // ~28 m bowl radius
    shape.bowlDepth01 = 0.09f;            // ~4.5 m dip at the centre

    Terrain& terrain = getTerrain();
    const int W = terrain.getWidth();
    const int D = terrain.getDepth();
    for (int z = 0; z < D; ++z)
    {
        for (int x = 0; x < W; ++x)
        {
            const float nx = static_cast<float>(x) / static_cast<float>(W - 1);
            const float nz = static_cast<float>(z) / static_cast<float>(D - 1);
            terrain.setRawHeight(x, z, meadowHeight01(nx, nz, shape));
        }
    }
    terrain.updateHeightmapRegion(0, 0, W, D);
    terrain.updateNormalMapRegion(0, 0, W, D);

    // Pond centre in world XZ (derived from the terrain config so the grid-space
    // pond aligns with the carved bowl).
    const TerrainConfig& tcfg = terrain.getConfig();
    const glm::vec2 pondCenterXZ = {
        tcfg.origin.x + shape.pondCenterGrid.x * static_cast<float>(W - 1) * tcfg.spacingX,
        tcfg.origin.z + shape.pondCenterGrid.y * static_cast<float>(D - 1) * tcfg.spacingZ,
    };

    // Physically-correct pond fill + footprint (design
    // phase_10_meadow_pond_physical_correctness). computePondFill ray-casts the
    // reshaped bowl for a CONTAINED water level (below the lowest rim) and the true
    // flood radius, so the water sheet fills the basin to a level contour instead
    // of floating as a fixed 14 m square. GL-free helper, sampled via getHeight.
    const float rRimWorld = shape.pondRadiusGrid * static_cast<float>(W - 1) * tcfg.spacingX;
    const float bowlFloorY = terrain.getHeight(pondCenterXZ.x, pondCenterXZ.y);
    // desiredDepth is the one art-directed value; the geometric knobs are derived
    // (design §8). TODO: revisit via Formula Workbench.
    // NOTE (project Rule 5): PondFillParams::minDepth OVERRIDES containment in a
    // degenerate basin (would trade INV-2 for a non-empty pond) — does not fire for
    // the authored bowl, but named here so the clamp is discoverable.
    PondFillParams pondParams;
    const PondFill pondFill = computePondFill(
        [&terrain](float wx, float wz) { return terrain.getHeight(wx, wz); },
        pondCenterXZ, rRimWorld, bowlFloorY, pondParams);
    const float waterLevelY = pondFill.waterLevelY;
    const float POND_SIZE = 2.0f * (pondFill.floodRadius + pondParams.edgePad);  // sheet extent (m)

    // Auto-texture (grass / rock / sand from slope + altitude) then blend sand
    // into the pond shore. Both edit only the splatmap.
    // Keep sand almost entirely UNDER the water. The default altitude-sand rule
    // paints sand wherever normalized height < 0.08, which covers the whole pond
    // bowl (floor ~0.05) — and the fbm noise (amp 0.12) spreads that bright sand
    // band well above the waterline (~0.08). That was the white square halo.
    // Drop the thresholds below the waterline and tighten the noise so grass
    // runs almost to the water.
    Terrain::AutoTextureConfig autoTex{};
    autoTex.altitudeSandEnd = 0.05f;   // was 0.08 — sand only on the submerged floor
    autoTex.altitudeSandStart = 0.0f;
    autoTex.noiseAmplitude = 0.05f;    // was 0.12 — tighter shore, less sand bleeding uphill
    // Realism C1 (3D_E-0038): scatter earthy soil patches across the flat field so
    // bare ground between grass reads as soil, not a mowed lawn. Opt-in on the
    // meadow only. TODO: revisit patch scale/amount via Formula Workbench.
    autoTex.dirtPatchAmount = 0.60f;    // up to 60% grass→dirt inside a patch
    autoTex.dirtPatchScale = 0.12f;     // ~patch size on the meadow's world scale
    autoTex.dirtPatchThreshold = 0.52f; // fbm clusters near 0.5 → ~a quarter of the field patches
    terrain.generateAutoTexture(autoTex);

    // A narrow brown *mud* waterline (dirt channel) that hugs the pond's natural
    // CONTOUR, not a straight-edged square: the damp band follows the height
    // contour at the waterline (design §3.4). Keyed to the terrain height vs the
    // water level, so it curves with the shoreline on every side.
    // TODO: revisit via Formula Workbench — blendWidth/strength are art-directed.
    Terrain::BankBlendConfig bankBlend{};
    bankBlend.bankChannel = 2;      // dirt (brown mud), not sand (near-white here)
    bankBlend.blendWidth = 4.0f;    // vertical band around the waterline (m)
    bankBlend.bankStrength = 0.5f;
    terrain.applyContourBankBlend(waterLevelY, pondCenterXZ,
                                  pondFill.floodRadius + bankBlend.blendWidth + 2.0f, bankBlend);
    terrain.updateSplatmapRegion(0, 0, W, D);

    // PBR ground materials (Phase 10 / 3D_E-0031). Replaces the flat-colour terrain
    // with real tiled grass/rock/dirt/sand (albedo + normal + AO/Rough/Height). A
    // git-ignored assets/textures/terrain_local/<file> override wins when present
    // (higher-res drop-in, mirrors the nature_local prop hook). Soft-fails to the
    // flat-colour path if any map is missing. Per-layer tiling is art-directed
    // (denser grass, coarser rock) — TODO: revisit via Formula Workbench if a
    // look-target dataset is captured.
    if (m_terrainRenderer)
    {
        auto groundPath = [this](const std::string& file)
        {
            return localOverridePath(m_assetPath, "textures/terrain", file);
        };
        std::array<TerrainLayerDesc, 4> groundLayers{{
            {groundPath("grass_albedo.jpg"), groundPath("grass_normal.png"),
             groundPath("grass_material.png"), 0.30f},   // layer 0 — grass (splat R)
            {groundPath("rock_albedo.jpg"),  groundPath("rock_normal.png"),
             groundPath("rock_material.png"),  0.12f},   // layer 1 — rock  (splat G)
            {groundPath("dirt_albedo.jpg"),  groundPath("dirt_normal.png"),
             groundPath("dirt_material.png"),  0.22f},   // layer 2 — dirt  (splat B)
            {groundPath("sand_albedo.jpg"),  groundPath("sand_normal.png"),
             groundPath("sand_material.png"),  0.25f},   // layer 3 — sand  (splat A)
        }};
        TerrainMaterialSet groundSet;
        if (groundSet.load(groundLayers))
        {
            m_terrainRenderer->setGroundMaterials(std::move(groundSet));
            Logger::info("Meadow: PBR ground materials active");
        }
    }
    terrain.buildQuadtree();
    // m_terrainEnabled stays true (its default) so the render loop draws it.

    // --- Pond ----------------------------------------------------------------
    // Water level + footprint were solved above by computePondFill: a level
    // surface contained below the lowest rim, filling the basin to its natural
    // contour (design phase_10_meadow_pond_physical_correctness).
    Scene* scene = m_sceneManager->getActiveScene();
    if (!scene)
    {
        Logger::warning("finalizeMeadowTerrain: no active scene — pond skipped");
        return;
    }

    Entity* pond = scene->createEntity("Pond");
    pond->transform.position = glm::vec3(pondCenterXZ.x, waterLevelY, pondCenterXZ.y);
    {
        auto* water = pond->addComponent<WaterSurfaceComponent>();
        auto& c = water->getConfig();
        c.width = POND_SIZE;
        c.depth = POND_SIZE;
        c.gridResolution = 128;
        c.numWaves = 3;
        c.waves[0] = {0.004f, 3.0f, 0.20f, 20.0f};
        c.waves[1] = {0.003f, 2.0f, 0.15f, 75.0f};
        c.waves[2] = {0.002f, 1.5f, 0.25f, 140.0f};
        // Silty green-brown, not sea-blue. deepColor is what the murk itself
        // looks like once the water column is thick enough to hide the bed;
        // turbidity (below) only sets how fast the water gets there, so the two
        // are tuned together against the pond_surface visual-test capture.
        // shallowColor is deliberately left near it but is INERT while
        // refraction is on: water.frag.glsl only reads it in the no-refraction
        // fallback branch.
        c.shallowColor = {0.16f, 0.30f, 0.16f, 0.85f};
        c.deepColor = {0.04f, 0.13f, 0.05f, 1.00f};
        // A meadow pond is standing water over a silt bed, not a swimming pool:
        // enough suspended matter to lose the bottom within a short depth and
        // read green-brown, while still mirroring the sky (user request).
        c.turbidity = 0.55f;
        c.reflectionMode = WaterReflectionMode::PLANAR;  // mirrors sky + trees
        // Half resolution: at the default quarter the mirrored leaf edges read as
        // coarse blocks (3D_E-0805).
        c.reflectionResolutionScale = 0.5f;
        c.causticsEnabled = true;
        // Still-unless-windy: the meadow runs at zero base wind, so the pond reads
        // as a flat mirror; ripples only appear if the wind is turned up (user directive).
        c.windDrivenAmplitude = true;
    }

    // --- Grass ----------------------------------------------------------------
    // The meadow grass is the GPU procedural blade field (built just below via
    // GrassRenderer::buildField) — real 3-D Bézier blades, not billboard cards.
    // The ground texture (C1) and the wildflowers (C3) stay on FoliageRenderer.

    // --- GPU grass field (meadow_gpu_grass_design) ---------------------------
    // The real 3-D clumped Bézier-blade field over the meadow, gated on the grass splat
    // layer + slope + the pond exclusion disc. Built once here (terrain + pond in scope);
    // the render loop draws it per chunk, shaded + wind-swayed (G4) at a quality tier (G5).
    GrassConfig grassCfg;                       // tall & wild defaults (§5.2a)
    grassCfg.exclusionCenter = pondCenterXZ;
    // No hard disc: floodRadius is the pond's LARGEST reach, so a disc that
    // clears the water everywhere left a bare strip wherever the shore is
    // nearer. The shore band follows the real waterline instead and grows
    // reed-like blades up to it (3D_E-0702).
    grassCfg.shoreRadius = pondFill.floodRadius + 4.0f;
    grassCfg.shoreWaterY = waterLevelY;
    // The field itself is built below, once the props have added their clearings.

    // --- Wildflowers (3D_E-0038 C3) ------------------------------------------
    // Clustered billboard wildflowers: real meadows grow flowers in species
    // patches (a lupine drift here, a daisy patch there), not an even sprinkle.
    // Three CC0 flower cards ride the unused foliage slots (types 1/2/3) via
    // setTypeTexture (B1 path); each cluster centre is one paintFoliage disc = one
    // species patch (design §4.3). Sparse accent colour, not a carpet.
    if (m_foliageRenderer && m_foliageManager)
    {
        const auto foliagePath = [this](const std::string& file)
        {
            return localOverridePath(m_assetPath, "textures/foliage", file);
        };
        constexpr uint32_t FL_YELLOW = 1, FL_PURPLE = 2, FL_WHITE = 3;
        m_foliageRenderer->setTypeTexture(FL_YELLOW, foliagePath("flower_yellow.png"));
        m_foliageRenderer->setTypeTexture(FL_PURPLE, foliagePath("flower_purple.png"));
        m_foliageRenderer->setTypeTexture(FL_WHITE,  foliagePath("flower_white.png"));

        FoliageTypeConfig flowerCfg;
        flowerCfg.name = "Wildflower";
        flowerCfg.minScale = 0.8f;
        flowerCfg.maxScale = 1.6f;
        flowerCfg.tintVariation = glm::vec3(0.05f, 0.05f, 0.05f);  // keep the species colour

        // Cluster centres: a coarse seeded jittered-grid over the field, pond
        // excluded (design §4.3 — the §7 test relies on this exclusion). Each
        // centre grows one single-species patch.
        constexpr float FLOWER_MARGIN = 6.0f;
        constexpr float FLOWER_SHORE_MARGIN = 1.5f;
        ScatterParams clusters;
        clusters.regionMin = {tcfg.origin.x + FLOWER_MARGIN, tcfg.origin.z + FLOWER_MARGIN};
        clusters.regionMax = {
            tcfg.origin.x + static_cast<float>(W - 1) * tcfg.spacingX - FLOWER_MARGIN,
            tcfg.origin.z + static_cast<float>(D - 1) * tcfg.spacingZ - FLOWER_MARGIN};
        clusters.cellSize = 15.0f;   // ~cluster spacing → a few dozen patches
        clusters.jitter = 0.9f;
        clusters.minDist = 0.0f;
        clusters.exclusionCenter = pondCenterXZ;
        clusters.exclusionRadius = pondFill.floodRadius + 4.0f;
        clusters.minScale = 1.0f;
        clusters.maxScale = 1.0f;
        const std::vector<ScatterPoint> centres = scatterProps(0xF10E12u, clusters);

        const uint32_t species[3] = {FL_YELLOW, FL_PURPLE, FL_WHITE};
        for (size_t i = 0; i < centres.size(); ++i)
        {
            const ScatterPoint& c = centres[i];
            const float cy = terrain.getHeight(c.x, c.z);
            if (cy < waterLevelY + FLOWER_SHORE_MARGIN)
            {
                continue;   // keep flowers off the damp shore
            }
            // One species per cluster (patchy drifts, not a mix), a small dense disc.
            m_foliageManager->paintFoliage(species[i % 3], glm::vec3(c.x, cy, c.z),
                /*radius=*/2.2f, /*density=*/1.0f, /*falloff=*/0.4f, flowerCfg);
        }
        Logger::info("Meadow wildflowers: " + std::to_string(centres.size())
            + " clusters painted");
    }

    // --- Props (slice 5) -----------------------------------------------------
    // Trees go to the TreeRenderer (LOLIPOP CC-BY LOD trees); rocks, bushes,
    // shore plants, lily pads and logs are Poly Haven CC0 models
    // (assets/models/nature/gameready/). Each model is loaded ONCE and
    // instantiated per scatter point (Model::instantiate reuses GPU data). scatterProps() gives deterministic jittered-grid
    // placement; ground props take their Y from the sampled terrain height so
    // they sit on the hills, lily pads sit on the water plane. propPath() checks
    // a git-ignored assets/models/nature_local/<file> first, so the maintainer
    // can drop in photoreal models without touching code (design §5.7).
    // TODO: revisit via Formula Workbench — scatter densities/scales are
    // art-directed (no reference dataset), hand-authored per project Rule 6.
    {
        const auto propPath = [this](const std::string& file)
        {
            return localOverridePath(m_assetPath, "models/nature", file);
        };

        // Load each distinct model once, then round-robin the variants across a
        // group's scatter points for cheap variety. onWater props sit on the
        // pond surface; the rest follow the terrain height.
        const auto scatterGroup = [&](const std::vector<std::string>& files,
                                      uint32_t seed, const ScatterParams& params,
                                      float yOffset, bool onWater,
                                      bool blocksMovement,
                                      SurfaceMaterial material = SurfaceMaterial::Default) -> int {
            std::vector<std::shared_ptr<Model>> models;
            for (const std::string& f : files)
            {
                if (auto m = m_resourceManager->loadModel(propPath(f)))
                {
                    models.push_back(m);
                }
                else
                {
                    Logger::warning("Meadow prop model missing: " + f);
                }
            }
            if (models.empty())
            {
                return 0;
            }
            int placed = 0;
            const std::vector<ScatterPoint> pts = scatterProps(seed, params);
            for (size_t i = 0; i < pts.size(); ++i)
            {
                const ScatterPoint& p = pts[i];
                const float baseY = onWater ? waterLevelY : terrain.getHeight(p.x, p.z);
                Entity* e = models[i % models.size()]->instantiate(*scene, nullptr, "Prop");
                e->transform.position = glm::vec3(p.x, baseY + yOffset, p.z);
                e->transform.rotation = glm::vec3(0.0f, p.yawDeg, 0.0f);
                e->transform.scale = glm::vec3(p.scale);
                if (!blocksMovement)
                {
                    setBlocksMovementRecursive(*e, false);
                }
                setSurfaceMaterialRecursive(*e, material);
                if (!onWater)
                {
                    const AABB bounds = models[i % models.size()]->getBounds();
                    grassCfg.clearings.push_back(grassClearingForProp(
                        {p.x, p.z}, p.yawDeg, p.scale, bounds.min, bounds.max));
                }
                ++placed;
            }
            return placed;
        };

        // Meadow world-XZ bounds (a margin in from the terrain border).
        constexpr float PROP_MARGIN = 6.0f;
        const glm::vec2 regionMin = {tcfg.origin.x + PROP_MARGIN,
                                     tcfg.origin.z + PROP_MARGIN};
        const glm::vec2 regionMax = {
            tcfg.origin.x + static_cast<float>(W - 1) * tcfg.spacingX - PROP_MARGIN,
            tcfg.origin.z + static_cast<float>(D - 1) * tcfg.spacingZ - PROP_MARGIN};
        const float pondClear = POND_SIZE * 0.5f + 10.0f;  // keep big props off the shore

        int propCount = 0;

        // Trees (3D_E-0033) — real artist LOD trees (LOLIPOP CC-BY packs) drawn
        // by TreeRenderer from FoliageManager chunks, replacing the old Kenney
        // glb props. A curated set of field species (medium/small) + hero species
        // (large landmark trees); speciesIndex indexes the renderer's table, hero
        // entries appended after the field entries (so hero placement offsets by
        // fieldSpecies — a bare i%heroSpecies would draw heroes as field trees).
        // Sparse = meadow, not forest; kept off the pond; the border row forms a
        // loose treeline that masks the blurry 1K-HDRI horizon.
        {
            const auto meshOf = [&](const MeadowTreeSpecies& s) -> std::string
            {
                return propPath(std::string("gameready/") + s.folder + "/" + s.stem
                                + "_lod0.gltf");
            };
            // A species whose model is missing is dropped on its own (3D_E-1045):
            // the rest still load and the meadow still gets its trees.
            const auto available = [&](const MeadowTreeSpecies& s)
            {
                if (std::filesystem::exists(meshOf(s)))
                {
                    return true;
                }
                Logger::warning(std::string("Meadow tree species missing, skipped: ") + s.stem);
                return false;
            };
            const auto treeCfg = [&](const MeadowTreeSpecies& s) -> TreeSpeciesConfig
            {
                TreeSpeciesConfig c;
                c.name = s.stem;
                const std::string dir = std::string("gameready/") + s.folder + "/" + s.stem;
                c.meshPath = propPath(dir + "_lod0.gltf");
                c.billboardTexturePath = propPath(dir + "_billboard.gltf");
                return c;
            };
            const auto toCfgs = [&](const std::vector<MeadowTreeSpecies>& species)
            {
                std::vector<TreeSpeciesConfig> out;
                for (const MeadowTreeSpecies& s : keepAvailableTreeSpecies(species, available))
                {
                    out.push_back(treeCfg(s));
                }
                return out;
            };

            const std::vector<TreeSpeciesConfig> fieldCfgs = toCfgs(meadowFieldTreeSpecies());
            const std::vector<TreeSpeciesConfig> heroCfgs = toCfgs(meadowHeroTreeSpecies());
            const uint32_t fieldSpecies = static_cast<uint32_t>(fieldCfgs.size());
            const uint32_t heroSpecies = static_cast<uint32_t>(heroCfgs.size());

            std::vector<TreeSpeciesConfig> allCfgs = fieldCfgs;
            allCfgs.insert(allCfgs.end(), heroCfgs.begin(), heroCfgs.end());
            m_treeRenderer->loadSpecies(allCfgs, *m_resourceManager);

            int treeCount = 0;
            if (!allCfgs.empty() && m_treeRenderer->getSpeciesCount() == allCfgs.size())
            {
                const auto placeSet = [&](uint32_t seed, const ScatterParams& params,
                                          uint32_t speciesBase, uint32_t speciesMod)
                {
                    if (speciesMod == 0)
                    {
                        return;  // every species of this set was missing
                    }
                    const std::vector<ScatterPoint> pts = scatterProps(seed, params);
                    for (size_t i = 0; i < pts.size(); ++i)
                    {
                        const ScatterPoint& p = pts[i];
                        TreeInstance inst;
                        inst.position = glm::vec3(p.x, terrain.getHeight(p.x, p.z), p.z);
                        inst.rotation = glm::radians(p.yawDeg);
                        inst.scale = p.scale;
                        inst.speciesIndex = speciesBase + static_cast<uint32_t>(i) % speciesMod;
                        m_foliageManager->placeTree(inst, 0.0f);
                        ++treeCount;
                    }
                };

                // Field trees (real-world-metre packs → smaller scale than Kenney).
                ScatterParams field;
                field.regionMin = regionMin;
                field.regionMax = regionMax;
                field.cellSize = 28.0f;
                field.jitter = 0.8f;
                field.minDist = 12.0f;
                field.exclusionCenter = pondCenterXZ;
                field.exclusionRadius = pondClear + 6.0f;
                field.minScale = 0.7f;
                field.maxScale = 1.2f;
                placeSet(0xA11CE01u, field, 0u, fieldSpecies);

                // Hero trees — a few large landmark trees, well spaced.
                ScatterParams hero;
                hero.regionMin = regionMin;
                hero.regionMax = regionMax;
                hero.cellSize = 60.0f;
                hero.jitter = 0.7f;
                hero.minDist = 40.0f;
                hero.exclusionCenter = pondCenterXZ;
                hero.exclusionRadius = pondClear + 10.0f;
                hero.minScale = 0.9f;
                hero.maxScale = 1.5f;
                placeSet(0x4E1D0A11u, hero, fieldSpecies, heroSpecies);
            }
            else
            {
                Logger::warning("Meadow tree species failed to load; trees skipped");
            }
            Logger::info("Meadow trees placed: " + std::to_string(treeCount));
        }

        // Rocks / boulders.
        ScatterParams rock;
        rock.regionMin = regionMin;
        rock.regionMax = regionMax;
        rock.cellSize = 34.0f;
        rock.jitter = 0.85f;
        rock.minDist = 12.0f;
        rock.exclusionCenter = pondCenterXZ;
        rock.exclusionRadius = pondClear;
        // Poly Haven CC0 photoscans (3D_E-0702), 2-3 m across at unit scale.
        rock.minScale = 0.35f;
        rock.maxScale = 0.9f;
        propCount += scatterGroup(
            {"gameready/rocks/rock_moss_set_01_rock01.gltf",
             "gameready/rocks/rock_moss_set_01_rock02.gltf",
             "gameready/rocks/rock_moss_set_01_rock03.gltf",
             "gameready/rocks/rock_moss_set_01_rock04.gltf",
             "gameready/rocks/rock_moss_set_01_rock05.gltf",
             "gameready/rocks/rock_moss_set_01_rock06.gltf",
             "gameready/rocks/boulder_01.gltf"},
            0x0B0DE5u, rock, 0.0f, false, /*blocksMovement=*/true, SurfaceMaterial::Stone);

        // Bushes — Poly Haven shrub_02 photoscans (3D_E-0702), about 0.6-1.7 m tall
        // as scattered, no taller than the GPU grass, so the clearing each prop
        // adds is what shows them (3D_E-0810). Wildflowers are the billboard
        // foliage painted above, not props.
        ScatterParams bush;
        bush.regionMin = regionMin;
        bush.regionMax = regionMax;
        bush.cellSize = 14.0f;
        bush.jitter = 0.9f;
        bush.minDist = 0.0f;
        bush.exclusionCenter = pondCenterXZ;
        bush.exclusionRadius = pondClear - 4.0f;
        bush.minScale = 0.5f;
        bush.maxScale = 1.0f;
        propCount += scatterGroup(
            {"gameready/plants/shrub_02_a.gltf", "gameready/plants/shrub_02_b.gltf",
             "gameready/plants/shrub_02_c.gltf", "gameready/plants/shrub_02_d.gltf"},
            0xF10E12u, bush, 0.0f, false, /*blocksMovement=*/false);

        // Small plants ringing the pond shore: an annulus from the waterline
        // outward, mixed in among the reed band of the GPU grass; further out the
        // ~1 m grass would hide plants this small.
        const float reedBox = pondFill.floodRadius + 4.0f;
        ScatterParams reed;
        reed.regionMin = {pondCenterXZ.x - reedBox, pondCenterXZ.y - reedBox};
        reed.regionMax = {pondCenterXZ.x + reedBox, pondCenterXZ.y + reedBox};
        reed.cellSize = 1.5f;
        reed.jitter = 0.9f;
        reed.minDist = 0.6f;
        reed.exclusionCenter = pondCenterXZ;
        reed.exclusionRadius = pondFill.floodRadius;  // the waterline
        // Poly Haven CC0 ground plants (3D_E-0702) at real size (5-45 cm).
        // The heavy dandelion variants (a, b: ~23k tris) are left out.
        reed.minScale = 1.0f;
        reed.maxScale = 1.6f;
        propCount += scatterGroup(
            {"gameready/plants/fern_02_a.gltf", "gameready/plants/fern_02_b.gltf",
             "gameready/plants/fern_02_c.gltf", "gameready/plants/fern_02_d.gltf",
             "gameready/plants/nettle_plant_tall_a.gltf",
             "gameready/plants/nettle_plant_tall_b.gltf",
             "gameready/plants/nettle_plant_medium_a.gltf",
             "gameready/plants/dandelion_01_c.gltf", "gameready/plants/dandelion_01_d.gltf",
             "gameready/plants/weed_plant_02_a.gltf", "gameready/plants/weed_plant_02_b.gltf",
             "gameready/plants/shrub_03_a.gltf", "gameready/plants/shrub_03_b.gltf",
             "gameready/plants/shrub_sorrel_01_d.gltf"},
            0x8EED50u, reed, 0.0f, false, /*blocksMovement=*/false);

        // Water-lily clusters floating on the water surface (inside the pond, no
        // exclusion disc). tools/asset_prep/make_water_lilies.py builds them
        // base-at-origin at real-world metres, about 1-1.7 m across, so the tiny +Y
        // offset only needs to clear z-fighting with the water plane (3D_E-0804).
        // Pads and flowering clumps scatter separately rather than round-robin
        // through one group: a pond reads wrong with a bloom on every pad, so
        // the pads go dense and the blooms stay occasional accents.
        // The scatter region is a SQUARE but the water is a disc, so the box is
        // inscribed in the flooded circle (half-side = r/sqrt(2), trimmed a
        // little more for the cluster's own radius). A box sized off POND_SIZE
        // — the sheet extent, which includes the dry edge pad — puts its corners
        // on the bank, and a water lily growing on dry grass is obvious once the
        // props are this visible.
        const float lilyBox = pondFill.floodRadius * 0.68f;
        ScatterParams lily;
        lily.regionMin = {pondCenterXZ.x - lilyBox, pondCenterXZ.y - lilyBox};
        lily.regionMax = {pondCenterXZ.x + lilyBox, pondCenterXZ.y + lilyBox};
        lily.cellSize = 2.2f;
        lily.jitter = 0.8f;
        lily.minDist = 1.5f;
        lily.minScale = 0.8f;
        lily.maxScale = 1.5f;
        propCount += scatterGroup(
            {"gameready/water/lily_pads_a.gltf", "gameready/water/lily_pads_b.gltf",
             "gameready/water/lily_pads_c.gltf"},
            0x111A0u, lily, 0.02f, true, /*blocksMovement=*/false);

        ScatterParams lilyBloom = lily;
        lilyBloom.cellSize = 6.0f;   // sparse — a few flowering clumps, not a field
        lilyBloom.minDist = 4.0f;
        lilyBloom.minScale = 0.9f;
        lilyBloom.maxScale = 1.25f;
        propCount += scatterGroup(
            {"gameready/water/lily_flowers_a.gltf", "gameready/water/lily_flowers_b.gltf"},
            0xB100Du, lilyBloom, 0.02f, true, /*blocksMovement=*/false);

        // A fallen log or two near the shore.
        const float logBox = POND_SIZE * 0.5f + 9.0f;
        ScatterParams logs;
        logs.regionMin = {pondCenterXZ.x - logBox, pondCenterXZ.y - logBox};
        logs.regionMax = {pondCenterXZ.x + logBox, pondCenterXZ.y + logBox};
        logs.cellSize = 12.0f;
        logs.jitter = 0.9f;
        logs.minDist = 8.0f;
        logs.exclusionCenter = pondCenterXZ;
        logs.exclusionRadius = POND_SIZE * 0.5f + 1.0f;
        logs.minScale = 0.9f;
        logs.maxScale = 1.4f;
        propCount += scatterGroup({"gameready/logs/dead_tree_trunk.gltf",
                                   "gameready/logs/tree_stump_01.gltf"}, 0x106u, logs, 0.0f, false, /*blocksMovement=*/true,
                                  SurfaceMaterial::Wood);

        Logger::info("Meadow props: " + std::to_string(propCount) + " instances placed");
    }

    if (m_grassRenderer)
    {
        m_grassRenderer->buildField(terrain, grassCfg);
    }

    // --- Camera vantage ------------------------------------------------------
    // The meadow raises the ground to ~3–7 m (base + rolling relief), but the
    // default camera eye is a fixed 1.7 m — which leaves it buried *under* the
    // terrain (you see the ground as a wall, grass floating above, and the
    // skybox's lower hemisphere below the terrain edge). The free editor camera
    // does no terrain collision, so we must place the eye ON the surface here.
    // Stand back from the pond on its +Z side, look −Z across the water, tilt
    // down slightly so the grassy ground and pond fill the lower frame.
    {
        const glm::vec2 eyeXZ = {pondCenterXZ.x, pondCenterXZ.y + 34.0f};
        const float eyeY = terrain.getHeight(eyeXZ.x, eyeXZ.y) + 1.7f;
        m_camera->setPosition(glm::vec3(eyeXZ.x, eyeY, eyeXZ.y));
        m_camera->setYaw(-90.0f);   // face −Z, toward the pond
        m_camera->setPitch(-9.0f);  // tilt down onto the ground + water
        if (m_editor && m_editor->getEditorCamera())
        {
            m_editor->getEditorCamera()->syncFromCamera(*m_camera);
        }
    }

    // --- Visual-test viewpoints (meadow-relative) ----------------------------
    // Registered here, not in setupVisualTestViewpoints(), because they sample
    // the terrain height that only exists now. Each eye sits 1.7 m above the
    // surface so the camera never clips into a hill. start() runs later.
    if (m_visualTestMode && !m_stills.empty())
    {
        addStillsViewpoints([&terrain](float x, float z) { return terrain.getHeight(x, z); });
    }
    else if (m_visualTestMode)
    {
        const auto eyeOnSurface = [&](float x, float z) {
            return glm::vec3(x, terrain.getHeight(x, z) + 1.7f, z);
        };
        const float px = pondCenterXZ.x;
        const float pz = pondCenterXZ.y;
        // Pond overview from the +Z side (matches the interactive vantage).
        m_visualTestRunner.addViewpoint({"pond_overview",
            eyeOnSurface(px, pz + 34.0f), -90.0f, -9.0f, 8, 45.0f});
        // Close to the shore, looking across the water.
        m_visualTestRunner.addViewpoint({"pond_shore",
            eyeOnSurface(px, pz + 12.0f), -90.0f, -4.0f, 8, 45.0f});
        // Pond surface, pitched down from above the reeds — the water-lily check
        // (T6). The eye-level viewpoints above cannot serve it: they sit inside
        // the ~1 m GPU grass and the pond is a ~4.5 m depression, so the water
        // never enters frame. This one is raised clear of the blades and aimed
        // down at the surface.
        m_visualTestRunner.addViewpoint({"pond_surface",
            glm::vec3(px, terrain.getHeight(px, pz + 11.0f) + 4.5f, pz + 11.0f),
            -90.0f, -28.0f, 1, 0.0f});
        // Out on the open meadow, away from the pond.
        m_visualTestRunner.addViewpoint({"open_meadow",
            eyeOnSurface(px + 45.0f, pz + 40.0f), -135.0f, -3.0f, 8, 45.0f});
        // G5 GPU-grass profile poses (single fixed capture each — reproducible for the
        // Grass-pass perf read + the base-density inspection, design §7). grass_dense is a
        // near-level grazing view (dense blade overlap flatters the field); grass_lookdown
        // is the downward-pitched worst case for the base-density read (thinning shows).
        m_visualTestRunner.addViewpoint({"grass_dense",
            eyeOnSurface(px + 25.0f, pz + 60.0f), -120.0f, -3.0f, 1, 0.0f});
        m_visualTestRunner.addViewpoint({"grass_lookdown",
            eyeOnSurface(px + 25.0f, pz + 60.0f), -120.0f, -45.0f, 1, 0.0f});
        Logger::info("Meadow visual-test viewpoints registered: "
            + std::to_string(m_visualTestRunner.viewpointCount()));
    }

    // --- Demo fly-through path (--demo-flythrough) --------------------------
    // Starts behind the interactive vantage, drifts down toward the pond,
    // circles its west and north shores with the water in view, then climbs
    // over the far shore (only to ~8 m: higher, the distance haze greys
    // the frame) and turns to look back across the pond and meadow. The whole
    // route stays inside the tree-free ring the scatter keeps around the pond
    // (field trees are excluded within pondClear + 6 m), so the camera never
    // flies through a canopy. Eyes sit ~3.5 m up: the GPU grass is ~1 m tall
    // and the pond is a ~4.5 m hollow, so eye height hides the water.
    // Heights are relative to the ground; the runtime clearance keeps the
    // spline out of hills between keys.
    if (m_demoFlythroughMode)
    {
        const float px = pondCenterXZ.x;
        const float pz = pondCenterXZ.y;
        const auto above = [&](float x, float z, float h) {
            return glm::vec3(x, terrain.getHeight(x, z) + h, z);
        };
        const glm::vec3 water(px, waterLevelY, pz);
        m_demoFlythrough.addKey(above(px, pz + 38.0f, 3.0f), water + glm::vec3(0.0f, 0.0f, -4.0f));
        m_demoFlythrough.addKey(above(px - 6.0f, pz + 22.0f, 3.5f), water + glm::vec3(-2.0f, 0.0f, -6.0f));
        m_demoFlythrough.addKey(above(px - 18.0f, pz + 10.0f, 3.5f), water + glm::vec3(2.0f, 0.0f, -2.0f));
        m_demoFlythrough.addKey(above(px - 24.0f, pz - 10.0f, 3.0f), water + glm::vec3(4.0f, 0.0f, -6.0f));
        m_demoFlythrough.addKey(above(px - 14.0f, pz - 28.0f, 4.0f), water + glm::vec3(6.0f, 0.0f, -2.0f));
        m_demoFlythrough.addKey(above(px + 8.0f, pz - 32.0f, 6.0f), water);
        m_demoFlythrough.addKey(above(px + 18.0f, pz - 24.0f, 8.0f), above(px - 20.0f, pz + 50.0f, 1.0f));
        m_demoFlythrough.setGroundClearance(
            [&terrain](float x, float z) { return terrain.getHeight(x, z); }, 1.6f);
        m_demoFlythrough.setStartHold(3.0f);
        m_demoFlythrough.setEndHold(2.0f);
        m_demoFlythrough.setSpeed(5.0f);
    }

    // --- Ambient soundscape (3D_E-0036) --------------------------------------
    // Three looping beds layered across the whole meadow: wind in the grass,
    // birdsong and insects. Each zone is centred on the terrain and its core
    // reaches the corners, so the beds play at full weight anywhere the camera
    // can go. Equal priorities mix rather than shadow (3D_E-S0016 INV-1). The
    // clips are CC0 field recordings from Freesound (ASSET_LICENSES.md).
    {
        const float extentX = static_cast<float>(W - 1) * tcfg.spacingX;
        const float extentZ = static_cast<float>(D - 1) * tcfg.spacingZ;
        const glm::vec2 centreXZ = {tcfg.origin.x + extentX * 0.5f,
                                    tcfg.origin.z + extentZ * 0.5f};
        const float coreRadius = 0.5f * std::sqrt(extentX * extentX + extentZ * extentZ);
        constexpr std::uint8_t DAWN  = 1u << static_cast<int>(TimeOfDayWindow::Dawn);
        constexpr std::uint8_t DAY   = 1u << static_cast<int>(TimeOfDayWindow::Day);
        constexpr std::uint8_t DUSK  = 1u << static_cast<int>(TimeOfDayWindow::Dusk);

        // TODO: revisit via Formula Workbench — bed levels are mixed by ear
        // (no reference data), hand-authored per project Rule 6.
        const auto addBed = [&](const char* name, const char* clip, float volume,
                                std::uint8_t windows)
        {
            Entity* e = scene->createEntity(name);
            e->transform.position = glm::vec3(
                centreXZ.x, terrain.getHeight(centreXZ.x, centreXZ.y), centreXZ.y);
            auto* amb = e->addComponent<AmbientZoneComponent>();
            amb->zone.clipPath = clip;
            amb->zone.coreRadius = coreRadius;
            amb->zone.falloffBand = 20.0f;
            amb->zone.maxVolume = volume;
            amb->windows = windows;
        };
        addBed("Ambience: wind", "audio/ambience/meadow_wind_loop.ogg",
               0.55f, kAllTimeOfDayWindows);
        addBed("Ambience: birdsong", "audio/ambience/meadow_birds_loop.ogg",
               0.6f, DAWN | DAY | DUSK);
        addBed("Ambience: insects", "audio/ambience/meadow_insects_loop.ogg",
               0.35f, DAY | DUSK);
    }

    scene->update(0.0f);

    Logger::info("Meadow terrain + pond ready: rolling hills + reflective pond");
}

void Engine::setupMaterialDemoScene()
{
    Logger::info("Setting up material-test demo scene...");

    // Renderer baseline for the material demo. The Tabernacle scene
    // overrides these values; keep them in sync when tuning either
    // scene. This demo draws on a solid sky-blue clear colour with no
    // skybox (the meadow scene's CC0 HDRI is not loaded here).
    m_renderer->setSkyboxEnabled(false);
    m_renderer->setClearColor(glm::vec3(0.53f, 0.68f, 0.86f));
    m_renderer->setAutoExposure(false);
    m_renderer->setExposure(1.0f);
    m_renderer->setBloomEnabled(true);
    m_renderer->setBloomThreshold(1.0f);
    m_renderer->setBloomIntensity(0.15f);
    m_renderer->setSsaoEnabled(true);

    Scene* scene = m_sceneManager->createScene("Demo");
    // 3D_E-0730: createScene returns the existing scene when this runs again
    // (the first-run wizard can call it), so empty it and announce the refill
    // when this function returns.
    Scene::Replacement replacement(*scene);

    // --- Create shared resources via ResourceManager ---
    auto cubeMesh = m_resourceManager->getCubeMesh();
    auto planeMesh = m_resourceManager->getPlaneMesh(30.0f);

    // --- PBR materials ---

    auto groundMat = m_resourceManager->createMaterial("ground");
    groundMat->setType(MaterialType::PBR);
    // Untextured grey ground — the original everytexture.com rock
    // textures are not redistributable in the public repo. A richer
    // ground material will land via the separate VestigeAssets repo
    // (see ASSET_LICENSES.md). Local maintainers retain the original
    // files (gitignored) and can re-enable a textured ground there.
    groundMat->setAlbedo(glm::vec3(0.55f, 0.52f, 0.50f));
    groundMat->setMetallic(0.0f);
    groundMat->setRoughness(0.9f);

    // Block 1 — Red Brick (left) — sealed/glazed brick with clearcoat
    auto redBrickMat = m_resourceManager->createMaterial("red_brick");
    redBrickMat->setType(MaterialType::PBR);
    redBrickMat->setAlbedo(glm::vec3(1.0f));
    redBrickMat->setMetallic(0.0f);
    redBrickMat->setRoughness(1.0f);
    redBrickMat->setClearcoat(0.5f);
    redBrickMat->setClearcoatRoughness(0.1f);
    redBrickMat->setDiffuseTexture(m_resourceManager->loadTexture("textures/red_brick_diff_2k.jpg"));
    redBrickMat->setNormalMap(m_resourceManager->loadTexture("textures/red_brick_nor_gl_2k.jpg", true));
    redBrickMat->setMetallicRoughnessTexture(
        m_resourceManager->loadTexture("textures/red_brick_rough_2k.jpg", true));
    redBrickMat->setUvScale(0.5f);

    // Block 2 — Gold (center)
    // The original Texturelabs metal diffuse is not redistributable; the
    // PBR metallic/roughness/albedo combination below renders convincingly
    // as gold on its own. A richer textured gold is queued for the
    // separate VestigeAssets repo (see ASSET_LICENSES.md).
    auto goldMat = m_resourceManager->createMaterial("gold");
    goldMat->setType(MaterialType::PBR);
    goldMat->setAlbedo(glm::vec3(1.4f, 1.1f, 0.5f));
    goldMat->setMetallic(1.0f);
    goldMat->setRoughness(0.25f);

    // Block 3 — Wood (right)
    // Switched from non-redistributable Texturelabs_Glass_120M to the
    // CC0 Poly Haven `plank_flooring_04` set already shipped in the repo.
    // Adds proper normal + roughness maps that the previous setup lacked.
    auto woodMat = m_resourceManager->createMaterial("wood");
    woodMat->setType(MaterialType::PBR);
    woodMat->setAlbedo(glm::vec3(1.0f));
    woodMat->setMetallic(0.0f);
    woodMat->setRoughness(0.9f);
    woodMat->setDiffuseTexture(m_resourceManager->loadTexture("textures/plank_flooring_04_diff_2k.jpg"));
    woodMat->setNormalMap(m_resourceManager->loadTexture("textures/plank_flooring_04_nor_gl_2k.jpg", true));
    woodMat->setMetallicRoughnessTexture(
        m_resourceManager->loadTexture("textures/plank_flooring_04_rough_2k.jpg", true));

    // Block 4 — Rough Brick (back)
    auto roughBrickMat = m_resourceManager->createMaterial("rough_brick");
    roughBrickMat->setType(MaterialType::PBR);
    roughBrickMat->setAlbedo(glm::vec3(1.0f));
    roughBrickMat->setMetallic(0.0f);
    roughBrickMat->setRoughness(0.9f);
    roughBrickMat->setDiffuseTexture(m_resourceManager->loadTexture("textures/brick_wall_005_diff_2k.jpg"));
    roughBrickMat->setNormalMap(m_resourceManager->loadTexture("textures/brick_wall_005_nor_gl_2k.jpg", true));

    // --- Height maps for POM ---

    // Ground height map removed alongside the everytexture rock textures
    // (see notes above). When the VestigeAssets repo ships a ground
    // material it can rewire setHeightMap() here.

    // Block 1 — embossed label "1" over red brick displacement
    auto redBrickHeightTex = std::make_shared<Texture>();
    if (redBrickHeightTex->loadFromFile(
            AssetPath::resolve(m_assetPath, "textures/red_brick_disp_2k.jpg").string(), true))
    {
        redBrickMat->setHeightMap(redBrickHeightTex);
        redBrickMat->setHeightScale(0.05f);
    }

    // Block 2 — normal map label "2" (generated from height map, visible from all angles)
    auto goldLabelNormal = Texture::generateNormalFromHeight(
        AssetPath::resolve(m_assetPath, "textures/label_2.png").string(), 12.0f);
    if (goldLabelNormal)
    {
        goldMat->setNormalMap(goldLabelNormal);
    }

    // Block 3 — normal map label "3" (generated from height map, visible from all angles)
    auto woodLabelNormal = Texture::generateNormalFromHeight(
        AssetPath::resolve(m_assetPath, "textures/label_3.png").string(), 12.0f);
    if (woodLabelNormal)
    {
        woodMat->setNormalMap(woodLabelNormal);
    }

    // Block 4 — brick wall displacement (deeper to show off self-shadowing)
    auto roughBrickHeightTex = std::make_shared<Texture>();
    if (roughBrickHeightTex->loadFromFile(
            AssetPath::resolve(m_assetPath, "textures/brick_wall_005_disp_2k.jpg").string(), true))
    {
        roughBrickMat->setHeightMap(roughBrickHeightTex);
        roughBrickMat->setHeightScale(0.08f);
    }

    // --- Ground ---
    Entity* ground = scene->createEntity("Ground");
    ground->transform.position = glm::vec3(0.0f, 0.02f, 0.0f);  // Slightly above terrain in flat zone
    auto* groundMR = ground->addComponent<MeshRenderer>(planeMesh, groundMat);
    // Ground only receives shadows, doesn't cast them (nothing is below it).
    // This prevents self-shadowing acne that causes visible cascade boundaries.
    groundMR->setCastsShadow(false);

    // --- Cubes ---
    Entity* redBrickCube = scene->createEntity("1 Red Brick");
    redBrickCube->transform.position = glm::vec3(-3.0f, 0.5f, -1.0f);
    redBrickCube->transform.rotation = glm::vec3(0.0f, 30.0f, 0.0f);
    auto* redBrickRenderer = redBrickCube->addComponent<MeshRenderer>(cubeMesh, redBrickMat);
    redBrickRenderer->setBounds(AABB::unitCube());

    Entity* goldCube = scene->createEntity("2 Gold");
    goldCube->transform.position = glm::vec3(0.0f, 0.5f, 0.0f);
    auto* goldRenderer = goldCube->addComponent<MeshRenderer>(cubeMesh, goldMat);
    goldRenderer->setBounds(AABB::unitCube());

    Entity* woodCube = scene->createEntity("3 Wood");
    woodCube->transform.position = glm::vec3(3.0f, 0.75f, -1.0f);
    woodCube->transform.scale = glm::vec3(1.0f, 1.5f, 1.0f);
    auto* woodRenderer = woodCube->addComponent<MeshRenderer>(cubeMesh, woodMat);
    woodRenderer->setBounds(AABB::unitCube());

    Entity* roughBrickCube = scene->createEntity("4 Rough Brick");
    roughBrickCube->transform.position = glm::vec3(0.0f, 1.0f, -5.0f);
    roughBrickCube->transform.scale = glm::vec3(2.0f, 2.0f, 2.0f);
    roughBrickCube->transform.rotation = glm::vec3(0.0f, 45.0f, 0.0f);
    auto* roughBrickRenderer = roughBrickCube->addComponent<MeshRenderer>(cubeMesh, roughBrickMat);
    roughBrickRenderer->setBounds(AABB::unitCube());

    // --- Glass cube (transparent) ---
    auto glassMat = m_resourceManager->createMaterial("glass");
    glassMat->setType(MaterialType::PBR);
    glassMat->setAlbedo(glm::vec3(0.4f, 0.6f, 0.9f));
    glassMat->setMetallic(0.0f);
    glassMat->setRoughness(0.1f);
    glassMat->setAlphaMode(AlphaMode::BLEND);
    glassMat->setBaseColorAlpha(0.3f);

    Entity* glassCube = scene->createEntity("5 Glass");
    glassCube->transform.position = glm::vec3(1.5f, 0.5f, 2.0f);
    glassCube->transform.rotation = glm::vec3(0.0f, 15.0f, 0.0f);
    auto* glassRenderer = glassCube->addComponent<MeshRenderer>(cubeMesh, glassMat);
    glassRenderer->setBounds(AABB::unitCube());

    // --- Emissive cube (lava glow) ---
    auto lavaMat = m_resourceManager->createMaterial("lava");
    lavaMat->setType(MaterialType::PBR);
    lavaMat->setAlbedo(glm::vec3(0.1f, 0.02f, 0.0f));
    lavaMat->setMetallic(0.0f);
    lavaMat->setRoughness(0.8f);
    lavaMat->setEmissive(glm::vec3(1.0f, 0.3f, 0.05f));
    lavaMat->setEmissiveStrength(5.0f);

    Entity* lavaCube = scene->createEntity("6 Lava");
    lavaCube->transform.position = glm::vec3(-1.5f, 0.35f, 2.5f);
    lavaCube->transform.scale = glm::vec3(0.7f);
    lavaCube->transform.rotation = glm::vec3(0.0f, 30.0f, 0.0f);
    auto* lavaRenderer = lavaCube->addComponent<MeshRenderer>(cubeMesh, lavaMat);
    lavaRenderer->setBounds(AABB::unitCube());

    // Emissive light component — auto-generates a point light from the emissive material
    auto* emissiveLC = lavaCube->addComponent<EmissiveLightComponent>();
    emissiveLC->lightRadius = 4.0f;
    emissiveLC->lightIntensity = 0.8f;

    // --- Lights ---
    Entity* sun = scene->createEntity("Sun");
    auto* dirLight = sun->addComponent<DirectionalLightComponent>();
    dirLight->light.direction = glm::vec3(-0.3f, -0.8f, -0.5f);
    dirLight->light.ambient = glm::vec3(0.15f, 0.15f, 0.18f);
    dirLight->light.diffuse = glm::vec3(1.8f, 1.7f, 1.5f);
    dirLight->light.specular = glm::vec3(1.0f);

    Entity* warmLight = scene->createEntity("Warm Light");
    warmLight->transform.position = glm::vec3(1.5f, 2.0f, 1.5f);
    auto* warmPL = warmLight->addComponent<PointLightComponent>();
    warmPL->light.ambient = glm::vec3(0.02f, 0.02f, 0.01f);
    warmPL->light.diffuse = glm::vec3(0.9f, 0.7f, 0.3f);
    warmPL->light.specular = glm::vec3(1.0f, 0.9f, 0.6f);
    warmPL->light.linear = 0.14f;
    warmPL->light.quadratic = 0.07f;
    warmPL->light.castsShadow = true;

    Entity* coolLight = scene->createEntity("Cool Light");
    coolLight->transform.position = glm::vec3(-2.0f, 2.5f, 2.0f);
    auto* coolPL = coolLight->addComponent<PointLightComponent>();
    coolPL->light.ambient = glm::vec3(0.01f, 0.01f, 0.02f);
    coolPL->light.diffuse = glm::vec3(0.3f, 0.5f, 0.9f);
    coolPL->light.specular = glm::vec3(0.5f, 0.7f, 1.0f);
    coolPL->light.linear = 0.14f;
    coolPL->light.quadratic = 0.07f;
    coolPL->light.castsShadow = true;

    // --- New primitive shapes (5B-1 test) ---
    auto sphereMesh = m_resourceManager->getSphereMesh();
    auto cylinderMesh = m_resourceManager->getCylinderMesh();
    auto coneMesh = m_resourceManager->getConeMesh();
    auto wedgeMesh = m_resourceManager->getWedgeMesh();

    auto primitiveMat = m_resourceManager->createMaterial("primitive_default");
    primitiveMat->setType(MaterialType::PBR);
    primitiveMat->setAlbedo(glm::vec3(0.7f));
    primitiveMat->setMetallic(0.0f);
    primitiveMat->setRoughness(0.5f);

    Entity* sphereEntity = scene->createEntity("7 Sphere");
    sphereEntity->transform.position = glm::vec3(-4.5f, 0.52f, 2.0f);
    auto* sphereMR = sphereEntity->addComponent<MeshRenderer>(sphereMesh, primitiveMat);
    sphereMR->setBounds(sphereMesh->getLocalBounds());

    Entity* cylinderEntity = scene->createEntity("8 Cylinder");
    cylinderEntity->transform.position = glm::vec3(-6.0f, 0.5f, 0.0f);
    auto* cylinderMR = cylinderEntity->addComponent<MeshRenderer>(cylinderMesh, primitiveMat);
    cylinderMR->setBounds(cylinderMesh->getLocalBounds());

    Entity* coneEntity = scene->createEntity("9 Cone");
    coneEntity->transform.position = glm::vec3(-6.0f, 0.5f, 2.0f);
    auto* coneMR = coneEntity->addComponent<MeshRenderer>(coneMesh, primitiveMat);
    coneMR->setBounds(coneMesh->getLocalBounds());

    Entity* wedgeEntity = scene->createEntity("10 Wedge");
    wedgeEntity->transform.position = glm::vec3(-4.5f, 0.5f, 4.0f);
    auto* wedgeMR = wedgeEntity->addComponent<MeshRenderer>(wedgeMesh, primitiveMat);
    wedgeMR->setBounds(wedgeMesh->getLocalBounds());

    // --- Optional glTF model loading ---
    auto testModel = m_resourceManager->loadModel("models/test_model.glb");
    if (testModel)
    {
        Entity* modelRoot = testModel->instantiate(*scene, nullptr, "TestModel");
        modelRoot->transform.position = glm::vec3(5.0f, 0.0f, -3.0f);
        Logger::info("Loaded glTF model: " + std::to_string(testModel->getMeshCount()) + " meshes");
    }

    // --- Animated glTF model (skeletal animation test) ---
    auto cesiumMan = m_resourceManager->loadModel("models/CesiumMan.glb");
    if (cesiumMan)
    {
        Entity* animRoot = cesiumMan->instantiate(*scene, nullptr, "CesiumMan");
        animRoot->transform.position = glm::vec3(-3.0f, 0.0f, 4.0f);
        animRoot->transform.scale = glm::vec3(2.0f);
    }

    // --- Hill with water basin ---
    // Outer hill ring (flattened cylinders arranged as a rim)
    auto hillMat = m_resourceManager->createMaterial("hill");
    hillMat->setType(MaterialType::PBR);
    hillMat->setAlbedo(glm::vec3(0.35f, 0.45f, 0.2f));  // Earthy green
    hillMat->setMetallic(0.0f);
    hillMat->setRoughness(0.95f);

    glm::vec3 hillCenter(5.0f, 0.0f, 4.0f);
    float hillRadius = 3.8f;
    float hillHeight = 0.6f;
    int rimSegments = 12;
    for (int i = 0; i < rimSegments; ++i)
    {
        float angle = static_cast<float>(i) * 2.0f * glm::pi<float>() / static_cast<float>(rimSegments);
        float x = hillCenter.x + hillRadius * std::cos(angle);
        float z = hillCenter.z + hillRadius * std::sin(angle);

        std::string name = "Hill Rim " + std::to_string(i);
        Entity* rim = scene->createEntity(name);
        rim->transform.position = glm::vec3(x, hillHeight * 0.5f, z);
        rim->transform.scale = glm::vec3(2.0f, hillHeight, 2.0f);
        rim->transform.rotation = glm::vec3(0.0f, -angle * 180.0f / glm::pi<float>(), 0.0f);
        auto* rimMR = rim->addComponent<MeshRenderer>(cubeMesh, hillMat);
        rimMR->setBounds(AABB::unitCube());
    }

    // Hill floor (flat disc under the water)
    auto basinMat = m_resourceManager->createMaterial("basin_floor");
    basinMat->setType(MaterialType::PBR);
    basinMat->setAlbedo(glm::vec3(0.25f, 0.2f, 0.15f));  // Dark muddy
    basinMat->setMetallic(0.0f);
    basinMat->setRoughness(1.0f);

    auto basinFloor = m_resourceManager->getPlaneMesh(6.0f);
    Entity* floor = scene->createEntity("Basin Floor");
    floor->transform.position = glm::vec3(hillCenter.x, 0.04f, hillCenter.z);
    auto* floorMR = floor->addComponent<MeshRenderer>(basinFloor, basinMat);
    floorMR->setCastsShadow(false);

    // Water surface sitting in the basin
    Entity* waterEntity = scene->createEntity("Water Pool");
    waterEntity->transform.position = glm::vec3(hillCenter.x, hillHeight * 0.65f, hillCenter.z);
    {
        auto* water = waterEntity->addComponent<WaterSurfaceComponent>();
        auto& wCfg = water->getConfig();
        wCfg.width = 5.5f;
        wCfg.depth = 5.5f;
        wCfg.gridResolution = 128;
        wCfg.numWaves = 3;
        wCfg.waves[0] = {0.005f, 3.0f, 0.2f, 10.0f};
        wCfg.waves[1] = {0.003f, 2.0f, 0.15f, 75.0f};
        wCfg.waves[2] = {0.002f, 1.5f, 0.25f, 140.0f};
        wCfg.shallowColor = {0.1f, 0.4f, 0.5f, 0.8f};
        wCfg.deepColor = {0.02f, 0.1f, 0.25f, 1.0f};
        wCfg.flowSpeed = 0.15f;
        wCfg.specularPower = 256.0f;
        wCfg.dudvStrength = 0.015f;
        wCfg.normalStrength = 0.8f;
    }

    addInteractionDemo(*scene, *m_resourceManager);
    addTalkingHeadDemo(*scene, *m_resourceManager);

    // --- Demo foliage (10K grass instances around the ground plane) ---
    {
        FoliageTypeConfig grassConfig;
        grassConfig.name = "Short Grass";
        grassConfig.minScale = 0.6f;
        grassConfig.maxScale = 1.3f;
        grassConfig.tintVariation = glm::vec3(0.12f, 0.15f, 0.05f);

        // Paint overlapping stamps across the ground plane for dense coverage
        const float groundHalf = 15.0f;  // Ground plane is 30m
        for (float x = -groundHalf + 1.0f; x < groundHalf - 1.0f; x += 3.0f)
        {
            for (float z = -groundHalf + 1.0f; z < groundHalf - 1.0f; z += 3.0f)
            {
                m_foliageManager->paintFoliage(
                    0, glm::vec3(x, 0.0f, z), 3.0f, 6.0f, 0.3f, grassConfig);
            }
        }
        // Clear grass around scene objects so it doesn't poke through
        struct Exclusion { glm::vec3 pos; float radius; };
        const Exclusion exclusions[] = {
            {{-3.0f, 0.0f, -1.0f}, 1.2f},   // Red Brick cube
            {{ 0.0f, 0.0f,  0.0f}, 1.2f},   // Gold cube
            {{ 3.0f, 0.0f, -1.0f}, 1.2f},   // Wood cube
            {{ 0.0f, 0.0f, -5.0f}, 2.2f},   // Rough Brick cube (2x scale)
            {{ 1.5f, 0.0f,  2.0f}, 1.2f},   // Glass cube
            {{-1.5f, 0.0f,  2.5f}, 1.0f},   // Lava cube
            {{-4.5f, 0.0f,  2.0f}, 0.8f},   // Sphere
            {{-6.0f, 0.0f,  0.0f}, 0.8f},   // Cylinder
            {{-6.0f, 0.0f,  2.0f}, 0.8f},   // Cone
            {{-4.5f, 0.0f,  4.0f}, 0.8f},   // Wedge
            {{ 5.0f, 0.0f, -3.0f}, 2.0f},   // glTF model
            {{ 5.0f, 0.0f,  4.0f}, 6.0f},   // Hill basin + water
            {{-10.2f, 0.0f, -9.8f}, 3.4f},  // Grab, throw and freeze station
            {{10.0f, 0.0f, -9.0f}, 1.6f},   // Talking head
        };
        for (const auto& ex : exclusions)
        {
            m_foliageManager->eraseAllFoliage(ex.pos, ex.radius);
        }

        Logger::info("Demo foliage: " + std::to_string(m_foliageManager->getTotalFoliageCount())
                     + " grass instances across " + std::to_string(m_foliageManager->getChunkCount()) + " chunks");
    }

    addBreakablesDemo(*scene, *m_resourceManager, *m_foliageManager);
    addCharactersDemo(*scene, *m_resourceManager, *m_foliageManager);
    addWalkerDemo(*scene, *m_resourceManager, *m_foliageManager);

    // Initial scene update to compute world matrices
    scene->update(0.0f);

    Logger::info("Demo scene ready: entities with components, 1 directional + 2 point lights + emissive lava + glass cube + foliage");
}

void Engine::setupStreetDemoScene(int peopleCount)
{
    Logger::info("Setting up the market street with " + std::to_string(peopleCount) + " people...");

    // The street brings its own ground.
    m_terrainEnabled = false;
    syncTerrainShadowCaster();
    m_renderer->setSkyboxEnabled(false);
    m_renderer->setClearColor(glm::vec3(0.53f, 0.68f, 0.86f));
    m_renderer->setAutoExposure(false);
    m_renderer->setExposure(1.0f);
    m_renderer->setBloomEnabled(true);
    m_renderer->setBloomThreshold(1.0f);
    m_renderer->setBloomIntensity(0.1f);
    m_renderer->setSsaoEnabled(true);

    Scene* scene = m_sceneManager->createScene("Street");
    Scene::Replacement replacement(*scene);
    buildStreetDemo(*scene, *m_resourceManager, peopleCount);
    addStreetFlythrough(m_demoFlythrough);
    scene->update(0.0f);  // world matrices

    if (!m_systemRegistry.getSystem<NavigationSystem>()->bakeNavMesh(*scene,
                                                                     streetNavMeshConfig()))
    {
        Logger::warning("The street has no navmesh: its people will stand still");
    }
}

void Engine::bakeGlobalIllumination(Scene& scene)
{
    auto* shGrid = m_renderer ? m_renderer->getSHProbeGrid() : nullptr;
    if (!shGrid)
    {
        Logger::warning("[GI] No SH probe grid on this renderer; nothing baked.");
        return;
    }
    // World matrices must be current before a bake. In Edit mode the scene must
    // not start playing: that would change its animators' clips and times.
    scene.update(0.0f, m_sceneManager->isEditing());
    auto renderData = scene.collectRenderData();
    AABB bounds;
    if (!sceneRenderBounds(renderData, bounds))
    {
        Logger::warning("[GI] The scene draws nothing; nothing to bake.");
        return;
    }
    const SHGridConfig config = makeSHGridConfigForBounds(bounds);
    if (!shGrid->initialize(config))
    {
        Logger::warning("[GI] Probe grid allocation failed; nothing baked.");
        return;
    }
    m_renderer->captureSHGrid(renderData, *m_camera, 1.0f, 32);

    RadiosityBaker radiosity;
    RadiosityConfig radConfig;
    radConfig.maxBounces = 3;
    radConfig.convergenceThreshold = 0.02f;
    m_renderer->setSHNormalBias(kSHNormalBiasMetres);
    radiosity.bake(*m_renderer, renderData, *m_camera, 1.0f, radConfig);
    Logger::info("[GI] Baked " + std::to_string(config.resolution.x * config.resolution.y
                 * config.resolution.z) + " probes.");
}

void Engine::setupTabernacleScene()
{
    Logger::info("Setting up Tabernacle scene...");

    // =========================================================================
    // Biblical Tabernacle / Tent of Meeting (Exodus 25-40)
    //
    // Dimensions (1 cubit = 0.445m, standard/common cubit):
    //   Tabernacle tent: 30 x 10 x 10 cubits = 13.35 x 4.45 x 4.45 m
    //   Holy Place:      20 x 10 x 10 cubits = 8.90 x 4.45 x 4.45 m
    //   Holy of Holies:  10 x 10 x 10 cubits = 4.45 x 4.45 x 4.45 m (perfect cube)
    //   Outer Court:     100 x 50 cubits     = 44.50 x 22.25 m
    //
    // Layout: Entrance faces East. Holy of Holies is at the West end.
    //   East -> entrance -> Holy Place -> veil -> Holy of Holies -> West
    //   Z-axis = East-West (entrance at +Z, back at -Z)
    //   X-axis = North-South
    // =========================================================================

    // --- Renderer configuration: outdoor desert scene ---
    m_terrainEnabled = false;
    syncTerrainShadowCaster();  // the light bakes below draw shadows
    m_renderer->setSkyboxEnabled(true);
    m_renderer->setClearColor(glm::vec3(0.53f, 0.68f, 0.86f));
    m_renderer->setAutoExposure(false);
    m_renderer->setExposure(3.0f);  // High: compensates for bright HDRI sky in tonemapper
    m_renderer->setBloomEnabled(true);
    m_renderer->setBloomThreshold(2.5f);   // High threshold: only bright specular highlights bloom
    m_renderer->setBloomIntensity(0.10f);  // Very subtle
    m_renderer->setSsaoEnabled(true);

    // Load desert HDRI skybox (Goegap Nature Reserve, South Africa — arid Namaqualand).
    // The `tabernacle/` asset directory is part of the separate biblical-project
    // repo (commercial Steam release) and is not present in fresh public clones
    // of the engine. Local maintainers retain it for development; the call below
    // will silently fail to load when the file is absent, leaving the previous
    // skybox state in place.
    m_renderer->loadSkyboxHDRI(AssetPath::resolve(m_assetPath, "textures/tabernacle/goegap_2k.hdr").string());

    Scene* scene = m_sceneManager->createScene("Tabernacle");
    // 3D_E-0730: createScene returns the existing scene when this runs again
    // (the first-run wizard can call it), so empty it and announce the refill
    // when this function returns.
    Scene::Replacement replacement(*scene);

    // --- Cubit conversion ---
    const float C = 0.445f;  // 1 cubit in meters (standard/common cubit)

    // --- Tent dimensions ---
    const float tentL = 30.0f * C;   // 13.35m length (Z)
    const float tentW = 10.0f * C;   // 4.45m width (X)
    const float tentH = 10.0f * C;   // 4.45m height (Y)
    const float wallThick = 0.40f;   // Wall/board thickness (thick enough for CSM shadow coverage)

    // Holy Place / Holy of Holies split
    const float holyPlaceL = 20.0f * C;    // 8.90m
    const float holyOfHoliesL = 10.0f * C; // 4.45m

    // Tent placement: back wall at Z=0, entrance at Z=tentL
    const float backZ = 0.0f;
    const float frontZ = tentL;
    const float veilZ = holyOfHoliesL;  // Divider between HoH and HP

    // --- Courtyard dimensions ---
    const float courtL = 100.0f * C;   // 44.50m (Z-axis)
    const float courtW = 50.0f * C;    // 22.25m (X-axis)
    const float fenceH = 5.0f * C;     // 2.225m curtain wall height
    const float courtMargin = 5.0f * C; // Space behind tent
    const float courtWestZ = backZ - courtMargin;
    const float courtEastZ = courtWestZ + courtL;
    const float courtCenterZ = (courtWestZ + courtEastZ) / 2.0f;
    const float gateW = 20.0f * C;       // 8.90m gate opening
    const float pillarSpacing = 5.0f * C; // 2.225m between courtyard pillars

    // --- Mesh primitives ---
    auto cubeMesh   = m_resourceManager->getCubeMesh();
    auto cylMesh    = m_resourceManager->getCylinderMesh(16);
    auto sphereMesh = m_resourceManager->getSphereMesh(16, 8);

    // --- Texture paths ---
    const std::string texBase = "textures/tabernacle/";

    // =====================================================================
    // MATERIALS
    // =====================================================================

    // Acacia wood (boards, pillars, furniture frames)
    auto woodMat = m_resourceManager->createMaterial("tab_acacia_wood");
    woodMat->setType(MaterialType::PBR);
    woodMat->setAlbedo(glm::vec3(1.0f));
    woodMat->setMetallic(0.0f);
    woodMat->setRoughness(0.98f);   // Unvarnished ancient acacia — very rough, no sheen
    woodMat->setDiffuseTexture(m_resourceManager->loadTexture(texBase + "brown_planks_09_diff.jpg"));
    woodMat->setNormalMap(m_resourceManager->loadTexture(texBase + "brown_planks_09_nor_gl.jpg", true));
    woodMat->setMetallicRoughnessTexture(m_resourceManager->loadTexture(texBase + "brown_planks_09_rough.jpg", true));
    woodMat->setDoubleSided(true);

    // Gold (overlays on Ark, Menorah, Incense Altar, Table)
    auto goldMat = m_resourceManager->createMaterial("tab_gold");
    goldMat->setType(MaterialType::PBR);
    goldMat->setAlbedo(glm::vec3(1.0f, 0.77f, 0.31f));  // Physically-based gold
    goldMat->setMetallic(1.0f);
    goldMat->setRoughness(0.50f);  // Beaten/hammered gold -- higher roughness shows normal map detail
    goldMat->setNormalMap(m_resourceManager->loadTexture(texBase + "hammered_gold_nor_gl.jpg", true));
    goldMat->setDoubleSided(true);

    // Bronze (altar, laver, pillar bases)
    auto bronzeMat = m_resourceManager->createMaterial("tab_bronze");
    bronzeMat->setType(MaterialType::PBR);
    bronzeMat->setAlbedo(glm::vec3(0.90f, 0.65f, 0.45f));  // Physically-based bronze
    bronzeMat->setMetallic(1.0f);
    bronzeMat->setRoughness(0.40f);
    bronzeMat->setNormalMap(m_resourceManager->loadTexture(texBase + "bronze_nor_gl.jpg", true));
    bronzeMat->setDoubleSided(true);

    // Silver (courtyard pillar caps, board sockets)
    auto silverMat = m_resourceManager->createMaterial("tab_silver");
    silverMat->setType(MaterialType::PBR);
    silverMat->setAlbedo(glm::vec3(0.95f, 0.93f, 0.88f));
    silverMat->setMetallic(1.0f);
    silverMat->setRoughness(0.30f);
    silverMat->setNormalMap(m_resourceManager->loadTexture(texBase + "silver_nor_gl.jpg", true));
    silverMat->setDoubleSided(true);

    // Linen curtains (inner tent curtains, slightly off-white)
    auto linenMat = m_resourceManager->createMaterial("tab_linen");
    linenMat->setType(MaterialType::PBR);
    linenMat->setAlbedo(glm::vec3(0.9f, 0.88f, 0.82f));
    linenMat->setMetallic(0.0f);
    linenMat->setRoughness(0.9f);
    linenMat->setDiffuseTexture(m_resourceManager->loadTexture(texBase + "rough_linen_diff.jpg"));
    linenMat->setNormalMap(m_resourceManager->loadTexture(texBase + "rough_linen_nor_gl.jpg", true));
    linenMat->setMetallicRoughnessTexture(m_resourceManager->loadTexture(texBase + "rough_linen_rough.jpg", true));
    linenMat->setUvScale(2.0f);
    linenMat->setDoubleSided(true);

    // Goat hair covering (dark, coarse)
    auto goatHairMat = m_resourceManager->createMaterial("tab_goat_hair");
    goatHairMat->setType(MaterialType::PBR);
    goatHairMat->setAlbedo(glm::vec3(0.25f, 0.22f, 0.18f));
    goatHairMat->setMetallic(0.0f);
    goatHairMat->setRoughness(0.95f);
    goatHairMat->setDiffuseTexture(m_resourceManager->loadTexture(texBase + "hessian_230_diff.jpg"));
    goatHairMat->setNormalMap(m_resourceManager->loadTexture(texBase + "hessian_230_nor_gl.jpg", true));
    goatHairMat->setMetallicRoughnessTexture(m_resourceManager->loadTexture(texBase + "hessian_230_rough.jpg", true));
    goatHairMat->setUvScale(3.0f);
    goatHairMat->setDoubleSided(true);

    // Ram skins dyed red (3rd covering layer)
    auto redLeatherMat = m_resourceManager->createMaterial("tab_red_leather");
    redLeatherMat->setType(MaterialType::PBR);
    redLeatherMat->setAlbedo(glm::vec3(0.7f, 0.15f, 0.1f));
    redLeatherMat->setMetallic(0.0f);
    redLeatherMat->setRoughness(0.75f);
    redLeatherMat->setDiffuseTexture(m_resourceManager->loadTexture(texBase + "red_leather_diff.jpg"));
    redLeatherMat->setNormalMap(m_resourceManager->loadTexture(texBase + "red_leather_nor_gl.jpg", true));
    redLeatherMat->setMetallicRoughnessTexture(m_resourceManager->loadTexture(texBase + "red_leather_rough.jpg", true));
    redLeatherMat->setUvScale(2.0f);
    redLeatherMat->setDoubleSided(true);

    // Tachash skins (4th/outermost covering layer)
    auto darkHideMat = m_resourceManager->createMaterial("tab_dark_hide");
    darkHideMat->setType(MaterialType::PBR);
    darkHideMat->setAlbedo(glm::vec3(0.25f, 0.22f, 0.20f));
    darkHideMat->setMetallic(0.0f);
    darkHideMat->setRoughness(0.9f);
    darkHideMat->setDiffuseTexture(m_resourceManager->loadTexture(texBase + "dark_hide_diff.jpg"));
    darkHideMat->setNormalMap(m_resourceManager->loadTexture(texBase + "dark_hide_nor_gl.jpg", true));
    darkHideMat->setMetallicRoughnessTexture(m_resourceManager->loadTexture(texBase + "dark_hide_rough.jpg", true));
    darkHideMat->setUvScale(2.0f);
    darkHideMat->setDoubleSided(true);

    // Sandy ground
    auto sandMat = m_resourceManager->createMaterial("tab_sand");
    sandMat->setType(MaterialType::PBR);
    sandMat->setAlbedo(glm::vec3(1.0f));
    sandMat->setMetallic(0.0f);
    sandMat->setRoughness(1.0f);  // Fully rough -- no specular hotspot on desert sand
    sandMat->setDiffuseTexture(m_resourceManager->loadTexture(texBase + "sandy_gravel_02_diff.jpg"));
    sandMat->setNormalMap(m_resourceManager->loadTexture(texBase + "sandy_gravel_02_nor_gl.jpg", true));
    // No metallicRoughness texture -- the rough.jpg has low-roughness areas that create
    // a camera-tracking specular highlight on the large flat ground plane
    sandMat->setStochasticTiling(true);
    sandMat->setUvScale(4.0f);
    sandMat->setDoubleSided(true);

    // Veil (blue/purple/scarlet -- the dividing curtain and courtyard gate)
    auto veilMat = m_resourceManager->createMaterial("tab_veil");
    veilMat->setType(MaterialType::PBR);
    veilMat->setAlbedo(glm::vec3(0.25f, 0.12f, 0.35f));
    veilMat->setMetallic(0.0f);
    veilMat->setRoughness(0.85f);
    veilMat->setDiffuseTexture(m_resourceManager->loadTexture(texBase + "rough_linen_diff.jpg"));
    veilMat->setNormalMap(m_resourceManager->loadTexture(texBase + "rough_linen_nor_gl.jpg", true));
    veilMat->setUvScale(1.5f);
    veilMat->setDoubleSided(true);
    // Subtle emissive glow: approximates subsurface scattering — sunlight
    // filtering through dense dyed fabric produces a warm reddish-purple glow
    // on the interior side. The material's subsurface strength (3D_E-S0121)
    // could replace it; the veil keeps this look, tuned by eye.
    veilMat->setEmissive(glm::vec3(0.12f, 0.04f, 0.10f));
    veilMat->setEmissiveStrength(0.4f);
    // IBL multipliers left at default 1.0 — the light probe system handles
    // indoor/outdoor IBL transitions properly. Interior surfaces inside the
    // tent probe volume blend from sky IBL to captured interior IBL.

    // =====================================================================
    // HELPER LAMBDAS
    // =====================================================================

    auto makeBox = [&](const std::string& name, glm::vec3 pos, glm::vec3 size,
                       std::shared_ptr<Material> mat) -> Entity*
    {
        Entity* e = scene->createEntity(name);
        e->transform.position = pos;
        e->transform.scale = size;
        auto* mr = e->addComponent<MeshRenderer>(cubeMesh, mat);
        mr->setBounds(cubeMesh->getLocalBounds());
        return e;
    };

    // Cylinder: base mesh is 1m diameter, 1m tall, centered at origin
    auto makeCylinder = [&](const std::string& name, glm::vec3 pos, float diameter,
                            float height, std::shared_ptr<Material> mat) -> Entity*
    {
        Entity* e = scene->createEntity(name);
        e->transform.position = pos;
        e->transform.scale = glm::vec3(diameter, height, diameter);
        auto* mr = e->addComponent<MeshRenderer>(cylMesh, mat);
        mr->setBounds(cylMesh->getLocalBounds());
        return e;
    };

    // Sphere: base mesh is 1m diameter, centered at origin
    auto makeSphere = [&](const std::string& name, glm::vec3 pos, glm::vec3 scale,
                          std::shared_ptr<Material> mat) -> Entity*
    {
        Entity* e = scene->createEntity(name);
        e->transform.position = pos;
        e->transform.scale = scale;
        auto* mr = e->addComponent<MeshRenderer>(sphereMesh, mat);
        mr->setBounds(sphereMesh->getLocalBounds());
        return e;
    };

    // =====================================================================
    // GROUND -- desert sand covering courtyard and surroundings
    // =====================================================================
    auto desertPlane = m_resourceManager->getPlaneMesh(courtL + 10.0f);
    Entity* ground = scene->createEntity("Desert Ground");
    ground->transform.position = glm::vec3(0.0f, -0.02f, courtCenterZ);
    auto* groundMR = ground->addComponent<MeshRenderer>(desertPlane, sandMat);
    groundMR->setCastsShadow(false);

    // =====================================================================
    // TENT STRUCTURE -- Acacia wood boards forming walls
    // =====================================================================

    // South wall (X = -tentW/2)
    makeBox("South Wall", {-tentW / 2.0f, tentH / 2.0f, tentL / 2.0f},
            {wallThick, tentH, tentL}, woodMat);

    // North wall (X = +tentW/2)
    makeBox("North Wall", {tentW / 2.0f, tentH / 2.0f, tentL / 2.0f},
            {wallThick, tentH, tentL}, woodMat);

    // Back (West) wall (Z = 0)
    makeBox("West Wall", {0.0f, tentH / 2.0f, backZ},
            {tentW, tentH, wallThick}, woodMat);

    // =====================================================================
    // ROOF -- Four biblical covering layers (Exodus 26:1-14)
    // =====================================================================

    // Layer 1: Inner linen curtains with cherubim (visible from inside)
    // Roof layers are 0.15m thick each for proper CSM shadow coverage.
    // 0.20m center-to-center spacing gives 0.05m gaps (prevents z-fighting).
    const float roofThick = 0.15f;
    const float roofGap = 0.20f;
    makeBox("Linen Ceiling", {0.0f, tentH, tentL / 2.0f},
            {tentW + 0.3f, roofThick, tentL + 0.3f}, linenMat);

    // Layer 2: Goat hair curtains
    makeBox("Goat Hair Roof", {0.0f, tentH + roofGap, tentL / 2.0f},
            {tentW + 0.6f, roofThick, tentL + 0.6f}, goatHairMat);

    // Layer 3: Ram skins dyed red
    makeBox("Ram Skin Roof", {0.0f, tentH + roofGap * 2.0f, tentL / 2.0f},
            {tentW + 0.9f, roofThick, tentL + 0.9f}, redLeatherMat);

    // Layer 4: Tachash skins (outermost, largest)
    makeBox("Tachash Roof", {0.0f, tentH + roofGap * 3.0f, tentL / 2.0f},
            {tentW + 1.2f, roofThick, tentL + 1.2f}, darkHideMat);

    // Scene-wide prevailing wind — configure EnvironmentForces so all
    // consumers (cloth, foliage, particles, water) blow consistently.
    // Desert wind from the east (positive Z toward entrance, slight northward drift).
    m_environmentForces->setWindDirection(glm::vec3(0.15f, 0.0f, -1.0f));
    m_environmentForces->setWindStrength(1.0f);
    const glm::vec3 sceneWindDir = m_environmentForces->getBaseWindDirection();

    // Interior pillar dimensions (used by veil and curtain colliders)
    const float intPillarH = tentH - 0.3f;
    const float intPillarDiam = 0.24f;
    const int intPillarCount = 6;

    // Cloth hang point: below the linen ceiling bottom (tentH - roofThick/2)
    // with a small clearance gap to avoid spawning inside the ceiling.
    const float clothCeilingGap = 0.025f;  // 2.5cm clearance
    const float clothHangY = tentH - roofThick / 2.0f - clothCeilingGap;

    // =====================================================================
    // VEIL -- Animated cloth dividing curtain between Holy Place and Holy of Holies
    // Uses heavy drape preset — dense fabric that barely moves in the sheltered
    // interior. Emissive glow approximates subsurface scattering (see the
    // veil material above).
    // =====================================================================
    {
        ClothPresetConfig veilPreset = ClothPresets::heavyDrape();

        float veilW = tentW - 2.0f * wallThick - 0.05f;  // Fit within wall inner surfaces
        float veilH = tentH - 0.1f;
        float veilSpacing = 0.2f;
        uint32_t veilGridW = std::max(3u, static_cast<uint32_t>(veilW / veilSpacing) + 1);
        uint32_t veilGridH = std::max(3u, static_cast<uint32_t>(veilH / veilSpacing) + 1);
        veilSpacing = std::min(veilW / static_cast<float>(veilGridW - 1),
                               veilH / static_cast<float>(veilGridH - 1));

        ClothConfig veilCfg = veilPreset.solver;
        veilCfg.width = veilGridW;
        veilCfg.height = veilGridH;
        veilCfg.spacing = veilSpacing;

        Entity* veilEntity = scene->createEntity("Veil");
        veilEntity->transform.position = glm::vec3(0.0f);

        auto* veilCloth = veilEntity->addComponent<ClothComponent>();
        veilCloth->initialize(veilCfg, veilMat, 33333u);
        veilCloth->setPresetType(ClothPresetType::HEAVY_DRAPE);

        auto& veilSim = veilCloth->getSimulator();

        // Pin all at desired world positions, then unpin non-top-row
        for (uint32_t gz = 0; gz < veilGridH; ++gz)
        {
            for (uint32_t gx = 0; gx < veilGridW; ++gx)
            {
                uint32_t idx = gz * veilGridW + gx;
                float worldX = (static_cast<float>(gx) / static_cast<float>(veilGridW - 1) - 0.5f) * veilW;
                float worldY = clothHangY - static_cast<float>(gz) * veilSpacing;
                float worldZ = veilZ;
                veilSim.pinParticle(idx, glm::vec3(worldX, worldY, worldZ));
            }
        }
        for (uint32_t gz = 1; gz < veilGridH; ++gz)
        {
            for (uint32_t gx = 0; gx < veilGridW; ++gx)
            {
                veilSim.unpinParticle(gz * veilGridW + gx);
            }
        }

        // Interior: deep inside tent, heavily sheltered by walls and roof.
        // Only trace amounts of wind reach the veil — barely perceptible sway.
        veilSim.setWind(sceneWindDir, veilPreset.windStrength * 0.15f);
        veilSim.setDragCoefficient(veilPreset.dragCoefficient);
        veilSim.setGroundPlane(0.0f);

        // Bending stiffness that keeps the veil's look from before the exact
        // dihedral gradients (3D_E-1285) at this grid's spacing, which the old
        // gradients' stiffness depended on.
        // TODO: revisit via Formula Workbench. Hand-fit by sweep: the mean fold angle
        // under wind matched the old gradients' (at the default compliance) within 1%.
        veilSim.setDihedralBendCompliance(0.23f);

        // Keep veil within tent walls
        float wallInnerV = tentW / 2.0f - wallThick / 2.0f;
        veilSim.addPlaneCollider(glm::vec3(1, 0, 0), -wallInnerV);
        veilSim.addPlaneCollider(glm::vec3(-1, 0, 0), -wallInnerV);

        // Cylinder colliders for the 2 interior pillar pairs nearest the veil
        // (one on each side of it), chosen by distance so a change to the
        // pillar count or spacing still picks the right ones.
        float veilPillarR = std::max(intPillarDiam / 2.0f + 0.04f,
                                      veilSpacing * 0.65f);
        float ipSxV = -tentW / 2.0f + wallThick + 0.1f;
        float ipNxV = tentW / 2.0f - wallThick - 0.1f;
        std::vector<float> pillarZs;
        for (int ip = 0; ip < intPillarCount; ++ip)
        {
            pillarZs.push_back(backZ + wallThick + static_cast<float>(ip + 1)
                               * (tentL / static_cast<float>(intPillarCount + 1)));
        }
        std::sort(pillarZs.begin(), pillarZs.end(), [veilZ](float a, float b)
        {
            return std::abs(a - veilZ) < std::abs(b - veilZ);
        });
        pillarZs.resize(std::min<size_t>(2, pillarZs.size()));
        for (float ipZ : pillarZs)
        {
            veilSim.addCylinderCollider(glm::vec3(ipSxV, 0.0f, ipZ), veilPillarR, intPillarH);
            veilSim.addCylinderCollider(glm::vec3(ipNxV, 0.0f, ipZ), veilPillarR, intPillarH);
        }

        veilSim.captureRestPositions();
        veilSim.rebuildLRA();
        veilCloth->syncMesh();
    }

    // =====================================================================
    // ENTRANCE SCREEN -- Animated cloth curtains at east end
    // Two curtain panels hanging from the top of the entrance, gently
    // swaying in the desert breeze. Each covers roughly half the opening.
    // =====================================================================

    {
        // Curtain material (reuse veil colors but create separate for cloth)
        auto entranceCurtainMat = m_resourceManager->createMaterial("tab_entrance_curtain");
        entranceCurtainMat->setType(MaterialType::PBR);
        entranceCurtainMat->setAlbedo(glm::vec3(0.25f, 0.12f, 0.35f));
        entranceCurtainMat->setMetallic(0.0f);
        entranceCurtainMat->setRoughness(0.85f);
        entranceCurtainMat->setDiffuseTexture(
            m_resourceManager->loadTexture(texBase + "rough_linen_diff.jpg"));
        entranceCurtainMat->setNormalMap(
            m_resourceManager->loadTexture(texBase + "rough_linen_nor_gl.jpg", true));
        entranceCurtainMat->setUvScale(1.5f);
        entranceCurtainMat->setDoubleSided(true);
        entranceCurtainMat->setEmissive(glm::vec3(0.12f, 0.04f, 0.10f));
        entranceCurtainMat->setEmissiveStrength(0.4f);

        // Use linen curtain preset for entrance cloth
        ClothPresetConfig curtainPreset = ClothPresets::linenCurtain();

        // Each curtain: grid hangs in XY plane (width along X, height along Y)
        // Width must fit inside the tent walls — the inner wall surface is at
        // ±wallInner. Each curtain covers one half of the entrance with a small
        // center gap. Margin prevents particles from spawning inside wall colliders.
        float wallInnerCurtain = tentW / 2.0f - wallThick / 2.0f;
        float curtainMargin = 0.05f;
        float curtainW = wallInnerCurtain - curtainMargin;  // ~1.975m per panel
        float curtainH = tentH - 0.2f;                      // ~4.25m tall
        float spacing = 0.4f;
        uint32_t gridW = std::max(3u, static_cast<uint32_t>(curtainW / spacing) + 1);
        uint32_t gridH = std::max(3u, static_cast<uint32_t>(curtainH / spacing) + 1);
        spacing = std::min(curtainW / static_cast<float>(gridW - 1),
                           curtainH / static_cast<float>(gridH - 1));

        ClothConfig curtainCfg = curtainPreset.solver;
        curtainCfg.width = gridW;
        curtainCfg.height = gridH;
        curtainCfg.spacing = spacing;

        // Bending stiffness that keeps the curtains' look from before the exact
        // dihedral gradients (3D_E-1285) at this grid's spacing, which the old
        // gradients' stiffness depended on.
        // TODO: revisit via Formula Workbench. Hand-fit by sweep: the mean fold angle
        // under wind matched the old gradients' (at the default compliance) within 2%.
        const float curtainDihedralCompliance = 0.045f;

        // --- Left curtain ---
        {
            // Center the curtain between the south wall inner surface and the center gap
            float leftCenterX = -(wallInnerCurtain + curtainMargin) / 2.0f;
            Entity* leftCurtain = scene->createEntity("Entrance Curtain L");
            leftCurtain->transform.position = glm::vec3(0.0f, 0.0f, 0.0f);

            auto* clothComp = leftCurtain->addComponent<ClothComponent>();
            clothComp->initialize(curtainCfg, entranceCurtainMat, 77777u);
            clothComp->setPresetType(ClothPresetType::LINEN_CURTAIN);

            auto& sim = clothComp->getSimulator();

            for (uint32_t gz = 0; gz < gridH; ++gz)
            {
                for (uint32_t gx = 0; gx < gridW; ++gx)
                {
                    uint32_t idx = gz * gridW + gx;
                    float worldX = leftCenterX + (static_cast<float>(gx) -
                                   static_cast<float>(gridW - 1) * 0.5f) * spacing;
                    // Pin below the ceiling — linen ceiling bottom is at tentH - 0.075
                    float worldY = clothHangY - static_cast<float>(gz) * spacing;
                    float worldZ = frontZ + 0.25f;

                    sim.pinParticle(idx, glm::vec3(worldX, worldY, worldZ));
                }
            }

            for (uint32_t gz = 1; gz < gridH; ++gz)
            {
                for (uint32_t gx = 0; gx < gridW; ++gx)
                {
                    sim.unpinParticle(gz * gridW + gx);
                }
            }

            sim.setWind(sceneWindDir, curtainPreset.windStrength);
            sim.setDragCoefficient(curtainPreset.dragCoefficient);
            sim.setDihedralBendCompliance(curtainDihedralCompliance);
            sim.setGroundPlane(0.0f);

            // Collision: ceiling + sphere colliders at entrance pillars
            sim.addPlaneCollider(glm::vec3(0, -1, 0), -(tentH - 0.1f)); // Below ceiling

            // Tent side walls as box colliders
            float halfW = wallThick / 2.0f;
            sim.addBoxCollider(
                glm::vec3(-tentW / 2.0f - halfW, 0.0f, backZ),
                glm::vec3(-tentW / 2.0f + halfW, tentH, frontZ));  // South wall
            sim.addBoxCollider(
                glm::vec3(tentW / 2.0f - halfW, 0.0f, backZ),
                glm::vec3(tentW / 2.0f + halfW, tentH, frontZ));   // North wall

            // Interior pillars: cylinder colliders for the 2 closest to the entrance.
            // Collider radius must exceed half the particle spacing so the
            // cylinder catches the mesh triangle between adjacent particles.
            float intPillarR = std::max(intPillarDiam / 2.0f + 0.04f,
                                         spacing * 0.65f);
            float ipSx = -tentW / 2.0f + wallThick + 0.1f;
            float ipNx = tentW / 2.0f - wallThick - 0.1f;
            for (int ip = intPillarCount - 1; ip >= std::max(0, intPillarCount - 2); --ip)
            {
                float ipZ = backZ + wallThick + static_cast<float>(ip + 1)
                            * (tentL / static_cast<float>(intPillarCount + 1));
                sim.addCylinderCollider(glm::vec3(ipSx, 0.0f, ipZ), intPillarR, intPillarH);
                sim.addCylinderCollider(glm::vec3(ipNx, 0.0f, ipZ), intPillarR, intPillarH);
            }

            clothComp->getSimulator().captureRestPositions();
            clothComp->getSimulator().rebuildLRA();
            clothComp->syncMesh();
        }

        // --- Right curtain ---
        {
            float rightCenterX = (wallInnerCurtain + curtainMargin) / 2.0f;
            Entity* rightCurtain = scene->createEntity("Entrance Curtain R");
            rightCurtain->transform.position = glm::vec3(0.0f, 0.0f, 0.0f);

            auto* clothComp = rightCurtain->addComponent<ClothComponent>();
            clothComp->initialize(curtainCfg, entranceCurtainMat, 99999u);
            clothComp->setPresetType(ClothPresetType::LINEN_CURTAIN);

            auto& sim = clothComp->getSimulator();

            for (uint32_t gz = 0; gz < gridH; ++gz)
            {
                for (uint32_t gx = 0; gx < gridW; ++gx)
                {
                    uint32_t idx = gz * gridW + gx;
                    float worldX = rightCenterX + (static_cast<float>(gx) -
                                   static_cast<float>(gridW - 1) * 0.5f) * spacing;
                    // Pin below the ceiling — linen ceiling bottom is at tentH - 0.075
                    float worldY = clothHangY - static_cast<float>(gz) * spacing;
                    float worldZ = frontZ + 0.25f;

                    sim.pinParticle(idx, glm::vec3(worldX, worldY, worldZ));
                }
            }

            for (uint32_t gz = 1; gz < gridH; ++gz)
            {
                for (uint32_t gx = 0; gx < gridW; ++gx)
                {
                    sim.unpinParticle(gz * gridW + gx);
                }
            }

            sim.setWind(sceneWindDir, curtainPreset.windStrength);
            sim.setDragCoefficient(curtainPreset.dragCoefficient);
            sim.setDihedralBendCompliance(curtainDihedralCompliance);
            sim.setGroundPlane(0.0f);

            // Colliders: identical to left curtain (walls, ceiling, pillars)
            sim.addPlaneCollider(glm::vec3(0, -1, 0), -(tentH - 0.1f)); // Below ceiling

            float halfW = wallThick / 2.0f;
            sim.addBoxCollider(
                glm::vec3(-tentW / 2.0f - halfW, 0.0f, backZ),
                glm::vec3(-tentW / 2.0f + halfW, tentH, frontZ));  // South wall
            sim.addBoxCollider(
                glm::vec3(tentW / 2.0f - halfW, 0.0f, backZ),
                glm::vec3(tentW / 2.0f + halfW, tentH, frontZ));   // North wall

            // Collider radius must exceed half the particle spacing so the
            // cylinder catches the mesh triangle between adjacent particles.
            float intPillarR = std::max(intPillarDiam / 2.0f + 0.04f,
                                         spacing * 0.65f);
            float ipSx = -tentW / 2.0f + wallThick + 0.1f;
            float ipNx = tentW / 2.0f - wallThick - 0.1f;
            for (int ip = intPillarCount - 1; ip >= std::max(0, intPillarCount - 2); --ip)
            {
                float ipZ = backZ + wallThick + static_cast<float>(ip + 1)
                            * (tentL / static_cast<float>(intPillarCount + 1));
                sim.addCylinderCollider(glm::vec3(ipSx, 0.0f, ipZ), intPillarR, intPillarH);
                sim.addCylinderCollider(glm::vec3(ipNx, 0.0f, ipZ), intPillarR, intPillarH);
            }

            clothComp->getSimulator().captureRestPositions();
            clothComp->getSimulator().rebuildLRA();
            clothComp->syncMesh();
        }
    }

    // =====================================================================
    // HOLY OF HOLIES FURNITURE -- Ark of the Covenant (Exodus 25:10-22)
    // =====================================================================

    float arkL = 2.5f * C;  // 1.1125m
    float arkW = 1.5f * C;  // 0.6675m
    float arkH = 1.5f * C;  // 0.6675m
    float arkY = arkH / 2.0f;
    float arkZ = holyOfHoliesL / 2.0f;

    makeBox("Ark of the Covenant", {0.0f, arkY, arkZ}, {arkL, arkH, arkW}, goldMat);

    // Mercy Seat (thin gold slab on top)
    makeBox("Mercy Seat", {0.0f, arkH + 0.03f, arkZ},
            {arkL + 0.08f, 0.06f, arkW + 0.08f}, goldMat);

    // Cherubim (simplified gold shapes on the mercy seat)
    float cherubH = 0.5f;
    makeBox("Cherub Left", {-arkL * 0.3f, arkH + 0.06f + cherubH / 2.0f, arkZ},
            {0.15f, cherubH, 0.2f}, goldMat);
    makeBox("Cherub Right", {arkL * 0.3f, arkH + 0.06f + cherubH / 2.0f, arkZ},
            {0.15f, cherubH, 0.2f}, goldMat);

    // =====================================================================
    // HOLY PLACE FURNITURE
    // =====================================================================

    float hpCenterZ = veilZ + holyPlaceL / 2.0f;

    // --- Golden Lampstand / Menorah -- south side (Exodus 25:31-40) ---
    float menorahX = -tentW / 2.0f + 1.0f;
    float menorahZ = hpCenterZ;
    float menorahH = 1.5f;  // ~3 cubits tall (scholarly estimate)

    makeBox("Menorah Base", {menorahX, 0.08f, menorahZ}, {0.4f, 0.16f, 0.4f}, goldMat);
    makeBox("Menorah Shaft", {menorahX, menorahH / 2.0f, menorahZ},
            {0.08f, menorahH, 0.08f}, goldMat);

    // 7 lamps (3 pairs + center) -- spheres for lamp cups
    float branchSpacing = 0.18f;
    for (int i = -3; i <= 3; i++)
    {
        float bx = menorahX + static_cast<float>(i) * branchSpacing;
        makeSphere("Menorah Lamp " + std::to_string(i + 4),
                   {bx, menorahH, menorahZ}, {0.08f, 0.08f, 0.08f}, goldMat);
    }

    // --- Table of Showbread -- north side (Exodus 25:23-30) ---
    float tableX = tentW / 2.0f - 1.0f;
    float tableZ = hpCenterZ;
    float tableH = 1.5f * C;
    float tableL = 2.0f * C;
    float tableW_dim = 1.0f * C;

    // Table legs (4 corners)
    float legW = 0.06f;
    for (int xi = -1; xi <= 1; xi += 2)
    {
        for (int zi = -1; zi <= 1; zi += 2)
        {
            float lx = tableX + static_cast<float>(xi) * (tableL / 2.0f - legW);
            float lz = tableZ + static_cast<float>(zi) * (tableW_dim / 2.0f - legW);
            makeBox("Table Leg", {lx, tableH / 2.0f, lz}, {legW, tableH, legW}, goldMat);
        }
    }
    // Tabletop
    makeBox("Showbread Table", {tableX, tableH + 0.025f, tableZ},
            {tableL, 0.05f, tableW_dim}, goldMat);

    // 12 bread loaves (2 stacks of 6, displayed as 2 columns x 3 rows)
    for (int stack = 0; stack < 2; stack++)
    {
        float sx = tableX + (stack == 0 ? -0.12f : 0.12f);
        for (int row = 0; row < 3; row++)
        {
            float sy = tableH + 0.05f + static_cast<float>(row) * 0.08f + 0.04f;
            makeBox("Bread Loaf", {sx, sy, tableZ}, {0.15f, 0.06f, 0.12f}, woodMat);
        }
    }

    // --- Altar of Incense -- center, before the veil (Exodus 30:1-10) ---
    float incenseZ = veilZ + 0.8f;
    float incenseH = 2.0f * C;
    float incenseW_dim = 1.0f * C;

    makeBox("Incense Altar", {0.0f, incenseH / 2.0f, incenseZ},
            {incenseW_dim, incenseH, incenseW_dim}, goldMat);

    // 4 horns on top corners
    float iHornH = 0.1f;
    for (int xi = -1; xi <= 1; xi += 2)
    {
        for (int zi = -1; zi <= 1; zi += 2)
        {
            makeBox("Incense Horn",
                    {static_cast<float>(xi) * incenseW_dim * 0.4f,
                     incenseH + iHornH / 2.0f,
                     incenseZ + static_cast<float>(zi) * incenseW_dim * 0.4f},
                    {0.05f, iHornH, 0.05f}, goldMat);
        }
    }

    // =====================================================================
    // INTERIOR PILLARS -- Gold-topped wooden pillars along tent walls
    // =====================================================================

    for (int i = 0; i < intPillarCount; i++)
    {
        float z = backZ + wallThick + static_cast<float>(i + 1)
                  * (tentL / static_cast<float>(intPillarCount + 1));

        float sx = -tentW / 2.0f + wallThick + 0.1f;
        float nx = tentW / 2.0f - wallThick - 0.1f;
        std::string idx = std::to_string(i);

        // South side
        makeCylinder("S Pillar " + idx, {sx, intPillarH / 2.0f, z},
                     intPillarDiam, intPillarH, woodMat);
        makeCylinder("S Pillar Cap " + idx, {sx, intPillarH + 0.05f, z},
                     intPillarDiam + 0.08f, 0.1f, goldMat);
        makeCylinder("S Pillar Base " + idx, {sx, 0.05f, z},
                     intPillarDiam + 0.12f, 0.1f, silverMat);

        // North side
        makeCylinder("N Pillar " + idx, {nx, intPillarH / 2.0f, z},
                     intPillarDiam, intPillarH, woodMat);
        makeCylinder("N Pillar Cap " + idx, {nx, intPillarH + 0.05f, z},
                     intPillarDiam + 0.08f, 0.1f, goldMat);
        makeCylinder("N Pillar Base " + idx, {nx, 0.05f, z},
                     intPillarDiam + 0.12f, 0.1f, silverMat);
    }

    // =====================================================================
    // OUTER COURTYARD -- Fence walls (Exodus 27:9-19)
    // =====================================================================

    // Fence walls: linen cloth panels between pillars, affected by wind.
    // Stiffer than entrance curtains — taut fabric that ripples subtly.
    // All panels use the same scene-wide wind direction for consistency.

    // Cloth material for the courtyard walls: bright white woven linen.
    auto fenceClothMat = m_resourceManager->createMaterial("tab_fence_cloth");
    fenceClothMat->setType(MaterialType::PBR);
    fenceClothMat->setAlbedo(glm::vec3(0.95f, 0.93f, 0.90f));
    fenceClothMat->setMetallic(0.0f);
    fenceClothMat->setRoughness(0.95f);   // Very rough — plain woven linen, no sheen
    fenceClothMat->setDiffuseTexture(
        m_resourceManager->loadTexture(texBase + "rough_linen_diff.jpg"));
    fenceClothMat->setNormalMap(
        m_resourceManager->loadTexture(texBase + "rough_linen_nor_gl.jpg", true));
    // No metallic-roughness texture — the packed texture had low roughness values
    // that made the linen look silver/reflective. Plain linen is uniformly rough.
    fenceClothMat->setUvScale(2.0f);
    fenceClothMat->setDoubleSided(true);

    // Helper: create a static mesh fence panel between two pillar tops.
    // Uses a flat quad instead of cloth simulation — the courtyard fence is
    // taut linen that barely moves, and simulating every panel as cloth would
    // cost far more CPU than its movement is worth.
    auto makeStaticFence = [&](const std::string& name,
                               glm::vec3 topLeft, glm::vec3 topRight,
                               float height)
    {
        float panelWidth = glm::length(topRight - topLeft);
        glm::vec3 along = glm::normalize(topRight - topLeft);
        glm::vec3 up(0, 1, 0);
        glm::vec3 normal = glm::normalize(glm::cross(along, up));

        // Build a simple quad: 4 vertices, 2 triangles, double-sided
        glm::vec3 bl = topLeft + glm::vec3(0, -height, 0);  // bottom-left
        glm::vec3 br = topRight + glm::vec3(0, -height, 0); // bottom-right
        glm::vec3 tl = topLeft;                               // top-left
        glm::vec3 tr = topRight;                              // top-right

        // UV: tile texture across panel width and height
        float uScale = panelWidth / 1.0f;  // 1m per UV repeat
        float vScale = height / 1.0f;
        glm::vec3 white(1.0f);
        glm::vec3 tangent = along;
        glm::vec3 bitangent = up;

        std::vector<Vertex> vertices = {
            {bl, normal, white, {0.0f, 0.0f}, tangent, bitangent},
            {br, normal, white, {uScale, 0.0f}, tangent, bitangent},
            {tr, normal, white, {uScale, vScale}, tangent, bitangent},
            {tl, normal, white, {0.0f, vScale}, tangent, bitangent},
        };
        std::vector<uint32_t> indices = {0, 1, 2, 0, 2, 3};

        auto mesh = std::make_shared<Mesh>();
        mesh->upload(vertices, indices);

        Entity* entity = scene->createEntity(name);
        entity->transform.position = glm::vec3(0.0f);
        auto* mr = entity->addComponent<MeshRenderer>(mesh, fenceClothMat);
        mr->setCastsShadow(false);  // Thin fabric — no meaningful shadow
    };

    // Split long walls into segments between pillars (~2.225m each).
    auto makeFenceWall = [&](const std::string& baseName,
                             glm::vec3 start, glm::vec3 end,
                             float height, int segments)
    {
        glm::vec3 step = (end - start) / static_cast<float>(segments);
        for (int i = 0; i < segments; ++i)
        {
            glm::vec3 segStart = start + step * static_cast<float>(i);
            glm::vec3 segEnd = segStart + step;
            makeStaticFence(baseName + " " + std::to_string(i + 1),
                            segStart, segEnd, height);
        }
    };

    // South wall: runs along Z at X = -courtW/2, 20 pillar spans
    makeFenceWall("Court South Wall",
        glm::vec3(-courtW / 2.0f, fenceH, courtWestZ),
        glm::vec3(-courtW / 2.0f, fenceH, courtEastZ),
        fenceH, 20);

    // North wall: runs along Z at X = +courtW/2, 20 pillar spans
    makeFenceWall("Court North Wall",
        glm::vec3(courtW / 2.0f, fenceH, courtWestZ),
        glm::vec3(courtW / 2.0f, fenceH, courtEastZ),
        fenceH, 20);

    // West wall: runs along X at Z = courtWestZ, 10 pillar spans
    makeFenceWall("Court West Wall",
        glm::vec3(-courtW / 2.0f, fenceH, courtWestZ),
        glm::vec3(courtW / 2.0f, fenceH, courtWestZ),
        fenceH, 10);

    // East wall: two sections flanking the gate
    const float eastSectionW = 15.0f * C;
    int eastSegments = static_cast<int>(eastSectionW / pillarSpacing);

    // East wall south section
    float eastSouthStart = -(gateW / 2.0f + eastSectionW);
    makeFenceWall("Court East Wall S",
        glm::vec3(eastSouthStart, fenceH, courtEastZ),
        glm::vec3(-gateW / 2.0f, fenceH, courtEastZ),
        fenceH, std::max(1, eastSegments));

    // East wall north section
    makeFenceWall("Court East Wall N",
        glm::vec3(gateW / 2.0f, fenceH, courtEastZ),
        glm::vec3(gateW / 2.0f + eastSectionW, fenceH, courtEastZ),
        fenceH, std::max(1, eastSegments));

    // =====================================================================
    // COURTYARD GATE -- Open (curtain pulled aside, not rendered)
    // The 20-cubit gate opening between the east wall sections is left clear.
    // =====================================================================

    // =====================================================================
    // COURTYARD PILLARS -- 60 total with silver caps and bronze bases
    // =====================================================================

    const float cPillarH = fenceH;
    const float cPillarDiam = 0.15f;
    const float capH = 0.08f;
    const float baseH = 0.08f;

    // Helper to place one courtyard pillar (post + silver cap + bronze base)
    // Shadow casting disabled -- tiny geometry creates CSM texel flicker artifacts
    auto makeCourtPillar = [&](const std::string& prefix, float x, float z)
    {
        auto* post = makeCylinder(prefix, {x, cPillarH / 2.0f, z}, cPillarDiam, cPillarH, woodMat);
        post->getComponent<MeshRenderer>()->setCastsShadow(false);
        auto* cap = makeCylinder(prefix + " Cap", {x, cPillarH + capH / 2.0f, z},
                     cPillarDiam + 0.04f, capH, silverMat);
        cap->getComponent<MeshRenderer>()->setCastsShadow(false);
        auto* base = makeCylinder(prefix + " Base", {x, baseH / 2.0f, z},
                     cPillarDiam + 0.06f, baseH, bronzeMat);
        base->getComponent<MeshRenderer>()->setCastsShadow(false);
    };

    // South wall pillars (20, along X = -courtW/2)
    for (int i = 0; i < 20; i++)
    {
        float z = courtWestZ + static_cast<float>(i) * pillarSpacing;
        makeCourtPillar("Court S " + std::to_string(i), -courtW / 2.0f, z);
    }

    // North wall pillars (20, along X = +courtW/2)
    for (int i = 0; i < 20; i++)
    {
        float z = courtWestZ + static_cast<float>(i) * pillarSpacing;
        makeCourtPillar("Court N " + std::to_string(i), courtW / 2.0f, z);
    }

    // West wall pillars (10, along Z = courtWestZ)
    for (int i = 0; i < 10; i++)
    {
        float x = -courtW / 2.0f + static_cast<float>(i) * pillarSpacing;
        makeCourtPillar("Court W " + std::to_string(i), x, courtWestZ);
    }

    // East wall pillars: 3 south of gate + 4 at gate + 3 north of gate
    for (int i = 0; i < 3; i++)
    {
        float x = -courtW / 2.0f + static_cast<float>(i) * pillarSpacing;
        makeCourtPillar("Court ES " + std::to_string(i), x, courtEastZ);
    }
    for (int i = 0; i < 4; i++)
    {
        float x = -gateW / 2.0f + static_cast<float>(i) * (gateW / 3.0f);
        makeCourtPillar("Court EG " + std::to_string(i), x, courtEastZ);
    }
    for (int i = 0; i < 3; i++)
    {
        float x = courtW / 2.0f - static_cast<float>(i) * pillarSpacing;
        makeCourtPillar("Court EN " + std::to_string(i), x, courtEastZ);
    }

    // =====================================================================
    // BRONZE ALTAR -- Altar of Burnt Offering (Exodus 27:1-8)
    // =====================================================================

    float altarZ = courtEastZ - 10.0f * C;  // ~10 cubits inside the gate
    float altarH = 3.0f * C;
    float altarSide = 5.0f * C;

    makeBox("Bronze Altar", {0.0f, altarH / 2.0f, altarZ},
            {altarSide, altarH, altarSide}, bronzeMat);

    // 4 horns on corners
    float bHornH = 0.2f;
    for (int xi = -1; xi <= 1; xi += 2)
    {
        for (int zi = -1; zi <= 1; zi += 2)
        {
            makeBox("Altar Horn",
                    {static_cast<float>(xi) * altarSide * 0.45f,
                     altarH + bHornH / 2.0f,
                     altarZ + static_cast<float>(zi) * altarSide * 0.45f},
                    {0.08f, bHornH, 0.08f}, bronzeMat);
        }
    }

    // Bronze grating at midpoint
    makeBox("Altar Grating", {0.0f, altarH / 2.0f, altarZ},
            {altarSide + 0.05f, 0.03f, altarSide + 0.05f}, bronzeMat);

    // =====================================================================
    // BRONZE LAVER -- Washing basin (Exodus 30:17-21)
    // =====================================================================

    float laverZ = (altarZ + frontZ) / 2.0f;  // Between altar and tent entrance

    // Pedestal
    makeCylinder("Laver Pedestal", {0.0f, 0.25f, laverZ}, 0.3f, 0.5f, bronzeMat);

    // Basin (squished sphere for bowl shape)
    makeSphere("Laver Basin", {0.0f, 0.65f, laverZ}, {0.7f, 0.5f, 0.7f}, bronzeMat);

    // =====================================================================
    // LIGHTING
    // =====================================================================

    // Directional light -- bright desert sun
    Entity* sunEntity = scene->createEntity("Sun");
    auto* dirLight = sunEntity->addComponent<DirectionalLightComponent>();
    dirLight->light.direction = glm::normalize(glm::vec3(0.3f, -0.8f, -0.5f));
    dirLight->light.diffuse = glm::vec3(3.0f, 2.7f, 2.2f);    // Bright desert sun
    dirLight->light.specular = glm::vec3(1.5f, 1.3f, 1.0f);
    dirLight->light.ambient = glm::vec3(0.15f, 0.13f, 0.10f);  // Low but visible: tent interior should be dim, not black

    // Menorah light (warm golden glow inside the Holy Place)
    Entity* menorahLight = scene->createEntity("Menorah Light");
    menorahLight->transform.position = glm::vec3(menorahX, menorahH + 0.2f, menorahZ);
    auto* ml = menorahLight->addComponent<PointLightComponent>();
    ml->light.diffuse = glm::vec3(1.5f, 1.2f, 0.6f);
    ml->light.specular = glm::vec3(1.0f, 0.9f, 0.5f);
    ml->light.constant = 1.0f;
    ml->light.linear = 0.45f;
    ml->light.quadratic = 0.50f;
    ml->light.castsShadow = false;  // Interior fill -- directional sun handles shadows

    // Fill light from tent entrance (confined to tent interior)
    Entity* entranceLight = scene->createEntity("Entrance Light");
    entranceLight->transform.position = glm::vec3(0.0f, tentH * 0.7f, frontZ - 0.5f);
    auto* el = entranceLight->addComponent<PointLightComponent>();
    el->light.diffuse = glm::vec3(1.0f, 0.95f, 0.8f);
    el->light.specular = glm::vec3(0.8f, 0.75f, 0.6f);
    el->light.constant = 1.0f;
    el->light.linear = 0.45f;
    el->light.quadratic = 0.50f;
    el->light.castsShadow = false;  // Interior fill -- directional sun handles shadows

    // =====================================================================
    // FIRE LIGHTS — Perpetual altar fire & gate torches
    // =====================================================================

    // Bronze Altar fire (Leviticus 6:12-13: "The fire must be kept burning
    // on the altar continuously; it must not go out.")
    Entity* altarFire = scene->createEntity("Altar Fire");
    altarFire->transform.position = glm::vec3(0.0f, altarH + 0.3f, altarZ);
    auto* af = altarFire->addComponent<PointLightComponent>();
    af->light.diffuse = glm::vec3(2.5f, 1.4f, 0.4f);   // Warm fire orange
    af->light.specular = glm::vec3(1.5f, 0.9f, 0.3f);
    af->light.constant = 1.0f;
    af->light.linear = 0.22f;
    af->light.quadratic = 0.20f;
    af->light.castsShadow = false;

    // Visible fire particles on the altar (campfire preset scaled to altar top)
    auto* altarParticles = altarFire->addComponent<ParticleEmitterComponent>();
    ParticleEmitterConfig altarFireCfg = ParticlePresets::campfire();
    altarFireCfg.emitsLight = false;         // Already have a PointLightComponent
    altarFireCfg.shapeRadius = altarSide * 0.35f;  // Spread across altar top
    altarFireCfg.shapeConeAngle = 25.0f;
    altarFireCfg.emissionRate = 200.0f;      // Large perpetual fire
    altarFireCfg.maxParticles = 600;
    altarFireCfg.startLifetimeMin = 0.5f;
    altarFireCfg.startLifetimeMax = 1.5f;
    altarFireCfg.startSpeedMin = 1.5f;
    altarFireCfg.startSpeedMax = 3.0f;
    altarFireCfg.startSizeMin = 0.08f;
    altarFireCfg.startSizeMax = 0.30f;
    altarParticles->getConfig() = altarFireCfg;

    // Gate torches — two fire braziers flanking the courtyard entrance
    for (int side = -1; side <= 1; side += 2)
    {
        Entity* torch = scene->createEntity(
            side < 0 ? "Gate Torch South" : "Gate Torch North");
        torch->transform.position = glm::vec3(
            static_cast<float>(side) * (gateW / 2.0f + 0.3f),
            fenceH + 0.2f,
            courtEastZ);
        auto* tl = torch->addComponent<PointLightComponent>();
        tl->light.diffuse = glm::vec3(1.8f, 1.0f, 0.3f);
        tl->light.specular = glm::vec3(1.0f, 0.6f, 0.2f);
        tl->light.constant = 1.0f;
        tl->light.linear = 0.35f;
        tl->light.quadratic = 0.44f;
        tl->light.castsShadow = false;

        // Visible fire particles on the torch (torchFire preset)
        auto* torchParticles = torch->addComponent<ParticleEmitterComponent>();
        ParticleEmitterConfig torchCfg = ParticlePresets::torchFire();
        torchCfg.emitsLight = false;         // Already have a PointLightComponent
        torchParticles->getConfig() = torchCfg;
    }

    // =====================================================================
    // LIGHT PROBE -- Tent interior (captures local lighting for correct IBL)
    // =====================================================================

    // --- SH Probe Grid: covers the entire scene (courtyard + tent) ---
    auto* shGrid = m_renderer->getSHProbeGrid();
    if (shGrid)
    {
        SHGridConfig gridConfig;
        // Grid covers courtyard + some margin
        gridConfig.worldMin = glm::vec3(-courtW / 2.0f - 2.0f, -0.5f, courtWestZ - 2.0f);
        gridConfig.worldMax = glm::vec3(courtW / 2.0f + 2.0f, tentH + 2.0f, courtEastZ + 5.0f);
        // ~2m probe spacing: good balance between quality and bake time.
        // Radiosity bounces re-capture the entire grid, so probe count matters.
        // 2 m gives about 2000 probes; 1 m would give about 12000.
        glm::vec3 gridSize = gridConfig.worldMax - gridConfig.worldMin;
        gridConfig.resolution = glm::ivec3(
            shGridProbesAlong(gridSize.x),
            shGridProbesAlong(gridSize.y),
            shGridProbesAlong(gridSize.z));

        shGrid->initialize(gridConfig);

        // World matrices MUST exist before any bake: Entity::m_worldMatrix is
        // identity until Entity::update() runs, and Scene::collectRenderData()
        // is const and does not update it, so without this every entity would
        // be baked at the world origin.
        scene->update(0.0f);

        // Capture from scene renders at each probe position (direct light pass).
        // 32×32 face size is sufficient for L2 SH (only 9 coefficients).
        auto renderData = scene->collectRenderData();
        m_renderer->captureSHGrid(renderData, *m_camera, 1.0f, 32);

        // Radiosity: bake multi-bounce indirect lighting into the SH grid.
        // Each bounce re-captures the grid with the previous bounce's indirect light
        // visible in the scene, accumulating realistic light transport.
        // Uses 16×16 face size for bounces (even faster, L2 tolerates this).
        RadiosityBaker radiosity;
        RadiosityConfig radConfig;
        radConfig.maxBounces = 3;
        radConfig.convergenceThreshold = 0.02f;
        m_renderer->setSHNormalBias(kSHNormalBiasMetres);
        radiosity.bake(*m_renderer, renderData, *m_camera, 1.0f, radConfig);
    }

    // Also keep the cubemap probe for specular reflections inside the tent
    auto* probeManager = m_renderer->getLightProbeManager();
    if (probeManager)
    {
        glm::vec3 probePos(0.0f, tentH * 0.5f, veilZ + holyPlaceL * 0.5f);
        AABB tentAABB;
        tentAABB.min = glm::vec3(-tentW / 2.0f - 0.5f, -0.1f, backZ - 0.5f);
        tentAABB.max = glm::vec3(tentW / 2.0f + 0.5f, tentH + 0.5f, frontZ + 0.5f);
        int probeIdx = probeManager->addProbe(probePos, tentAABB, 1.5f);
        auto renderData = scene->collectRenderData();
        m_renderer->captureLightProbe(probeIdx, renderData, *m_camera, 1.0f);
    }

    // =====================================================================
    // CAMERA -- Start outside the courtyard gate facing west
    // =====================================================================
    m_camera->setPosition(glm::vec3(0.0f, 2.5f, courtEastZ + 5.0f));
    m_camera->setYaw(-90.0f);
    m_camera->setPitch(-5.0f);

    // (scene->update(0.0f) now runs before the probe bakes above, where the
    // world matrices are actually needed.)

    Logger::info("Tabernacle scene ready: courtyard (60 pillars, gate, altar, laver), "
                 "tent (4 roof layers, veil, entrance), Ark, Menorah, Table, Incense Altar, "
                 "cloth demo, SH probe grid + cubemap probe");
}

} // namespace Vestige

namespace Vestige
{

void Engine::tickUpdateStartup(float deltaTime)
{
    if (m_updateStartupDone || !m_editor || m_visualTestMode || m_demoFlythroughMode)
    {
        return;
    }
    m_updateStartupTimer += deltaTime;
    if (m_updateStartupTimer < 3.0f)
    {
        return;  // let the first frames settle before touching disk or network
    }
    if (!m_updateCleanup)
    {
        // Copying the user's files out of the previous version and deleting it
        // can take seconds, so a thread of its own does it, not a frame.
        const char* appimage = std::getenv("APPIMAGE");
        m_updateCleanup = std::make_unique<Update::UpdateCleanup>(
            Update::detectInstall(), executableDir(),
            appimage != nullptr ? std::filesystem::path(appimage) : std::filesystem::path());
    }
    UpdateDialog& dialog = m_editor->getUpdateDialog();
    const UpdateSettings& updates = m_settingsEditor->applied().updates;
    const bool wizardDone = m_settings.onboarding.hasCompletedFirstRun
                         && !m_editor->getFirstRunWizard().isOpen();
    if (updates.mode == UpdateCheckMode::Ask && !wizardDone)
    {
        return;  // ask only once the first-run wizard is out of the way
    }
    m_updateStartupDone = true;
    if (shouldAskAboutUpdateChecks(updates, wizardDone))
    {
        dialog.askAboutAutomaticChecks();
    }
    else if (shouldAutoCheckForUpdates(updates))
    {
        dialog.startCheck(/*manual=*/false);
    }
}

}  // namespace Vestige
