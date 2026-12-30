# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT

## @file CMakeLists.txt
## @brief Build configuration for the Vestige engine static library.

# Collect all engine source files
set(ENGINE_SOURCES
    core/logger.cpp
    core/timer.cpp
    core/stop_signal.cpp
    core/event_bus.cpp
    core/system_registry.cpp
    core/job_system.cpp
    systems/atmosphere_system.cpp
    systems/particle_system.cpp
    systems/water_system.cpp
    systems/vegetation_system.cpp
    systems/terrain_system.cpp
    systems/cloth_system.cpp
    systems/destruction_system.cpp
    systems/dismemberment_system.cpp
    systems/ragdoll_system.cpp
    systems/crowd_system.cpp
    systems/mind_system.cpp
    systems/motion_matching_system.cpp
    systems/animation_event_system.cpp
    systems/character_system.cpp
    systems/footstep_system.cpp
    systems/interaction_system.cpp
    systems/impact_audio_system.cpp
    systems/lighting_system.cpp
    core/window.cpp
    core/window_state.cpp
    core/input_manager.cpp
    core/engine.cpp
    core/demo_breakables.cpp
    core/demo_interaction.cpp
    core/demo_talking_head.cpp
    core/demo_characters.cpp
    core/demo_walker.cpp
    core/demo_street.cpp
    core/engine_paths.cpp
    core/first_person_controller.cpp
    scene/component.cpp
    scene/entity.cpp
    scene/joint_space.cpp
    scene/mesh_renderer.cpp
    scene/scene.cpp
    scene/scene_manager.cpp
    scene/camera_component.cpp
    scene/camera_mode.cpp
    scene/particle_emitter.cpp
    scene/gpu_particle_emitter.cpp
    scene/particle_presets.cpp
    scene/sprite_component.cpp
    scene/rigid_body_2d_component.cpp
    scene/collider_2d_component.cpp
    scene/tilemap_component.cpp
    scene/camera_2d_component.cpp
    scene/character_controller_2d_component.cpp
    scene/shmup_controller_2d_component.cpp
    scene/game_templates_2d.cpp
    resource/resource_manager.cpp
    renderer/shader.cpp
    renderer/mesh.cpp
    renderer/camera.cpp
    renderer/renderer.cpp
    renderer/texture.cpp
    renderer/caustics_params.cpp
    renderer/material.cpp
    renderer/framebuffer.cpp
    renderer/fullscreen_quad.cpp
    renderer/cascaded_shadow_map.cpp
    renderer/skybox.cpp
    renderer/point_shadow_map.cpp
    renderer/taa.cpp
    renderer/font.cpp
    renderer/font_stack.cpp
    renderer/text_renderer.cpp
    renderer/color_grading_lut.cpp
    renderer/color_grading_presets.cpp
    renderer/color_vision_filter.cpp
    renderer/fog.cpp
    renderer/volumetric_fog.cpp
    renderer/volumetric_fog_pass.cpp
    accessibility/photosensitive_safety.cpp
    accessibility/post_process_accessibility.cpp
    ui/subtitle.cpp
    ui/subtitle_renderer.cpp
    ui/text_wrap.cpp
    ui/caption_map.cpp
    ui/game_screen.cpp
    ui/ui_accessible.cpp
    input/input_bindings.cpp
    input/input_bindings_wire.cpp
    renderer/instance_buffer.cpp
    renderer/readback_queue.cpp
    renderer/equirect_to_cubemap.cpp
    renderer/environment_map.cpp
    renderer/ibl_capture_sequence.cpp
    renderer/ibl_prefilter.cpp
    renderer/light_probe.cpp
    renderer/light_probe_manager.cpp
    renderer/sampler_fallback.cpp
    renderer/directional_shadow_uniforms.cpp
    renderer/scoped_blend_state.cpp
    renderer/scoped_cull_face.cpp
    renderer/scoped_shadow_depth_state.cpp
    renderer/sh_probe_grid.cpp
    renderer/gi_bake_setup.cpp
    renderer/frame_diagnostics.cpp
    renderer/debug_draw.cpp
    renderer/depth_reducer.cpp
    renderer/smaa.cpp
    renderer/mesh_pool.cpp
    renderer/indirect_buffer.cpp
    renderer/particle_renderer.cpp
    renderer/gpu_particle_system.cpp
    renderer/sprite_atlas.cpp
    renderer/sprite_renderer.cpp
    renderer/tilemap_renderer.cpp
    resource/model.cpp
    platform/folder_dialog.cpp
    utils/asset_locator.cpp
    utils/obj_loader.cpp
    utils/gltf_loader.cpp
    utils/procedural_mesh.cpp
    utils/wall_mesh.cpp
    utils/mesh_recipe.cpp
    utils/catmull_rom_spline.cpp
    utils/gltf_loader_impl.cpp
    utils/cube_loader.cpp
    utils/json_size_cap.cpp
    utils/sha256.cpp
    utils/utf8.cpp
    utils/rtl.cpp
    localization/string_table.cpp
    localization/localization_service.cpp
    utils/config_path.cpp
    utils/atomic_write.cpp
    utils/path_sandbox.cpp
    utils/asset_path.cpp
    # Self-updater (3D_E-0729)
    update/update_version.cpp
    update/update_release.cpp
    update/update_signature.cpp
    update/update_installer.cpp
    update/stop_signal.cpp
    update/update_carry.cpp
    update/update_folders.cpp
    update/update_cleanup.cpp
    update/windows_app_list.cpp
    update/setup_folders.cpp
    update/setup_messages.cpp
    update/setup_msi.cpp
    update/setup_session.cpp
    update/notes_markup.cpp
    update/http_transport.cpp
    update/update_service.cpp
    core/settings.cpp
    core/settings_migration.cpp
    core/settings_apply.cpp
    editor/editor.cpp
    editor/dialog_layout.cpp
    editor/editor_viewport_tools.cpp
    editor/ui_scale.cpp
    editor/editor_camera.cpp
    editor/entity_actions.cpp
    editor/gizmo_drag.cpp
    editor/entity_factory.cpp
    editor/light_color.cpp
    editor/selection.cpp
    editor/play_camera.cpp
    editor/play_session.cpp
    editor/play_snapshot.cpp
    editor/panels/held_field.cpp
    editor/panels/hierarchy_panel.cpp
    editor/panels/history_panel.cpp
    editor/panels/import_dialog.cpp
    editor/panels/inspector_panel.cpp
    editor/panels/add_component.cpp
    editor/panels/asset_browser_panel.cpp
    editor/panels/sprite_panel.cpp
    editor/panels/tilemap_panel.cpp
    editor/panels/localization_debug_panel.cpp
    editor/prefab_system.cpp
    editor/command_history.cpp
    editor/file_menu.cpp
    editor/recent_files.cpp
    editor/scene_color_look.cpp
    editor/scene_fog_settings.cpp
    editor/older_2d_scene.cpp
    editor/scene_serializer.cpp
    editor/material_preview.cpp
    editor/tools/brush_tool.cpp
    editor/tools/brush_preview.cpp
    editor/tools/terrain_brush.cpp
    editor/panels/environment_panel.cpp
    editor/panels/terrain_panel.cpp
    editor/commands/terrain_sculpt_command.cpp
    editor/commands/group_entities_command.cpp
    editor/commands/cutout_opening_command.cpp
    editor/widgets/animation_curve.cpp
    editor/widgets/color_gradient.cpp
    editor/widgets/curve_editor_widget.cpp
    editor/widgets/gradient_editor_widget.cpp
    editor/widgets/node_editor_widget.cpp
    scene/water_surface.cpp
    renderer/water_renderer.cpp
    renderer/water_fbo.cpp
    renderer/foliage_renderer.cpp
    renderer/grass_renderer.cpp
    renderer/tree_renderer.cpp
    environment/environment_forces.cpp
    environment/density_map.cpp
    environment/foliage_chunk.cpp
    environment/foliage_manager.cpp
    environment/spline_path.cpp
    environment/biome_preset.cpp
    environment/terrain.cpp
    environment/ground_query.cpp
    environment/scatter_palette.cpp
    environment/terrain_material_set.cpp
    environment/meadow_terrain.cpp
    environment/scene_environment_reset.cpp
    renderer/terrain_renderer.cpp
    formula/expression.cpp
    formula/formula.cpp
    formula/expression_eval.cpp
    formula/formula_library.cpp
    formula/physics_templates.cpp
    formula/audio_templates.cpp
    formula/codegen_cpp.cpp
    formula/codegen_glsl.cpp
    formula/lut_generator.cpp
    formula/lut_loader.cpp
    formula/curve_fitter.cpp
    formula/formula_preset.cpp
    formula/quality_manager.cpp
    formula/node_graph.cpp
    formula/sensitivity_analysis.cpp
    formula/formula_benchmark.cpp
    formula/formula_doc_generator.cpp
    animation/skeleton.cpp
    animation/skeleton_pose.cpp
    animation/humanoid_rig.cpp
    animation/animation_clip.cpp
    animation/animation_sampler.cpp
    animation/animation_state_machine.cpp
    animation/skeleton_animator.cpp
    animation/easing.cpp
    animation/tween.cpp
    animation/ik_solver.cpp
    animation/ik_component.cpp
    animation/animation_state_machine_component.cpp
    animation/morph_target.cpp
    animation/sprite_animation.cpp
    animation/facial_presets.cpp
    animation/eye_controller.cpp
    animation/facial_animation.cpp
    animation/facial_animation_component.cpp
    animation/viseme_map.cpp
    animation/audio_analyzer.cpp
    animation/lip_sync.cpp
    animation/lip_sync_component.cpp
    animation/feature_vector.cpp
    animation/kd_tree.cpp
    animation/motion_database.cpp
    animation/trajectory_predictor.cpp
    animation/inertialization.cpp
    animation/motion_matcher.cpp
    animation/motion_preprocessor.cpp
    animation/mirror_generator.cpp
    animation/motion_database_cache.cpp
    animation/motion_matching_component.cpp
    physics/physics_world.cpp
    physics/static_collider_bodies.cpp
    physics/rigid_body.cpp
    physics/triangle_weld.cpp
    physics/joint_component.cpp
    physics/physics_scene_sync.cpp
    physics/physics_character_controller.cpp
    physics/terrain_height_field.cpp
    physics/physics_constraint.cpp
    physics/physics_debug.cpp
    physics/cloth_simulator.cpp
    physics/cloth_wind_model.cpp
    physics/cloth_component.cpp
    physics/cloth_presets.cpp
    physics/fabric_material.cpp
    physics/bvh.cpp
    physics/cloth_mesh_collider.cpp
    physics/collider_generator.cpp
    physics/spatial_hash.cpp
    physics/deformable_mesh.cpp
    physics/grab_system.cpp
    physics/stasis_system.cpp
    physics/fracture.cpp
    physics/fracture_pieces.cpp
    physics/breakable_component.cpp
    physics/dismemberable_component.cpp
    physics/ragdoll_component.cpp
    physics/ground_probe.cpp
    physics/severed_limb.cpp
    physics/ragdoll_preset.cpp
    physics/ragdoll.cpp
    physics/dismemberment_zones.cpp
    physics/dismemberment.cpp
    scene/interactable_component.cpp
    scene/freezable_component.cpp
    scene/pressure_plate_component.cpp
    renderer/dynamic_mesh.cpp
    profiler/gpu_timer.cpp
    profiler/cpu_profiler.cpp
    profiler/drm_fdinfo.cpp
    profiler/memory_tracker.cpp
    profiler/performance_profiler.cpp
    profiler/profile_log.cpp
    profiler/frame_ledger_log.cpp
    profiler/machine_load.cpp
    profiler/run_inputs.cpp
    editor/panels/performance_panel.cpp
    editor/panels/validation_panel.cpp
    editor/panels/script_editor_panel.cpp
    editor/panels/welcome_panel.cpp
    editor/panels/texture_viewer_panel.cpp
    editor/panels/hdri_viewer_panel.cpp
    editor/panels/model_viewer_panel.cpp
    editor/panels/navigation_panel.cpp
    editor/panels/audio_panel.cpp
    editor/panels/fog_panel.cpp
    editor/panels/ui_layout_panel.cpp
    editor/panels/ui_runtime_panel.cpp
    editor/panels/template_dialog.cpp
    editor/panels/water_presets.cpp
    editor/panels/first_run_wizard.cpp
    editor/panels/update_dialog.cpp
    editor/panels/audio_device_dialog.cpp
    editor/panels/settings_editor_panel.cpp
    editor/panels/panel_registry.cpp
    core/settings_editor.cpp
    editor/tools/ruler_tool.cpp
    editor/tools/wall_tool.cpp
    editor/tools/room_tool.cpp
    editor/tools/cutout_tool.cpp
    editor/tools/roof_tool.cpp
    editor/tools/stair_tool.cpp
    editor/tools/path_tool.cpp
    utils/entity_references.cpp
    utils/entity_serializer.cpp
    utils/physics_animation_serializers.cpp
    utils/facial_animation_serializers.cpp
    utils/scene_component_serializers.cpp
    utils/component_serializer_registry.cpp
    utils/material_library.cpp
    utils/material_json.cpp
    utils/json_field.cpp
    testing/demo_flythrough.cpp
    testing/stills_file.cpp
    testing/visual_test_runner.cpp
    renderer/radiosity_baker.cpp
    # Audio system
    audio/audio_engine.cpp
    audio/audio_clip.cpp
    audio/pcm_resample.cpp
    audio/audio_device_question.cpp
    audio/audio_source_component.cpp
    audio/audio_attenuation.cpp
    audio/audio_doppler.cpp
    audio/audio_hrtf.cpp
    audio/audio_output_mode.cpp
    audio/audio_device_hotswap.cpp
    audio/audio_loudness.cpp
    audio/audio_air_absorption.cpp
    audio/audio_lod.cpp
    audio/audio_ducking.cpp
    audio/audio_occlusion.cpp
    audio/audio_reverb.cpp
    audio/reverb_ir_file.cpp
    audio/reverb_ir_pool.cpp
    audio/acoustic_bake.cpp
    audio/acoustic_baker.cpp
    audio/ir_level.cpp
    audio/room_estimate.cpp
    audio/acoustic_bake_job.cpp
    audio/acoustics_stale_tracker.cpp
    audio/audio_ambient.cpp
    audio/audio_music.cpp
    audio/audio_mixer.cpp
    audio/audio_spectrum.cpp
    audio/audio_mix_monitor.cpp
    audio/audio_music_stream.cpp
    audio/audio_music_player.cpp
    audio/audio_source_state.cpp
    audio/procedural/modal_synth.cpp
    audio/procedural/phisem.cpp
    audio/procedural/material_sound_bank.cpp
    systems/audio_system.cpp
    systems/facial_animation_system.cpp
    systems/audio_occlusion_system.cpp
    systems/reverb_system.cpp
    systems/ambient_system.cpp
    systems/music_system.cpp
    # UI/HUD system
    ui/sprite_batch_renderer.cpp
    ui/ui_element.cpp
    ui/ui_canvas.cpp
    ui/ui_label.cpp
    ui/ui_image.cpp
    ui/ui_panel.cpp
    ui/ui_scroll_rows.cpp
    ui/ui_crosshair.cpp
    ui/ui_progress_bar.cpp
    ui/ui_fps_counter.cpp
    ui/ui_world_projection.cpp
    ui/ui_world_label.cpp
    ui/ui_interaction_prompt.cpp
    ui/ui_theme.cpp
    ui/ui_button.cpp
    ui/ui_slider.cpp
    ui/ui_checkbox.cpp
    ui/ui_dropdown.cpp
    ui/ui_keybind_row.cpp
    ui/menu_prefabs.cpp
    ui/graphics_settings_page.cpp
    ui/audio_settings_page.cpp
    ui/controls_settings_page.cpp
    ui/menu_gamepad.cpp
    ui/accessibility_settings_page.cpp
    ui/settings_page_layout.cpp
    ui/ui_notification_toast.cpp
    systems/ui_system.cpp
    # Phase 9F: 2D game support
    systems/sprite_system.cpp
    systems/scene_2d_runtime.cpp
    systems/physics2d_system.cpp
    # Navigation system
    navigation/nav_mesh_builder.cpp
    navigation/nav_mesh_bake_job.cpp
    navigation/nav_mesh_overlay_cache.cpp
    physics/cloth_backend_factory.cpp
    physics/cloth_constraint_graph.cpp
    physics/gpu_cloth_simulator.cpp
    navigation/nav_mesh_query.cpp
    navigation/nav_agent_component.cpp
    navigation/nav_crowd.cpp
    # What people notice, remember and feel
    mind/memory.cpp
    mind/mind_component.cpp
    mind/mind_rules.cpp
    mind/people_library.cpp
    systems/navigation_system.cpp
    # Visual scripting system
    scripting/script_value.cpp
    scripting/pin_id.cpp
    scripting/blackboard.cpp
    scripting/node_type_registry.cpp
    scripting/script_graph.cpp
    scripting/script_instance.cpp
    scripting/script_context.cpp
    scripting/script_component.cpp
    scripting/scripting_system.cpp
    scripting/core_nodes.cpp
    scripting/event_nodes.cpp
    scripting/action_nodes.cpp
    scripting/pure_nodes.cpp
    scripting/flow_nodes.cpp
    scripting/latent_nodes.cpp
    scripting/script_templates.cpp
    scripting/script_compiler.cpp
    # glad OpenGL loader
    ${CMAKE_SOURCE_DIR}/external/glad/src/gl.c
    # stb_image implementation
    ${CMAKE_SOURCE_DIR}/external/stb/stb_image_impl.cpp
    ${CMAKE_SOURCE_DIR}/external/stb/stb_image_write_impl.cpp
    # Audio decoder implementations (dr_libs + stb_vorbis)
    ${CMAKE_SOURCE_DIR}/external/dr_libs/dr_libs_impl.cpp
    ${CMAKE_SOURCE_DIR}/external/stb/stb_vorbis_impl.cpp
)

