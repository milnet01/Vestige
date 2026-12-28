include(FetchContent)

# ---------------------------------------------------------------------------
# Helper: silence informational deprecation warnings from upstream
# vendored dependencies that still declare an old cmake_minimum_required
# value. The warning is purely a hint to the upstream maintainer
# ("update your VERSION argument") and adds noise to our build log
# without indicating any real problem on our side.
#
# Usage:
#     _vestige_silence_upstream_dep_warnings()
#     FetchContent_MakeAvailable(some_old_dep)
#     _vestige_restore_dep_warnings()
#
# CMAKE_WARN_DEPRECATED is restored immediately after, so deprecation
# warnings about OUR code still surface normally.
# ---------------------------------------------------------------------------
macro(_vestige_silence_upstream_dep_warnings)
    set(_vestige_warn_dep_save ${CMAKE_WARN_DEPRECATED})
    set(CMAKE_WARN_DEPRECATED OFF CACHE BOOL "" FORCE)
endmacro()
macro(_vestige_restore_dep_warnings)
    set(CMAKE_WARN_DEPRECATED ${_vestige_warn_dep_save} CACHE BOOL "" FORCE)
    unset(_vestige_warn_dep_save)
endmacro()

# ---------------------------------------------------------------------------
# IF THIS BREAKS — FetchContent compatibility notes for future maintainers.
# ---------------------------------------------------------------------------
#
# Several FetchContent_Declare blocks below use the pattern:
#
#     FetchContent_Declare(name ... SOURCE_SUBDIR __engine_defines_target__)
#     FetchContent_MakeAvailable(name)
#
# This is a deliberate trick. The engine wants to populate (download +
# extract) a dependency without invoking add_subdirectory on its
# upstream CMakeLists — usually because the engine defines its own
# INTERFACE / STATIC library target from the populated source tree
# (e.g. imgui_lib, tinygltf, vestige_assets which has no CMakeLists at
# all). Pointing SOURCE_SUBDIR at a non-existent path tells
# FetchContent_MakeAvailable "populate but skip add_subdirectory".
#
# Why this pattern, and not FetchContent_Populate?
#   - CMake 3.27 deprecated direct FetchContent_Populate(name) calls
#     under policy CMP0169. The Populate function is scheduled for
#     eventual removal in some future CMake.
#   - SOURCE_SUBDIR has been stable since CMake 3.18; project min is
#     3.21. The trick is widely used for header-only / asset-only deps
#     and CMake has no announced deprecation for it.
#
# IF a future CMake breaks this pattern (e.g. by failing when
# SOURCE_SUBDIR points at a non-existent path), the migration paths in
# rough order of effort:
#
#   1. OVERRIDE_FIND_PACKAGE (CMake 3.24+) — declare the dep and route
#      a find_package() call through FetchContent. Only works for some
#      shapes (deps that already publish a *Config.cmake).
#
#   2. Use the dep's upstream CMakeLists.txt with EXCLUDE_FROM_ALL
#      (CMake 3.28+) — keeps the dep's targets out of the default ALL
#      target while letting us link them. Works when upstream has a
#      build system; the cost is that upstream's targets clutter the
#      project namespace.
#
#   3. ExternalProject_Add(... DOWNLOAD_ONLY ...) — completely
#      separate configure step from the parent build. Bulletproof but
#      heavy: requires a second cmake invocation.
#
#   4. A small CMake module wrapping file(DOWNLOAD) +
#      file(ARCHIVE_EXTRACT) — bypasses FetchContent entirely. Most
#      work to write but most resilient to FetchContent API churn.
#
#   5. Vendor the dep directly (commit it to external/<name>/) — same
#      trade-off as we already make for stb / glad / dr_libs. Loses
#      the version-pin benefit and adds repo size.
#
# Hedge: see the "CMake version matrix" note in ROADMAP.md
# Post-Release Commitments — CI should test against multiple CMake
# versions to catch silent regressions before they hit production builds.
# ---------------------------------------------------------------------------

