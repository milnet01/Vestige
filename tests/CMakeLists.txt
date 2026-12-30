# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT

## @file CMakeLists.txt
## @brief Build configuration for Vestige unit tests.

add_executable(vestige_tests
    gl_test_fixture.cpp
    shader_parity_helpers.cpp
    test_cli_args.cpp
    ../app/cli_args.cpp
    test_shader_parity_smoke.cpp
    test_ibl_parity.cpp
    test_bloom_parity.cpp
    test_skybox_hdr_range.cpp
    test_skybox_cubemap_load.cpp
    test_skybox_equirect_size.cpp
    test_readback_queue.cpp
    test_equirect_to_cubemap.cpp
    test_color_grading_parity.cpp
    test_subsurface_parity.cpp
    test_light_zero_distance.cpp
    test_equirect_preview_pitch.cpp
    test_foliage_translucency.cpp
    test_terrain_ggx_parity.cpp
    test_terrain_normal_variance.cpp
    test_terrain_material_set.cpp
    test_terrain_edges.cpp
    test_terrain_lod_scale.cpp
    test_terrain_brush.cpp
    test_volumetric_fog_gpu.cpp
    test_gi_gpu.cpp
    test_gi_probe_gpu.cpp
    test_debug_draw_occlusion.cpp
    test_gi_probe_math.cpp
    test_asset_locator.cpp
    test_fog_benchmark.cpp
    test_event_bus.cpp
    test_timer.cpp
    test_stop_signal.cpp
    test_logger.cpp
    test_log_hygiene.cpp
    test_aabb.cpp
    test_entity.cpp
    test_entity_actions.cpp
    test_scene.cpp
    test_scene_change_events.cpp
    test_scene_light_limits.cpp
    test_scene_deferred_mutation.cpp
    test_ui_focus_navigation.cpp
    test_framebuffer.cpp
    test_fxaa.cpp
    test_smaa.cpp
    test_contact_shadow_steps.cpp
    test_hdr_nan_guards.cpp
    test_motion_vectors_mrt.cpp
    test_motion_combine_shader.cpp
    test_scene_attachments.cpp
    test_tangent_calc.cpp
    test_light_probe_uninitialized.cpp
    test_frame_diagnostics_dir.cpp
    test_frame_diagnostics_gl_state.cpp
    test_mesh_empty_upload.cpp
    test_point_shadow_map.cpp
    test_pom.cpp
    test_gltf_animation_loading.cpp
    test_joint_space.cpp
    test_gltf_loader.cpp
    test_pbr_material.cpp
    test_subsurface.cpp
    test_gi.cpp
    test_bloom.cpp
    test_ssao.cpp
    test_depth_reducer.cpp
    test_depth_sort.cpp
    test_grass_clump_layout.cpp
    test_transparency.cpp
    test_emissive_lighting.cpp
    test_taa.cpp
    test_taa_resolve.cpp
    test_text_rendering.cpp
    test_text_renderer_perf.cpp
    test_color_grading.cpp
    test_instanced_rendering.cpp
    test_cascaded_shadow_map.cpp
    test_sh_probe_grid.cpp
    test_frustum_culling.cpp
    test_scene_serializer.cpp
    test_file_menu.cpp
    test_unsaved_work.cpp
    test_dialog_layout.cpp
    test_editor_ui_scale.cpp
    test_gizmo_drag.cpp
    test_config_sandbox.cpp
    test_review_b5_l1.cpp
    test_review_b5_l2.cpp
    test_review_b5_l3.cpp
    test_review_b5_l4.cpp
    test_command_history.cpp
    test_cutout_opening_command.cpp
    test_panel_registry.cpp
    test_panel_edit_undo.cpp
    test_edit_left_by_selecting.cpp
    test_editor_frame.cpp
    test_scene_envelope_atomicity.cpp
    test_particle_data.cpp
    test_animation_curve.cpp
    test_water_surface.cpp
    test_water_wind.cpp
    test_water_reflection_size.cpp
    test_water_fbo.cpp
    test_foliage_chunk.cpp
    test_foliage_texture_load.cpp
    test_foliage_wind.cpp
    test_grass_blade.cpp
    test_grass_clump.cpp
    test_grass_placement.cpp
    test_grass_lod.cpp
    test_spline_path.cpp
    test_demo_flythrough.cpp
    test_demo_street.cpp
    test_stills_file.cpp
    test_biome_preset.cpp
    test_selection.cpp
    test_camera.cpp
    test_cpu_profiler.cpp
    test_memory_tracker.cpp
    test_gpu_timer.cpp
    test_profile_log.cpp
    test_window_state.cpp
    test_visual_test_runner.cpp
    test_performance_profiler.cpp
    test_frame_ledger_log.cpp
    test_machine_load.cpp
    test_run_inputs.cpp
    test_obj_loader.cpp
    test_load_guard.cpp
    test_picture_load_guard.cpp
    test_shadow_morph.cpp
    test_scene_color_look.cpp
    test_weld.cpp
    test_skeleton.cpp
    test_animation_sampler.cpp
    test_skeleton_animator.cpp
    test_cubicspline.cpp
    test_crossfade.cpp
    test_animation_state_machine.cpp
    test_root_motion.cpp
    test_easing.cpp
    test_tween.cpp
    test_tween_wiring.cpp
    test_ik_solver.cpp
    test_morph_target.cpp
    test_physics_world.cpp
    test_physics_debug.cpp
    test_rigid_body.cpp
    test_physics_waking.cpp
    test_physics_lifecycle.cpp
    test_physics_edits.cpp
    test_fixed_surface.cpp
    test_mesh_colliders.cpp
    test_surface_material.cpp
    test_contact_event.cpp
    test_procedural_synth.cpp
    test_material_sound_bank.cpp
    test_audio_curves_parity.cpp
    test_footstep_system.cpp
    test_player_footsteps.cpp
    test_player_gamepad.cpp
    test_engine_gamepad.cpp
    test_impact_audio_system.cpp
    test_audio_source_tracker.cpp
    test_audio_engine_failures.cpp
    test_audio_source_mute_solo.cpp
    test_water_presets.cpp
    test_audio_playback_ticket.cpp
    test_ambient_system.cpp
    test_audio_systems_engine.cpp
    test_audio_captions_no_device.cpp
    test_audio_bus_activity.cpp
    test_audio_no_scene_ducking.cpp
    test_scene_playback_edit_silence.cpp
    test_play_snapshot.cpp
    test_play_camera.cpp
    test_animated_model_save.cpp
    test_entity_references.cpp
    test_audio_source_gone.cpp
    test_audio_clip_prefetch.cpp
    test_audio_source_reuse.cpp
    test_audio_motion_doppler.cpp
    test_audio_distance_model.cpp
    test_shipped_mix_graph.cpp
    test_terrain_render_no_shadows.cpp
    test_terrain_drawn_surface.cpp
    test_terrain_shadow_cast.cpp
    test_caustics_uniforms.cpp
    test_mirrored_winding_render.cpp
    test_point_shadow_instancing.cpp
    test_particle_instance_ranges.cpp
    test_sh_capture_pipelined.cpp
    test_renderer_frame_inputs.cpp
    test_texture_upload.cpp
    test_texture_reload.cpp
    test_skybox_exposure.cpp
    test_ibl_face_pass.cpp
    test_water_renderer_gl_state.cpp
    test_renderer_window_resize.cpp
    test_material_json.cpp
    test_inspector_transform_undo.cpp
    test_inspector_typed_limits.cpp
    test_inspector_cloth_limits.cpp
    test_load_notice.cpp
    test_hierarchy_delete_key.cpp
    test_terrain_panel_tabs.cpp
    test_terrain_edit_undo.cpp
    test_history_panel_scroll.cpp
    test_script_editor_shortcuts.cpp
    test_script_editor_warn_once.cpp
    test_audio_panel_zone_ids.cpp
    test_audio_panel_undo.cpp
    test_audio_pause_menu.cpp
    test_scene_component_serializers.cpp
    test_asset_browser_unreadable.cpp
    test_script_editor_open.cpp
    test_audio_channel_formats.cpp
    test_audio_clip_decode.cpp
    test_localization_format.cpp
    test_localization_tables.cpp
    test_physics_character_controller.cpp
    test_terrain_height_field.cpp
    test_collider_sync.cpp
    test_static_collider_bodies.cpp
    test_physics_constraint.cpp
    test_cloth_simulator.cpp
    test_cloth_presets.cpp
    test_camera_component.cpp
    test_morph_target_pipeline.cpp
    test_texture_filter.cpp
    test_ruler_tool.cpp
    test_density_map.cpp
    test_brush_tool.cpp
    test_ground_under_cursor.cpp
    test_scatter_palette.cpp
    test_ground_scene.cpp
    test_editor_viewport_tools.cpp
    test_procedural_mesh.cpp
    test_procedural_mesh_save.cpp
    test_mesh_recipe.cpp
    alloc_counter.cpp
    test_alloc_counter.cpp
    test_facial_animation.cpp
    test_fabric_material.cpp
    test_viseme_map.cpp
    test_audio_analyzer.cpp
    test_lip_sync_player.cpp
    test_lip_sync_audio_feed.cpp
    test_facial_animation_system.cpp
    test_bvh.cpp
    test_spatial_hash.cpp
    test_cloth_mesh_collider.cpp
    test_cloth_simulation_collision.cpp
    test_cloth_solver_improvements.cpp
    test_cloth_friction.cpp
    test_gpu_particle_system.cpp
    test_gpu_particle_sort.cpp
    test_gpu_particle_layout.cpp
    test_motion_matching.cpp
    test_advanced_physics.cpp
    test_environment_forces.cpp
    test_formula_library.cpp
    test_audio_templates.cpp
    test_formula_compiler.cpp
    test_curve_fitter.cpp
    test_quality_manager.cpp
    test_architectural_tools.cpp
    test_catmull_rom_spline.cpp
    test_pressure_plate.cpp
    test_stasis_system.cpp
    test_fracture.cpp
    test_dismemberment.cpp
    test_grab_system.cpp
    test_interaction_system.cpp
    test_system_registry.cpp
    test_job_system.cpp
    test_domain_systems.cpp
    test_destruction_system.cpp
    test_ragdoll_rigs.cpp
    test_ragdoll_system.cpp
    test_motion_matching_system.cpp
    test_dismemberment_system.cpp
    test_editor_viewers.cpp
    test_model_preview.cpp
    test_settings_editor_rebind.cpp
    test_navigation_panel.cpp
    test_nav_mesh_query.cpp
    test_nav_crowd.cpp
    test_crowd_system.cpp
    test_mind_memory.cpp
    test_people_library.cpp
    test_mind_system.cpp
    test_nav_mesh_builder.cpp
    test_nav_mesh_bake_job.cpp
    test_mesh_renderer.cpp
    test_cloth_solver_backend.cpp
    test_cloth_constraint_graph.cpp
    test_cloth_wind_model.cpp
    test_cloth_backend_factory.cpp
    test_gpu_cloth_simulator.cpp
    test_grass_shadow_parity.cpp
    test_grass_renderer_gl_state.cpp
    test_tree_shadow_parity.cpp
    test_tree_instance_streams.cpp
    test_texture_exr.cpp
    test_cloth_cpu_gpu_parity.cpp
    test_ui_widgets.cpp
    test_ui_system_input.cpp
    test_ui_overlay_gl_state.cpp
    test_text_centering.cpp
    test_ui_canvas_layers.cpp
    test_ui_checkbox_render.cpp
    test_ui_focus_ring_render.cpp
    test_ui_notification_toast_fit.cpp
    test_ui_text_scale.cpp
    test_ui_interaction_prompt_fade.cpp
    test_graphics_settings_page.cpp
    test_settings_pages.cpp
    test_ui_world_projection.cpp
    test_ui_design_widgets.cpp
    test_ui_theme_accessibility.cpp
    test_color_vision_filter.cpp
    test_fog.cpp
    test_tonemap_mode.cpp
    test_volumetric_fog.cpp
    test_photosensitive_safety.cpp
    test_photosensitive_retrofit.cpp
    test_subtitle.cpp
    test_subtitle_renderer.cpp
    test_subtitle_narrator_style.cpp
    test_caption_map.cpp
    test_json_number_hardening.cpp
    test_game_screen.cpp
    test_ui_system_screen_stack.cpp
    test_notification_queue.cpp
    test_default_hud.cpp
    test_ui_runtime_panel.cpp
    test_ui_accessible.cpp
    test_input_bindings.cpp
    test_settings.cpp
    test_first_run_wizard.cpp
    test_fly_mode_ground_clamp.cpp
    test_underwater_parity.cpp
    test_blocks_movement.cpp
    test_edit_tracker_drag_undo.cpp
    test_group_edit_watch.cpp
    test_node_editor_canvas_clip.cpp
    test_light_color.cpp
    test_sun_scale_parity.cpp
    test_shader_copies_registry.cpp
    test_renderer_view_override.cpp
    test_update_core.cpp
    test_update_service.cpp
    test_update_installer.cpp
    test_update_carry.cpp
    test_setup_folders.cpp
    test_setup_msi.cpp
    test_post_process_accessibility.cpp
    test_audio_attenuation.cpp
    test_audio_doppler.cpp
    test_audio_hrtf.cpp
    test_audio_output_mode.cpp
    test_audio_device_swap.cpp
    test_audio_device_question.cpp
    test_audio_loudness.cpp
    test_audio_voice_eviction.cpp
    test_audio_air_absorption.cpp
    test_audio_lod.cpp
    test_audio_ducking.cpp
    test_audio_occlusion.cpp
    test_occlusion_material_map.cpp
    test_audio_occlusion_system.cpp
    test_audio_reverb.cpp
    test_reverb_ir_pool.cpp
    test_reverb_system.cpp
    test_openal_convolution.cpp
    test_reverb_zone_select.cpp
    test_acoustic_bake.cpp
    test_acoustic_baker.cpp
    test_room_estimate.cpp
    test_acoustic_bake_job.cpp
    test_acoustics_stale_tracker.cpp
    test_acoustics_index_load.cpp
    test_audio_ambient.cpp
    test_audio_music.cpp
    test_audio_mixer.cpp
    test_audio_spectrum.cpp
    test_audio_mix_monitor.cpp
    test_audio_source_component.cpp
    test_audio_source_state.cpp
    test_audio_music_stream.cpp
    test_audio_music_player.cpp
    test_scene_load_audio_integration.cpp
    test_audio_panel.cpp
    test_fog_panel.cpp
    test_fog_panel_undo.cpp
    test_camera_mode.cpp
    test_engine_paths.cpp
    test_component_clone.cpp
    test_entity_serializer_registry.cpp
    test_add_component.cpp
    test_physics_animation_components.cpp
    test_atomic_write_routing.cpp
    test_path_sandbox.cpp
    test_asset_path.cpp
    test_resource_manager_sandbox.cpp
    test_resource_manager_lru.cpp
    test_physics_layer_filter.cpp
    test_physics_fixed_step_callback.cpp
    test_audio_buffer_cache.cpp
    test_command_history_dirty.cpp
    test_audio_engine_sandbox.cpp
    test_lip_sync_sandbox.cpp
    test_gltf_bounds_checks.cpp
    test_gltf_texcoord_origin.cpp
    test_gltf_vertex_color.cpp
    test_gltf_tangents.cpp
    test_formula_glsl_snippet.cpp
    test_stream_read.cpp
    test_gltf_fs_sandbox.cpp
    test_obj_mtl_warning.cpp
    test_cube_loader_hardening.cpp
    test_json_size_cap.cpp
    test_image_decode_caps.cpp
    test_sha256.cpp
    test_utf8.cpp
    test_rtl.cpp
    test_string_table.cpp
    test_localization_service.cpp
    test_result.cpp
    test_terrain_size_caps.cpp
    test_meadow_terrain.cpp
    test_meadow_tree_assets.cpp
    test_scene_environment_reset.cpp
    test_entity_serializer_depth_cap.cpp
    test_ibl_capture_sequence.cpp
    test_skybox_depth.cpp
    test_point_shadow_skinning.cpp
    test_gpu_particle_speed_curve.cpp
    test_gpu_particle_depth_collision.cpp
    test_particle_texture_cache.cpp
    test_environment_map_brdf_lut.cpp
    test_cloth_dihedral.cpp
    test_motion_overlay_prev_world.cpp
    test_normal_matrix.cpp
    test_audio_stop_sound.cpp
    test_scoped_shadow_depth_state.cpp
    test_bloom_downsample_karis.cpp
    test_sampler_fallback.cpp
    test_scoped_blend_state.cpp
    test_scoped_cull_face.cpp
    test_menu_prefabs.cpp
    test_menu_window_fit.cpp
    test_ui_layout_panel.cpp
    test_ui_hit_test.cpp
    test_node_graph.cpp
    test_script_value.cpp
    test_blackboard.cpp
    test_node_type_registry.cpp
    test_script_graph.cpp
    test_script_context.cpp
    test_script_variable_scopes.cpp
    test_node_library.cpp
    test_scripting_system_bridge.cpp
    test_world_change_events.cpp
    test_script_component.cpp
    test_object_lifetimes.cpp
    test_gl_object.cpp
    test_script_templates.cpp
    test_script_compiler.cpp
    test_sprite_atlas.cpp
    test_sprite_animation.cpp
    test_sprite_renderer.cpp
    test_sprite_renderer_gl_state.cpp
    test_sprite_image.cpp
    test_physics2d_system.cpp
    test_tilemap.cpp
    test_camera_2d.cpp
    test_scene_2d_runtime.cpp
    test_gi_bake_setup.cpp
    test_character_controller_2d.cpp
    test_game_templates_2d.cpp
    test_sprite_panel.cpp
    # FormulaWorkbench tool-side unit tests + their sources are POSIX-only and
    # added below under `if(NOT WIN32)` (the workbench forks Python; it is not
    # built on Windows — see tools/CMakeLists.txt).
)