# Create static library
add_library(vestige_engine STATIC ${ENGINE_SOURCES})

# Every program that links the engine takes file names as UTF-8 text.
if(MSVC)
    target_sources(vestige_engine INTERFACE ${CMAKE_SOURCE_DIR}/cmake/utf8_code_page.manifest)
endif()

# Precompiled headers — GLM appears in nearly every engine TU; precompiling it
# once speeds clean builds (engine_pch.h says why the STL is left out). Routed through a
# header file (not inline <angle> headers, which clash with the genexp's own
# <> delimiters) and scoped to C++ only — the target also compiles
# external/glad/src/gl.c, which must not receive a C++ PCH.
target_precompile_headers(vestige_engine PRIVATE
    "$<$<COMPILE_LANGUAGE:CXX>:${CMAKE_CURRENT_SOURCE_DIR}/engine_pch.h>"
)

# Include directories
target_include_directories(vestige_engine
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_SOURCE_DIR}/external/glad/include
        ${CMAKE_SOURCE_DIR}/external/stb
        ${CMAKE_SOURCE_DIR}/external/dr_libs
        ${tinyexr_SOURCE_DIR}
        ${tinygltf_INCLUDE_DIRS}
    PRIVATE
        ${freetype_SOURCE_DIR}/include
)

# tl::expected — vendored single-header fallback for engine/utils/result.h
# on the C++17 baseline (std::expected is C++23-only). SYSTEM so the strict
# -Werror flag set below does not police the third-party header.
target_include_directories(vestige_engine SYSTEM PUBLIC
    ${CMAKE_SOURCE_DIR}/external/tl_expected
)

