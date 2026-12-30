// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file main.cpp
/// @brief Vestige application entry point.
///
/// Single binary hosts both the editor UI and the runtime walkthrough.
/// CLI flags control which mode the window opens in and whether a custom
/// scene replaces the built-in demo. Invoked by default with no flags,
/// the editor opens on the demo scene (this is what the `vestige-editor`
/// wrapper / `.desktop` entry launches).
#include "cli_args.h"
#include "core/engine.h"
#include "core/logger.h"
#include "platform/folder_dialog.h"
#include "update/update_cleanup.h"
#include "update/update_installer.h"
#include "utils/asset_locator.h"
#include "utils/config_path.h"

#include <exception>
#include <filesystem>
#include <functional>
#include <string>

static int runEngine(int argc, char* argv[]);

int main(int argc, char* argv[])
{
    // Kept so a self-update can relaunch with the user's arguments (3D_E-0729).
    Vestige::Update::setLaunchArguments(argc, argv);
    // runEngine catches initialization's throws itself (the Window
    // constructor throws when GLFW, the window or GL 4.5 is missing). This
    // catches whatever else escapes, so the process returns the exit code
    // cli_args.h documents instead of aborting, and the log is flushed.
    try
    {
        return runEngine(argc, argv);
    }
    catch (const std::exception& e)
    {
        Vestige::Logger::fatal(std::string("Engine initialization failed — ") + e.what());
        Vestige::Logger::closeLogFile();
        return 1;
    }
}

static int runEngine(int argc, char* argv[])
{
    Vestige::EngineConfig config;
    config.window.title = std::string("Vestige Engine v") + VESTIGE_ENGINE_VERSION;
    config.window.width = 1280;
    config.window.height = 720;
    config.window.isVsyncEnabled = true;
    config.assetPath = "";  // empty ⇒ auto-locate after arg parsing (--assets sets it)

    int exitCode = 0;
    if (!parseArgs(argc, argv, config, exitCode))
    {
        return exitCode;
    }

    // First of all that reads the assets: a failed update can leave some of the
    // files Vestige cannot start without beside it (3D_E-0729 §4.6). Its log is one
    // of its own, as the engine opens the usual one later.
    const Vestige::Update::InstallKind installKind = Vestige::Update::detectInstall();
    Vestige::Update::putBackAtStart(installKind, Vestige::executableDir(), []
    {
        namespace ConfigPath = Vestige::ConfigPath;
        Vestige::Logger::openLogFile(ConfigPath::getLogDir(ConfigPath::getConfigDir()));
    });

    // Resolve the asset root in layers:
    //   A. auto-locate — explicit --assets / $VESTIGE_ASSETS, else the assets
    //      shipped next to the binary, else the working directory (this is what
    //      makes the AppImage / tarball / zip run from any directory);
    //   B. a previously-remembered path; then a native folder-picker, whose valid
    //      choice is persisted so the user is not asked again.
    {
        const std::string autoResolved = Vestige::resolveAssetPath(config.assetPath);
        const std::string remembered =
            Vestige::readRememberedAssetPath().value_or(std::string{});
        const auto isValid = [](const std::string& p) {
            return Vestige::isAssetDir(std::filesystem::path(p));
        };
        // A batch run (visual test, stills, fly-through, acoustics bake) has
        // nobody to answer a folder dialog, so it gets no picker (C-196).
        const std::function<std::string()> picker = config.isUnattended()
            ? std::function<std::string()>([] { return std::string(); })
            : std::function<std::string()>(Vestige::pickAssetFolder);
        const Vestige::AssetRootChoice choice = Vestige::chooseAssetRoot(
            autoResolved, remembered, isValid, picker);
        if (choice.path.empty())
        {
            Vestige::Logger::fatal(
                "Could not locate the 'assets' directory next to the executable or "
                "in the current directory, and no folder was selected. Pass "
                "--assets <path> or set VESTIGE_ASSETS.");
            return 1;
        }
        if (choice.persist)
        {
            Vestige::writeRememberedAssetPath(choice.path);
        }
        // Absolute, so every relative asset path resolves against one fixed
        // folder however the root was given (--assets foo, a picker, the
        // environment), and the editor's asset browser builds paths from the
        // same root (3D_E-0874).
        std::error_code absEc;
        std::filesystem::path absRoot =
            std::filesystem::absolute(choice.path, absEc).lexically_normal();
        if (!absRoot.has_filename())
        {
            absRoot = absRoot.parent_path();  // "foo/" normalises with a trailing separator
        }
        config.assetPath = absEc ? choice.path : absRoot.string();
    }
    Vestige::Logger::info("Asset root: " + Vestige::Logger::fileNameForLog(config.assetPath));

    Vestige::Engine engine;

    // Caught here, not only in main: ~Engine closes the log file, so an error
    // caught after the Engine is gone reaches the console but not the log.
    try
    {
        if (!engine.initialize(config))
        {
            Vestige::Logger::fatal("Engine initialization failed — exiting");
            return 1;
        }
    }
    catch (const std::exception& e)
    {
        Vestige::Logger::fatal(std::string("Engine initialization failed — ") + e.what());
        return 1;
    }

    bool succeeded = false;
    try
    {
        // Offline acoustic bake (--bake-acoustics): initialize() has loaded the
        // scene; the bake creates its RigidBody bodies (normally made by the
        // frame loop), bakes the sidecar, and we exit without entering the loop.
        if (config.bakeAcousticsAndExit)
        {
            const bool ok = engine.bakeActiveSceneAcoustics();
            engine.shutdown();
            return ok ? 0 : 1;
        }
        succeeded = engine.run();
    }
    catch (const std::exception& e)
    {
        Vestige::Logger::fatal(std::string("Engine stopped on an error — ") + e.what());
        return 1;
    }
    engine.shutdown();

    return succeeded ? 0 : 1;
}