# GLFW — windowing and input
# HELD at 3.4 below the latest release (3.5.1): 3.5.1 unloads libXext at
# glfwTerminate, and LeakSanitizer then reports the memory libXext still held
# as leaked, failing the Debug+ASan test gate. Rule-8 row and re-test trigger:
# DEPENDENCY_STANDARDS.md §4.
FetchContent_Declare(
    glfw
    GIT_REPOSITORY https://github.com/glfw/glfw.git
    GIT_TAG        3.4
    GIT_SHALLOW    TRUE
)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
# GLFW 3.4 and later build a Wayland backend by default, which requires wayland-scanner
# at configure time — a build tool the CI/release runners don't reliably have.
# We ship an X11 backend (universal on Linux via XWayland), matching the
# pre-3.4 behaviour. Flip this ON (and install wayland-scanner in CI) if native
# Wayland support is wanted later.
set(GLFW_BUILD_WAYLAND OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_X11 ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(glfw)

# GLM — mathematics
FetchContent_Declare(
    glm
    GIT_REPOSITORY https://github.com/g-truc/glm.git
    GIT_TAG        1.0.3
    GIT_SHALLOW    TRUE
)
_vestige_silence_upstream_dep_warnings()
FetchContent_MakeAvailable(glm)
_vestige_restore_dep_warnings()
# GLM's include dirs are promoted to SYSTEM in engine/CMakeLists.txt via the
# explicit Detour-style pattern (works on CMake 3.21.0 and later) — keep the
# fix in one place rather than fragmenting it across both files.

# tinyexr — EXR image loading (single-header, like stb_image)
FetchContent_Declare(
    tinyexr
    GIT_REPOSITORY https://github.com/syoyo/tinyexr.git
    GIT_TAG        v3.4.0
    GIT_SHALLOW    TRUE
)
_vestige_silence_upstream_dep_warnings()
FetchContent_MakeAvailable(tinyexr)
_vestige_restore_dep_warnings()
# tinyexr's own CMakeLists compiles tinyexr.cc with -Weverything -Werror under
# Clang, so any new Clang warning breaks our build. Third-party warnings are
# silenced as for implot above.
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND NOT MSVC)
    set_source_files_properties(${tinyexr_SOURCE_DIR}/tinyexr.cc
        DIRECTORY ${tinyexr_SOURCE_DIR} PROPERTIES COMPILE_FLAGS "-w")
endif()

# tinygltf — glTF 2.0 model loading
# HELD at v3.0.0 below the latest release (v3.1.0): v3.0.0 is the last release
# with the C++ header tiny_gltf.h that engine/utils/gltf_loader.cpp is written
# against. v3.0.1 leaves only a new C interface, so moving on means rewriting
# the loader. Rule-8 row and re-test trigger: DEPENDENCY_STANDARDS.md §4.
FetchContent_Declare(
    tinygltf
    GIT_REPOSITORY https://github.com/syoyo/tinygltf.git
    GIT_TAG        v3.0.0
    GIT_SHALLOW    TRUE
    # Skip add_subdirectory — the engine defines its own INTERFACE
    # target below using the populated source tree. SOURCE_SUBDIR
    # pointing at a non-existent path silences the CMP0169-deprecated
    # FetchContent_Populate path (CMake 3.18+; project min is 3.21).
    SOURCE_SUBDIR  __engine_defines_target__
)
FetchContent_MakeAvailable(tinygltf)

# loadTextures() in engine/utils/gltf_loader.cpp checks and decodes a model's
# images. tinygltf has no switch for leaving an image in a buffer alone, so the
# engine compiles a copy of the header with that step turned off. The copy is
# in the build tree: an edited checkout could not move to a new tag. When an
# update no longer has this line, look for how that version loads such images.
file(READ "${tinygltf_SOURCE_DIR}/tiny_gltf.h" _tinygltf_header)
set(_tinygltf_buffer_image_step "      if (image.bufferView != -1) {")
string(FIND "${_tinygltf_header}" "${_tinygltf_buffer_image_step}" _tinygltf_step_at)
if(_tinygltf_step_at EQUAL -1)
    message(FATAL_ERROR "tinygltf changed how it loads images: see external/CMakeLists.txt")
endif()
string(REPLACE "${_tinygltf_buffer_image_step}"
       "      if (false) {  // Vestige: loadTextures() reads it"
       _tinygltf_header "${_tinygltf_header}")
set(_tinygltf_copy_dir "${CMAKE_CURRENT_BINARY_DIR}/tinygltf")
file(WRITE "${_tinygltf_copy_dir}/tiny_gltf.h.new" "${_tinygltf_header}")
file(COPY_FILE "${_tinygltf_copy_dir}/tiny_gltf.h.new" "${_tinygltf_copy_dir}/tiny_gltf.h"
     ONLY_IF_DIFFERENT)