# frameledger's vendored headers (the --frame-log writer). SYSTEM for the
# same -Werror reason.
target_include_directories(vestige_engine SYSTEM PUBLIC
    ${CMAKE_SOURCE_DIR}/external/frameledger
)
# SMAA reference lookup tables (vendored AreaTex.h / SearchTex.h, MIT), read
# only by renderer/smaa.cpp. SYSTEM for the same -Werror reason.
target_include_directories(vestige_engine SYSTEM PRIVATE
    ${CMAKE_SOURCE_DIR}/external/smaa
)

# Mark third-party headers as SYSTEM to suppress their warnings
get_target_property(JOLT_INCLUDE_DIRS Jolt INTERFACE_INCLUDE_DIRECTORIES)
if(JOLT_INCLUDE_DIRS)
    target_include_directories(vestige_engine SYSTEM PUBLIC ${JOLT_INCLUDE_DIRS})
endif()

# Recast Navigation headers trigger -Wconversion in their inline functions
get_target_property(RECAST_INCLUDE_DIRS RecastNavigation::Recast INTERFACE_INCLUDE_DIRECTORIES)
if(RECAST_INCLUDE_DIRS)
    target_include_directories(vestige_engine SYSTEM PUBLIC ${RECAST_INCLUDE_DIRS})