# FormulaWorkbench tool-side tests + the tool sources they exercise. The
# workbench forks a Python process (popen / fork / waitpid, sys/wait.h) and so
# is POSIX-only; excluded from the Windows test build, matching the tool itself
# (tools/CMakeLists.txt). The engine-side formula tests (curve fitter, quality
# manager, etc.) stay in the cross-platform list above.
if(NOT WIN32)
    target_sources(vestige_tests PRIVATE
        test_formula_tools.cpp
        test_fit_history.cpp
        test_benchmark.cpp
        test_formula_export_cli.cpp
        test_fit_diagnostics.cpp
        test_reference_harness.cpp
        test_async_driver.cpp
        test_pysr_parser.cpp
        test_markdown_render.cpp
        test_formula_node_editor_panel.cpp
        test_plot_cache_guard.cpp
        test_workbench_layout.cpp
        test_workbench_fit_options.cpp
        test_workbench_actions.cpp
        ${CMAKE_SOURCE_DIR}/tools/formula_workbench/workbench.cpp
        ${CMAKE_SOURCE_DIR}/tools/formula_workbench/formula_node_editor_panel.cpp
        ${CMAKE_SOURCE_DIR}/tools/formula_workbench/workbench_fit_options.cpp
        ${CMAKE_SOURCE_DIR}/tools/formula_workbench/workbench_layout.cpp
        ${CMAKE_SOURCE_DIR}/tools/formula_workbench/plot_cache_guard.cpp
        ${CMAKE_SOURCE_DIR}/tools/formula_workbench/fit_history.cpp
        ${CMAKE_SOURCE_DIR}/tools/formula_workbench/benchmark.cpp
        ${CMAKE_SOURCE_DIR}/tools/formula_workbench/fit_diagnostics.cpp
        ${CMAKE_SOURCE_DIR}/tools/formula_workbench/reference_harness.cpp
        ${CMAKE_SOURCE_DIR}/tools/formula_workbench/async_driver.cpp
        ${CMAKE_SOURCE_DIR}/tools/formula_workbench/pysr_parser.cpp
        ${CMAKE_SOURCE_DIR}/tools/formula_workbench/markdown_render.cpp
        # Headless core of the FormulaNodeEditorPanel (sampler + state-only
        # methods). Split from formula_node_editor_panel.cpp so tests don't
        # need ImGui / ImPlot / imgui-node-editor linkage.
        ${CMAKE_SOURCE_DIR}/tools/formula_workbench/formula_node_editor_core.cpp
    )
