# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT
#
# wixnative.exe, with which WiX packs the files into the .msi, made from WiX 7.0.1's own
# source by scripts/build_wix.py (3D_E-S0803). WIX_SOURCE is the folder of that source.
# WiX's own project files need its NuGet packages; this needs only the compiler.
cmake_minimum_required(VERSION 3.25)
project(wixnative LANGUAGES CXX)

file(GLOB dutil_sources "${WIX_SOURCE}/src/libs/dutil/WixToolset.DUtil/*.cpp")
# It needs SQL Server Compact's SDK; wixnative does not use it.
list(FILTER dutil_sources EXCLUDE REGEX "/sceutil\\.cpp$")
list(LENGTH dutil_sources dutil_count)
if(dutil_count EQUAL 0)
    message(FATAL_ERROR "No WiX source in WIX_SOURCE: ${WIX_SOURCE}")
endif()
set(native "${WIX_SOURCE}/src/wix/wixnative")

# As in WiX's src/Directory.vcxproj.props.
set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreaded)
add_compile_definitions(WIN32 _WINDOWS _WIN32_MSI=500 _WIN32_WINNT=0x0600
    _CRT_STDIO_LEGACY_WIDE_SPECIFIERS _WINSOCK_DEPRECATED_NO_WARNINGS)
add_compile_options(/guard:cf /Zc:threadSafeInit-)

# The linker takes from the library only what wixnative uses.
add_library(dutil STATIC ${dutil_sources})
target_include_directories(dutil PUBLIC "${WIX_SOURCE}/src/libs/dutil/WixToolset.DUtil/inc"
    PRIVATE "${WIX_SOURCE}/src/libs/dutil/WixToolset.DUtil")

file(GLOB native_sources "${native}/*.cpp")
add_executable(wixnative ${native_sources} "${native}/wixnative.manifest")
target_compile_definitions(wixnative PRIVATE UNICODE _UNICODE)
target_link_libraries(wixnative PRIVATE dutil crypt32 cabinet msi wintrust
    advapi32 comdlg32 user32 oleaut32 gdi32 shell32 ole32 version)