unset(_tinygltf_header)

# The copy first, then the checkout for the json.hpp it includes.
set(tinygltf_INCLUDE_DIRS "${_tinygltf_copy_dir}" "${tinygltf_SOURCE_DIR}")
add_library(tinygltf INTERFACE)
target_include_directories(tinygltf INTERFACE ${tinygltf_INCLUDE_DIRS})
# Make the folders available to parent scope (for engine include paths)
set(tinygltf_INCLUDE_DIRS ${tinygltf_INCLUDE_DIRS} PARENT_SCOPE)

# FreeType — font rendering
FetchContent_Declare(
    freetype
    GIT_REPOSITORY https://github.com/freetype/freetype.git
    GIT_TAG        VER-2-15-0
    GIT_SHALLOW    TRUE
)
set(FT_DISABLE_HARFBUZZ ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BROTLI ON CACHE BOOL "" FORCE)
set(FT_DISABLE_PNG ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BZIP2 ON CACHE BOOL "" FORCE)
set(FT_DISABLE_ZLIB OFF CACHE BOOL "" FORCE)
_vestige_silence_upstream_dep_warnings()
FetchContent_MakeAvailable(freetype)
_vestige_restore_dep_warnings()

# Dear ImGui — immediate-mode GUI.
# Pinned to 4cb21e4 (docking branch tip, 2026-05-28) for reproducible builds.
# We need the docking branch (panel docking is not in any tagged release), so
# the pin is a docking-branch commit rather than a version tag. Bump deliberately
# — re-pin to a newer docking commit when a feature/fix is needed, not implicitly.
# No GIT_SHALLOW: shallow fetch of a non-tip SHA is unreliable once upstream moves.
FetchContent_Declare(
    imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG        4cb21e4a1e6a1fe19617c5c64ffba051ddd274e7
    # Engine defines `imgui_lib` STATIC target below from the
    # populated tree — SOURCE_SUBDIR skip pattern (CMake 3.18+).
    SOURCE_SUBDIR  __engine_defines_target__
)
FetchContent_MakeAvailable(imgui)
add_library(imgui_lib STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_demo.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
)
target_include_directories(imgui_lib PUBLIC
    ${imgui_SOURCE_DIR}
    ${imgui_SOURCE_DIR}/backends
)
target_link_libraries(imgui_lib PUBLIC glfw)
target_compile_options(imgui_lib PRIVATE -w)
set(imgui_SOURCE_DIR ${imgui_SOURCE_DIR} PARENT_SCOPE)

# ImGuizmo — 3D transform gizmos for the editor. Latest release tag (1.10).
# 1.10 moved the sources under src/ and adopted Dear ImGui 1.92.8's
# AddPolyline(…, thickness, flags) order; older commits passed a hard-coded
# `true` as flags, which 1.92.8 rejects ("Did you swap 'thickness' and
# 'flags'?"), so the gizmo's plane handles failed to draw.
FetchContent_Declare(
    imguizmo
    GIT_REPOSITORY https://github.com/CedricGuillemet/ImGuizmo.git
    GIT_TAG        1.10
    # Engine defines `imguizmo_lib` STATIC target below — SOURCE_SUBDIR skip.
    SOURCE_SUBDIR  __engine_defines_target__
)
FetchContent_MakeAvailable(imguizmo)
add_library(imguizmo_lib STATIC
    ${imguizmo_SOURCE_DIR}/src/ImGuizmo.cpp
)
target_include_directories(imguizmo_lib PUBLIC ${imguizmo_SOURCE_DIR}/src)
target_link_libraries(imguizmo_lib PUBLIC imgui_lib)
target_compile_options(imguizmo_lib PRIVATE -w)
set(imguizmo_SOURCE_DIR ${imguizmo_SOURCE_DIR} PARENT_SCOPE)