endif()

target_include_directories(vestige_tests
    PRIVATE
        ${CMAKE_SOURCE_DIR}/tools/formula_workbench
)
# 3D_E-0631 — test_smaa.cpp reads the vendored reference lookup tables.
target_include_directories(vestige_tests SYSTEM PRIVATE
    ${CMAKE_SOURCE_DIR}/external/smaa
)

# §3.4 reference-case harness needs to know where the JSON specs live.
# Pass the absolute source path so tests run from any cwd.
target_compile_definitions(vestige_tests
    PRIVATE
        VESTIGE_REFERENCE_CASES_DIR="${CMAKE_SOURCE_DIR}/tools/formula_workbench/reference_cases"
        VESTIGE_WORKBENCH_SCRIPTS_DIR="${CMAKE_SOURCE_DIR}/tools/formula_workbench/scripts"
        # Phase 10.9 Sh2/Sh3 — cloth shader-source parity tests read the GLSL
        # files to pin CPU/GPU intent (no GL context in the test binary, so
        # the shaders themselves are the spec for the parity contract).
        VESTIGE_AUDIO_ASSETS_DIR="${CMAKE_SOURCE_DIR}/assets/audio"
        VESTIGE_SHADER_DIR="${CMAKE_SOURCE_DIR}/assets/shaders"
        # 3D_E-0631 — test_smaa.cpp compares the SMAA shaders with the
        # vendored reference source.
        VESTIGE_SMAA_REFERENCE_DIR="${CMAKE_SOURCE_DIR}/external/smaa"
        # Phase 10.9 W8 — streaming-music player tests read a committed
        # 0.5 s OGG fixture (decode/loop coverage runs headless, no device).
        VESTIGE_AUDIO_FIXTURES_DIR="${CMAKE_SOURCE_DIR}/tests/fixtures/audio"
        # Phase 10.9 W8 — committed pre-v2 scene fixture for the scene-format
        # v1→v2 backwards-compatible-load test.
        VESTIGE_SCENE_FIXTURES_DIR="${CMAKE_SOURCE_DIR}/tests/fixtures/scenes"
        # A settings.json written by the build before schema 9.
        VESTIGE_SETTINGS_FIXTURES_DIR="${CMAKE_SOURCE_DIR}/tests/fixtures/settings"
        # 3D_E-0686 — committed 2x3 fp32 EXR for the Texture::decodeExr test.
        VESTIGE_TEXTURE_FIXTURES_DIR="${CMAKE_SOURCE_DIR}/tests/fixtures/textures"
        # 3D_E-0683 — the scene engine-version stamp is checked against this file.
        VESTIGE_ROOT_CMAKELISTS="${CMAKE_SOURCE_DIR}/CMakeLists.txt"
        # Non-empty when a build overrides the stamp (release builds pass the tag).
        VESTIGE_TEST_STAMP_OVERRIDE="${VESTIGE_VERSION_STAMP}"
        # Phase 10 Localization L1 — bundled fonts dir for the Font ASCII
        # back-compat test (loads arimo.ttf under a real GL context).
        VESTIGE_FONT_DIR="${CMAKE_SOURCE_DIR}/assets/fonts"
        # Phase 10 Localization L4 — source-tree seed string-table dir so the
        # LocalizationService tests load {en,he,el,la}.json independent of cwd.
        VESTIGE_LOCALIZATION_DIR="${CMAKE_SOURCE_DIR}/assets/localization"
        # 3D_E-1045 — the meadow tree-asset test reads git's file list from here.
        VESTIGE_SOURCE_ROOT="${CMAKE_SOURCE_DIR}"
)

