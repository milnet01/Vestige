# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT

## @file CMakeLists.txt
## @brief Build configuration for the Vestige application executable.

add_executable(vestige main.cpp cli_args.cpp)

target_link_libraries(vestige PRIVATE vestige_engine)

# Ensure assets are copied before running
add_dependencies(vestige copy_assets)

if(WIN32)
    # The icon and the version Windows shows for the file. GLFW takes the window's
    # icon from the same resource. FILEVERSION holds numbers only.
    string(REGEX MATCH "^[0-9]+\\.[0-9]+\\.[0-9]+" VESTIGE_RC_NUMBERS "${VESTIGE_ENGINE_VERSION}")
    string(REPLACE "." "," VESTIGE_RC_NUMBERS "${VESTIGE_RC_NUMBERS}")
    configure_file(${CMAKE_SOURCE_DIR}/packaging/windows/vestige.rc.in
                   ${CMAKE_CURRENT_BINARY_DIR}/vestige.rc @ONLY)
    target_sources(vestige PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/vestige.rc)
    set_source_files_properties(${CMAKE_CURRENT_BINARY_DIR}/vestige.rc PROPERTIES
        OBJECT_DEPENDS ${CMAKE_SOURCE_DIR}/packaging/windows/vestige.ico)

    # What the installers run for the user's files (3D_E-S0803). They run it
    # alone from a temporary folder, so the C++ runtime is linked in and it takes
    # only the engine files it needs.
    add_executable(vestige-setup-helper WIN32
        setup_helper.cpp
        ${CMAKE_SOURCE_DIR}/engine/core/logger.cpp
        ${CMAKE_SOURCE_DIR}/engine/update/setup_folders.cpp
        ${CMAKE_SOURCE_DIR}/engine/update/setup_messages.cpp
        ${CMAKE_SOURCE_DIR}/engine/update/setup_session.cpp
        ${CMAKE_SOURCE_DIR}/engine/update/stop_signal.cpp
        ${CMAKE_SOURCE_DIR}/engine/update/update_carry.cpp
        ${CMAKE_SOURCE_DIR}/engine/update/update_folders.cpp
        ${CMAKE_SOURCE_DIR}/engine/update/update_version.cpp
        ${CMAKE_SOURCE_DIR}/engine/utils/atomic_write.cpp
        ${CMAKE_SOURCE_DIR}/engine/utils/config_path.cpp
        ${CMAKE_SOURCE_DIR}/engine/utils/sha256.cpp
        ${CMAKE_SOURCE_DIR}/cmake/utf8_code_page.manifest)
    target_include_directories(vestige-setup-helper PRIVATE ${CMAKE_SOURCE_DIR}/engine)
    set_target_properties(vestige-setup-helper PROPERTIES
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    # config_path.cpp calls getenv, which MSVC warns about at this level.
    target_compile_definitions(vestige-setup-helper PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(vestige-setup-helper PRIVATE /W4 /WX)

    # The same helper as Windows Installer can call it, for the .msi: in a DLL, which has
    # the program in it as a resource. Not beside vestige.exe: a release takes every DLL there
    # (release.yml), and this one belongs in the .msi only.
    set(INSTALLER_DIR ${CMAKE_BINARY_DIR}/installer)
    set(HELPER_TO_PACK ${INSTALLER_DIR}/helper_to_pack.exe)
    add_custom_command(OUTPUT ${HELPER_TO_PACK}
        COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:vestige-setup-helper> ${HELPER_TO_PACK}
        DEPENDS vestige-setup-helper)
    configure_file(setup_actions.rc.in ${CMAKE_CURRENT_BINARY_DIR}/setup_actions.rc @ONLY)
    set_source_files_properties(${CMAKE_CURRENT_BINARY_DIR}/setup_actions.rc PROPERTIES
        OBJECT_DEPENDS ${HELPER_TO_PACK})
    add_library(vestige-setup-actions MODULE setup_actions.cpp setup_actions.def
        ${CMAKE_SOURCE_DIR}/engine/update/setup_msi.cpp
        ${CMAKE_CURRENT_BINARY_DIR}/setup_actions.rc ${HELPER_TO_PACK})
    target_include_directories(vestige-setup-actions PRIVATE
        ${CMAKE_SOURCE_DIR}/engine ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(vestige-setup-actions PRIVATE msi)
    set_target_properties(vestige-setup-actions PROPERTIES
        LIBRARY_OUTPUT_DIRECTORY ${INSTALLER_DIR}
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    target_compile_options(vestige-setup-actions PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/W4>
        $<$<COMPILE_LANGUAGE:CXX>:/WX>)
endif()

# -----------------------------------------------------------------------
# Editor launcher — stage the `vestige-editor` wrapper and `.desktop`
# file alongside the binary in the build tree so users can launch
# directly from the build output without `cmake --install`. Same files
# are picked up by install(DIRECTORY) when a system install is requested.
# -----------------------------------------------------------------------
add_custom_target(editor_launcher ALL
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_SOURCE_DIR}/packaging/vestige-editor.sh
        ${CMAKE_BINARY_DIR}/bin/vestige-editor
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_SOURCE_DIR}/packaging/vestige-editor.desktop
        ${CMAKE_BINARY_DIR}/bin/vestige-editor.desktop
    COMMENT "Staging vestige-editor wrapper + .desktop into build/bin/"
)
add_dependencies(vestige editor_launcher)

# Install layout (only invoked via `cmake --install` / CPack):
#   ${prefix}/bin/vestige
#   ${prefix}/bin/vestige-editor
#   ${prefix}/lib/libopenal.so.*   (the one shared library built from external/)
#   ${prefix}/share/applications/vestige-editor.desktop
#   ${prefix}/share/icons/hicolor/512x512/apps/vestige.png
#   ${prefix}/share/mime/packages/vestige-scene.xml
#   ${prefix}/share/vestige/assets/   (component vestige_assets; where
#       engine/utils/asset_locator.cpp looks for `<prefix>/bin/../share/vestige/assets`)
# The assets are the build tree's merged copy, so build `copy_assets` (part of
# ALL) before installing. Third-party dependencies install nothing: the
# top-level CMakeLists.txt adds external/ with EXCLUDE_FROM_ALL.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    install(TARGETS vestige RUNTIME DESTINATION bin)
    install(PROGRAMS ${CMAKE_SOURCE_DIR}/packaging/vestige-editor.sh
            DESTINATION bin
            RENAME vestige-editor)
    install(FILES ${CMAKE_SOURCE_DIR}/packaging/vestige-editor.desktop
            DESTINATION share/applications)
    install(FILES ${CMAKE_SOURCE_DIR}/packaging/vestige.png
            DESTINATION share/icons/hicolor/512x512/apps)
    install(FILES ${CMAKE_SOURCE_DIR}/packaging/vestige-scene.xml
            DESTINATION share/mime/packages)
    # OpenAL Soft is built here as a shared library (LGPL, so never static) and
    # the binary loads it at run time: ship it, and let the binary find it.
    install(TARGETS OpenAL LIBRARY DESTINATION lib NAMELINK_SKIP)
    set_target_properties(vestige PROPERTIES INSTALL_RPATH "$ORIGIN/../lib")
    install(DIRECTORY ${CMAKE_BINARY_DIR}/bin/assets
            DESTINATION share/vestige
            COMPONENT vestige_assets)
endif()