# imgui-filebrowser — file browser dialog for ImGui (header-only, C++17 std::filesystem)
# Pinned to 47a1884 (master tip, 2025-09-24) for reproducible builds. Upstream
# ships no version tags, so the pin is a master commit. Bump deliberately.
FetchContent_Declare(
    imgui_filebrowser
    GIT_REPOSITORY https://github.com/AirGuanZ/imgui-filebrowser.git
    GIT_TAG        47a1884524d6a3df5d99f70ecc82e1ed0ccd26cf
    # Engine defines `imgui_filebrowser` INTERFACE target below — SOURCE_SUBDIR skip.
    SOURCE_SUBDIR  __engine_defines_target__
)
FetchContent_MakeAvailable(imgui_filebrowser)
add_library(imgui_filebrowser INTERFACE)
target_include_directories(imgui_filebrowser INTERFACE ${imgui_filebrowser_SOURCE_DIR})
target_link_libraries(imgui_filebrowser INTERFACE imgui_lib)

# imgui-node-editor — node graph editor widget for visual scripting (MIT, Phase 9E-3)
# See docs/phases/phase_09e3_research.md for the library survey + fallback strategy.
#
# v0.9.4 builds against ImGui 1.92.x as released, so the configure-time
# string patches v0.9.3 needed are gone. It also fixes 3D_E-0761: v0.9.3's
# canvas left its first draw command's clip rect in canvas space, so the
# Script Editor grid drew only in a top-left strip (upstream #260).
# Fetched as the release archive rather than a git checkout: the old
# patches edited the checkout in place, and a git update cannot move a
# dirty checkout to a new tag.
#
# CMP0135 NEW dates extracted files at extraction (CMake 3.24+). Set here
# for the directory, so later archive fetches below get it too.
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()
FetchContent_Declare(
    imgui_node_editor
    URL      https://github.com/thedmd/imgui-node-editor/archive/refs/tags/v0.9.4.tar.gz
    URL_HASH SHA256=14189f3c36289411469004a4101d97d9741fb68be90ea1b09beaaaa7405c05ed
    # Engine defines `imgui_node_editor_lib` STATIC target below — SOURCE_SUBDIR skip.
    SOURCE_SUBDIR  __engine_defines_target__
)
FetchContent_MakeAvailable(imgui_node_editor)

# The archive keeps upstream's file dates, which predate objects an existing
# build tree compiled from an older version, so those would not be rebuilt.
# Re-date the sources once per extraction: a new extraction replaces the
# directory, marker included. CMP0135 does this only from CMake 3.24.
set(_ne_marker "${imgui_node_editor_SOURCE_DIR}/.vestige-redated")
if(NOT EXISTS "${_ne_marker}")
    file(GLOB _ne_sources "${imgui_node_editor_SOURCE_DIR}/*.cpp"
                          "${imgui_node_editor_SOURCE_DIR}/*.h"
                          "${imgui_node_editor_SOURCE_DIR}/*.inl")
    file(TOUCH ${_ne_sources} "${_ne_marker}")
    unset(_ne_sources)
endif()
unset(_ne_marker)

add_library(imgui_node_editor_lib STATIC
    ${imgui_node_editor_SOURCE_DIR}/imgui_node_editor.cpp
    ${imgui_node_editor_SOURCE_DIR}/imgui_node_editor_api.cpp
    ${imgui_node_editor_SOURCE_DIR}/imgui_canvas.cpp
    ${imgui_node_editor_SOURCE_DIR}/crude_json.cpp
)
target_include_directories(imgui_node_editor_lib PUBLIC ${imgui_node_editor_SOURCE_DIR})
target_link_libraries(imgui_node_editor_lib PUBLIC imgui_lib)
# Suppress warnings from third-party code (same policy as imgui_lib / imguizmo_lib).
target_compile_options(imgui_node_editor_lib PRIVATE -w)
set(imgui_node_editor_SOURCE_DIR ${imgui_node_editor_SOURCE_DIR} PARENT_SCOPE)

# nlohmann/json — JSON serialization (header-only, MIT)
# Use URL tarball to avoid cloning the ~150 MB repo
FetchContent_Declare(json
    URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
)
FetchContent_MakeAvailable(json)