target_link_libraries(vestige_tests
    PRIVATE
        vestige_engine
        GTest::gtest_main
)

# Precompiled headers — GLM is the heaviest header shared across the test TUs;
# precompiling it cuts clean/multi-file build time. GoogleTest is deliberately
# NOT precompiled: it pulls in <string>, which trips a GCC 13 -Warray-bounds
# false positive in char_traits.h under -O3 + _FORTIFY_SOURCE=3 (Release) that
# -Werror turns fatal. GLM compiles clean at -O3.
target_precompile_headers(vestige_tests PRIVATE
    <glm/glm.hpp>
)

# The gtest suite runs as a few ctest entries, one process each (the shards
# below), NOT via gtest_discover_tests' per-case registration.
# Rationale (CI speed, robust): with per-case discovery, each of the ~3.5k gtest
# cases becomes its own ctest process and every GPU test re-creates an OpenGL context on launch. That process-spawn +
# per-process GL-context-init dominated CI's "Run tests" step — ~12.5 min in Debug
# under xvfb (CI run 28116388509), vs ~20 s for the same cases in one process
# locally. A shard creates its GLTestEnvironment context once, and across the
# shards every case still runs — identical tests, identical assertions, no
# coverage change and nothing cached, so a future test can never be silently
# skipped. `ctest --output-on-failure` still surfaces the failing case via gtest's
# own output. To run a single case locally:
#   ./build/bin/vestige_tests --gtest_filter='Suite.Case'
#
# No LSan suppression file: the only intentional third-party leaks (GLFW/Mesa
# init/teardown, llvmpipe JIT shader state) are excluded at their exact call
# sites via ScopedLeakCheckDisable (tests/lsan_guard.h), so the suite is
# leak-clean under default options with no environment setup.
#
# The wall-clock budget tests are the one exception, split into their own entry
# labelled `perf` (3D_E-0714). They time the machine, so on a loaded box they
# fail for reasons unrelated to the push, and a flaky push gate teaches
# --no-verify. Push gates run `ctest -LE perf`; ci.yml's nightly schedule and
# scripts/final_launch_sweep.sh run everything; scripts/wintest.sh invokes the
# binary directly and is unaffected. The list is by exact name, not a pattern:
# `*UnderBudget` also matched AudioOcclusionSystem's budget-PLAN logic test,
# which is not timed. A new timing test left off this list stays in the push
# gate, which is the safe direction.
set(VESTIGE_PERF_TESTS
    "FogBenchmarkTest.*:TextRendererPerfTest.*:ReverbZoneSelect.SelectionUnderPerFrameBudget:MotionMatchingBenchmark.*:NavCrowdTest.TwentyWalkersCost_1843:NavCrowdTest.APushingCrowdsCost_1843")