endif()
get_target_property(DETOUR_INCLUDE_DIRS RecastNavigation::Detour INTERFACE_INCLUDE_DIRECTORIES)
if(DETOUR_INCLUDE_DIRS)
    target_include_directories(vestige_engine SYSTEM PUBLIC ${DETOUR_INCLUDE_DIRS})
endif()

get_target_property(DETOUR_CROWD_INCLUDE_DIRS RecastNavigation::DetourCrowd INTERFACE_INCLUDE_DIRECTORIES)
if(DETOUR_CROWD_INCLUDE_DIRS)
    target_include_directories(vestige_engine SYSTEM PUBLIC ${DETOUR_CROWD_INCLUDE_DIRS})
endif()

# GLM vendored headers trigger -Wsign-conversion in qualifier.hpp (packed_highp
# array indexing on int literal). The CMake 3.25+ shorthand
# `set_target_properties(glm-header-only PROPERTIES SYSTEM TRUE)` is silently
# ignored on the 3.21.0 cmake-compat CI matrix runner — replicate the explicit
# Detour pattern instead: pull GLM's interface include dirs and re-add them
# to vestige_engine as SYSTEM PUBLIC so consumers see -isystem rather than -I.
foreach(_glm_target glm-header-only glm::glm glm)
    if(TARGET ${_glm_target})
        get_target_property(_glm_inc ${_glm_target} INTERFACE_INCLUDE_DIRECTORIES)
        if(_glm_inc)
            target_include_directories(vestige_engine SYSTEM PUBLIC ${_glm_inc})
            break()
        endif()
    endif()
