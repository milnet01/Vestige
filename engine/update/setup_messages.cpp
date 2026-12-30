// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file setup_messages.cpp
/// @brief The texts that the .msi shows for the setup helper. The setup .exe has its own.
#include "update/setup_messages.h"

#include "update/update_folders.h"

#include <algorithm>
#include <vector>

namespace fs = std::filesystem;

namespace Vestige::Update
{

namespace
{

std::string shown(const fs::path& path)
{
    std::string text = nameForLog(path);
#ifdef _WIN32
    std::replace(text.begin(), text.end(), '/', '\\');
#endif
    return text;
}

/// The first thing of Vestige's beside `app` that could not be deleted.
fs::path leftover(const fs::path& outer)
{
    const fs::path app = outer / "app";
    std::vector<fs::path> folders = numberedFolders(withSuffix(app, ".old-done-"));
    const std::vector<fs::path> previous = previousInstalls(app);
    const std::vector<fs::path> updater = updaterFolders(app);
    folders.insert(folders.end(), previous.begin(), previous.end());
    folders.insert(folders.end(), updater.begin(), updater.end());
    for (const fs::path& folder : folders)
    {
        if (isVestigeFolder(folder))
        {
            return folder;
        }
    }
    const SetAsideMark mark = readSetAsideMark(outer);
    return mark == SetAsideMark::None || mark == SetAsideMark::Foreign
               ? outer
               : outer / SET_ASIDE_MARKER_NAME;
}

std::string removeMessage(SetupExit result, const fs::path& outer)
{
    const fs::path app = outer / "app";
    switch (result)
    {
    case SetupExit::FilesLeft:
        return "Vestige was removed. The files that are yours, or may be, are still in:\n\n"
               + shown(app);
    case SetupExit::FilesNotCopied:
        return "Vestige was not removed completely, because some of your files could not be"
               " copied. All your files are in the folders whose names begin with app, in:\n\n"
               + shown(outer);
    case SetupExit::FolderLeft:
        return "Vestige was removed, but this could not be deleted. Another program may have it"
               " open:\n\n"
               + shown(leftover(outer))
               + (isTaken(app) ? "\n\nYour own files are in:\n\n" + shown(app) : "");
    default:
        return "Vestige was not removed completely. All your files are still in the folders whose"
               " names begin with app, in:\n\n"
               + shown(outer)
               + "\n\nDo not delete those folders by hand. Uninstall Vestige again. If Windows no"
                 " longer lists it, first install it again in this folder.";
    }
}

std::string goBackMessage(SetupExit result, const fs::path& outer)
{
    if (result == SetupExit::FolderLeft)
    {
        return "Vestige was not installed, and everything is as it was before, but this copy of the"
               " new version could not be deleted. Another program may have it open:\n\n"
               + shown(leftover(outer));
    }
    if (result == SetupExit::Running)
    {
        return "Vestige was not installed. This setup put nothing back, because Vestige is running,"
               " another setup of it is at work, or another program has one of its files open. All"
               " your files are in the folders whose names begin with app, in:\n\n"
               + shown(outer) + "\n\nOnce that is over, run the setup again.";
    }
    return "Vestige was not installed, and its setup could not put everything back as it was. All"
           " your files are in the folders whose names begin with app, in:\n\n"
           + shown(outer) + "\n\nClose Vestige if it is running, and run its setup again.";
}

std::string carryMessage(SetupExit result, const fs::path& outer)
{
    if (result == SetupExit::FilesNotCopied)
    {
        return "Vestige was installed, but some of your files or links could not be moved into it."
               " Vestige tries again each time it starts. Until then they are in the folders whose"
               " names begin with app.old, in:\n\n"
               + shown(outer);
    }
    return "Vestige's setup did not finish. All your files are in the folders whose names begin"
           " with app, in:\n\n"
           + shown(outer) + "\n\nRun it again.";
}

/// Why an install, repair or uninstall cannot begin. Only what runs is called running.
std::string whyRunningMessage(const fs::path& outer, const SetupHost& host)
{
    if (host.runsFrom(outer / "app").value_or(false)
        || host.runsFrom(outer / "app.old").value_or(false))
    {
        return "Vestige is running. Close it, and try again. Nothing was changed.";
    }
    if (!host.hasTurn() || isAnotherSetupAtWork(outer, host.installer(), host.isRunning))
    {
        return "Another setup of Vestige is at work. Let it finish, and try again. Nothing was"
               " changed.";
    }
    return "Windows does not let Vestige's folder be moved now:\n\n" + shown(outer / "app")
           + "\n\nAn update may be at work there, or another program may have a file or folder in"
             " it open. Try again in a few minutes. Nothing was changed.";
}

}  // namespace

std::string setupMessage(SetupExit result, std::string_view verb, const fs::path& outer,
                         const SetupHost& host)
{
    if (verb == "remove")
    {
        return removeMessage(result, outer);
    }
    if (verb == "go-back")
    {
        return goBackMessage(result, outer);
    }
    if (verb == "carry")
    {
        return carryMessage(result, outer);
    }
    switch (result)
    {
    case SetupExit::Running:
        return whyRunningMessage(outer, host);
    case SetupExit::NotVestige:
        return "Vestige's setup needs this name, but what has it is not known to be Vestige's:\n\n"
               + shown(whatIsNotVestiges(outer).value_or(outer))
               + "\n\nIt was left as it is. Move or rename it, and try again. A first install can"
                 " also use another folder.";
    case SetupExit::SystemFolder:
        return "Vestige cannot be installed in a folder of the system:\n\n" + shown(outer)
               + "\n\nIt saves files in its own folder, which Windows does not allow there. Choose"
                 " another folder. Nothing was changed.";
    case SetupExit::NotPutBack:
        return "Vestige's setup stopped, and could not put everything back as it was. All your"
               " files are in the folders whose names begin with app, in:\n\n"
               + shown(outer) + "\n\nRun the setup again: it puts Vestige back.";
    default:
        return "Vestige's setup could not make or change files in this folder:\n\n" + shown(outer)
               + "\n\nTry again. A first install can also use another folder.";
    }
}

}  // namespace Vestige::Update
