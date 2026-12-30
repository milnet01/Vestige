// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file wine_check.h
/// @brief Whether a Windows build of the tests runs on Wine, for the few things
///        Wine does not do as Windows does.
#pragma once

#ifdef _WIN32
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <windows.h>
#endif

namespace Vestige::Testing
{

inline bool runsOnWine()
{
#ifdef _WIN32
    return ::GetProcAddress(::GetModuleHandleW(L"ntdll.dll"), "wine_get_version") != nullptr;
#else
    return false;
#endif
}

}  // namespace Vestige::Testing