endforeach()

# Link dependencies
target_link_libraries(vestige_engine
    PUBLIC
        glfw
        glm::glm
        tinyexr
        freetype
        imgui_lib
        implot_lib          # AX12 — audio spectrum/waveform viewer (Debug tab)
        imguizmo_lib
        imgui_filebrowser
        imgui_node_editor_lib
        nlohmann_json::nlohmann_json
        Jolt
        OpenAL::OpenAL
        ebur128
        enkiTS
        RecastNavigation::Recast
        RecastNavigation::Detour
        RecastNavigation::DetourCrowd
        tinyfiledialogs
        monocypher          # 3D_E-0729 — update signature check
)

# DXGI gives the profiler this process's video memory on Windows (3D_E-0820);
# PDH gives it the "GPU Engine" counters for the frame log's load (3D_E-0971).
if(WIN32)
    target_link_libraries(vestige_engine PRIVATE dxgi pdh)
endif()

# libcurl for the self-updater (3D_E-0729). Only engine/update/http_transport.cpp
# includes it (INV-4). Windows builds it in external/CMakeLists.txt.
if(NOT WIN32)
    find_package(CURL 8 REQUIRED)
endif()
target_link_libraries(vestige_engine PRIVATE CURL::libcurl)
# miniz (built by tinyexr) unpacks the Windows update zip (3D_E-0729).
target_link_libraries(vestige_engine PRIVATE miniz)
# enkiTS (MT2) carries its header dir as a SYSTEM INTERFACE include (set in
# external/CMakeLists.txt), so linking it above propagates <TaskScheduler.h>
# -Werror-safe — no extra include wiring needed here.

