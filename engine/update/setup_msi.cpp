// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file setup_msi.cpp
#include "update/setup_msi.h"

namespace Vestige::Update
{

std::wstring helperTroubleMessage(HelperTrouble trouble, bool isFirst, const std::wstring& outer)
{
    const std::wstring what =
        trouble == HelperTrouble::NotStarted
            ? L"Vestige's setup could not start its helper program."
            : L"The helper program of Vestige's setup stopped before its end.";
    const std::wstring why = what + L" A virus scanner may have stopped it.";
    if (trouble == HelperTrouble::NotStarted && isFirst)
    {
        return why + L" Nothing was changed.";
    }
    return why + L" All your files are in the folders whose names begin with app, in:\n\n" + outer
           + L"\n\nRun the setup again, with this folder.";
}

std::wstring volumeOf(std::wstring_view folder)
{
    const auto isSeparator = [](wchar_t letter) { return letter == L'\\' || letter == L'/'; };
    if (folder.size() >= 2 && folder[1] == L':')
    {
        return std::wstring(folder.substr(0, 2)) + L'\\';
    }
    if (folder.size() < 3 || !isSeparator(folder[0]) || !isSeparator(folder[1]))
    {
        return {};
    }
    // The name of the server, and that of the folder it shares.
    std::size_t end = 2;
    for (int names = 0; names < 2; ++names)
    {
        const std::size_t start = end + static_cast<std::size_t>(names);
        end = start;
        while (end < folder.size() && !isSeparator(folder[end]))
        {
            ++end;
        }
        if (end == start)
        {
            return {};
        }
    }
    return std::wstring(folder.substr(0, end)) + L'\\';
}

}  // namespace Vestige::Update