# Jolt Physics — physics engine (MIT license)
FetchContent_Declare(
    JoltPhysics
    GIT_REPOSITORY https://github.com/jrouwe/JoltPhysics.git
    GIT_TAG        v5.7.0
    GIT_SHALLOW    TRUE
    SOURCE_SUBDIR  Build
)
# v5.6.0 adds compute backends (DX12, Vulkan, Metal and a CPU emulation), all
# ON by default. The engine uses none of them: the GPU ones would pull in the
# Vulkan / DirectX toolchains, and the CPU one exports JPH_USE_CPU_COMPUTE to
# every target linking Jolt. So all four stay off.
set(JPH_USE_DX12 OFF CACHE BOOL "" FORCE)
set(JPH_USE_VK OFF CACHE BOOL "" FORCE)
set(JPH_USE_MTL OFF CACHE BOOL "" FORCE)
set(JPH_USE_CPU_COMPUTE OFF CACHE BOOL "" FORCE)
set(TARGET_UNIT_TESTS OFF CACHE BOOL "" FORCE)
set(TARGET_HELLO_WORLD OFF CACHE BOOL "" FORCE)
set(TARGET_PERFORMANCE_TEST OFF CACHE BOOL "" FORCE)
set(TARGET_SAMPLES OFF CACHE BOOL "" FORCE)
set(TARGET_VIEWER OFF CACHE BOOL "" FORCE)
set(CPP_RTTI_ENABLED ON CACHE BOOL "" FORCE)
set(ENABLE_ALL_WARNINGS OFF CACHE BOOL "" FORCE)
# Jolt defaults to the STATIC MSVC runtime (/MT); the rest of the engine + app
# use the default dynamic runtime (/MD), so linking Jolt.lib into vestige.exe
# fails with LNK2038 (RuntimeLibrary mismatch). Force Jolt onto the dynamic
# runtime to match. No-op on non-MSVC toolchains.
set(USE_STATIC_MSVC_RUNTIME_LIBRARY OFF CACHE BOOL "" FORCE)
# Jolt defaults to exceptions OFF, and on MSVC that adds _HAS_EXCEPTIONS=0 as a
# PUBLIC definition, so it reached every target linking Jolt, the engine
# included. In that mode MSVC's std::exception keeps the message pointer instead
# of copying it, so an engine `throw std::runtime_error("..." + name)` carried a
# pointer into a freed temporary and what() read garbage on Windows only
# (found 2026-09-28 by ExpressionEvalVectorOps.DotThrowsWithDescriptiveMessage_Sc3,
# which passed only when earlier tests left the freed bytes intact). The engine
# uses exceptions, so Jolt is built with them too; the guard below keeps the
# definition from coming back.
set(CPP_EXCEPTIONS_ENABLED ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(JoltPhysics)
get_target_property(_jolt_iface_defs Jolt INTERFACE_COMPILE_DEFINITIONS)
if(_jolt_iface_defs MATCHES "_HAS_EXCEPTIONS=0")
    message(FATAL_ERROR
        "Jolt exports _HAS_EXCEPTIONS=0 to its dependents; the engine throws "
        "exceptions, so their messages would dangle on MSVC. Keep "
        "CPP_EXCEPTIONS_ENABLED ON (see the comment above).")
endif()

# ImPlot — 2D plotting extension for ImGui (MIT)
# Pinned to 1351ab2 (master, 2026-05-10), four commits past the latest release
# tag v1.0. One of them is "fix: ImDrawList::AddRect() signature change in 19276
# (#703)": v1.0 predates Dear ImGui 1.92.8's AddRect(…, thickness, flags) order
# that we build against. Move to the first tag that contains that fix.
FetchContent_Declare(
    implot
    GIT_REPOSITORY https://github.com/epezent/implot.git
    GIT_TAG        1351ab2c46d7a05a60f3533047bfba8a953520a1
)
FetchContent_MakeAvailable(implot)
add_library(implot_lib STATIC
    ${implot_SOURCE_DIR}/implot.cpp
    ${implot_SOURCE_DIR}/implot_items.cpp
)
target_include_directories(implot_lib PUBLIC ${implot_SOURCE_DIR})
target_link_libraries(implot_lib PUBLIC imgui_lib)
target_compile_options(implot_lib PRIVATE -w)

# OpenAL Soft — spatial audio (LGPL 2.0+)
FetchContent_Declare(
    openal-soft
    GIT_REPOSITORY https://github.com/kcat/openal-soft.git
    GIT_TAG        1.25.2
    GIT_SHALLOW    TRUE
)
set(ALSOFT_UTILS OFF CACHE BOOL "" FORCE)
set(ALSOFT_EXAMPLES OFF CACHE BOOL "" FORCE)
set(ALSOFT_INSTALL OFF CACHE BOOL "" FORCE)
set(ALSOFT_INSTALL_CONFIG OFF CACHE BOOL "" FORCE)
set(ALSOFT_INSTALL_HRTF_DATA OFF CACHE BOOL "" FORCE)
set(ALSOFT_INSTALL_AMBDEC_PRESETS OFF CACHE BOOL "" FORCE)
set(ALSOFT_INSTALL_UTILS OFF CACHE BOOL "" FORCE)
# CMake 4.5 builds the compiler's `import std` module for every target with
# C++ modules, as OpenAL Soft 1.25.2 has, though OpenAL never imports std.
# With GCC 16 that build fails on OpenAL's own -Werror=undef (std.cc tests
# undefined feature macros). Hiding the std module metadata stops the build.
set(_vestige_std_modules_json "${CMAKE_CXX_STDLIB_MODULES_JSON}")
set(CMAKE_CXX_STDLIB_MODULES_JSON "")
FetchContent_MakeAvailable(openal-soft)
set(CMAKE_CXX_STDLIB_MODULES_JSON "${_vestige_std_modules_json}")
# Clang 20+ only: OpenAL Soft turns -Wfunction-effects into an error even with
# ALSOFT_WERROR OFF, and its own code trips it (alc/alu.cpp, 1.25.2 under Clang
# 23). A warning in upstream code is upstream's to fix; keep it a warning so the
# Clang CI build compiles. GCC and MSVC never see the flag.
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND NOT MSVC)
    foreach(_alsoft_target OpenAL alsoft.common)
        if(TARGET ${_alsoft_target})
            target_compile_options(${_alsoft_target} PRIVATE -Wno-error=function-effects -Wno-unknown-warning-option)
        endif()
    endforeach()