#
# The push-gate entry is split into VESTIGE_TEST_SHARDS processes by gtest's own
# sharding (GTEST_TOTAL_SHARDS / GTEST_SHARD_INDEX), so `ctest -j` runs them side
# by side: one GL context per shard, not per case (3D_E-0707). Every case still
# runs exactly once. Measured 2026-09-28, Debug + ASan under llvmpipe: 59 s in
# one process, 31.5-32.6 s at 4 shards (2.8 GB summed peak RSS), 39.7 s at 3,
# 32.0 s at 6 (3.9 GB). Lower it with -DVESTIGE_TEST_SHARDS=N where memory is
# short; 1 restores a single process. Tests running in different shards at the
# same moment must not share a scratch path: name one with vestigeTestStamp().
set(VESTIGE_TEST_SHARDS "4" CACHE STRING "Parallel gtest shards for the push-gate ctest entries")
if(NOT VESTIGE_TEST_SHARDS MATCHES "^[1-9][0-9]*$")
    message(FATAL_ERROR "VESTIGE_TEST_SHARDS must be a positive integer, got '${VESTIGE_TEST_SHARDS}'")
endif()
math(EXPR _vestige_last_shard "${VESTIGE_TEST_SHARDS} - 1")
foreach(_shard RANGE ${_vestige_last_shard})
    add_test(NAME vestige_tests_shard_${_shard}
             COMMAND vestige_tests "--gtest_filter=-${VESTIGE_PERF_TESTS}")
    set_tests_properties(vestige_tests_shard_${_shard} PROPERTIES
        ENVIRONMENT "GTEST_TOTAL_SHARDS=${VESTIGE_TEST_SHARDS};GTEST_SHARD_INDEX=${_shard}")
endforeach()
add_test(NAME vestige_perf_budgets COMMAND vestige_tests "--gtest_filter=${VESTIGE_PERF_TESTS}")
set_tests_properties(vestige_perf_budgets PROPERTIES LABELS perf)

# 3D_E-0786 — frameledger.h at the strictest warning level, as C++17. Not linked
# to the engine, so the engine's own SYSTEM include cannot hide a warning.
add_executable(frameledger_header_check frameledger_header_check.cpp)
target_include_directories(frameledger_header_check PRIVATE
    ${CMAKE_SOURCE_DIR}/external/frameledger)
target_compile_features(frameledger_header_check PRIVATE cxx_std_17)
set_target_properties(frameledger_header_check PROPERTIES CXX_EXTENSIONS OFF)
if(MSVC)
    target_compile_options(frameledger_header_check PRIVATE /W4 /WX)
else()
    target_compile_options(frameledger_header_check PRIVATE -Wall -Wextra -Wpedantic -Werror)
    target_link_libraries(frameledger_header_check PRIVATE m)
endif()
add_test(NAME frameledger_header_check COMMAND frameledger_header_check)