# libebur128 (AX9) is a C library; mark its header dir SYSTEM so the engine's
# -Werror/-Wconversion flag set doesn't police the third-party <ebur128.h>
# (same treatment as Jolt / Recast / GLM above).
get_target_property(EBUR128_INCLUDE_DIRS ebur128 INTERFACE_INCLUDE_DIRECTORIES)
if(EBUR128_INCLUDE_DIRS)
    target_include_directories(vestige_engine SYSTEM PUBLIC ${EBUR128_INCLUDE_DIRS})
endif()

# Suppress warnings from third-party source files compiled as part of the engine
set_source_files_properties(
    ${CMAKE_SOURCE_DIR}/external/stb/stb_image_impl.cpp
    ${CMAKE_SOURCE_DIR}/external/stb/stb_image_write_impl.cpp
    ${CMAKE_SOURCE_DIR}/external/glad/src/gl.c
    ${CMAKE_CURRENT_SOURCE_DIR}/utils/gltf_loader_impl.cpp
    ${CMAKE_SOURCE_DIR}/external/dr_libs/dr_libs_impl.cpp
    ${CMAKE_SOURCE_DIR}/external/stb/stb_vorbis_impl.cpp
    PROPERTIES COMPILE_FLAGS "-w"
)

# Compiler warnings (OpenSSF Compiler Hardening Guide compliance).
# -Werror is on: the 2026-04-19 L41 sweep drove the engine to zero
# warnings under this flag set, and -Werror locks that in — future
# regressions fail the build instead of silently accumulating. If a
# warning ever needs a justified suppression, prefer a #pragma at the
# narrowest possible scope; do not disable the flag globally.
target_compile_options(vestige_engine PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang>:
        -Werror
        -Wall -Wextra -Wpedantic
        -Wformat=2
        -Wconversion
        -Wsign-conversion
        -Wshadow
        -Wnull-dereference
        -Wdouble-promotion
        -Wimplicit-fallthrough
        -Werror=format-security
        -fstack-protector-strong
        -fstack-clash-protection
        -ftrivial-auto-var-init=zero
        -fno-delete-null-pointer-checks
        -fno-strict-overflow
    >
)