endif()

# libebur128 — EBU R128 / ITU-R BS.1770 loudness measurement (MIT, Phase 10 AX9).
# Used at clip-decode time (engine/audio/audio_loudness.cpp) to measure each
# clip's integrated loudness (LUFS) so the engine can normalise perceived
# loudness across clips. Forced static (BUILD_SHARED_LIBS saved + restored)
# so the build doesn't ship an extra .so; MIT licensing makes static linking
# safe (unlike OpenAL's LGPL, which we link dynamically). Upstream pins
# cmake_minimum_required(2.8.12), which CMake 3.27+ rejects — raise the policy
# floor for this dep only (same fix as Recast below), then restore it.
FetchContent_Declare(
    ebur128
    GIT_REPOSITORY https://github.com/jiixyj/libebur128.git
    GIT_TAG        v1.2.6
    GIT_SHALLOW    TRUE
)
set(_vestige_shared_save "${BUILD_SHARED_LIBS}")
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
# The engine, app, and test binaries compile -fPIE; libebur128's static target
# is only built position-independent when WITH_STATIC_PIC is ON (upstream
# default OFF). Without this, linking the non-PIC libebur128.a into a PIE
# target fails with `relocation R_X86_64_32 ... can not be used when making a
# PIE object` on hardened toolchains. WITH_STATIC_PIC is libebur128-specific,
# so it needs no save/restore.
set(WITH_STATIC_PIC ON CACHE BOOL "" FORCE)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5 CACHE STRING "" FORCE)
_vestige_silence_upstream_dep_warnings()
FetchContent_MakeAvailable(ebur128)
_vestige_restore_dep_warnings()
unset(CMAKE_POLICY_VERSION_MINIMUM CACHE)
if(_vestige_shared_save STREQUAL "")
    unset(BUILD_SHARED_LIBS CACHE)
else()
    set(BUILD_SHARED_LIBS ${_vestige_shared_save} CACHE BOOL "" FORCE)
endif()
unset(_vestige_shared_save)
# The `ebur128` target sets only an internal EBUR128_INCLUDE_DIR cache var, not
# a PUBLIC include on the target — add the public header dir so consumers that
# link `ebur128` (the engine) resolve <ebur128.h>.
target_include_directories(ebur128 PUBLIC ${ebur128_SOURCE_DIR}/ebur128)
set(ebur128_SOURCE_DIR ${ebur128_SOURCE_DIR} PARENT_SCOPE)