# Plays vestige.exe in scripts/wintest_update_swap.sh, with the real clean-up
# after an update. Only the files it needs, so it builds in seconds.
if(WIN32)
    add_executable(update_swap_stand_in
        update_swap_stand_in.cpp
        ${CMAKE_SOURCE_DIR}/engine/core/logger.cpp
        ${CMAKE_SOURCE_DIR}/engine/update/stop_signal.cpp
        ${CMAKE_SOURCE_DIR}/engine/update/update_carry.cpp
        ${CMAKE_SOURCE_DIR}/engine/update/update_cleanup.cpp
        ${CMAKE_SOURCE_DIR}/engine/update/setup_session.cpp
        ${CMAKE_SOURCE_DIR}/engine/update/update_folders.cpp
        ${CMAKE_SOURCE_DIR}/engine/update/update_installer.cpp
        ${CMAKE_SOURCE_DIR}/engine/update/update_version.cpp
        ${CMAKE_SOURCE_DIR}/engine/update/windows_app_list.cpp
        ${CMAKE_SOURCE_DIR}/engine/utils/asset_locator.cpp
        ${CMAKE_SOURCE_DIR}/engine/utils/atomic_write.cpp
        ${CMAKE_SOURCE_DIR}/engine/utils/config_path.cpp
        ${CMAKE_SOURCE_DIR}/engine/utils/path_sandbox.cpp
        ${CMAKE_SOURCE_DIR}/engine/utils/sha256.cpp)
    target_include_directories(update_swap_stand_in PRIVATE ${CMAKE_SOURCE_DIR}/engine)
    target_link_libraries(update_swap_stand_in PRIVATE miniz)
    # SetupFoldersTest starts it on Windows.
    add_dependencies(vestige_tests update_swap_stand_in)
    # The engine files call getenv, which MSVC warns about at this level.
    target_compile_definitions(update_swap_stand_in PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(update_swap_stand_in PRIVATE /W4 /WX)
    # UpdateInstallerTest starts it on Windows.
    add_dependencies(vestige_tests update_swap_stand_in)
endif()

# The built Workbench refuses an argument no command takes; it used to open its
# window, which the timeout ends.
if(TARGET formula_workbench)
    add_test(
        NAME WorkbenchRefusesAnUnknownArgument
        COMMAND sh -c "\"$0\" --no-such-command || echo \"exit $?\""
                $<TARGET_FILE:formula_workbench>
    )
    set_tests_properties(WorkbenchRefusesAnUnknownArgument PROPERTIES
                         TIMEOUT 60
                         PASS_REGULAR_EXPRESSION "unknown argument '--no-such-command'.*exit 2")
endif()

# --- Phase 10 Localization L6 — string-coverage lint (design § 5.7) ----------
# The audit is a standalone Python regex line-scan, so it runs as its own ctest
# entries rather than inside the gtest binary.
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_FOUND)
    # The Windows release's list of shipped files (3D_E-1537). The same list is
    # read by test_update_carry.cpp.
    add_test(
        NAME ReleaseManifest
        COMMAND Python3::Interpreter -I
                ${CMAKE_CURRENT_SOURCE_DIR}/test_release_manifest.py
    )

    # What goes into the Windows .msi, and that WiX is built without its fee
    # agreement (3D_E-S0803).
    add_test(
        NAME MsiFiles
        COMMAND Python3::Interpreter -I
                ${CMAKE_CURRENT_SOURCE_DIR}/test_msi_files.py
    )

    # What the string and shader lints and the version hook must catch
    # (3D_E-1296).
    add_test(
        NAME ToolLints
        COMMAND Python3::Interpreter -I
                ${CMAKE_CURRENT_SOURCE_DIR}/test_tool_lints.py
    )

    # The asset scripts' offline checks. The scripts link into the tree with
    # symlinks and run on the Linux asset machine only.
    if(NOT WIN32)
        foreach(_asset_test test_fetch_hardening test_split_tree_packs)
            add_test(
                NAME AssetPrep.${_asset_test}
                COMMAND Python3::Interpreter -I
                        ${CMAKE_SOURCE_DIR}/tools/asset_prep/tests/${_asset_test}.py
            )
        endforeach()
    endif()

    # The Formula Workbench's Python drivers.
    add_test(
        NAME WorkbenchDatasetCsv
        COMMAND Python3::Interpreter -I
                ${CMAKE_SOURCE_DIR}/tools/formula_workbench/tests/test_dataset_csv.py
    )
    add_test(
        NAME WorkbenchPysrDriver
        COMMAND Python3::Interpreter -I
                ${CMAKE_SOURCE_DIR}/tools/formula_workbench/tests/test_pysr_driver.py
    )
    add_test(
        NAME WorkbenchLlmRankDisclosure
        COMMAND Python3::Interpreter -I
                ${CMAKE_SOURCE_DIR}/tools/formula_workbench/tests/test_llm_rank_disclosure.py
    )

    # Which release may be marked Latest (3D_E-1099).
    add_test(
        NAME ReleaseLatestFlag
        COMMAND Python3::Interpreter -I
                ${CMAKE_CURRENT_SOURCE_DIR}/test_release_latest.py
    )

    # What a review settled about the workflow files stays true (3D_E-0635), and
    # each package holds the licences it must (3D_E-1263, 3D_E-1794). The
    # release packs with bash.
    if(NOT WIN32)
        add_test(
            NAME WorkflowHardening
            COMMAND Python3::Interpreter -I
                    ${CMAKE_SOURCE_DIR}/scripts/test_workflow_hardening.py
        )
    endif()

    # STRICT gate on the real tree — must pass (no hardcoded user-visible
    # strings, every literal tr() key present in en.json). Reviewer decision 4.
    add_test(
        NAME LocalizationAuditStrict
        COMMAND Python3::Interpreter
                ${CMAKE_SOURCE_DIR}/tools/localization_audit.py --strict
    )

    # Test 21 — the audit DETECTS a deliberately hardcoded literal: run it
    # against a fixture and expect a non-zero exit (WILL_FAIL inverts the pass
    # condition). Pins that strict mode actually fails on a violation.
    add_test(
        NAME LocalizationAuditCatchesHardcoded
        COMMAND Python3::Interpreter
                ${CMAKE_SOURCE_DIR}/tools/localization_audit.py --strict
                --root ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/localization_audit
                --reference ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/localization_audit/en.json
                --secondary ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/localization_audit/en.json
    )
    set_tests_properties(LocalizationAuditCatchesHardcoded
                         PROPERTIES WILL_FAIL TRUE)

    # 3D_E-0024 INV-6 — one fixture per new check, each with a single defect:
    # a key held in a table that en.json lacks, and a literal passed to the
    # menu builders' makeLabel.
    foreach(_l10n_case keys menu)
        if(_l10n_case STREQUAL "keys")
            set(_l10n_name LocalizationAuditCatchesMissingTableKey)
        else()
            set(_l10n_name LocalizationAuditCatchesMenuLiteral)
        endif()
        add_test(
            NAME ${_l10n_name}
            COMMAND Python3::Interpreter
                    ${CMAKE_SOURCE_DIR}/tools/localization_audit.py --strict
                    --root ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/localization_audit_${_l10n_case}
                    --reference ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/localization_audit_${_l10n_case}/en.json
                    --secondary ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/localization_audit_${_l10n_case}/en.json
        )
        set_tests_properties(${_l10n_name} PROPERTIES WILL_FAIL TRUE)
    endforeach()

    # A missing key used twice is reported at its first use, as the message
    # says (3D_E-0874: it named the last). The fixture's first use is line 8.
    add_test(
        NAME LocalizationAuditNamesTheFirstUse
        COMMAND Python3::Interpreter
                ${CMAKE_SOURCE_DIR}/tools/localization_audit.py --strict
                --root ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/localization_audit_first_use
                --reference ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/localization_audit_first_use/en.json
                --secondary ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/localization_audit_first_use/en.json
    )
    set_tests_properties(LocalizationAuditNamesTheFirstUse PROPERTIES
                         PASS_REGULAR_EXPRESSION "first use [^\n]*twice\\.cpp:8\\)")

    # One tr("ui....") call is one call site. It was counted twice, once as a
    # tr() call and once as a key-shaped literal (3D_E-0874).
    add_test(
        NAME LocalizationAuditCountsACallSiteOnce
        COMMAND Python3::Interpreter
                ${CMAKE_SOURCE_DIR}/tools/localization_audit.py --strict
                --root ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/localization_audit_count
                --reference ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/localization_audit_count/en.json
                --secondary ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/localization_audit_count/en.json
    )
    set_tests_properties(LocalizationAuditCountsACallSiteOnce PROPERTIES
                         PASS_REGULAR_EXPRESSION ", 1 tr\\(\\) call site")

    # A hardcoded literal is flagged on a line that also calls c_str(): only a
    # whole-word tr( excuses a line (3D_E-0874).
    add_test(
        NAME LocalizationAuditCatchesALiteralBesideCStr
        COMMAND Python3::Interpreter
                ${CMAKE_SOURCE_DIR}/tools/localization_audit.py --strict
                --root ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/localization_audit_c_str
                --reference ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/localization_audit_c_str/en.json
                --secondary ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/localization_audit_c_str/en.json
    )
    set_tests_properties(LocalizationAuditCatchesALiteralBesideCStr
                         PROPERTIES WILL_FAIL TRUE)

    # --- 3D_E-0628 — input-poll audit (input spec § 12) ------------------------
    # "No raw key poll is reachable from gameplay code." The spec defines the
    # rule as two greps and says to wire them into the suite as part of
    # 3D_E-0628, in the same change that makes them pass — deliberately NOT
    # before, because grep 2 failed by design until the controller was rewired
    # and a gate that fails by design blocks every push.
    add_test(
        NAME InputPollAudit
        COMMAND Python3::Interpreter
                ${CMAKE_SOURCE_DIR}/tools/input_poll_audit.py
    )

    # The audit is only worth having if it fails on a violation. Four fixtures,
    # three that must be caught and one that must not — a check that flagged
    # everything would look identical to a correct one from the green side.
    foreach(_poll_fixture raw_wrapper bare_glfw near_miss)
        add_test(
            NAME InputPollAuditCatches_${_poll_fixture}
            COMMAND Python3::Interpreter
                    ${CMAKE_SOURCE_DIR}/tools/input_poll_audit.py
                    --root ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/input_poll_audit/${_poll_fixture}
        )
        set_tests_properties(InputPollAuditCatches_${_poll_fixture}
                             PROPERTIES WILL_FAIL TRUE)
    endforeach()

    # near_miss above is the important one: it pins that the exemption prefix
    # `engine/core/input_manager.` is EXACT. A loose prefix would let any
    # input_manager*-named file hide a raw poll, which is the file-scoped
    # exemption trap the spec section documents.
    add_test(
        NAME InputPollAuditHonoursExemption
        COMMAND Python3::Interpreter
                ${CMAKE_SOURCE_DIR}/tools/input_poll_audit.py
                --root ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/input_poll_audit/exempt
    )

    # --- Shader standards lint -------------------------------------------------
    # Static line-scan keeping every GLSL shader on the engine's GL 4.5 target
    # (#version 450 core, ARB-suffixed draw-parameter built-ins). Catches the
    # class of bug that broke run 28092225316 (scene.vert at #version 460) at the
    # cheapest stage — no GPU or software renderer needed.
    add_test(
        NAME ShaderLintStrict
        COMMAND Python3::Interpreter
                ${CMAKE_SOURCE_DIR}/tools/shader_lint.py --strict
    )

    # Pins that strict mode actually fails on an off-standard shader: run it
    # against a fixture with a seeded #version 460 + suffixless built-in and
    # expect a non-zero exit (WILL_FAIL inverts the pass condition).
    add_test(
        NAME ShaderLintCatchesViolation
        COMMAND Python3::Interpreter
                ${CMAKE_SOURCE_DIR}/tools/shader_lint.py --strict
                --root ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/shader_lint
    )
    set_tests_properties(ShaderLintCatchesViolation
                         PROPERTIES WILL_FAIL TRUE)

    # The clean message counts only shaders on the standard version: the
    # fixture holds one, beside one whose other version is marked exempt.
    add_test(
        NAME ShaderLintCountsShadersOnTheStandardVersion
        COMMAND Python3::Interpreter
                ${CMAKE_SOURCE_DIR}/tools/shader_lint.py --strict
                --root ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/shader_lint_count
    )
    set_tests_properties(ShaderLintCountsShadersOnTheStandardVersion
                         PROPERTIES PASS_REGULAR_EXPRESSION
                         "clean .+ 1 shader\\(s\\) on")

    # --- Shader compile check (3D_E-0638) -------------------------------------
    # Compiles every shader with glslangValidator, the Khronos reference front
    # end: the only semantic check the shaders get before a GPU runs them.
    # VESTIGE_REQUIRE_GLSLANG=ON (set by CI's Linux jobs and local-ci.sh) makes a
    # missing validator a configure error, so the check cannot vanish silently.
    find_program(VESTIGE_GLSLANG_VALIDATOR NAMES glslangValidator)
    option(VESTIGE_REQUIRE_GLSLANG
           "Fail configure if glslangValidator is not installed" OFF)
    if(VESTIGE_GLSLANG_VALIDATOR)
        add_test(
            NAME ShaderCompileGlslang
            COMMAND Python3::Interpreter
                    ${CMAKE_SOURCE_DIR}/tools/shader_lint.py --strict
                    --glslang ${VESTIGE_GLSLANG_VALIDATOR}
        )
        # The fixture passes the #version line-scan, so only the compile can
        # fail it: pins that a real type error turns the check red.
        add_test(
            NAME ShaderCompileCatchesError
            COMMAND Python3::Interpreter
                    ${CMAKE_SOURCE_DIR}/tools/shader_lint.py --strict
                    --root ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/shader_compile
                    --glslang ${VESTIGE_GLSLANG_VALIDATOR}
        )
        set_tests_properties(ShaderCompileCatchesError
                             PROPERTIES WILL_FAIL TRUE)
    elseif(VESTIGE_REQUIRE_GLSLANG)
        message(FATAL_ERROR
            "VESTIGE_REQUIRE_GLSLANG is ON but glslangValidator was not found "
            "(install glslang-tools).")
    else()
        message(WARNING
            "glslangValidator not found — the shader compile check "
            "(ShaderCompileGlslang) is not registered.")
    endif()

    # --- Performance-regression gate (3D_E-0970) -------------------------------
    # frameledger compare judges fresh runs against a saved baseline: a text
    # file that lists the baseline's run files. The live check needs real GPU
    # hardware and a baseline recorded there (README, Tooling). Here the vendored
    # analyser (external/frameledger/frameledger.pyz, Python 3.10 or newer) runs
    # over small committed run files, which is valid on GPU-less CI. Each is a
    # 40-frame slice of a real meadow flythrough; the slower_* set is the same
    # frames with every time multiplied by 1.4.
    #
    # Each fixture's header lists the inputs of a real meadow run, the same
    # in all nine, so compare accepts them as the same content (3D_E-0972).
    set(_fled ${CMAKE_SOURCE_DIR}/external/frameledger/frameledger.pyz)
    set(_fled_fixtures ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/perf_compare)
    set(_fled_compare -I ${_fled} compare
            --baseline ${_fled_fixtures}/baseline.txt)
    # ctest cannot pin an exit code itself, so a one-line Python wrapper
    # compares it: its first argument is the exit code the rest must give.
    set(_exits_with -c
            "import subprocess, sys; raise SystemExit(subprocess.call([sys.executable] + sys.argv[2:]) != int(sys.argv[1]))")

    # The analyser's own checks pass on this Python.
    add_test(
        NAME PerfGateSelftest
        COMMAND Python3::Interpreter -I ${_fled} --selftest
    )
    # Runs as fast as the baseline's pass: exit 0.
    add_test(
        NAME PerfGatePassesUnchangedRuns
        COMMAND Python3::Interpreter ${_exits_with} 0 ${_fled_compare}
                --new ${_fled_fixtures}/same_1.csv ${_fled_fixtures}/same_2.csv
                      ${_fled_fixtures}/same_3.csv
    )
    # Slower runs are reported as slower: exit 1, never 2 (cannot be judged)
    # or 3 (refused), which WILL_FAIL would also accept.
    add_test(
        NAME PerfGateCatchesRegression
        COMMAND Python3::Interpreter ${_exits_with} 1 ${_fled_compare}
                --new ${_fled_fixtures}/slower_1.csv ${_fled_fixtures}/slower_2.csv
                      ${_fled_fixtures}/slower_3.csv
    )

    # tools/fps_floor.py (3D_E-0792): a steady run whose only slow frame is in
    # the warm-up passes; one hitch after warm-up fails; a file with nothing
    # after warm-up says so (exit 2). A first sample that ends after warm-up
    # but began with the scene loading is warm-up too (3D_E-0704).
    add_test(
        NAME FpsFloorIgnoresAFirstSampleThatHoldsTheLoad
        COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tools/fps_floor.py
                ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/fps_floor/slow_start.csv
    )
    add_test(
        NAME FpsFloorPassesSteadyRunAfterWarmUp
        COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tools/fps_floor.py
                ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/fps_floor/steady.csv
    )
    add_test(
        NAME FpsFloorCatchesOneHitch
        COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tools/fps_floor.py
                ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/fps_floor/hitch.csv
    )
    set_tests_properties(FpsFloorCatchesOneHitch PROPERTIES WILL_FAIL TRUE)
    add_test(
        NAME FpsFloorReportsNoSampleAfterWarmUp
        COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tools/fps_floor.py
                ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/fps_floor/warmup_only.csv
    )
    set_tests_properties(FpsFloorReportsNoSampleAfterWarmUp PROPERTIES
                         PASS_REGULAR_EXPRESSION "no frame samples after 2.0 s")
    # A row cut off mid-write (the run was killed) cannot be judged: exit 2,
    # never 1, which means "below the floor" (3D_E-0874). ctest cannot pin an
    # exit code itself, so a one-line Python wrapper compares it.
    add_test(
        NAME FpsFloorSaysAGarbledRowCannotBeJudged
        COMMAND Python3::Interpreter -c
                "raise SystemExit(__import__('subprocess').call([__import__('sys').executable] + __import__('sys').argv[1:]) != 2)"
                ${CMAKE_SOURCE_DIR}/tools/fps_floor.py
                ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/fps_floor/truncated_row.csv
    )

    # Whole-program tests: run the real vestige binary (3D_E-0874). POSIX only:
    # the Windows build runs under Wine, and one test locks a folder with chmod.
    if(NOT WIN32)
        add_test(
            NAME ProcessFatalErrorReachesTheLogFile
            COMMAND Python3::Interpreter -I
                    ${CMAKE_CURRENT_SOURCE_DIR}/process/fatal_reaches_log.py
                    $<TARGET_FILE:vestige>
                    ${CMAKE_SOURCE_DIR}/assets
                    ${CMAKE_CURRENT_BINARY_DIR}/process/fatal_reaches_log
        )
        set_tests_properties(ProcessFatalErrorReachesTheLogFile PROPERTIES
                             LABELS process TIMEOUT 180)
        add_test(
            NAME ProcessLockedScenePathKeepsTheDemo
            COMMAND Python3::Interpreter -I
                    ${CMAKE_CURRENT_SOURCE_DIR}/process/locked_scene_keeps_demo.py
                    $<TARGET_FILE:vestige>
                    ${CMAKE_SOURCE_DIR}/assets
                    ${CMAKE_CURRENT_BINARY_DIR}/process/locked_scene_keeps_demo
        )
        set_tests_properties(ProcessLockedScenePathKeepsTheDemo PROPERTIES
                             SKIP_RETURN_CODE 77 LABELS process TIMEOUT 330)
        add_test(
            NAME ProcessMissingSceneFailsUnattended
            COMMAND Python3::Interpreter -I
                    ${CMAKE_CURRENT_SOURCE_DIR}/process/missing_scene_fails_unattended.py
                    $<TARGET_FILE:vestige>
                    ${CMAKE_SOURCE_DIR}/assets
                    ${CMAKE_CURRENT_BINARY_DIR}/process/missing_scene_fails_unattended
        )
        set_tests_properties(ProcessMissingSceneFailsUnattended PROPERTIES
                             LABELS process TIMEOUT 630)
        add_test(
            NAME ProcessStillsOnAFullDiskFail
            COMMAND Python3::Interpreter -I
                    ${CMAKE_CURRENT_SOURCE_DIR}/process/stills_on_a_full_disk_fail.py
                    $<TARGET_FILE:vestige>
                    ${CMAKE_SOURCE_DIR}/assets
                    ${CMAKE_CURRENT_BINARY_DIR}/process/stills_on_a_full_disk_fail
        )
        set_tests_properties(ProcessStillsOnAFullDiskFail PROPERTIES
                             LABELS process TIMEOUT 330)
        add_test(
            NAME ProcessGroundReachesTheScreen
            COMMAND Python3::Interpreter -I
                    ${CMAKE_CURRENT_SOURCE_DIR}/process/ground_reaches_the_screen.py
                    $<TARGET_FILE:vestige>
                    $<TARGET_FILE:vestige_tests>
                    ${CMAKE_SOURCE_DIR}/assets
                    ${CMAKE_CURRENT_BINARY_DIR}/process/ground_reaches_the_screen
        )
        set_tests_properties(ProcessGroundReachesTheScreen PROPERTIES
                             SKIP_RETURN_CODE 77 LABELS process TIMEOUT 900)
        # An installed copy loads its libraries, has the asset-install rule and
        # ships no third-party files (3D_E-1049). Does not install the assets.
        add_test(
            NAME ProcessInstalledCopyHasItsAssets
            COMMAND Python3::Interpreter -I
                    ${CMAKE_CURRENT_SOURCE_DIR}/process/install_layout.py
                    ${CMAKE_COMMAND}
                    ${CMAKE_BINARY_DIR}
                    ${CMAKE_CURRENT_BINARY_DIR}/process/install_layout
        )
        set_tests_properties(ProcessInstalledCopyHasItsAssets PROPERTIES
                             LABELS process TIMEOUT 300)
    endif()
else()
    message(WARNING
        "Python3 not found — skipping localization_audit + shader_lint + "
        "frameledger compare ctest gates.")
endif()