# Linker hardening (RELRO, non-executable stack, PIE)
target_link_options(vestige_engine PUBLIC
    $<$<CXX_COMPILER_ID:GNU,Clang>:
        -Wl,-z,relro
        -Wl,-z,now
        -Wl,-z,noexecstack
        -Wl,--as-needed
    >
)
target_compile_options(vestige_engine PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang>:-fPIE>
)

# Runtime buffer overflow detection and libstdc++ assertions
# _FORTIFY_SOURCE=3 requires GCC 12+ and -O1 or higher
# _GLIBCXX_ASSERTIONS enables precondition checks on container operations
target_compile_definitions(vestige_engine PRIVATE
    $<$<AND:$<CXX_COMPILER_ID:GNU,Clang>,$<NOT:$<CONFIG:Debug>>>:
        _FORTIFY_SOURCE=3
    >
    $<$<CXX_COMPILER_ID:GNU,Clang>:_GLIBCXX_ASSERTIONS>
)

# Debug sanitizers. ENGINE_TSAN swaps ASan/UBSan for ThreadSanitizer — they are
# mutually exclusive — to race-check the MT2 job system (design D6) and future
# threaded subsystems (MT4). Default OFF (ASan/UBSan, the everyday build).
# Usage: cmake -B build-tsan -DCMAKE_BUILD_TYPE=Debug -DENGINE_TSAN=ON
option(ENGINE_TSAN "Build Debug with ThreadSanitizer instead of ASan/UBSan" OFF)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    if(ENGINE_TSAN)
        target_compile_options(vestige_engine PUBLIC
            $<$<CXX_COMPILER_ID:GNU,Clang>:-fsanitize=thread>
        )
        target_link_options(vestige_engine PUBLIC
            $<$<CXX_COMPILER_ID:GNU,Clang>:-fsanitize=thread>
        )
    else()
    target_compile_options(vestige_engine PUBLIC
        $<$<CXX_COMPILER_ID:GNU,Clang>:
            -fsanitize=address
            -fsanitize=undefined
        >
    )
    target_link_options(vestige_engine PUBLIC
        $<$<CXX_COMPILER_ID:GNU,Clang>:
            -fsanitize=address
            -fsanitize=undefined
        >
    )
    endif()
    # No LSan suppression file: intentional third-party leaks (GLFW/Mesa driver
    # init/teardown, llvmpipe JIT shader state) are excluded at their exact call
    # sites via ScopedLeakCheckDisable (tests/lsan_guard.h).

    # Phase 10 Localization L4 — warn (once per session per key) on a missing
    # string-table lookup so translators/QA see coverage gaps. Debug-only;
    # Release omits it to keep StringTable::get branch-free (design § 5.5).
    # PUBLIC so the test binary compiles StringTable with the same member layout
    # (the macro gates a member — must match across TUs to avoid an ODR clash).
    target_compile_definitions(vestige_engine PUBLIC VESTIGE_LOCALIZATION_WARN_MISSING)
