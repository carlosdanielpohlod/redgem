add_executable(redgem_tests
  test_main.cpp
  allocation_failure.cpp
  unit/math_test.cpp
  unit/secret_text_test.cpp
  unit/string_helpers_test.cpp
  unit/input_window_test.cpp
  unit/interest_test.cpp
  unit/collision_layers_test.cpp
  unit/body_limit_test.cpp
  unit/nav_settings_test.cpp
  unit/nav_path_test.cpp
  unit/nav_steering_test.cpp
  unit/fixed_clock_test.cpp
  unit/debug_draw_test.cpp
  unit/frame_profiler_test.cpp
  unit/script_profile_test.cpp
  unit/profile_overlay_test.cpp
  unit/frame_costs_test.cpp
  unit/gpu_tier_test.cpp
  unit/frame_hitches_test.cpp
  unit/tool_pose_test.cpp
  unit/gpu_timers_test.cpp
  unit/frame_pacer_test.cpp
  unit/texture_limits_test.cpp
  unit/card_memory_test.cpp
  unit/picture_check_test.cpp
  unit/debug_labels_test.cpp
  unit/coarse_clock_test.cpp
  unit/stopwatch_test.cpp
  unit/frame_budget_test.cpp
  unit/clock_test.cpp
  unit/log_test.cpp
  unit/event_journal_test.cpp
  unit/files_test.cpp
unit/temp_dirs_test.cpp
  unit/game_archive_test.cpp
  unit/command_line_test.cpp
  unit/names_test.cpp
  unit/folder_names_test.cpp
  unit/texts_test.cpp
  unit/dialogue_file_test.cpp
  unit/quest_file_test.cpp
  unit/splat_map_test.cpp
  unit/ground_rules_test.cpp
  unit/ground_brush_test.cpp
  unit/terrain_look_test.cpp
  unit/ground_cover_test.cpp
  unit/terrain_layers_file_test.cpp
  unit/translation_keys_test.cpp
  unit/embed_test.cpp
  unit/platform_test.cpp
  unit/property_test.cpp
  unit/props_test.cpp
  unit/json_scanner_test.cpp
  unit/extras_parser_test.cpp
  unit/transform_test.cpp
  unit/scene_test.cpp
  unit/scene_runtime_identity_test.cpp
  unit/object_state_test.cpp
  unit/scene_identity_test.cpp
  unit/prefabs_test.cpp
  unit/prefab_budget_test.cpp
  unit/prefab_export_test.cpp
  unit/prefab_overrides_test.cpp
  unit/prefab_instances_test.cpp
  unit/prefab_card_test.cpp
  unit/script_reload_test.cpp
  unit/scene_stable_ids_test.cpp
  unit/scene_diff_test.cpp
  unit/asset_search_test.cpp
  unit/import_settings_test.cpp
  unit/lod_levels_test.cpp
  unit/lod_bake_test.cpp
  unit/pose_preview_test.cpp
  unit/mcp_test.cpp
  unit/prop_words_test.cpp
  unit/vcs_files_test.cpp
  unit/vcs_github_test.cpp
  unit/project_json_files_test.cpp
  unit/new_object_kinds_test.cpp
  unit/gltf_accessors_test.cpp
  unit/gltf_loader_test.cpp
  unit/gltf_loader_safety_test.cpp
  unit/spatial_audio_test.cpp
  unit/music_player_test.cpp
  unit/music_ducking_test.cpp
  unit/audio_effects_test.cpp
  unit/mix_group_tree_test.cpp
  unit/occlusion_test.cpp
  unit/doppler_test.cpp
  unit/sound_handles_test.cpp
  unit/safe_path_test.cpp
  unit/image_header_test.cpp
  unit/webp_image_test.cpp
  unit/ktx2_image_test.cpp
  unit/block_texture_encoder_test.cpp
  unit/radiance_image_test.cpp
  unit/body_config_test.cpp
  unit/joint_config_test.cpp
  unit/contact_events_test.cpp
  unit/input_test.cpp
  unit/composition_test.cpp
  unit/input_bindings_test.cpp
  unit/input_bindings_store_test.cpp
  unit/mouse_bindings_test.cpp
  unit/input_playback_test.cpp
  unit/run_input_test.cpp
  unit/bench_stats_test.cpp
  bench/bench_stats.cpp
  unit/script_naming_test.cpp
  unit/cli_test.cpp
  unit/recording_test.cpp
  unit/editor_setup_test.cpp
  unit/build_job_test.cpp
  unit/mesh_builder_test.cpp
  unit/mesh_pieces_test.cpp
  unit/mesh_welding_test.cpp
  unit/detail_levels_test.cpp
  unit/detail_level_cache_test.cpp
  unit/auto_lods_test.cpp
  unit/scatter_details_test.cpp
  unit/impostor_atlas_test.cpp
  unit/scene_recovery_test.cpp
  unit/scene_document_test.cpp
  unit/scene_document_clipboard_test.cpp
  unit/scene_document_textures_test.cpp
  unit/material_textures_test.cpp
  unit/selection_test.cpp
  unit/group_transform_test.cpp
  unit/box_select_test.cpp
  unit/object_clipboard_test.cpp
  unit/scene_tree_test.cpp
  unit/gltf_json_test.cpp
  unit/glb_geometry_test.cpp
  unit/glb_compact_test.cpp
  unit/glb_dedup_test.cpp
  unit/glb_usage_test.cpp
  unit/undo_history_test.cpp
  unit/model_import_test.cpp
  unit/editor_logic_test.cpp
  unit/preview_restore_test.cpp
  unit/story_preview_test.cpp
  unit/menu_theme_edit_test.cpp
  unit/npc_gizmo_test.cpp
  unit/inspector_logic_test.cpp
  unit/hierarchy_rows_test.cpp
  unit/project_folders_test.cpp
  unit/theme_test.cpp
  unit/labels_test.cpp
  unit/edit_stream_test.cpp
  unit/inspector_typing_test.cpp
  unit/ui_widgets_test.cpp
  unit/editor_camera_test.cpp
  unit/editor_preferences_test.cpp
  unit/gated_input_source_test.cpp
  unit/gizmo_test.cpp
  unit/scene_overlays_test.cpp
  unit/script_files_test.cpp
  unit/ruby_tokens_test.cpp
  unit/primitives_test.cpp
  unit/file_drop_test.cpp
  unit/project_files_test.cpp
  unit/game_scenes_test.cpp
  unit/environment_test.cpp
  unit/environment_settings_test.cpp
  unit/auto_exposure_test.cpp
  unit/scene_lights_test.cpp
  unit/local_shadows_test.cpp
  unit/sky_occlusion_test.cpp
  unit/view_model_shadow_test.cpp
  unit/gpu_select_test.cpp
  unit/window_test.cpp
  unit/display_settings_test.cpp
  unit/ui_scale_test.cpp
  unit/quality_test.cpp
  unit/device_quality_test.cpp
  unit/culling_test.cpp
  unit/render_math_test.cpp
  unit/piece_culling_test.cpp
  unit/wet_zones_test.cpp
  unit/crown_shade_test.cpp
  unit/atmosphere_test.cpp
  unit/font_chain_test.cpp
  unit/bidi_text_test.cpp
  unit/text_shaping_test.cpp
  unit/material_alpha_test.cpp
  unit/srgb_mipmaps_test.cpp
  unit/material_specular_test.cpp
  unit/material_emission_test.cpp
  unit/visibility_test.cpp
  unit/texel_rows_test.cpp
  unit/instance_records_test.cpp
  unit/morph_shapes_test.cpp
  unit/scatter_test.cpp
  unit/scatter_spacing_test.cpp
  unit/grass_blades_test.cpp
  unit/leaf_through_test.cpp
  unit/decals_test.cpp
  unit/triangle_index_test.cpp
  unit/capture_views_test.cpp
  unit/shadow_cascades_test.cpp
  unit/shadow_reach_test.cpp
  unit/still_casters_test.cpp
  unit/fast_trig_test.cpp
  unit/temporal_test.cpp
  unit/water_interactions_test.cpp
  unit/water_volume_test.cpp
  unit/water_waves_test.cpp
  unit/flowing_water_test.cpp
  unit/river_field_test.cpp
  unit/buoyancy_test.cpp
  unit/sky_light_test.cpp
  unit/sky_cache_test.cpp
  unit/sky_fog_test.cpp
  unit/shader_source_test.cpp
  unit/terrain_test.cpp
  unit/animation_test.cpp
  unit/user_settings_test.cpp
  unit/save_file_test.cpp
  unit/game_data_location_test.cpp
  unit/save_slots_test.cpp
  unit/save_safety_test.cpp
  unit/save_database_test.cpp
  unit/xml_writer_test.cpp
  unit/touch_controls_test.cpp
  unit/touch_input_source_test.cpp
  unit/soft_keyboard_test.cpp
  unit/android_package_test.cpp
  unit/game_settings_test.cpp
  unit/json_file_test.cpp
  unit/game_build_test.cpp
  unit/build_steps_test.cpp
  unit/game_identity_test.cpp
  unit/game_shipping_test.cpp
  unit/exe_icon_test.cpp
  unit/frame_buffer_test.cpp
  unit/wire_test.cpp
  unit/wire_codec_test.cpp
  unit/pose_codec_test.cpp
  unit/animation_codec_test.cpp
  unit/http_url_test.cpp
  unit/http_message_test.cpp
  unit/http_response_parser_test.cpp
  unit/http_redirect_test.cpp
  unit/http_cookies_test.cpp
  unit/http_encoding_test.cpp
  unit/socket_test.cpp
  unit/http_stream_test.cpp
  unit/lan_discovery_test.cpp
  unit/nearby_games_test.cpp
  unit/network_event_test.cpp
  unit/resume_token_test.cpp
  unit/byte_allowance_test.cpp
  unit/movement_validator_test.cpp
  unit/placed_objects_test.cpp
  unit/movement_rules_test.cpp
  unit/relay_program_test.cpp
  unit/stun_message_test.cpp
  unit/stun_probe_test.cpp
  unit/route_choice_test.cpp
  unit/replay_window_test.cpp
  unit/datagram_packet_test.cpp
  unit/datagram_channel_test.cpp
  unit/datagram_wire_test.cpp
  unit/room_choice_test.cpp
  unit/room_codes_test.cpp
  unit/code_guessers_test.cpp
  unit/handshake_allowance_test.cpp
  unit/tick_pacer_test.cpp
  unit/server_command_test.cpp
  unit/server_status_test.cpp
  unit/particle_emitters_test.cpp
  unit/particles_test.cpp
  unit/step_worker_test.cpp
  unit/particle_layout_test.cpp
  unit/animation_player_test.cpp
  unit/head_aim_test.cpp
  unit/foot_plant_test.cpp
  unit/limb_reach_test.cpp
  unit/animation_blend_grid_test.cpp
  unit/animation_blend_triangles_test.cpp
  unit/animation_graph_test.cpp
  unit/animation_graph_player_test.cpp
  unit/animation_graph_integration_test.cpp
  unit/graph_animation_codec_test.cpp
  unit/animation_sync_test.cpp
  unit/clip_clock_test.cpp
  unit/cubic_spline_test.cpp
  unit/animation_markers_test.cpp
  unit/animation_events_test.cpp
  unit/root_motion_test.cpp
  unit/camera_ray_test.cpp
  unit/crash_report_test.cpp
  unit/build_id_test.cpp
  unit/symbolize_test.cpp
  unit/agent_protocol_test.cpp
  unit/agent_client_test.cpp
  unit/agent_files_test.cpp
  unit/voice_input_test.cpp
  unit/voice_model_test.cpp
  unit/markdown_blocks_test.cpp
  unit/session_history_test.cpp
  unit/capsule_shape_test.cpp
  integration/physics_world_test.cpp
  integration/character_replay_test.cpp
  integration/character_resize_test.cpp
  integration/load_progress_test.cpp
  integration/character_slope_test.cpp
  integration/threaded_physics_test.cpp
  integration/physics_debug_test.cpp
  integration/physics_queries_test.cpp
  integration/navigation_bake_test.cpp
  integration/navigation_api_test.cpp
  integration/environment_api_test.cpp
  integration/material_api_test.cpp
  integration/terrain_api_test.cpp
  integration/terrain_paint_test.cpp
  integration/terrain_files_test.cpp
  integration/navigation_crowd_test.cpp
  integration/physics_forces_test.cpp
  integration/physics_api_test.cpp
  integration/physics_joints_test.cpp
  integration/physics_joint_api_test.cpp
  integration/scene_joints_test.cpp
  integration/vehicle_test.cpp
  integration/ruby_vm_test.cpp
  integration/symbol_cache_test.cpp
  integration/script_budget_test.cpp
  integration/tick_rate_test.cpp
  integration/render_poses_test.cpp
  integration/script_budget_clock_test.cpp
  integration/save_budget_test.cpp
  integration/crash_handling_test.cpp
  integration/engine_headless_test.cpp
  integration/scene_parts_test.cpp
  integration/presenter_test.cpp
  integration/first_frame_test.cpp
  integration/picture_memory_test.cpp
  integration/water_interaction_test.cpp
  integration/story_preview_test.cpp
  integration/npc_settings_test.cpp
  integration/water_buoyancy_test.cpp
  integration/scene_script_test.cpp
  integration/profile_api_test.cpp
  integration/script_sampler_test.cpp
  integration/save_slot_api_test.cpp
  integration/save_migration_api_test.cpp
  integration/spawn_persistence_api_test.cpp
  integration/scene_identity_api_test.cpp
  integration/scene_reset_test.cpp
  integration/auto_lods_api_test.cpp
  integration/object_state_api_test.cpp
  integration/shape_key_api_test.cpp
  integration/dialogue_voice_test.cpp
  integration/debug_draw_api_test.cpp
  integration/async_scene_test.cpp
  integration/scene_activation_test.cpp
  integration/ui_input_test.cpp
  integration/ui_scale_test.cpp
  integration/camera_helpers_test.cpp
  integration/hitboxes_test.cpp
  integration/foot_plant_game_test.cpp
  integration/limb_reach_game_test.cpp
  integration/lag_history_test.cpp
  integration/lag_compensation_test.cpp
  integration/prediction_test.cpp
  integration/decals_test.cpp
  integration/camera_switch_test.cpp
  integration/listener_follow_test.cpp
  integration/scene_parenting_test.cpp
  integration/input_actions_test.cpp
  integration/gameplay_api_test.cpp
  integration/animation_events_api_test.cpp
  integration/scatter_test.cpp
  integration/scenery_run_test.cpp
  integration/grass_test.cpp
  integration/flowing_water_test.cpp
  integration/native_arguments_test.cpp
  integration/game_translations_test.cpp
  integration/game_languages_test.cpp
  integration/message_values_test.cpp
  integration/connection_test.cpp
  integration/http_test_server.cpp
  integration/http_client_test.cpp
  integration/http_game_test.cpp
  integration/network_session_test.cpp
  integration/network_datagrams_test.cpp
  integration/relay_datagrams_test.cpp
  integration/shared_datagram_port_test.cpp
  integration/network_reconnect_test.cpp
  integration/movement_validation_test.cpp
  integration/multiplayer_test.cpp
  integration/swordsman.cpp
  integration/relay_test.cpp
  integration/encrypted_connection_test.cpp
  integration/relay_approval_test.cpp
  integration/lobby_test.cpp
  integration/route_choice_socket_test.cpp
  integration/dedicated_server_test.cpp
  integration/connection_approval_test.cpp
  integration/editor_session_test.cpp
  integration/editor_layer_brush_test.cpp
  integration/editor_joints_test.cpp
  integration/editor_bridge_test.cpp
  integration/mcp_game_tools_test.cpp
  integration/game_project_test.cpp
  integration/packed_game_test.cpp
  integration/scene_tools_test.cpp
  integration/project_tools_test.cpp
  integration/prefab_tools_test.cpp
  integration/import_settings_tool_test.cpp
  integration/environment_tool_test.cpp
  integration/material_tool_test.cpp
  integration/net_tool_test.cpp
  integration/middleman_test.cpp
  integration/build_tool_test.cpp
  integration/crash_record_tools_test.cpp
  integration/terrain_tool_test.cpp
  integration/scene_revision_test.cpp
  integration/play_tools_test.cpp
  integration/menu_checks_test.cpp
  integration/api_reference_test.cpp
  integration/api_types_test.cpp
  integration/error_hints_test.cpp
  integration/agent_connection_test.cpp
  integration/vcs_repo_test.cpp)