# enkiTS — CPU task scheduler (MT2, Phase 10.6 job system). zlib license.
# Backs engine/core/job_system.{h,cpp}. C++11 library; builds cleanly under our
# C++17. Static only (no shared .so), no examples/install. See
# docs/phases/phase_10_6_design.md for the wrapper design + library rationale.
FetchContent_Declare(
    enkiTS
    GIT_REPOSITORY https://github.com/dougbinks/enkiTS.git
    GIT_TAG        v1.12
    GIT_SHALLOW    TRUE
)
set(ENKITS_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(ENKITS_BUILD_SHARED OFF CACHE BOOL "" FORCE)
set(ENKITS_INSTALL OFF CACHE BOOL "" FORCE)
_vestige_silence_upstream_dep_warnings()
FetchContent_MakeAvailable(enkiTS)
_vestige_restore_dep_warnings()
# enkiTS uses a directory-scoped include_directories() internally, so the target
# exposes no include for consumers. Attach the header dir as a SYSTEM INTERFACE
# include so anything linking `enkiTS` resolves <TaskScheduler.h> and the
# engine's -Werror flag set doesn't police the third-party header.
target_include_directories(enkiTS SYSTEM INTERFACE ${enkits_SOURCE_DIR}/src)

# Recast Navigation — navmesh generation and pathfinding (ZLib license)
FetchContent_Declare(
    recastnavigation
    GIT_REPOSITORY https://github.com/recastnavigation/recastnavigation.git
    GIT_TAG        v1.6.0
    GIT_SHALLOW    TRUE
)
set(RECASTNAVIGATION_DEMO OFF CACHE BOOL "" FORCE)
set(RECASTNAVIGATION_TESTS OFF CACHE BOOL "" FORCE)
set(RECASTNAVIGATION_EXAMPLES OFF CACHE BOOL "" FORCE)
# Recast's CMakeLists.txt uses cmake_minimum_required(VERSION 3.0) which is
# deprecated in CMake 3.27+. Allow it to configure anyway.
set(CMAKE_POLICY_VERSION_MINIMUM 3.5 CACHE STRING "" FORCE)
_vestige_silence_upstream_dep_warnings()
FetchContent_MakeAvailable(recastnavigation)
_vestige_restore_dep_warnings()
# Restore policy version for subsequent projects
unset(CMAKE_POLICY_VERSION_MINIMUM CACHE)

# Google Test — unit testing
FetchContent_Declare(
    googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG        v1.18.0
    GIT_SHALLOW    TRUE
)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

# VestigeAssets — large CC0 textures (Poly Haven 4K diffuse JPGs,
# .blend.zip archives, extracted blend dirs). Split out from the
# engine repo to keep clones small. See ASSET_LICENSES.md and the
# top-level CMakeLists.txt copy_assets target — when enabled, it
# merges this repo's assets/ into the build output alongside the
# in-engine small assets.
#
# The repo has no CMakeLists.txt — Populate (not MakeAvailable) so
# CMake just clones it without trying to add_subdirectory. The
# clone path is exposed as ${vestige_assets_SOURCE_DIR}.
#
# Default OFF while milnet01/VestigeAssets is still private
# (pending full CC0 provenance re-audit before the v1.0.0 release).
# Fresh public clones build cleanly without authentication: the
# engine's demo scene uses the smaller in-engine 2K CC0 textures
# (Poly Haven plank_flooring_04, the glTF sample models, Arimo font)
# and falls back to flat-colour materials where the 4K variants
# would normally be. Set VESTIGE_FETCH_ASSETS=ON explicitly (and
# authenticate to the private repo) to opt in; once VestigeAssets
# goes public the default will flip back to ON.
option(VESTIGE_FETCH_ASSETS
    "Pull large CC0 assets from milnet01/VestigeAssets via FetchContent (private until ~v1.0.0)" OFF)
if(VESTIGE_FETCH_ASSETS)
    FetchContent_Declare(
        vestige_assets
        GIT_REPOSITORY https://github.com/milnet01/VestigeAssets.git
        GIT_TAG        v0.1.0
        GIT_SHALLOW    TRUE
        # SOURCE_SUBDIR points at a path that does not exist inside the
        # assets repo (which has no CMakeLists.txt). This tells the
        # newer FetchContent_MakeAvailable pattern to populate-only
        # without trying to add_subdirectory, and avoids the
        # CMP0169-deprecated direct call to FetchContent_Populate.
        # SOURCE_SUBDIR has been available since CMake 3.18; project
        # min is 3.21 so no bump needed.
        SOURCE_SUBDIR  __no_cmakelists_in_assets_repo__
    )
    FetchContent_MakeAvailable(vestige_assets)
    set(VESTIGE_ASSETS_DIR "${vestige_assets_SOURCE_DIR}" CACHE INTERNAL
        "Path to the populated VestigeAssets clone")
endif()

# ---------------------------------------------------------------------------
# tinyfiledialogs — native OS file/folder dialogs (vendored single .c, Zlib).
# Used by the asset folder-picker fallback (engine/platform/folder_dialog.cpp)
# when the engine can't auto-locate its assets. Built as its own static lib so
# the C source never receives the engine's C++ PCH (same reasoning as glad).
# ---------------------------------------------------------------------------
add_library(tinyfiledialogs STATIC
    ${CMAKE_CURRENT_SOURCE_DIR}/tinyfiledialogs/tinyfiledialogs.c)
target_include_directories(tinyfiledialogs PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/tinyfiledialogs)

# ---------------------------------------------------------------------------
# Monocypher 4.0.3 — Ed25519 signature check + BLAKE2b for the self-updater
# (3D_E-0729, docs/specs/3D_E-0729-self-update.md §4.4). Vendored from the
# release tarball; the four files match tag 4.0.3 apart from the version-stamp
# comment. BSD-2-Clause or CC0. Own static lib so the C source never receives
# the engine's C++ PCH; SYSTEM include so -Werror does not police it.
# ---------------------------------------------------------------------------
add_library(monocypher STATIC
    ${CMAKE_CURRENT_SOURCE_DIR}/monocypher/monocypher.c
    ${CMAKE_CURRENT_SOURCE_DIR}/monocypher/monocypher-ed25519.c)
target_include_directories(monocypher SYSTEM PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/monocypher)

# ---------------------------------------------------------------------------
# libcurl — HTTPS for the self-updater (3D_E-0729, spec §4.5). MIT-style curl
# licence. Linux links the system libcurl (engine/CMakeLists.txt,
# find_package), which linuxdeploy bundles into the AppImage. Windows has no
# system libcurl, so it is built here, static, HTTP-only, over Schannel (the
# OS TLS and certificate store), with every optional codec and protocol off.
# ---------------------------------------------------------------------------
if(WIN32)
    FetchContent_Declare(
        curl
        GIT_REPOSITORY https://github.com/curl/curl.git
        GIT_TAG        curl-8_23_0
        GIT_SHALLOW    TRUE
    )
    set(_vestige_shared_save "${BUILD_SHARED_LIBS}")
    set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
    set(BUILD_CURL_EXE OFF CACHE BOOL "" FORCE)
    set(BUILD_STATIC_LIBS ON CACHE BOOL "" FORCE)
    set(BUILD_LIBCURL_DOCS OFF CACHE BOOL "" FORCE)
    set(BUILD_MISC_DOCS OFF CACHE BOOL "" FORCE)
    set(ENABLE_CURL_MANUAL OFF CACHE BOOL "" FORCE)
    set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(CURL_USE_SCHANNEL ON CACHE BOOL "" FORCE)
    set(CURL_USE_OPENSSL OFF CACHE BOOL "" FORCE)
    set(CURL_USE_LIBPSL OFF CACHE BOOL "" FORCE)
    set(CURL_USE_LIBSSH2 OFF CACHE BOOL "" FORCE)
    set(CURL_ZLIB OFF CACHE STRING "" FORCE)
    set(CURL_BROTLI OFF CACHE STRING "" FORCE)
    set(CURL_ZSTD OFF CACHE STRING "" FORCE)
    set(USE_NGHTTP2 OFF CACHE BOOL "" FORCE)
    set(USE_LIBIDN2 OFF CACHE BOOL "" FORCE)
    # curl 8.23.0 dropped HTTP_ONLY: every other protocol is switched off by name.
    foreach(_vestige_curl_proto DICT FILE FTP GOPHER IMAP IPFS LDAP LDAPS MQTT
            POP3 RTSP SMTP TELNET TFTP WEBSOCKETS)
        set(CURL_DISABLE_${_vestige_curl_proto} ON CACHE BOOL "" FORCE)
    endforeach()
    set(CURL_DISABLE_INSTALL ON CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(curl)
    set(BUILD_SHARED_LIBS "${_vestige_shared_save}" CACHE BOOL "" FORCE)
endif()