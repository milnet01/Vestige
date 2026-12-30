// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file cli_args.cpp
/// @brief Implementation of the Vestige CLI parser (see cli_args.h).

#include "cli_args.h"

#include "core/logger.h"

#include <charconv>
#include <cstring>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

namespace Vestige
{

namespace
{

/// The accepted --isolate-feature names, comma-separated, for messages.
std::string isolateFeatureNameList()
{
    std::string list;
    for (const char* name : EngineConfig::ISOLATE_FEATURE_NAMES)
    {
        list += list.empty() ? name : std::string(", ") + name;
    }
    return list;
}

/// Fetches the value that must follow @a argv[i]. When it is missing, prints
/// what is needed and the --help hint, sets @a exitCode to 2 and returns null.
const char* takeValue(int argc, char* argv[], int& i, const char* what, int& exitCode)
{
    if (i + 1 >= argc)
    {
        std::cerr << argv[i] << " requires " << what << "\n"
                  << "Run '" << argv[0] << " --help' for usage.\n";
        exitCode = 2;
        return nullptr;
    }
    return argv[++i];
}

/// True when @a arg starts with @a prefix.
bool hasPrefix(const char* arg, std::string_view prefix)
{
    return std::strncmp(arg, prefix.data(), prefix.size()) == 0;
}

constexpr std::string_view kIsolateFeaturePrefix = "--isolate-feature=";
constexpr std::string_view kProfileLogPrefix     = "--profile-log=";
constexpr std::string_view kFrameLogPrefix       = "--frame-log=";
constexpr std::string_view kWindowSizePrefix     = "--window-size=";
constexpr std::string_view kStreetDemoPrefix     = "--street-demo=";
/// Larger than any display the engine targets; refuses a slip of the hand.
constexpr int kMaxWindowDimension = 16384;

/// Reads how many people the street gets; nothing when it is no whole number
/// from 0 to MAX_STREET_PEOPLE.
std::optional<int> parseStreetPeople(std::string_view text)
{
    int count = 0;
    const char* end = text.data() + text.size();
    const auto [stop, error] = std::from_chars(text.data(), end, count);
    if (error != std::errc{} || stop != end || count < 0
        || count > EngineConfig::MAX_STREET_PEOPLE)
    {
        return std::nullopt;
    }
    return count;
}

/// Reads "1920x1080": two whole numbers from 1 to kMaxWindowDimension with
/// one 'x' between and nothing else.
bool parseWindowSize(const char* text, int& width, int& height)
{
    int values[2] = {0, 0};
    int which = 0;
    int digits = 0;
    for (const char* c = text; *c != '\0'; ++c)
    {
        if (*c >= '0' && *c <= '9')
        {
            values[which] = values[which] * 10 + (*c - '0');
            ++digits;
            if (values[which] > kMaxWindowDimension)
            {
                return false;
            }
        }
        else if (*c == 'x' && which == 0 && digits > 0)
        {
            which = 1;
            digits = 0;
        }
        else
        {
            return false;
        }
    }
    if (which != 1 || digits == 0 || values[0] < 1 || values[1] < 1)
    {
        return false;
    }
    width = values[0];
    height = values[1];
    return true;
}

bool isIsolateFeatureName(const std::string& name)
{
    for (const char* known : EngineConfig::ISOLATE_FEATURE_NAMES)
    {
        if (name == known)
        {
            return true;
        }
    }
    return false;
}

} // namespace

void printUsage(const char* argv0)
{
    std::cout
        << "Vestige — 3D exploration engine\n"
        << "\n"
        << "Usage: " << argv0 << " [OPTIONS] [SCENE]\n"
        << "\n"
        << "With no options the editor opens on the built-in demo scene.\n"
        << "\n"
        << "Options:\n"
        << "  --editor                Open in editor mode (default).\n"
        << "  --play                  Skip the editor UI and start the\n"
        << "                          first-person walkthrough directly.\n"
        << "                          Inside the engine, Esc toggles back\n"
        << "                          to editor mode.\n"
        << "  --player                Play as a shipped game would: like\n"
        << "                          --play, but Esc opens the pause menu\n"
        << "                          (Resume / Settings / Quit) instead of\n"
        << "                          the editor.\n"
        << "  --scene PATH            Load a .scene file on startup,\n"
        << "                          replacing the built-in demo. PATH\n"
        << "                          is resolved against the current\n"
        << "                          directory first, then\n"
        << "                          <assets>/scenes/PATH.\n"
        << "  SCENE                   A bare .scene path, the same as\n"
        << "                          --scene SCENE (what a file manager\n"
        << "                          passes when it opens a scene).\n"
        << "  --assets PATH           Override the asset directory\n"
        << "                          (default: \"assets\").\n"
        << "  --bake-acoustics PATH   Load the scene at PATH, bake its\n"
        << "                          acoustic probe IRs into its\n"
        << "                          <scene>_acoustics/ sidecar, and exit.\n"
        << "                          Needs a display (or xvfb) like\n"
        << "                          --visual-test. For asset pipelines.\n"
        << "  --visual-test           Run the automated visual-test\n"
        << "                          harness and exit. Used by CI.\n"
        << "  --demo-flythrough       Fly the camera along a built-in path\n"
        << "                          over the meadow, or once round the\n"
        << "                          middle of any other terrain, with no\n"
        << "                          input, then exit. For recording demo\n"
        << "                          videos and timed runs.\n"
        << "  --demo-capture DIR      Like --demo-flythrough, but step time\n"
        << "                          by exactly 1/30 s per frame and save\n"
        << "                          every frame to DIR as a numbered PNG,\n"
        << "                          so the video is smooth at any speed.\n"
        << "  --stills FILE           Save one picture per camera spot in\n"
        << "                          FILE, then exit. One spot per line:\n"
        << "                          name x y z yaw pitch. Write y as ~1.7\n"
        << "                          for 1.7 m above the ground. Pictures\n"
        << "                          go to Testing/visual_tests/run_<time>/.\n"
        << "  --isolate-feature=NAME  Disable one feature for visual-test\n"
        << "                          bisection. NAME is one of:\n"
        << "                          " << isolateFeatureNameList() << ".\n"
        << "                          The ibl names remove IBL's light,\n"
        << "                          not its cost, so they cannot time it.\n"
        << "  --profile-log[=PATH]    Enable the profiler and append ~1 Hz\n"
        << "                          per-pass CPU/GPU timings to PATH as CSV\n"
        << "                          (default: vestige_profile_<ts>.csv in the\n"
        << "                          current directory). For bottleneck\n"
        << "                          analysis of the benchmark scene.\n"
        << "  --frame-log=PATH        Write every frame's timings to PATH, in\n"
        << "                          frameledger's run file format.\n"
        << "  --window-size=WxH       Open the window at this size for this run,\n"
        << "                          such as 1920x1080, whatever the saved\n"
        << "                          display settings say. For benchmarking at\n"
        << "                          a known size.\n"
        << "  --no-vsync              Disable vertical sync so the frame rate runs\n"
        << "                          uncapped. For benchmarking: with vsync on,\n"
        << "                          FPS reports the display's refresh rate, not\n"
        << "                          what the frame actually costs.\n"
        << "  --material-demo         Open the legacy material-test-cube demo\n"
        << "                          (PBR / glass / emissive / skeletal-\n"
        << "                          animation bench) instead of the default\n"
        << "                          natural meadow scene.\n"
        << "  --street-demo[=COUNT]   Open a market street with COUNT walking\n"
        << "                          figures, 0 to 200 (default 20). Add --play\n"
        << "                          to walk among them, or\n"
        << "                          --demo-flythrough for a timed run.\n"
        << "  --biblical-demo         Maintainer-only: open the built-in\n"
        << "                          Tabernacle scene instead of the\n"
        << "                          neutral demo. Requires the private\n"
        << "                          assets/textures/tabernacle/ set,\n"
        << "                          which is not in public clones.\n"
        << "  -h, --help              Print this message and exit.\n"
        << "\n"
        << "Examples:\n"
        << "  " << argv0 << "                   # open editor with demo scene\n"
        << "  " << argv0 << " --play            # first-person walkthrough\n"
        << "  " << argv0 << " --scene my.scene  # open a saved scene\n"
        << "\n"
        << "Full docs: ARCHITECTURE.md, README.md\n";
}

bool parseArgs(int argc, char* argv[], EngineConfig& config, int& exitCode)
{
    for (int i = 1; i < argc; i++)
    {
        const char* arg = argv[i];

        if (std::strcmp(arg, "-h") == 0 || std::strcmp(arg, "--help") == 0)
        {
            printUsage(argv[0]);
            exitCode = 0;
            return false;
        }
        else if (std::strcmp(arg, "--editor") == 0)
        {
            // Default — explicit form is accepted for symmetry with --play
            // and so desktop launchers can be unambiguous. It restores the
            // whole default, so it also undoes --player's game screens.
            config.startInPlayMode   = false;
            config.enableGameScreens = false;
        }
        else if (std::strcmp(arg, "--play") == 0)
        {
            config.startInPlayMode = true;
        }
        else if (std::strcmp(arg, "--player") == 0)
        {
            config.startInPlayMode   = true;
            config.enableGameScreens = true;
        }
        else if (std::strcmp(arg, "--scene") == 0)
        {
            const char* path = takeValue(argc, argv, i, "a path argument", exitCode);
            if (path == nullptr)
            {
                return false;
            }
            if (!config.startupScene.empty())
            {
                std::cerr << "--scene: a startup scene was already given\n";
                exitCode = 2;
                return false;
            }
            config.startupScene = path;
        }
        else if (std::strcmp(arg, "--test-fail-after-window") == 0)
        {
            // Test-only, so not in printUsage (tests/process/fatal_reaches_log.py).
            config.testFailAfterWindow = true;
        }
        else if (std::strcmp(arg, "--assets") == 0)
        {
            const char* path = takeValue(argc, argv, i, "a path argument", exitCode);
            if (path == nullptr)
            {
                return false;
            }
            config.assetPath = path;
        }
        else if (std::strcmp(arg, "--bake-acoustics") == 0)
        {
            const char* path = takeValue(argc, argv, i, "a scene path argument", exitCode);
            if (path == nullptr)
            {
                return false;
            }
            if (!config.startupScene.empty())
            {
                std::cerr << "--bake-acoustics: a startup scene was already given\n";
                exitCode = 2;
                return false;
            }
            config.startupScene         = path;
            config.bakeAcousticsAndExit = true;
            Logger::info("Acoustic bake requested for scene: " +
                         config.startupScene);
        }
        else if (std::strcmp(arg, "--visual-test") == 0)
        {
            config.visualTestMode = true;
            Logger::info("Visual test mode enabled via CLI");
        }
        else if (std::strcmp(arg, "--demo-flythrough") == 0)
        {
            config.demoFlythroughMode = true;
            Logger::info("Demo fly-through enabled via CLI");
        }
        else if (std::strcmp(arg, "--demo-capture") == 0)
        {
            const char* dir = takeValue(argc, argv, i, "a directory argument", exitCode);
            if (dir == nullptr)
            {
                return false;
            }
            config.demoFlythroughMode = true;
            config.demoCaptureDir = dir;
            Logger::info("Demo capture enabled: " + config.demoCaptureDir);
        }
        else if (std::strcmp(arg, "--stills") == 0)
        {
            const char* path = takeValue(argc, argv, i, "a path argument", exitCode);
            if (path == nullptr)
            {
                return false;
            }
            const StillsParseResult stills = loadStillsFile(path);
            if (!stills.error.empty())
            {
                std::cerr << "--stills " << path << ": " << stills.error << "\n";
                exitCode = 2;
                return false;
            }
            config.stills = stills.spots;
            config.visualTestMode = true;
            Logger::info("Stills: " + std::to_string(config.stills.size())
                         + " camera spots from " + path);
        }
        else if (hasPrefix(arg, kIsolateFeaturePrefix))
        {
            config.isolateFeature = arg + kIsolateFeaturePrefix.size();
            if (!isIsolateFeatureName(config.isolateFeature))
            {
                std::cerr << "--isolate-feature= needs one of: "
                          << isolateFeatureNameList() << "\n";
                exitCode = 2;
                return false;
            }
            Logger::info("Isolate feature requested: " + config.isolateFeature);
        }
        else if (std::strcmp(arg, "--profile-log") == 0)
        {
            // Bare `--profile-log` (no `=PATH`): store the shared sentinel;
            // Engine::initialize() resolves it to a timestamped default path.
            config.profileLogPath = EngineConfig::PROFILE_LOG_DEFAULT_SENTINEL;
            Logger::info("Profiler CSV logging enabled (default path)");
        }
        else if (hasPrefix(arg, kProfileLogPrefix))
        {
            config.profileLogPath = arg + kProfileLogPrefix.size();
            if (config.profileLogPath.empty())
            {
                std::cerr << "--profile-log= requires a non-empty path\n";
                exitCode = 2;
                return false;
            }
            Logger::info("Profiler CSV logging enabled: " + config.profileLogPath);
        }
        else if (hasPrefix(arg, kFrameLogPrefix))
        {
            config.frameLogPath = arg + kFrameLogPrefix.size();
            if (config.frameLogPath.empty())
            {
                std::cerr << "--frame-log= requires a non-empty path\n";
                exitCode = 2;
                return false;
            }
        }
        else if (hasPrefix(arg, kWindowSizePrefix))
        {
            if (!parseWindowSize(arg + kWindowSizePrefix.size(), config.window.width,
                                 config.window.height))
            {
                std::cerr << "--window-size= needs WIDTHxHEIGHT, such as 1920x1080\n";
                exitCode = 2;
                return false;
            }
            config.window.isSizeFromCommandLine = true;
        }
        else if (std::strcmp(arg, "--no-vsync") == 0)
        {
            // Benchmarking aid: vsync pins the frame to the display's refresh, so
            // frame/FPS numbers in the --profile-log CSV read as the cap rather than
            // as what the frame actually costs. Uncapped, a pass optimisation shows
            // up in FPS instead of only in the per-pass GPU timings.
            config.window.isVsyncEnabled = false;
            Logger::info("VSync disabled via CLI (uncapped frame rate)");
        }
        else if (std::strcmp(arg, "--biblical-demo") == 0)
        {
            config.biblicalDemo = true;
            Logger::info("Biblical demo (Tabernacle) scene requested via CLI");
        }
        else if (std::strcmp(arg, "--street-demo") == 0)
        {
            config.streetDemoPeople = EngineConfig::DEFAULT_STREET_PEOPLE;
        }
        else if (hasPrefix(arg, kStreetDemoPrefix))
        {
            config.streetDemoPeople = parseStreetPeople(arg + kStreetDemoPrefix.size());
            if (!config.streetDemoPeople)
            {
                std::cerr << "--street-demo= needs a whole number from 0 to "
                          << EngineConfig::MAX_STREET_PEOPLE << "\n";
                exitCode = 2;
                return false;
            }
        }
        else if (std::strcmp(arg, "--material-demo") == 0)
        {
            config.materialDemo = true;
            Logger::info("Material-test-cube demo scene requested via CLI");
        }
        else if (arg[0] != '-' && arg[0] != '\0')
        {
            // 3D_E-1050 — a bare path is the startup scene: the desktop entry
            // runs `vestige-editor %f`, so a file manager hands over a path
            // alone. Two scenes are as much an error as two --scene options.
            if (!config.startupScene.empty())
            {
                std::cerr << "A startup scene was already given; cannot also open: " << arg << "\n";
                exitCode = 2;
                return false;
            }
            config.startupScene = arg;
        }
        else
        {
            std::cerr << "Unknown argument: " << arg << "\n";
            std::cerr << "Run '" << argv[0] << " --help' for usage.\n";
            exitCode = 2;
            return false;
        }
    }
    return true;
}

} // namespace Vestige