# (zlib: the tests compress the answers their web servers send.)
target_link_libraries(redgem_tests PRIVATE redgem_project redgem_game_server doctest::doctest redgem_zlib)
# (The editor's Ruby evaluation is in development builds only, and so are its tests.)
if(REDGEM_RUBY_EVAL)
  target_sources(redgem_tests PRIVATE integration/ruby_eval_test.cpp)
endif()
target_include_directories(redgem_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
# A program that crashes on purpose, for the tests of crash reports (tests/tools/crash_helper.cpp).
add_executable(redgem_crash_helper tools/crash_helper.cpp)
target_link_libraries(redgem_crash_helper PRIVATE redgem_runtime)
if(REDGEM_SANITIZERS)
  # Its invalid access is meant to reach the engine's crash handler as a signal: UBSan would stop
  # the program at the null pointer first.
  target_compile_options(redgem_crash_helper PRIVATE -fno-sanitize=undefined)
endif()
# A coding agent for the tests of the Agent panel: it speaks the Agent Client Protocol on its
# standard streams (tests/tools/fake_acp_agent.cpp).
add_executable(redgem_fake_acp_agent tools/fake_acp_agent.cpp)
target_link_libraries(redgem_fake_acp_agent PRIVATE nlohmann_json::nlohmann_json)
# A reader that finishes during static destruction must still be able to reject linked assets.
add_executable(redgem_scene_shutdown_test tools/scene_shutdown_test.cpp)
target_link_libraries(redgem_scene_shutdown_test PRIVATE redgem_runtime)
add_test(NAME app.async_scene_shutdown COMMAND redgem_scene_shutdown_test
         "${CMAKE_CURRENT_BINARY_DIR}/async-shutdown-files")
set_tests_properties(app.async_scene_shutdown PROPERTIES TIMEOUT 30)
# The tests of builds copy the real player, and look for it where a build does: beside redgem.
add_dependencies(redgem_tests redgem_player redgem redgem_crash_helper redgem_scene_shutdown_test redgem_fake_acp_agent)
target_compile_definitions(redgem_tests PRIVATE
  REDGEM_FIXTURES_DIR="${CMAKE_SOURCE_DIR}/tests/fixtures"
  REDGEM_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  REDGEM_HARFBUZZ_DIR="${harfbuzz_SOURCE_DIR}"
  REDGEM_TEMPLATES_DIR="${CMAKE_SOURCE_DIR}/templates"
  REDGEM_PLATFORMER_DIR="${CMAKE_SOURCE_DIR}/games/platformer"
  REDGEM_PLAYER_FILE="$<TARGET_FILE:redgem_player>"
  REDGEM_CRASH_HELPER_FILE="$<TARGET_FILE:redgem_crash_helper>"
  REDGEM_FAKE_AGENT_FILE="$<TARGET_FILE:redgem_fake_acp_agent>"
  REDGEM_EDITOR_FILE="$<TARGET_FILE:redgem>")
target_compile_options(redgem_tests PRIVATE -Wall -Wextra -Wno-unused-parameter)

add_test(NAME cpp.unit_and_integration COMMAND redgem_tests)

# What tests are run with (src/testing, redgem-test) has tests of its own, in a program of their
# own: redgem_tests above links the engine and its tools, and nothing of what tests are run with.
add_executable(redgem_testing_tests
  testing/testing_test_main.cpp
  testing/test_cli_test.cpp
  testing/test_saves_test.cpp
  testing/frame_pictures_test.cpp
  testing/test_library_test.cpp
  testing/opened_classes_test.cpp
  testing/test_stage_test.cpp
  testing/game_test_suite_test.cpp)
target_link_libraries(redgem_testing_tests PRIVATE redgem_testing doctest::doctest)
target_include_directories(redgem_testing_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(redgem_testing_tests PRIVATE
  REDGEM_FIXTURES_DIR="${CMAKE_SOURCE_DIR}/tests/fixtures"
  REDGEM_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
target_compile_options(redgem_testing_tests PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME cpp.testing_library COMMAND redgem_testing_tests)

# The engine's layers only include what is below them (the table is in the script).
add_test(NAME layering.include_directions
         COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/include_directions.sh ${CMAKE_SOURCE_DIR}/src)
# Guards the check itself: a low layer that includes a higher one must fail it.
add_test(NAME layering.check_catches_upward_includes
         COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/include_directions.sh
                 ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/include_directions/src)
# (Matched on its message: a script that did not run must not count as "it failed as expected".)
set_tests_properties(layering.check_catches_upward_includes PROPERTIES
  PASS_REGULAR_EXPRESSION "forbidden include: src/core/upward.hpp includes render/picture.hpp")

# Neither the program games ship as, nor the one that runs them on a server, nor the one they are
# made with has test code in it. (redgem carries the templates, and the tests their games come
# with, as text: those are the games' own.)
add_test(NAME app.ships_no_test_code
         COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/ships_no_test_code.sh --templates ${CMAKE_SOURCE_DIR}/templates
                 $<TARGET_FILE:redgem_player>
                 $<TARGET_FILE:redgem_server> $<TARGET_FILE:redgem>)
# Guards the check itself: the test tool, which is made of test code, must fail it.
add_test(NAME app.check_catches_test_code
         COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/ships_no_test_code.sh $<TARGET_FILE:redgem_test_tool>)
# (Matched on its message: a script that did not run must not count as "it failed as expected".)
set_tests_properties(app.check_catches_test_code PROPERTIES
  PASS_REGULAR_EXPRESSION "test code in .*redgem-test: \"SystemTest\"")

# The player and the game server never have the editor's Ruby evaluation; nor has redgem in a
# release build (REDGEM_RUBY_EVAL off: the release workflow runs the same script on it).
add_test(NAME app.ships_no_ruby_eval
         COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/ships_no_ruby_eval.sh
                 $<TARGET_FILE:redgem_player> $<TARGET_FILE:redgem_server>)
if(REDGEM_RUBY_EVAL)
  # Guards the check itself: redgem, built with the evaluation here, must fail it.
  add_test(NAME app.check_catches_ruby_eval
           COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/ships_no_ruby_eval.sh $<TARGET_FILE:redgem>)
  # (Matched on its message: a script that did not run must not count as "it failed as expected".)
  set_tests_properties(app.check_catches_ruby_eval PROPERTIES
    PASS_REGULAR_EXPRESSION "ruby eval in [^\n]*redgem: \"game_eval\".*ruby eval in [^\n]*redgem: \"--ruby-eval\".*ruby eval in [^\n]*redgem: \"ruby eval token\"")
endif()

# The program games ship as has none of the tools games are made with in it (no editor, no project
# hub, no templates, no packer of phone apps, no relay), and the relay has nothing that draws.
# The raylib built stops its audio device before the lock the device's thread takes
# (cmake/PatchRaylibAudioClose.cmake).
add_test(NAME audio.raylib_stops_device_before_its_lock
         COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/audio_closes_device_first.sh ${raylib_SOURCE_DIR}/src/raudio.c)
# Guards the check itself: raylib as it was (the lock first, the device stopped first only in
# InitAudioDevice) must fail it.
add_test(NAME audio.check_catches_lock_destroyed_first
         COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/audio_closes_device_first.sh
                 ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/raylib_audio_lock_first/raudio.c)
# (Matched on its message: a script that did not run must not count as "it failed as expected".)
set_tests_properties(audio.check_catches_lock_destroyed_first PROPERTIES
  PASS_REGULAR_EXPRESSION "destroys the audio lock \\(line 12\\) before it stops the device \\(line 13\\)")
add_test(NAME app.player_ships_no_tools
         COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/ships_no_tools.sh player $<TARGET_FILE:redgem_player>)
add_test(NAME app.relay_ships_no_game
         COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/ships_no_tools.sh relay $<TARGET_FILE:redgem_relay>)
add_test(NAME app.server_ships_no_tools
         COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/ships_no_tools.sh server $<TARGET_FILE:redgem_server>)
# Guards the check itself: redgem, which is the tools, must fail it, with every kind of tool
# found (in the order the script looks for them); so must the relay, for the one thing of its own
# that is no player's; and the player, which draws and runs scripts, is no relay.
add_test(NAME app.check_catches_tools
         COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/ships_no_tools.sh player $<TARGET_FILE:redgem>)
# (Matched on its messages: a script that did not run must not count as "it failed as expected".)
set_tests_properties(app.check_catches_tools PROPERTIES
  PASS_REGULAR_EXPRESSION "found in [^\n]*redgem: \"Dear ImGui\".*found in [^\n]*redgem: \"Hierarchy\".*found in [^\n]*redgem: \"Create game\".*found in [^\n]*redgem: \"apksigner\".*found in [^\n]*redgem: \"class Spinner < Behaviour\".*found in [^\n]*redgem: \"cannot import\".*found in [^\n]*redgem: \"--template\".*found in [^\n]*redgem: \"THIRD_PARTY_LICENSES\"")
add_test(NAME app.check_catches_the_relay
         COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/ships_no_tools.sh player $<TARGET_FILE:redgem_relay>)
set_tests_properties(app.check_catches_the_relay PROPERTIES
  PASS_REGULAR_EXPRESSION "found in [^\n]*redgem-relay: \"relay listening on port\"")
# ... and the player is no game server, nor the game server a relay.
add_test(NAME app.check_catches_the_server
         COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/ships_no_tools.sh player $<TARGET_FILE:redgem_server>)
set_tests_properties(app.check_catches_the_server PROPERTIES
  PASS_REGULAR_EXPRESSION "found in [^\n]*redgem-server: \"game server listening on port\"")
add_test(NAME app.check_catches_a_relay_in_the_server
         COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/ships_no_tools.sh server $<TARGET_FILE:redgem_relay>)
set_tests_properties(app.check_catches_a_relay_in_the_server PROPERTIES
  PASS_REGULAR_EXPRESSION "found in [^\n]*redgem-relay: \"relay listening on port\"")
add_test(NAME app.check_catches_a_game_in_the_relay
         COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/ships_no_tools.sh relay $<TARGET_FILE:redgem_player>)
set_tests_properties(app.check_catches_a_game_in_the_relay PROPERTIES
  PASS_REGULAR_EXPRESSION "found in .*redgem-player: \"raylib\"")

# The tools of redgem's command line that open a window or start another program (the others are
# tested in integration/scene_tools_test.cpp and play_tools_test.cpp): a picture of a game at a
# moment, and a game's own tests run by its check.
add_test(NAME system.tools.shot
         COMMAND redgem shot ${CMAKE_SOURCE_DIR}/games/platformer ${CMAKE_CURRENT_BINARY_DIR}/tools_shot.png --at 0.5)
set_tests_properties(system.tools.shot PROPERTIES LABELS system RUN_SERIAL TRUE
  PASS_REGULAR_EXPRESSION "saved [^\n]*tools_shot.png \\(512x288, scene main at 0.5 s, quality (low|medium|high)\\)")
# (Full HD, a few seconds in: a picture the card does not draw whole warns, see picture_check.hpp.)
add_test(NAME system.tools.shot_full_hd_drawn_whole
         COMMAND redgem shot ${CMAKE_SOURCE_DIR}/games/platformer ${CMAKE_CURRENT_BINARY_DIR}/tools_shot_full_hd.png
                 --at 4 --size 1920x1080)
set_tests_properties(system.tools.shot_full_hd_drawn_whole PROPERTIES LABELS system RUN_SERIAL TRUE
  PASS_REGULAR_EXPRESSION "saved [^\n]*tools_shot_full_hd.png \\(1920x1080, scene main at 4 s, quality (low|medium|high)\\)"
  FAIL_REGULAR_EXPRESSION "came back see-through;ran out of memory")
# (--at 0: the game as it starts, before its first step.)
add_test(NAME system.tools.shot_at_the_start
         COMMAND redgem shot ${CMAKE_SOURCE_DIR}/games/platformer ${CMAKE_CURRENT_BINARY_DIR}/tools_shot_start.png
                 --at 0 --size 64x36)
set_tests_properties(system.tools.shot_at_the_start PROPERTIES LABELS system RUN_SERIAL TRUE
  PASS_REGULAR_EXPRESSION "saved [^\n]*tools_shot_start.png \\(64x36, scene main at 0 s, quality (low|medium|high)\\)")
add_test(NAME system.tools.shot_through_a_camera
         COMMAND redgem shot ${CMAKE_SOURCE_DIR}/games/platformer ${CMAKE_CURRENT_BINARY_DIR}/tools_shot_camera.png
                 --at 0 --size 64x36 --camera Nowhere)
set_tests_properties(system.tools.shot_through_a_camera PROPERTIES LABELS system RUN_SERIAL TRUE
  PASS_REGULAR_EXPRESSION "no camera called Nowhere; the cameras are: Camera")
add_test(NAME system.tools.shot_at_a_quality
         COMMAND redgem shot ${CMAKE_SOURCE_DIR}/games/platformer ${CMAKE_CURRENT_BINARY_DIR}/tools_shot_low.png
                 --at 0 --size 64x36 --quality low)
set_tests_properties(system.tools.shot_at_a_quality PROPERTIES LABELS system RUN_SERIAL TRUE
  PASS_REGULAR_EXPRESSION "saved [^\n]*tools_shot_low.png \\(64x36, scene main at 0 s, quality low\\)")
# The basic tier, held on a card that has more: the path a Mac or a phone draws with stays covered.
add_test(NAME system.tools.shot_at_the_basic_tier
         COMMAND redgem shot ${CMAKE_SOURCE_DIR}/games/platformer ${CMAKE_CURRENT_BINARY_DIR}/tools_shot_basic.png
                 --at 0 --size 64x36)
set_tests_properties(system.tools.shot_at_the_basic_tier PROPERTIES LABELS system RUN_SERIAL TRUE
  ENVIRONMENT "REDGEM_GPU_TIER=basic"
  PASS_REGULAR_EXPRESSION "drawn with OpenGL[^\n]*, basic tier")
# (--to: the camera of --from moves there, and the shot says how smooth its frames were.)
add_test(NAME system.tools.shot_moving
         COMMAND redgem shot ${CMAKE_SOURCE_DIR}/games/platformer ${CMAKE_CURRENT_BINARY_DIR}/tools_shot_moving.png
                 --at 1 --size 64x36 --from 0,3,10 --look-at 0,1,0 --to 6,3,10)
set_tests_properties(system.tools.shot_moving PROPERTIES LABELS system RUN_SERIAL TRUE
  PASS_REGULAR_EXPRESSION "moving: [0-9]+ frames, [0-9.]+ ms a frame on average, [0-9.]+ ms at the 99th percentile")
add_test(NAME system.tools.shot_moving_needs_a_start
         COMMAND redgem shot ${CMAKE_SOURCE_DIR}/games/platformer ${CMAKE_CURRENT_BINARY_DIR}/tools_shot_nowhere.png
                 --to 6,3,10)
set_tests_properties(system.tools.shot_moving_needs_a_start PROPERTIES LABELS system
  PASS_REGULAR_EXPRESSION "--to x,y,z \\(meters\\) moves the camera of --from and --look-at there")
# (The fixture's tests: a system test that passes and unit tests that fail.)
add_test(NAME system.tools.check_runs_the_tests
         COMMAND redgem check ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/games/checked --run-tests)
set_tests_properties(system.tools.check_runs_the_tests PROPERTIES LABELS system RUN_SERIAL TRUE
  PASS_REGULAR_EXPRESSION "FAIL tests/score_test.rb: FAIL ScoreTest#test_a_coin_is_worth_ten: [^\n]*expected 10, got 1.*tests: 1 passed, 1 failed")

# The relay's command line, as the program itself answers it.
add_test(NAME relay.help COMMAND redgem_relay --help)
set_tests_properties(relay.help PROPERTIES PASS_REGULAR_EXPRESSION "usage:.*redgem-relay \\[--port <number>\\]")
add_test(NAME relay.refuses_what_it_does_not_understand COMMAND redgem_relay --port many)
set_tests_properties(relay.refuses_what_it_does_not_understand PROPERTIES
  PASS_REGULAR_EXPRESSION "--port needs a number from 0 to 65535")
# What games pin a relay by: its certificate's SHA-256, made and kept in its data folder.
set(REDGEM_FINGERPRINT_PATTERN "[0-9A-F][0-9A-F](:[0-9A-F][0-9A-F])+")
add_test(NAME relay.prints_its_fingerprint
         COMMAND redgem_relay --fingerprint --data ${CMAKE_CURRENT_BINARY_DIR}/relay-fingerprint-test)
set_tests_properties(relay.prints_its_fingerprint PROPERTIES PASS_REGULAR_EXPRESSION "${REDGEM_FINGERPRINT_PATTERN}")

# The game server's command line, as the program itself answers it.
add_test(NAME server.help COMMAND redgem_server --help)
set_tests_properties(server.help PROPERTIES PASS_REGULAR_EXPRESSION "usage:.*redgem-server <game_dir>")
add_test(NAME server.refuses_what_it_does_not_understand COMMAND redgem_server ${CMAKE_SOURCE_DIR}/games/platformer --rooms many)
set_tests_properties(server.refuses_what_it_does_not_understand PROPERTIES
  PASS_REGULAR_EXPRESSION "--rooms needs a number from 1 to 64")
add_test(NAME server.prints_its_fingerprint
         COMMAND redgem_server ${CMAKE_SOURCE_DIR}/games/platformer --fingerprint
                 --data ${CMAKE_CURRENT_BINARY_DIR}/server-fingerprint-test)
set_tests_properties(server.prints_its_fingerprint PROPERTIES PASS_REGULAR_EXPRESSION "${REDGEM_FINGERPRINT_PATTERN}")

# Ruby unit tests run inside the engine's own mruby, by the test tool.
file(GLOB REDGEM_RUBY_TESTS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/ruby/*_test.rb)
foreach(test_file IN LISTS REDGEM_RUBY_TESTS)
  get_filename_component(test_name ${test_file} NAME_WE)
  add_test(NAME ruby.${test_name} COMMAND redgem_test_tool --ruby ${test_file})
endforeach()

# Ruby unit tests of a game's own classes: tests/ruby_games/<game>/*_test.rb run against games/<game>.
file(GLOB REDGEM_GAME_RUBY_TESTS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/ruby_games/*/*_test.rb)
foreach(test_file IN LISTS REDGEM_GAME_RUBY_TESTS)
  get_filename_component(test_name ${test_file} NAME_WE)
  get_filename_component(game_dir ${test_file} DIRECTORY)
  get_filename_component(game ${game_dir} NAME)
  add_test(NAME ruby.${game}.${test_name}
           COMMAND redgem_test_tool --ruby ${test_file} --game ${CMAKE_SOURCE_DIR}/games/${game})
endforeach()
# Without its game, such a file knows none of the game's classes; and --game wants a game.
add_test(NAME ruby.game_classes_need_their_game
         COMMAND redgem_test_tool --ruby ${CMAKE_CURRENT_SOURCE_DIR}/ruby_games/platformer/mover_test.rb)
set_tests_properties(ruby.game_classes_need_their_game PROPERTIES
  PASS_REGULAR_EXPRESSION "uninitialized constant Mover")
add_test(NAME ruby.game_needs_scripts
         COMMAND redgem_test_tool --ruby ${CMAKE_CURRENT_SOURCE_DIR}/ruby_games/platformer/mover_test.rb
                 --game ${CMAKE_SOURCE_DIR}/docs)
set_tests_properties(ruby.game_needs_scripts PROPERTIES PASS_REGULAR_EXPRESSION "has no scripts folder")

# Guards the harness itself: a failing Ruby test must make the process fail.
add_test(NAME ruby.harness_reports_failures
         COMMAND redgem_test_tool --ruby ${CMAKE_CURRENT_SOURCE_DIR}/ruby_failing/failing_test.rb)
# (Matched on its message: a crash or a missing binary must not count as "it failed as expected".)
set_tests_properties(ruby.harness_reports_failures PROPERTIES
  PASS_REGULAR_EXPRESSION "FAIL HarnessFailureTest.*1 tests, 1 failures")

# System tests open the real game window and drive it with simulated input.
# tests/system/<game>/*_test.rb runs against games/<game>.
#
# Starting a game again: tests/system_restarts/<game>/<name>_restarted_test.rb plays games/<game>
# after tests/system/<game>/<name>_test.rb did, with what that run kept (its save, settings and
# bindings, copied). The first run is a ctest fixture of the second, in a work folder they share.
set(REDGEM_SCREENSHOT_DIR ${CMAKE_BINARY_DIR}/screenshots)
set(REDGEM_RESTART_WORK_DIR ${CMAKE_BINARY_DIR}/test-runs)
file(GLOB REDGEM_SYSTEM_TESTS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/system/*/*_test.rb)
foreach(test_file IN LISTS REDGEM_SYSTEM_TESTS)
  get_filename_component(test_name ${test_file} NAME_WE)
  get_filename_component(game_dir ${test_file} DIRECTORY)
  get_filename_component(game ${game_dir} NAME)
  string(REGEX REPLACE "_test$" "_restarted_test" restarted_name ${test_name})
  set(restarted_test ${CMAKE_CURRENT_SOURCE_DIR}/system_restarts/${game}/${restarted_name}.rb)
  set(work "")
  if(EXISTS ${restarted_test})
    set(work --work ${REDGEM_RESTART_WORK_DIR}/${game}/${test_name})
  endif()
  add_test(NAME system.${game}.${test_name}
           COMMAND redgem_test_tool ${CMAKE_SOURCE_DIR}/games/${game} ${test_file}
                   --screenshots ${REDGEM_SCREENSHOT_DIR}/${game} ${work})
  set_tests_properties(system.${game}.${test_name} PROPERTIES LABELS system RUN_SERIAL TRUE)
  if(EXISTS ${restarted_test})
    set_tests_properties(system.${game}.${test_name} PROPERTIES FIXTURES_SETUP restart.${game}.${test_name})
    add_test(NAME system.${game}.${restarted_name}
             COMMAND redgem_test_tool ${CMAKE_SOURCE_DIR}/games/${game} ${restarted_test}
                     --screenshots ${REDGEM_SCREENSHOT_DIR}/${game} ${work} --after ${test_file})
    set_tests_properties(system.${game}.${restarted_name} PROPERTIES LABELS system RUN_SERIAL TRUE
                         FIXTURES_REQUIRED restart.${game}.${test_name})
  endif()
endforeach()

# tests/system_fixtures/<game>/*_test.rb runs against tests/fixtures/games/<game>: small games made
# for one look at the engine (the menus' pictures, compared with the baselines in the game's folder).
file(GLOB REDGEM_FIXTURE_SYSTEM_TESTS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/system_fixtures/*/*_test.rb)
foreach(test_file IN LISTS REDGEM_FIXTURE_SYSTEM_TESTS)
  get_filename_component(test_name ${test_file} NAME_WE)
  get_filename_component(game_dir ${test_file} DIRECTORY)
  get_filename_component(game ${game_dir} NAME)
  add_test(NAME system.fixture.${game}.${test_name}
           COMMAND redgem_test_tool ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/games/${game} ${test_file}
                   --screenshots ${REDGEM_SCREENSHOT_DIR}/fixtures/${game})
  set_tests_properties(system.fixture.${game}.${test_name} PROPERTIES LABELS system RUN_SERIAL TRUE)
endforeach()

# The templates (the folders of templates/ with a template.json): a game is made from each as
# `redgem new` makes it, and played by the tests of tests/system_templates/<template>/. A template
# with no test of its own stops the build. A template that comes with tests of its own (its
# tests/ folder) also has the new game's check run them, as its developer and the CI example do.
file(GLOB REDGEM_TEMPLATE_INFOS CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/templates/*/template.json)
foreach(template_info IN LISTS REDGEM_TEMPLATE_INFOS)
  get_filename_component(template_dir ${template_info} DIRECTORY)
  get_filename_component(template ${template_dir} NAME)
  if(EXISTS ${template_dir}/tests)
    add_test(NAME system.template.${template}.own_tests
             COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/system_templates/check_template.sh $<TARGET_FILE:redgem> ${template})
    set_tests_properties(system.template.${template}.own_tests PROPERTIES LABELS system RUN_SERIAL TRUE)
  endif()
  file(GLOB template_tests CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/system_templates/${template}/*_test.rb)
  if(NOT template_tests)
    message(FATAL_ERROR "the template '${template}' has no system test in tests/system_templates/${template}/")
  endif()
  foreach(test_file IN LISTS template_tests)
    get_filename_component(test_name ${test_file} NAME_WE)
    add_test(NAME system.template.${template}.${test_name}
             COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/system_templates/run_template.sh $<TARGET_FILE:redgem>
                     $<TARGET_FILE:redgem_test_tool> ${template} ${test_file}
                     ${REDGEM_SCREENSHOT_DIR}/template_${template})
    set_tests_properties(system.template.${template}.${test_name} PROPERTIES LABELS system RUN_SERIAL TRUE)
  endforeach()
endforeach()

# Multiplayer: two copies of the game run at once and play together, each driven by its own test.
# tests/system_pairs/<game>/<name>_host_test.rb pairs up with <name>_guest_test.rb. A pair whose
# name ends in _room also gets a relay to meet on (the relay is the engine's own program,
# redgem-relay; the two games are run by the test tool). Each run has a folder and ports of its
# own (see run_pair.sh).
file(GLOB REDGEM_PAIRED_TESTS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/system_pairs/*/*_host_test.rb)
foreach(host_test IN LISTS REDGEM_PAIRED_TESTS)
  get_filename_component(game_dir ${host_test} DIRECTORY)
  get_filename_component(game ${game_dir} NAME)
  get_filename_component(host_name ${host_test} NAME_WE)
  string(REGEX REPLACE "_host_test$" "" pair_name ${host_name})
  set(with_relay "")
  if(pair_name MATCHES "_room$")
    set(with_relay relay)
  endif()
  add_test(NAME system.${game}.${pair_name}_together
           COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/system_pairs/run_pair.sh $<TARGET_FILE:redgem_relay>
                   $<TARGET_FILE:redgem_test_tool> ${CMAKE_SOURCE_DIR}/games/${game} ${host_test} ${game_dir}/${pair_name}_guest_test.rb
                   ${REDGEM_SCREENSHOT_DIR}/${game} ${with_relay})
  set_tests_properties(system.${game}.${pair_name}_together PROPERTIES LABELS system RUN_SERIAL TRUE)
endforeach()
# A template's pairs, tests/system_pairs/templates/<template>/, play templates/<template> the same way.
file(GLOB REDGEM_TEMPLATE_PAIRED_TESTS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/system_pairs/templates/*/*_host_test.rb)
foreach(host_test IN LISTS REDGEM_TEMPLATE_PAIRED_TESTS)
  get_filename_component(tests_dir ${host_test} DIRECTORY)
  get_filename_component(template ${tests_dir} NAME)
  get_filename_component(host_name ${host_test} NAME_WE)
  string(REGEX REPLACE "_host_test$" "" pair_name ${host_name})
  set(test_name system.template.${template}.${pair_name}_together)
  add_test(NAME ${test_name}
           COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/system_pairs/run_pair.sh $<TARGET_FILE:redgem_relay>
                   $<TARGET_FILE:redgem_test_tool> ${CMAKE_SOURCE_DIR}/templates/${template} ${host_test}
                   ${tests_dir}/${pair_name}_guest_test.rb ${REDGEM_SCREENSHOT_DIR}/template_${template})
  set_tests_properties(${test_name} PROPERTIES LABELS system RUN_SERIAL TRUE)
endforeach()

# Online play with nobody hosting: a game runs on a dedicated server (redgem-server, with no
# display) and two copies of it join, each driven by its own test.
# tests/system_servers/games/<game>/<name>_first_test.rb pairs up with <name>_second_test.rb, and
# plays games/<game>; tests/system_servers/templates/<template>/ plays templates/<template> the
# same way. Each run has a folder and a port of its own (see run_with_server.sh).
foreach(kind games templates)
  file(GLOB server_tests CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/system_servers/${kind}/*/*_first_test.rb)
  foreach(first_test IN LISTS server_tests)
    get_filename_component(tests_dir ${first_test} DIRECTORY)
    get_filename_component(game ${tests_dir} NAME)
    get_filename_component(first_name ${first_test} NAME_WE)
    string(REGEX REPLACE "_first_test$" "" run_name ${first_name})
    set(test_name system.${kind}.${game}.${run_name}_on_a_server)
    add_test(NAME ${test_name}
             COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/system_servers/run_with_server.sh $<TARGET_FILE:redgem_server>
                     $<TARGET_FILE:redgem_test_tool> ${CMAKE_SOURCE_DIR}/${kind}/${game} ${first_test}
                     ${tests_dir}/${run_name}_second_test.rb ${REDGEM_SCREENSHOT_DIR}/${kind}_${game})
    set_tests_properties(${test_name} PROPERTIES LABELS system RUN_SERIAL TRUE)
  endforeach()
endforeach()

# Guards the system test harness: a failing assertion must make the game exit with an error.
add_test(NAME system.harness_reports_failures
         COMMAND redgem_test_tool ${CMAKE_SOURCE_DIR}/games/platformer
                 ${CMAKE_CURRENT_SOURCE_DIR}/system_failing/failing_system_test.rb
                 --screenshots ${REDGEM_SCREENSHOT_DIR})
set_tests_properties(system.harness_reports_failures PROPERTIES LABELS system RUN_SERIAL TRUE
  PASS_REGULAR_EXPRESSION "system test failed: .*this must fail")

# The editor window itself, driven by a doctest program.
add_executable(redgem_editor_system_tests editor_system/editor_test_main.cpp editor_system/editor_window_test.cpp
               editor_system/prefab_preview_test.cpp
               editor_system/pose_preview_test.cpp
               editor_system/script_reload_test.cpp
               editor_system/physics_debug_test.cpp
               editor_system/play_quality_test.cpp
               editor_system/story_panel_test.cpp
               editor_system/menu_panel_test.cpp
               editor_system/check_console_test.cpp
               editor_system/npc_gizmos_test.cpp
               editor_system/scene_recovery_test.cpp
               editor_system/scenery_preview_test.cpp
               editor_system/dpi_test.cpp
               editor_system/agent_panel_test.cpp
               editor_system/build_progress_test.cpp
               editor_system/editor_layout_test.cpp
               editor_system/window_picture.cpp
               editor_system/window_mouse.cpp)
target_link_libraries(redgem_editor_system_tests PRIVATE redgem_project doctest::doctest)
# It stands where the editor does, beside the player: its Build finds the player as redgem's does.
add_dependencies(redgem_editor_system_tests redgem_player redgem_fake_acp_agent)
target_include_directories(redgem_editor_system_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
set_target_properties(redgem_editor_system_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY $<TARGET_FILE_DIR:redgem_player>)
target_compile_definitions(redgem_editor_system_tests PRIVATE
  REDGEM_PLATFORMER_DIR="${CMAKE_SOURCE_DIR}/games/platformer"
  REDGEM_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
  REDGEM_SCREENSHOT_DIR="${REDGEM_SCREENSHOT_DIR}"
  REDGEM_PLAYER_FILE="$<TARGET_FILE:redgem_player>"
  REDGEM_FAKE_AGENT_FILE="$<TARGET_FILE:redgem_fake_acp_agent>")
add_test(NAME system.editor.window COMMAND redgem_editor_system_tests)
# (Under an hour: a hang fails the test with its log, before a CI job's own limit cancels it bare.)
set(REDGEM_EDITOR_TEST_SECONDS 3000)
set_tests_properties(system.editor.window PROPERTIES LABELS system RUN_SERIAL TRUE TIMEOUT ${REDGEM_EDITOR_TEST_SECONDS})

# What the renderer draws, in a real window, read back as pixels: scenes made in code.
add_executable(redgem_render_system_tests render_system/render_test_main.cpp render_system/render_system_test.cpp
               render_system/animation_graph_render_test.cpp
               render_system/debug_draw_render_test.cpp
               render_system/profile_overlay_render_test.cpp
               render_system/async_scene_render_test.cpp
               render_system/staged_upload_render_test.cpp
               render_system/texture_readback_render_test.cpp
               render_system/normal_map_render_test.cpp
               render_system/skin_render_test.cpp
               render_system/sky_occlusion_render_test.cpp
               render_system/specular_brdf_render_test.cpp
               render_system/texture_limits_render_test.cpp
               render_system/height_fog_render_test.cpp
               render_system/fog_shafts_render_test.cpp
               render_system/tone_curve_render_test.cpp
               render_system/atmosphere_render_test.cpp
               render_system/render_look_test.cpp
               render_system/scatter_tint_render_test.cpp
               render_system/crown_shade_render_test.cpp
               render_system/cascade_level_render_test.cpp
               render_system/shadow_turn_render_test.cpp render_system/screen_shade_render_test.cpp render_system/water_render_test.cpp render_system/scatter_lod_render_test.cpp render_system/size_fade_render_test.cpp render_system/impostor_render_test.cpp render_system/impostor_fidelity_render_test.cpp render_system/screen_lod_render_test.cpp render_system/particle_render_test.cpp
               render_system/shadow_turn_render_test.cpp render_system/shadow_truth_render_test.cpp render_system/screen_shade_render_test.cpp render_system/water_render_test.cpp render_system/scatter_lod_render_test.cpp render_system/size_fade_render_test.cpp render_system/impostor_render_test.cpp render_system/screen_lod_render_test.cpp render_system/particle_render_test.cpp
               render_system/see_through_render_test.cpp render_system/temporal_render_test.cpp
               render_system/motion_pieces_render_test.cpp
               render_system/cut_out_render_test.cpp render_system/grass_blades_render_test.cpp
               render_system/thin_blades_render_test.cpp
               render_system/ground_cover_render_test.cpp render_system/flowing_water_render_test.cpp
               render_system/waterfall_shape_render_test.cpp render_system/water_pond_render_test.cpp render_system/lit_cost_render_test.cpp render_system/shader_tables_render_test.cpp render_system/waterfall_ropes_render_test.cpp
               render_system/sky_cover_render_test.cpp
               render_system/mirrored_render_test.cpp
               render_system/view_model_render_test.cpp
               render_system/decals_render_test.cpp
               render_system/temporal_depth_render_test.cpp
               render_system/upscale_render_test.cpp
               render_system/webp_render_test.cpp
               render_system/ktx2_render_test.cpp
               render_system/material_pictures_render_test.cpp
               render_system/morph_render_test.cpp
               render_system/game_font_render_test.cpp
               render_system/missing_picture_render_test.cpp
               render_system/hud_clip_render_test.cpp
               render_system/hud_held_render_test.cpp
               render_system/hud_opacity_render_test.cpp
               render_system/recording_render_test.cpp
               render_system/display_render_test.cpp
               render_system/camera_far_render_test.cpp
               render_system/camera_marker_render_test.cpp
               render_system/local_shadow_render_test.cpp
               render_system/exposure_foliage_render_test.cpp
               render_system/srgb_render_test.cpp
               render_system/material_specular_render_test.cpp
               render_system/uv_sets_render_test.cpp
               render_system/terrain_render_test.cpp
               render_system/auto_lod_render_test.cpp
               render_system/scatter_shade_render_test.cpp
               render_system/render_stage.cpp)
target_link_libraries(redgem_render_system_tests PRIVATE redgem_runtime doctest::doctest)
target_include_directories(redgem_render_system_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(redgem_render_system_tests PRIVATE REDGEM_SCREENSHOT_DIR="${REDGEM_SCREENSHOT_DIR}"
  REDGEM_TEMPLATES_DIR="${CMAKE_SOURCE_DIR}/templates"
  REDGEM_GAMES_DIR="${CMAKE_SOURCE_DIR}/games"
  REDGEM_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
  REDGEM_EDITOR_FONTS_DIR="${CMAKE_SOURCE_DIR}/assets/editor/fonts")
add_test(NAME system.render.pictures COMMAND redgem_render_system_tests)
set_tests_properties(system.render.pictures PROPERTIES LABELS system RUN_SERIAL TRUE)

# Window after window in one process, as the render system tests open them (render/window.cpp):
# Linux only, where glibc's limit on libraries loaded again is.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_executable(redgem_window_reopen_tests render_system/render_test_main.cpp render_system/window_reopen_test.cpp)
  target_link_libraries(redgem_window_reopen_tests PRIVATE redgem_runtime doctest::doctest)
  add_test(NAME system.render.windows_reopen COMMAND redgem_window_reopen_tests)
  set_tests_properties(system.render.windows_reopen PROPERTIES LABELS system RUN_SERIAL TRUE)
endif()

# Games whose scene is generated from downloaded assets (not committed) are tested when it is
# there, and reported as skipped when it is not: a test that did not run never counts as passed.
set(REDGEM_RUN_IF_BUILT ${CMAKE_CURRENT_SOURCE_DIR}/system_optional/run_if_built.sh)
set(REDGEM_SKIPPED_EXIT_CODE 77)  # what run_if_built.sh ends with when the scene is missing
foreach(game showcase arena)
  file(GLOB optional_tests CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/system_optional/${game}/*_test.rb)
  foreach(test_file IN LISTS optional_tests)
    get_filename_component(test_name ${test_file} NAME_WE)
    add_test(NAME system.${game}.${test_name}
             COMMAND ${REDGEM_RUN_IF_BUILT} ${CMAKE_SOURCE_DIR}/games/${game}/scene.glb
                     $<TARGET_FILE:redgem_test_tool> ${CMAKE_SOURCE_DIR}/games/${game} ${test_file}
                     --screenshots ${REDGEM_SCREENSHOT_DIR}/${game})
    set_tests_properties(system.${game}.${test_name} PROPERTIES LABELS system RUN_SERIAL TRUE
      SKIP_RETURN_CODE ${REDGEM_SKIPPED_EXIT_CODE})
  endforeach()
endforeach()
# Guards the skipping itself: without the scene the test is not run and says so, with the exit
# code that means "skipped"; with it, the test is run.
add_test(NAME system.optional_tests_without_their_scene_are_skipped
         COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/system_optional/skips_without_scene.sh
                 ${REDGEM_RUN_IF_BUILT} ${REDGEM_SKIPPED_EXIT_CODE})

# The tools that are scripts.
add_test(NAME system.mcp_stdio
         COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/tools/mcp_stdio_test.py
                 $<TARGET_FILE:redgem> ${CMAKE_SOURCE_DIR}/games/platformer)
set_tests_properties(system.mcp_stdio PROPERTIES LABELS system RUN_SERIAL TRUE TIMEOUT 180 SKIP_RETURN_CODE 77)
add_test(NAME tools.embedded_text
         COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/tools/embed_files_test.py ${CMAKE_CXX_COMPILER})
add_test(NAME tools.blender_runs_in_a_home_of_its_own
         COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tools/blender_home.sh ${CMAKE_SOURCE_DIR}/tools/blender/run.sh)
# The Blender builders write the same scene to the same bytes: vertex, triangle, accessor
# and buffer-view order are the exporter's, and none of them may reach the file.
add_test(NAME tools.glb_canonical
         COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/tools/glb_canonical_test.py)
# What refuses a release whose downloads are not all there, or miss what they must hold.
add_test(NAME tools.release_downloads
         COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tools/release_downloads_test.sh ${CMAKE_SOURCE_DIR}/tools/release)
# What refuses Linux programs that need a newer glibc than the docs say, and how the AppImage
# starts its programs.
add_test(NAME tools.release_linux
         COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tools/release_linux_test.sh ${CMAKE_SOURCE_DIR}/tools/release)
# What opens a download's windows before a release is published, on stand-ins for its programs.
add_test(NAME tools.release_smoke
         COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tools/release_smoke_test.sh ${CMAKE_SOURCE_DIR}/tools/release)
# Which tag a run of the release workflow releases, and whether it touches a release at all.
add_test(NAME tools.release_plan
         COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tools/release_plan_test.sh ${CMAKE_SOURCE_DIR}/tools/release)
# The CI example every new game gets: it downloads what a release has, and the manual shows it.
add_test(NAME tools.game_ci_example COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tools/game_ci_example_test.sh ${CMAKE_SOURCE_DIR})
# The manual's index for coding assistants (llms.txt), which the docs build writes.
add_test(NAME tools.llms_txt COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/tools/llms_txt_test.py)
# THIRD_PARTY_LICENSES.md is what the dependencies this build fetched make: a dependency updated
# without the file fails here (and the script that writes it is tested on its own).
add_test(NAME tools.license_notices COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/tools/collect_notices_test.py)
add_test(NAME tools.license_notices_are_up_to_date
         COMMAND python3 -I ${CMAKE_SOURCE_DIR}/tools/licenses/collect_notices.py --deps ${FETCHCONTENT_BASE_DIR} --check)

# How a dedicated server holds up under players (see load/load_test.cpp): bots join a room of the
# platformer on redgem-server and play, and what it costs is measured, a tool for whoever works on
# the network code. load.short is a short run of it, whose numbers the CI prints. (Linux only: it
# reads the server's processor time from /proc.)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_executable(redgem_load_test load/load_test.cpp load/load_bot.cpp load/load_play.cpp load/load_report.cpp)
  target_link_libraries(redgem_load_test PRIVATE redgem_net)
  target_include_directories(redgem_load_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  add_test(NAME load.short
           COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/load/run_load_test.sh $<TARGET_FILE:redgem_server>
                   $<TARGET_FILE:redgem_load_test> ${CMAKE_SOURCE_DIR}/games/platformer --seconds 5 4 8 15)
  set_tests_properties(load.short PROPERTIES LABELS load RUN_SERIAL TRUE)

  # The server load test of the Benchmarks workflow (see load/server_load.cpp, and docs/contributing.md):
  # K rooms filled by bots while the server's status port is read. Built only when asked for
  # (cmake --build build --target redgem_server_load), never by the tests.
  add_executable(redgem_server_load EXCLUDE_FROM_ALL load/server_load.cpp load/status_probe.cpp load/load_bot.cpp
                 load/load_play.cpp bench/bench_stats.cpp bench/bench_results.cpp)
  target_link_libraries(redgem_server_load PRIVATE redgem_net)
  target_include_directories(redgem_server_load PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  target_compile_options(redgem_server_load PRIVATE -Wall -Wextra)
endif()

# How long a frame of a field of grass and trees takes to draw (see benchmark/field_benchmark.cpp):
# a tool for whoever works on the renderer, built with the tests and never run by them.
add_executable(redgem_field_benchmark
  benchmark/field_benchmark.cpp
  benchmark/field_scene.cpp
  benchmark/field_placements.cpp
  benchmark/field_textures.cpp
  benchmark/terrain_scene.cpp)
target_link_libraries(redgem_field_benchmark PRIVATE redgem_runtime)
target_include_directories(redgem_field_benchmark PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# How long the scripts and the scene take a frame, and whether that grows while a game spawns
# and destroys objects (see benchmark/scripting_benchmark.cpp): built with the tests, never run by them.
add_executable(redgem_scripting_benchmark benchmark/scripting_benchmark.cpp)
target_link_libraries(redgem_scripting_benchmark PRIVATE redgem_runtime)
target_compile_definitions(redgem_scripting_benchmark PRIVATE
  REDGEM_BENCHMARK_GAME="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/games/sandbox")

# The engine's benchmarks (see bench/bench_main.cpp, and docs/contributing.md): the hot paths
# that need no window, timed, for the Benchmarks workflow to hold to bench/thresholds.json. Built
# only when asked for (cmake --build build --target redgem_bench), never by the tests.
add_executable(redgem_bench EXCLUDE_FROM_ALL
  bench/bench_main.cpp
  bench/bench_case.cpp
  bench/bench_stats.cpp
  bench/bench_results.cpp
  bench/bench_script.cpp
  bench/bench_physics.cpp
  bench/bench_scene.cpp
  bench/bench_network.cpp
  bench/bench_save.cpp
  bench/bench_http.cpp)
target_link_libraries(redgem_bench PRIVATE redgem_runtime)
target_include_directories(redgem_bench PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(redgem_bench PRIVATE -Wall -Wextra)
target_compile_definitions(redgem_bench PRIVATE
  REDGEM_BENCH_SANDBOX="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/games/sandbox"
  REDGEM_BENCH_SCENE="${CMAKE_SOURCE_DIR}/games/platformer/scene.glb")

# The threshold checker of the benchmarks (tools/bench/check_thresholds.py) and the committed
# thresholds it reads.
add_test(NAME tools.bench_thresholds COMMAND python3 -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/check_thresholds_test.py)

# The parsers of untrusted input, fuzzed (tests/fuzz): their corpora replayed by every build.
add_subdirectory(fuzz)