endif()

# 3D_E-0683 — the version stamped into every saved scene
# (SceneSerializer::ENGINE_VERSION). A release build passes the tag it is
# built for (.github/workflows/release.yml), so a tag rebuilt from a tree whose
# project(VERSION) differs is still stamped right; any other build stamps
# project(VERSION).
# Validated because it is compiled into a C++ string literal. PUBLIC because
# the constant lives in a header.
# Unset or empty means project(VERSION), re-read on every configure so a
# version bump reaches existing build directories.
set(_vestige_stamp "${VESTIGE_VERSION_STAMP}")
if(_vestige_stamp STREQUAL "")
    set(_vestige_stamp "${CMAKE_PROJECT_VERSION}")
endif()
if(NOT _vestige_stamp MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+([-+][0-9A-Za-z.-]+)?$")
    message(FATAL_ERROR "VESTIGE_VERSION_STAMP '${_vestige_stamp}' is not a version")
endif()
target_compile_definitions(vestige_engine PUBLIC
    VESTIGE_ENGINE_VERSION="${_vestige_stamp}")
# app/CMakeLists.txt puts it in vestige.exe's version details.
set(VESTIGE_ENGINE_VERSION "${_vestige_stamp}" PARENT_SCOPE)

# 3D_E-0786 — the commit and build type a run file records. A separate target
# so only this one small file rebuilds when the commit changes; a compile
# definition would rebuild the engine on every commit.
set(_vestige_stamp_cpp "${CMAKE_BINARY_DIR}/generated/build_stamp.cpp")
add_custom_target(vestige_build_stamp
    COMMAND ${CMAKE_COMMAND}
        -DOUTPUT=${_vestige_stamp_cpp}
        -DSOURCE_DIR=${CMAKE_SOURCE_DIR}
        -DBUILD_TYPE=$<CONFIG>
        -P ${CMAKE_SOURCE_DIR}/cmake/write_build_stamp.cmake
    BYPRODUCTS ${_vestige_stamp_cpp}
    COMMENT "Stamping the build's commit"
    VERBATIM)
target_sources(vestige_engine PRIVATE ${_vestige_stamp_cpp})
set_source_files_properties(${_vestige_stamp_cpp} PROPERTIES
    GENERATED TRUE
    SKIP_PRECOMPILE_HEADERS TRUE)
add_dependencies(vestige_engine vestige_build_stamp)

# Which release package this build is (3D_E-0729, spec §4.6): release.yml sets
# "linux" (one build feeds the tarball and the AppImage) or "windows-zip".
# Empty for every other build, which then never installs an update.
set(VESTIGE_PACKAGE "" CACHE STRING "Release package kind: linux, windows-zip, or empty")
if(NOT VESTIGE_PACKAGE MATCHES "^(|linux|windows-zip)$")
    message(FATAL_ERROR "VESTIGE_PACKAGE '${VESTIGE_PACKAGE}' must be linux, windows-zip or empty")
endif()
target_compile_definitions(vestige_engine PRIVATE VESTIGE_PACKAGE="${VESTIGE_PACKAGE}")
