# Ruby prelude embedded into the binary (order matters: later files build on earlier ones).
# Only what a game runs on: what tests are written with lives in ruby/testing and src/testing.
set(REDGEM_PRELUDE_SOURCES
  ${CMAKE_SOURCE_DIR}/ruby/engine/kernel.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/vector3.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/game_object.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/components.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/physics.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/physics_rewind.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/joint.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/navigation.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/scene.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/behaviour.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/behaviour_timers.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/nav_agent.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/scene_script.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/save.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/save_spawns.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/i18n.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/game_loading.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/ui.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/ui_theme.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/ui_theme_kinds.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/ui_look.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/ui_button.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/debug.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/ui_widgets.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/ui_layout.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/ui_scroll.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/game_menu.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/game_menu_screen.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/game_menu_theme.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/game_menu_look.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/game_menu_loading.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/game_menu_camera_path.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/game_menu_settings.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/settings.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/input.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/game_menu_binding_names.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/game_menu_controls_page.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/game_menu_controls.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/audio.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/particles.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/decals.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/scatter.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/grass.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/ground_cover.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/river.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/waterfall.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/camera.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/camera_follow.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/camera_orbit.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/camera_shake.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/camera_rig.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/camera_cut.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/camera_dissolve.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/camera_wipe.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/animation.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/hitboxes.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/animation_graph.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/network.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/network_said.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/network_spawns.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/network_spawn_requests.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/network_levels.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/network_sync.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/network_movement.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/network_snapshots.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/network_approval.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/network_interactions.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/line_of_sight.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/interactable.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/interaction.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/interactor.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/game_variables.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/dialogue.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/dialogue_script.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/dialogue_conversation.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/dialogue_voice.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/network_dialogues.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/talkable.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/quests.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/quest.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/quest_progress.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/quest_tracker.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/quest_markers.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/quest_markers_marks.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/game_menu_journal.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/game_menu_journal_screen.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/network_quests.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/network_inputs.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/predicted_character.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/dialogue_box.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/perception.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/brain.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/game_clock.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/schedule.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/head_look.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/voice_mouth.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/editor_preview.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/editor_preview_menu.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/editor_gizmos.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/http.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/environment.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/material.rb
  ${CMAKE_SOURCE_DIR}/ruby/engine/terrain.rb)
set(REDGEM_GENERATED_DIR ${CMAKE_BINARY_DIR}/generated_include)
set(REDGEM_PRELUDE_HEADER ${REDGEM_GENERATED_DIR}/generated/ruby_prelude.hpp)
add_custom_command(
  OUTPUT ${REDGEM_PRELUDE_HEADER}
  COMMAND ${CMAKE_COMMAND} -DOUTPUT=${REDGEM_PRELUDE_HEADER} "-DSOURCES=${REDGEM_PRELUDE_SOURCES}"
          -P ${CMAKE_SOURCE_DIR}/cmake/EmbedRuby.cmake
  DEPENDS ${REDGEM_PRELUDE_SOURCES} ${CMAKE_SOURCE_DIR}/cmake/EmbedRuby.cmake
  COMMENT "Embedding the Ruby prelude"
  VERBATIM)

# Starting points for new games: every file of templates/<name>/ is built into the program as it
# is. A template is a game folder with a template.json; the program knows none of its files by
# name. (A folder without that file, such as a build made beside a template, is not one.)
file(GLOB REDGEM_TEMPLATE_INFOS CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/templates/*/template.json)
set(REDGEM_TEMPLATE_SOURCES "")
foreach(info IN LISTS REDGEM_TEMPLATE_INFOS)
  get_filename_component(template_dir ${info} DIRECTORY)
  file(GLOB_RECURSE template_files CONFIGURE_DEPENDS ${template_dir}/*)
  list(APPEND REDGEM_TEMPLATE_SOURCES ${template_files})
endforeach()
# What every new game gets, whatever its template (templates/_shared/: the CI example, see
# docs/testing.md). (Hidden files too: the glob lists them as any other.)
file(GLOB_RECURSE REDGEM_SHARED_TEMPLATE_FILES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/templates/_shared/*)
list(APPEND REDGEM_TEMPLATE_SOURCES ${REDGEM_SHARED_TEMPLATE_FILES})
# (In a folder of their own, which only the tools' library is given.)
set(REDGEM_PROJECT_GENERATED_DIR ${CMAKE_BINARY_DIR}/generated_project_include)
set(REDGEM_TEMPLATES_HEADER ${REDGEM_PROJECT_GENERATED_DIR}/generated/templates.hpp)
add_custom_command(
  OUTPUT ${REDGEM_TEMPLATES_HEADER}
  COMMAND ${CMAKE_COMMAND} -DOUTPUT=${REDGEM_TEMPLATES_HEADER} -DROOT=${CMAKE_SOURCE_DIR}/templates
          -DNAME=template_files "-DSOURCES=${REDGEM_TEMPLATE_SOURCES}" -P ${CMAKE_SOURCE_DIR}/cmake/EmbedFolder.cmake
  DEPENDS ${REDGEM_TEMPLATE_SOURCES} ${CMAKE_SOURCE_DIR}/cmake/EmbedFolder.cmake
  COMMENT "Embedding game templates"
  VERBATIM)

# What the tools tell about the scripting API and new games: the API reference (one source of
# truth, see project/api_reference.hpp) and the guide new games get (project/assistant_guide.hpp).
set(REDGEM_ASSISTANT_SOURCES ${CMAKE_SOURCE_DIR}/docs/scripting/api.json ${CMAKE_SOURCE_DIR}/assets/assistant/AGENTS.md)
set(REDGEM_ASSISTANT_HEADER ${REDGEM_PROJECT_GENERATED_DIR}/generated/assistant_files.hpp)
add_custom_command(
  OUTPUT ${REDGEM_ASSISTANT_HEADER}
  COMMAND ${CMAKE_COMMAND} -DOUTPUT=${REDGEM_ASSISTANT_HEADER} -DROOT=${CMAKE_SOURCE_DIR}
          -DNAME=kAssistantFiles "-DSOURCES=${REDGEM_ASSISTANT_SOURCES}" -P ${CMAKE_SOURCE_DIR}/cmake/EmbedFiles.cmake
  DEPENDS ${REDGEM_ASSISTANT_SOURCES} ${CMAKE_SOURCE_DIR}/cmake/EmbedFiles.cmake
  COMMENT "Embedding the API reference and the guide of new games"
  VERBATIM)

# The licenses that travel with every built game (see project/notices.hpp), embedded in the binary.
set(REDGEM_LICENSE_SOURCES ${CMAKE_SOURCE_DIR}/LICENSE ${CMAKE_SOURCE_DIR}/THIRD_PARTY_LICENSES.md)
set(REDGEM_LICENSES_HEADER ${REDGEM_PROJECT_GENERATED_DIR}/generated/licenses.hpp)
add_custom_command(
  OUTPUT ${REDGEM_LICENSES_HEADER}
  COMMAND ${CMAKE_COMMAND} -DOUTPUT=${REDGEM_LICENSES_HEADER} -DROOT=${CMAKE_SOURCE_DIR}
          -DNAME=kLicenseFiles "-DSOURCES=${REDGEM_LICENSE_SOURCES}" -P ${CMAKE_SOURCE_DIR}/cmake/EmbedFiles.cmake
  DEPENDS ${REDGEM_LICENSE_SOURCES} ${CMAKE_SOURCE_DIR}/cmake/EmbedFiles.cmake
  COMMENT "Embedding the licenses"
  VERBATIM)

# The texts users read, in translation files: locales/<part>/<language>.json (see
# core/translations.hpp). Each part is built into the library that shows it, which adds it with a
# function of its own (add_<part>_texts), so that a program carries the texts of its parts and no
# others': the player has none of the editor's.
function(redgem_embed_texts target part)
  file(GLOB files CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/locales/${part}/*.json)
  set(folder ${CMAKE_BINARY_DIR}/generated_texts/${part})
  set(header ${folder}/generated/${part}_texts.hpp)
  add_custom_command(
    OUTPUT ${header}
    COMMAND ${CMAKE_COMMAND} -DOUTPUT=${header} -DROOT=${CMAKE_SOURCE_DIR}/locales/${part} -DNAME=${part}_texts
            "-DSOURCES=${files}" -P ${CMAKE_SOURCE_DIR}/cmake/EmbedFolder.cmake
    DEPENDS ${files} ${CMAKE_SOURCE_DIR}/cmake/EmbedFolder.cmake
    COMMENT "Embedding the ${part} texts"
    VERBATIM)
  target_sources(${target} PRIVATE ${header})
  target_include_directories(${target} PRIVATE ${folder})
endfunction()

# The engine is a few libraries, one on top of the other, and each program links only the ones it
# is made of: what players receive (redgem-player) has none of the tools in it, and what runs on a
# server (redgem-relay) has nothing that draws.
#   redgem_core     what everything shares
#   redgem_net      sockets, messages, the relay, web requests: no window, no scripts
#   redgem_runtime  everything a game needs to run
#   redgem_game_server  a game run on a server for players to join, in rooms (redgem-server)
#   redgem_editor   the editor, with the library its interface is drawn with
#   redgem_project  the tools around a game: templates, builds, the project hub, the command line
include(Hardening)

# One of the engine's libraries: its sources are compiled like all the engine's own code.
function(redgem_add_library name)
  add_library(${name} STATIC ${ARGN})
  target_include_directories(${name} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
  target_compile_options(${name} PRIVATE -Wall -Wextra -Wpedantic -Wno-unused-parameter)
  redgem_harden(${name})
endfunction()

# One of the engine's programs (or, on Android, the library the system loads).
function(redgem_finish_program target)
  target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
  redgem_harden(${target})
  redgem_harden_program(${target})
endfunction()

redgem_add_library(redgem_core
  core/log.cpp
  core/event_journal.cpp
  core/short_text.cpp
  core/build_id.cpp
  core/message_lines.cpp
  core/coarse_clock.cpp
  core/signal_stack.cpp
  core/engine_thread.cpp
  core/xml_writer.cpp
  core/platform.cpp
  core/platform_desktop.cpp
  core/platform_log.cpp
  core/files.cpp
  core/recovery_lease.cpp
  core/command_line.cpp
  core/names.cpp
  core/folder_names.cpp
  core/texts.cpp
  core/text_placeholders.cpp
  core/translations.cpp
  core/language_names.cpp
  core/filled_texts.cpp
  core/core_texts.cpp
  core/platform_language.cpp
  core/safe_path.cpp
  core/game_archive.cpp
  core/game_archive_writer.cpp
  core/game_files.cpp
  core/import_settings.cpp
  core/image_header.cpp
  core/webp_image.cpp
  core/ktx2_header.cpp
  core/ktx2_image.cpp
  core/gpu_texture_formats.cpp
  core/block_texture_encoder.cpp
  core/float_image.cpp
  core/radiance_header.cpp
  core/radiance_pixels.cpp
  core/math.cpp
  core/fixed_clock.cpp
  core/frame_budget.cpp
  core/frame_profiler.cpp
  core/stopwatch.cpp
  core/clock.cpp)
target_link_libraries(redgem_core PUBLIC nlohmann_json::nlohmann_json m)
target_link_libraries(redgem_core PRIVATE webpdecoder)
# (The Basis Universal transcoder: KTX2 textures, see core/ktx2_image.hpp.)
target_link_libraries(redgem_core PRIVATE basisu_transcoder)
# (zlib: the game archive's compressed files and CRC32s, see core/game_archive.hpp.)
target_link_libraries(redgem_core PRIVATE redgem_zlib)
redgem_embed_texts(redgem_core core)
if(ANDROID)
  # Where a phone shows a program's messages (see core/platform.cpp).
  target_link_libraries(redgem_core PUBLIC log)
endif()

redgem_add_library(redgem_net
  net/frame_buffer.cpp
  net/socket/socket_native.cpp
  net/socket/socket.cpp
  net/socket/socket_io.cpp
  net/socket/datagrams.cpp
  net/wire.cpp
  net/wire_checks.cpp
  net/wire_codec.cpp
  net/private_address.cpp
  net/decimal_text.cpp
  net/utf8_text.cpp
  net/pose_quantization.cpp
  net/pose_codec.cpp
  net/animation_codec.cpp
  net/graph_animation_codec.cpp
  net/pose_baselines.cpp
  net/interest.cpp
  net/movement_validator.cpp
  net/placed_objects.cpp
  net/movement_rules.cpp
  net/secure/tls_basics.cpp
  net/secure/fingerprint.cpp
  net/secure/secret_text.cpp
  net/secure/tls_identity.cpp
  net/secure/tls_session.cpp
  net/secure/server_pins.cpp
  net/connection.cpp
  net/traffic.cpp
  net/network_session.cpp
  net/network_session_host.cpp
  net/network_session_guest.cpp
  net/network_session_server.cpp
  net/network_session_approval.cpp
  net/network_session_room_approval.cpp
  net/network_session_poses.cpp
  net/network_session_held.cpp
  net/network_session_reconnect.cpp
  net/resume_token.cpp
  net/rooms/room_codes.cpp
  net/handshake_allowance.cpp
  net/rooms/code_guessers.cpp
  net/rooms/lobby.cpp
  net/discovery/nearby_games.cpp
  net/discovery/lan_discovery.cpp
  net/rooms/relay_server.cpp
  net/rooms/relay_server_visitors.cpp
  net/rooms/relay_server_rooms.cpp
  net/rooms/relay_server_approval.cpp
  net/rooms/relay_server_datagrams.cpp
  net/rooms/relay_server_poses.cpp
  net/rooms/relay_program.cpp
  net/rooms/relay_texts.cpp
  net/turn_away.cpp
  net/stun/stun_message.cpp
  net/stun/stun_probe.cpp
  net/stun/stun_responder.cpp
  net/stun/route_choice.cpp
  net/datagram/replay_window.cpp
  net/datagram/datagram_packet.cpp
  net/datagram/datagram_offer.cpp
  net/datagram/datagram_frames.cpp
  net/datagram/datagram_channel.cpp
  net/datagram/impaired_link.cpp
  net/datagram/shared_datagram_port.cpp
  net/network_session_datagrams.cpp
  net/http/http_url.cpp
  net/http/http_message.cpp
  net/http/http_chunks.cpp
  net/http/http_response_parser.cpp
  net/http/http_response_head.cpp
  net/http/http_trust.cpp
  net/http/http_trust_system.cpp
  net/http/http_stream.cpp
  net/http/http_tls.cpp
  net/http/http_redirect.cpp
  net/http/http_cookies.cpp
  net/http/http_encoding.cpp
  net/http/http_exchange.cpp
  net/http/http_client.cpp)
target_link_libraries(redgem_net PUBLIC redgem_core nlohmann_json::nlohmann_json mbedtls)
# (zlib: decompressing the answers to web requests.)
target_link_libraries(redgem_net PRIVATE redgem_zlib)
redgem_embed_texts(redgem_net relay)
if(WIN32)
  # (crypt32: the Windows certificate store, which https:// answers are checked against.)
  target_link_libraries(redgem_net PUBLIC ws2_32 crypt32)
endif()

redgem_add_library(redgem_runtime
  ${REDGEM_PRELUDE_HEADER}
  scene/property.cpp
  scene/gltf/json_scanner.cpp
  scene/gltf/json_scanner_strings.cpp
  scene/gltf/extras_parser.cpp
  scene/transform.cpp
  scene/scene_desc.cpp
  scene/scene_ids.cpp
  scene/prefab_animations.cpp
  scene/prefab_assets.cpp
  scene/prefab_nodes.cpp
  scene/prefab_origins.cpp
  scene/prefab_kept.cpp
  scene/prefab_loader.cpp
  scene/prefab_overrides.cpp
  scene/prefab_customize.cpp
  scene/gltf/gltf_checks.cpp
  scene/gltf/gltf_budget.cpp
  scene/gltf/gltf_accessors.cpp
  scene/gltf/gltf_loader.cpp
  scene/gltf/gltf_reader_materials.cpp
  scene/gltf/gltf_reader_meshes.cpp
  scene/mesh_welding.cpp
  scene/detail_levels.cpp
  scene/detail_level_cache.cpp
  scene/auto_lods.cpp
  scene/gltf/gltf_reader_nodes.cpp
  scene/gltf/gltf_reader_skins.cpp
  scene/gltf/gltf_reader_animations.cpp
  scene/gltf/cgltf_impl.cpp
  scene/scene.cpp
  scene/object_state.cpp
  scene/scene_from_desc.cpp
  scene/scene_copies.cpp
  scene/scatter.cpp
  scene/scatter_spacing.cpp
  scene/impostor.cpp
  scene/blade_levels.cpp
  scene/blade_mesh.cpp
  scene/scatter_looks.cpp
  scene/animation/animation.cpp
  scene/animation/animation_blend.cpp
  scene/animation/animation_blend_grid.cpp
  scene/animation/animation_blend_triangles.cpp
  scene/animation/animation_graph.cpp
  scene/animation/animation_graph_player.cpp
  scene/animation/clip_clock.cpp
  scene/animation/cubic_spline.cpp
  scene/animation/character_parts.cpp
  scene/animation/animation_player.cpp
  scene/animation/head_aim.cpp
  scene/animation/held_rotation.cpp
  scene/animation/foot_plant.cpp
  scene/animation/limb_reach.cpp
  scene/animation/animation_player_characters.cpp
  scene/animation/animation_player_sync.cpp
  scene/animation/animation_player_posing.cpp
  scene/animation/animation_player_graph.cpp
  scene/animation/animation_player_events.cpp
  scene/animation/animation_player_root_motion.cpp
  scene/animation/animation_markers.cpp
  scene/camera_ray.cpp
  scene/particle_emitters.cpp
  scene/particles.cpp
  scene/particle_look.cpp
  scene/decal_clip.cpp
  scene/decals.cpp
  scene/triangle_index.cpp
  scene/flow_path.cpp
  scene/fall_mist.cpp
  scene/flowing_water.cpp
  scene/river_field.cpp
  scene/river_solids.cpp
  scene/water_geometry.cpp
  scene/water_interactions.cpp
  scene/water_volume.cpp
  scene/water_waves.cpp
  scene/shapes/terrain.cpp
  scene/ground/splat_map.cpp
  scene/ground/terrain_layers_file.cpp
  scene/ground/ground_survey.cpp
  scene/ground/ground_weights.cpp
  scene/ground/ground_rules.cpp
  scene/ground/ground_brush.cpp
  scene/shapes/terrain_sculpt.cpp
  scene/shapes/terrain_raycast.cpp
  scene/shapes/primitives.cpp
  scene/shapes/primitive_round_shapes.cpp
  physics/body_config.cpp
  physics/joint_config.cpp
  physics/body_limit.cpp
  physics/buoyancy.cpp
  physics/collision_layers.cpp
  physics/contact_events.cpp
  physics/physics_threads.cpp
  physics/step_worker.cpp
  physics/overlapped_physics_world.cpp
  physics/static_between.cpp
  physics/jolt/jolt_runtime.cpp
  physics/jolt/jolt_shapes.cpp
  physics/jolt/jolt_vehicle.cpp
  physics/jolt/jolt_physics_world.cpp
  physics/jolt/jolt_physics_world_bodies.cpp
  physics/jolt/jolt_physics_world_characters.cpp
  physics/jolt/jolt_physics_world_vehicles.cpp
  physics/jolt/jolt_physics_world_contacts.cpp
  physics/jolt/jolt_physics_world_forces.cpp
  physics/jolt/jolt_physics_world_joints.cpp
  physics/jolt/jolt_joints.cpp
  physics/jolt/jolt_physics_world_queries.cpp
  physics/jolt/jolt_physics_world_debug.cpp
  navigation/nav_settings.cpp
  navigation/nav_grid.cpp
  navigation/nav_bake.cpp
  navigation/nav_physics_probe.cpp
  navigation/nav_path.cpp
  navigation/nav_queries.cpp
  navigation/nav_steering.cpp
  navigation/navigation.cpp
  audio/audio.cpp
  audio/sound_import.cpp
  audio/ducking.cpp
  audio/envelope_follower.cpp
  audio/audio_effects.cpp
  audio/effect_rack.cpp
  audio/mix_group_tree.cpp
  audio/occlusion.cpp
  audio/doppler.cpp
  audio/mixed_audio.cpp
  audio/music_player.cpp
  audio/raylib_audio.cpp
  audio/game_music.cpp
  input/keys.cpp
  input/devices.cpp
  input/input.cpp
  input/input_map.cpp
  input/input_config.cpp
  input/player_bindings.cpp
  input/composition.cpp
  input/raylib_input_source.cpp
  input/windows_ime.cpp
  input/touch_controls.cpp
  input/touch_input_source.cpp
  input/soft_keyboard.cpp
  input/soft_keyboard_input_source.cpp
  storage/saved_values.cpp
  storage/durable_file.cpp
  storage/staged_write.cpp
  storage/staged_write_posix.cpp
  storage/staged_write_windows.cpp
  storage/save_file.cpp
  storage/save_slots.cpp
  storage/save_file_slots.cpp
  script/script_naming.cpp
  script/ruby_vm.cpp
  script/symbol_cache.cpp
  script/reload_shape.cpp
  script/ruby_reload.cpp
  script/ruby_classes.cpp
  script/engine_constants.cpp
  script/reload_ownership.cpp
  script/script_budget.cpp
  script/script_profile.cpp
  script/script_sampler.cpp
  script/script_host.cpp
  script/script_host_scripts.cpp
  script/script_host_reload.cpp
  script/script_host_callbacks.cpp
  script/script_host_network.cpp
  script/script_host_gizmos.cpp
  script/npc_settings.cpp
  script/script_host_http.cpp
  script/script_host_animation.cpp
  script/script_host_input.cpp
  script/game_locales.cpp
  script/game_json_files.cpp
  script/dialogue_file.cpp
  script/quest_file.cpp
  script/bindings/bindings.cpp
  script/bindings/binding_helpers.cpp
  script/bindings/game_object_bindings.cpp
  script/bindings/object_state_bindings.cpp
  script/bindings/shape_key_bindings.cpp
  script/bindings/vector3_bindings.cpp
  script/bindings/transform_bindings.cpp
  script/bindings/scene_bindings.cpp
  script/bindings/scatter_bindings.cpp
  script/bindings/scatter_args.cpp
  script/bindings/grass_bindings.cpp
  script/bindings/camera_bindings.cpp
  script/bindings/exposure_bindings.cpp
  script/bindings/physics_bindings.cpp
  script/bindings/physics_args.cpp
  script/bindings/physics_query_bindings.cpp
  script/bindings/rewind_bindings.cpp
  script/bindings/rigidbody_bindings.cpp
  script/bindings/joint_args.cpp
  script/bindings/joint_bindings.cpp
  script/bindings/light_bindings.cpp
  script/bindings/navigation_bindings.cpp
  script/bindings/navigation_crowd_bindings.cpp
  script/bindings/water_bindings.cpp
  script/bindings/flowing_water_bindings.cpp
  script/bindings/environment_bindings.cpp
  script/bindings/material_bindings.cpp
  script/bindings/terrain_bindings.cpp
  script/bindings/profile_bindings.cpp
  script/bindings/debug_draw_bindings.cpp
  script/bindings/runtime_bindings.cpp
  script/bindings/loading_bindings.cpp
  script/bindings/game_identity_bindings.cpp
  script/bindings/ui_bindings.cpp
  script/bindings/audio_bindings.cpp
  script/bindings/input_bindings.cpp
  script/bindings/input_action_bindings.cpp
  script/bindings/animation_bindings.cpp
  script/bindings/head_aim_bindings.cpp
  script/bindings/foot_plant_bindings.cpp
  script/bindings/limb_reach_bindings.cpp
  script/bindings/animation_graph_bindings.cpp
  script/bindings/animation_graph_sync.cpp
  script/bindings/animation_sync_bindings.cpp
  script/bindings/particles_bindings.cpp
  script/bindings/hitboxes_bindings.cpp
  script/bindings/decals_bindings.cpp
  script/bindings/particle_look_args.cpp
  script/bindings/save_bindings.cpp
  script/bindings/save_slot_bindings.cpp
  script/bindings/settings_bindings.cpp
  script/bindings/i18n_bindings.cpp
  script/bindings/dialogue_bindings.cpp
  script/bindings/quest_bindings.cpp
  script/bindings/message_values.cpp
  script/bindings/network_bindings.cpp
  script/bindings/network_search_bindings.cpp
  script/bindings/network_state_bindings.cpp
  script/bindings/network_security_bindings.cpp
  script/bindings/network_pose_bindings.cpp
  script/bindings/network_movement_bindings.cpp
  script/bindings/network_input_bindings.cpp
  script/bindings/network_approval_bindings.cpp
  script/bindings/http_bindings.cpp
  render/mesh_builder.cpp
  render/environment_quality.cpp
  render/sky_directions.cpp
  render/sky_harmonics.cpp
  render/sky_fog.cpp
  render/half_float.cpp
  render/sky_sampling.cpp
  render/sky_cube.cpp
  render/sky_light.cpp
  render/sky_picture.cpp
  render/renderer_sky.cpp
  render/atmosphere.cpp
  render/cloud_noise.cpp
  render/renderer_atmosphere.cpp
  render/shadow_cascades.cpp
  render/shadow_reach.cpp
  render/still_casters.cpp
  render/temporal.cpp
  render/gl_extras.cpp
  render/gpu_tier.cpp
  render/card_memory.cpp
  render/device_quality.cpp
  render/frame_costs.cpp
  render/frame_hitches.cpp
  render/gpu_timers.cpp
  render/frame_pacer.cpp
  render/picture_check.cpp
  render/frame_readback.cpp
  render/mesh_pieces.cpp
  render/compressed_textures.cpp
  render/texture_loading.cpp
  render/texture_readback.cpp
  render/debug_draw.cpp
  render/renderer_debug.cpp
  render/renderer.cpp
  render/renderer_pipeline.cpp
  render/renderer_targets.cpp
  render/renderer_assets.cpp
  render/renderer_pictures.cpp
  render/renderer_frame.cpp
  render/renderer_frame_texels.cpp
  render/renderer_environment.cpp
  render/renderer_objects.cpp
  render/renderer_see_through.cpp
  render/renderer_terrain.cpp
  render/renderer_ground_cover.cpp
  render/terrain_textures.cpp
  render/terrain_look.cpp
  render/blade_columns.cpp
  render/leaf_through.cpp
  render/ground_cover.cpp
  render/renderer_water.cpp
  render/renderer_view_model.cpp
  render/water_ripple_packet.cpp
  render/underwater.cpp
  render/wet_zones.cpp
  render/crown_shade.cpp
  render/piece_culling.cpp
  render/renderer_water_ripples.cpp
  render/renderer_scatter.cpp
  render/renderer_impostors.cpp
  render/impostor_bake.cpp
  render/renderer_temporal.cpp
  render/renderer_particles.cpp
  render/renderer_decals.cpp
  render/renderer_particle_glow.cpp
  render/renderer_shadows.cpp
  render/renderer_still_casters.cpp
  render/renderer_reflections.cpp
  render/renderer_post.cpp
  render/renderer_overlay.cpp
  render/mesh_pass.cpp
  render/particle_buffer.cpp
  render/shader_programs.cpp
  render/render_math.cpp
  render/material_alpha.cpp
  render/srgb_mipmaps.cpp
  render/material_specular.cpp
  render/particle_layout.cpp
  render/visibility.cpp
  render/screen_levels.cpp
  render/level_span.cpp
  render/scatter_details.cpp
  render/impostor_atlas.cpp
  render/texel_rows.cpp
  render/instance_records.cpp
  render/instance_batches.cpp
  render/morph_shapes.cpp
  render/scatter_chunks.cpp
  render/capture_views.cpp
  render/shader_source.cpp
  render/environment.cpp
  render/environment_settings.cpp
  render/auto_exposure.cpp
  render/material_emission.cpp
  render/scene_lights.cpp
  render/local_shadows.cpp
  render/view_model_shadow.cpp
  render/renderer_local_shadows.cpp
  render/sky_occlusion.cpp
  render/renderer_sky_occlusion.cpp
  render/gpu_select.cpp
  render/window.cpp
  render/display_settings.cpp
  render/texture_limits.cpp
  render/ui_scale.cpp
  render/quality.cpp
  render/font_rasterizer.cpp
  render/font_chain.cpp
  render/bidi_text.cpp
  render/text_shaping.cpp
  render/game_fonts.cpp
  render/ui_font.cpp
  render/culling.cpp
  app/json_file.cpp
  app/android/android_settings.cpp
  app/game_settings.cpp
  app/prefab_budget.cpp
  app/game_identity.cpp
  app/splash_screen.cpp
  app/bundled_game.cpp
  app/raylib_file_reading.cpp
  app/game_data_location.cpp
  app/input_bindings_store.cpp
  app/user_settings.cpp
  app/game_display.cpp
  app/presenter.cpp
  app/frame_painter.cpp
  app/window_presenter.cpp
  app/recording.cpp
  app/video_recorder.cpp
  app/sound_track.cpp
  app/encoder_process.cpp
  app/engine.cpp
  app/sound_walls.cpp
  app/engine_saves.cpp
  app/engine_object_state.cpp
  app/profile_overlay.cpp
  app/debug_labels.cpp
  app/engine_footing.cpp
  app/engine_frame.cpp
  app/engine_scenes.cpp
  app/engine_prefabs.cpp
  app/engine_loading.cpp
  app/scene_loader.cpp
  app/scene_activation.cpp
  app/scene_bodies.cpp
  app/scenery_run.cpp
  app/render_poses.cpp
  app/lag_history.cpp
  app/scene_joints.cpp
  app/scene_water.cpp
  app/scene_files.cpp
  app/terrain_files.cpp
  app/terrain_pictures.cpp
  app/touch_circles.cpp
  app/game_texts.cpp
  app/crash_text.cpp
  app/crash_report.cpp
  app/crash_handlers_posix.cpp
  app/crash_handlers_windows.cpp)
redgem_embed_texts(redgem_runtime game)
# (The prelude is the runtime's alone: no other library is given the folder it is generated in.)
target_include_directories(redgem_runtime PRIVATE ${REDGEM_GENERATED_DIR})
# script/reload_shape.cpp reads the AST of the pinned mruby compiler (Prism since mruby 4.1): its own
# headers, Prism's, and the Prism headers mruby's build generates into its build folder. As system
# headers, so their warnings are not reported against the engine.
target_include_directories(redgem_runtime SYSTEM PRIVATE
  "${mruby_SOURCE_DIR}/mrbgems/mruby-compiler/include"
  "${mruby_SOURCE_DIR}/mrbgems/mruby-compiler/lib/prism/include"
  "${CMAKE_BINARY_DIR}/mruby/prism/include")
target_link_libraries(redgem_runtime PUBLIC redgem_net raylib Jolt mruby_lib cgltf_headers nlohmann_json::nlohmann_json m)
target_link_libraries(redgem_runtime PRIVATE freetype redgem_sheenbidi redgem_harfbuzz meshoptimizer)
target_link_libraries(redgem_runtime PRIVATE ${CMAKE_DL_LIBS})  # render/window.cpp keeps the OpenGL libraries loaded
if(WIN32)
  # mruby's socket and time gems use Windows' own libraries; an input method's composition is
  # read through IMM32 (input/windows_ime.cpp).
  target_link_libraries(redgem_runtime PUBLIC ws2_32 imm32)
endif()
# What a crash report says the engine's version is: the version in project() at the top of the build.
set_source_files_properties(app/crash_report.cpp PROPERTIES COMPILE_DEFINITIONS REDGEM_VERSION="${redgem_VERSION}")

if(NOT ANDROID)
  redgem_add_library(redgem_game_server
    server/room_choice.cpp
    server/tick_pacer.cpp
    server/game_server.cpp
    server/game_server_rooms.cpp
    server/game_server_status.cpp
    server/frame_window.cpp
    server/traffic_rate.cpp
    server/server_status.cpp
    server/status_request.cpp
    server/status_port.cpp
    server/status_signal.cpp
    server/server_command.cpp
    server/stop_signals.cpp
    server/server_program.cpp
    server/key_locks.cpp
    server/save_database.cpp
    server/save_database_slots.cpp
    server/room_slot.cpp
    server/room_thread.cpp
    server/server_texts.cpp)
  redgem_embed_texts(redgem_game_server server)
  target_link_libraries(redgem_game_server PUBLIC redgem_runtime sqlite3)

  redgem_add_library(redgem_editor
    editor/document/glb_file.cpp
    editor/document/glb_images.cpp
    editor/document/material_textures.cpp
    editor/document/glb_usage.cpp
    editor/document/glb_compact.cpp
    editor/document/glb_dedup.cpp
    editor/document/gltf_json.cpp
    editor/document/gltf_json_entries.cpp
    editor/document/glb_geometry.cpp
    editor/document/model_import.cpp
    editor/document/model_merge.cpp
    editor/document/model_import_desc.cpp
    editor/node_tree.cpp
    editor/selection.cpp
    editor/group_transform.cpp
    editor/box_select.cpp
    editor/object_clipboard.cpp
    editor/document/scene_document.cpp
    editor/document/scene_document_history.cpp
    editor/document/scene_document_node_edit.cpp
    editor/document/scene_document_memory.cpp
    editor/document/scene_document_history_bytes.cpp
    editor/document/scene_document_terrain.cpp
  editor/document/scene_document_layers.cpp
    editor/document/scene_document_edits.cpp
    editor/document/scene_document_copies.cpp
    editor/document/scene_document_clipboard.cpp
    editor/document/scene_document_images.cpp
    editor/document/scene_document_levels.cpp
    editor/document/picture_fit.cpp
    editor/document/scene_document_create.cpp
    editor/document/scene_document_skeletons.cpp
    editor/document/scene_document_import.cpp
    editor/editor_camera.cpp
    editor/editor_fly_bindings.cpp
    editor/editor_preferences.cpp
    editor/editor_preferences_dialog.cpp
    editor/editor_logic.cpp
    editor/edit_stream.cpp
    editor/picking.cpp
    editor/editor_session_prefabs.cpp
    editor/prefab_preview.cpp
    editor/prefab_instances.cpp
    editor/model_import_settings.cpp
    editor/lod_levels.cpp
    editor/pose_preview.cpp
    editor/editor_session_pose.cpp
    editor/prefab_files.cpp
    editor/ui/prefab_tools.cpp
  editor/editor_session.cpp
    editor/editor_session_create.cpp
    editor/editor_session_models.cpp
    editor/editor_session_overrides.cpp
    editor/new_object_kinds.cpp
    editor/editor_session_play.cpp
    editor/editor_session_joints.cpp
    editor/scene_recovery.cpp
    editor/editor_session_recovery.cpp
    editor/editor_session_scenery.cpp
    editor/editor_recovery.cpp
    editor/console_log.cpp
    editor/gizmo.cpp
    editor/scene_viewport.cpp
    editor/scene_overlays.cpp
    editor/joint_gizmo.cpp
    editor/story_preview.cpp
    editor/preview_calls.cpp
    editor/menu_preview.cpp
    editor/menu_theme_edit.cpp
    editor/npc_gizmo.cpp
    editor/scene_overlays_physics.cpp
    editor/scene_viewport_debug.cpp
    editor/editor_app.cpp
    editor/editor_frame.cpp
    editor/editor_commands.cpp
    editor/editor_builds.cpp
    editor/editor_check.cpp
    editor/build_job.cpp
    editor/editor_capture.cpp
    editor/editor_input.cpp
    editor/editor_menus.cpp
    editor/editor_bars.cpp
    editor/editor_rail.cpp
    editor/editor_layout.cpp
    editor/editor_dialogs.cpp
    editor/editor_viewport.cpp
    editor/editor_selection.cpp
    editor/editor_scene_view.cpp
    editor/editor_npc_gizmos.cpp
    editor/editor_scenes.cpp
    editor/editor_agent.cpp
    editor/scripts/script_files.cpp
    editor/scripts/script_editor.cpp
    editor/scripts/script_workspace.cpp
    editor/scripts/ruby_tokens.cpp
    editor/file_drop.cpp
    editor/project_files.cpp
    editor/game_scenes.cpp
    editor/ui/script_editor_panel.cpp
    editor/ui/code_colors.cpp
    editor/ui/hierarchy_panel.cpp
    editor/ui/hierarchy_rows.cpp
    editor/inspector_logic.cpp
    editor/ui/inspector_panel.cpp
    editor/ui/inspector_widgets.cpp
    editor/ui/inspector_object.cpp
    editor/ui/inspector_prefab.cpp
    editor/ui/inspector_group.cpp
    editor/ui/inspector_material.cpp
    editor/ui/inspector_pose.cpp
    editor/ui/inspector_textures.cpp
    editor/ui/inspector_light_camera.cpp
    editor/ui/inspector_terrain.cpp
    editor/ui/inspector_asset.cpp
    editor/ui/inspector_scripts.cpp
    editor/ui/inspector_physics.cpp
    editor/ui/inspector_joint.cpp
    editor/ui/inspector_properties.cpp
    editor/ui/console_panel.cpp
    editor/ui/story_panel.cpp
    editor/ui/menu_panel.cpp
    editor/ui/agent_panel.cpp
    editor/ui/agent_voice_view.cpp
    editor/ui/agent_settings_view.cpp
    editor/ui/agent_transcript_view.cpp
    editor/ui/agent_markdown_view.cpp
    editor/ui/project_panel.cpp
    editor/ui/project_folders.cpp
    editor/ui/new_script_form.cpp
    editor/ui/create_menu.cpp
    editor/ui/style.cpp
    editor/ui/side_rail.cpp
    editor/ui/brand_mark.cpp
    editor/ui/labels.cpp
    editor/ui/theme.cpp
    editor/ui/fonts.cpp
    editor/ui/interface.cpp
    editor/ui/dpi.cpp
    editor/ui/embedded_fonts.cpp
    editor/agent/program_search.cpp
    editor/vcs/git_status.cpp
    editor/vcs/repo_files.cpp
    editor/vcs/git_runner.cpp
    editor/vcs/repo_actions.cpp
    editor/vcs/github.cpp
    editor/vcs/publish.cpp
    editor/vcs/vcs_job.cpp
    editor/ui/changes_panel.cpp
    editor/agent/child_process_posix.cpp
    editor/agent/child_process_windows.cpp
    editor/agent/json_rpc.cpp
    editor/agent/acp_messages.cpp
    editor/agent/agent_transcript.cpp
    editor/agent/workspace_files.cpp
    editor/agent/agent_client.cpp
    editor/agent/agent_connection.cpp
    editor/agent/agent_profiles.cpp
    editor/agent/markdown_blocks.cpp
    editor/agent/text_diff.cpp
    editor/agent/session_history.cpp
    editor/voice/speech_models.cpp
    editor/voice/model_download.cpp
    editor/voice/http_chunk_fetcher.cpp
    editor/voice/dictation.cpp
    editor/voice/text_insert.cpp
    editor/voice/voice_settings.cpp
    editor/voice/microphone.cpp
    editor/voice/threaded_transcriber.cpp
    editor/voice/whisper_engine.cpp
    editor/voice/voice_input.cpp
    editor/editor_texts.cpp)
  redgem_embed_texts(redgem_editor editor)
  target_link_libraries(redgem_editor PUBLIC redgem_runtime imgui_stack PRIVATE meshoptimizer)
  # The microphone is opened through miniaudio, which is inside raylib (editor/voice/microphone.cpp).
  target_include_directories(redgem_editor SYSTEM PRIVATE ${raylib_SOURCE_DIR}/src/external)
  if(REDGEM_VOICE)
    target_link_libraries(redgem_editor PRIVATE whisper)
    target_compile_definitions(redgem_editor PRIVATE REDGEM_VOICE)
  endif()

  redgem_add_library(redgem_project
    ${REDGEM_TEMPLATES_HEADER}
    ${REDGEM_LICENSES_HEADER}
    ${REDGEM_ASSISTANT_HEADER}
    project/notices.cpp
    project/game_templates.cpp
    project/game_names.cpp
    project/build_record.cpp
    project/build_steps.cpp
    project/game_build.cpp
    project/archive_key.cpp
    project/game_build_targets.cpp
    project/game_build_files.cpp
    project/game_build_shipping.cpp
    project/game_build_mac.cpp
    project/icons/icon_set.cpp
    project/icons/icon_files.cpp
    project/icons/exe_icon.cpp
    project/android/android_package.cpp
    project/android/android_package_names.cpp
    project/android/android_package_sdk.cpp
    project/android/android_package_id.cpp
    project/android/android_package_signing.cpp
    project/android/android_package_manifest.cpp
    project/android/android_package_stage.cpp
    project/android/android_stage_cache.cpp
    project/android/android_stage_folder.cpp
    project/android/android_package_icons.cpp
    project/android/android_package_bundle.cpp
    project/android/android_package_tools.cpp
    project/recent_games.cpp
    project/project_hub.cpp
    project/project_hub_frame.cpp
    project/project_hub_card.cpp
    project/project_hub_panels.cpp
    project/editor_setup.cpp
    project/editor_run.cpp
    project/agent_tools.cpp
    project/cli.cpp
    project/cli_options.cpp
    project/tool_line.cpp
    project/tool_commands.cpp
    project/mcp_protocol.cpp
    project/mcp_catalog.cpp
    project/mcp_tools.cpp
    project/mcp_command.cpp
    project/editor_bridge.cpp
    project/editor_bridge_client.cpp
    project/editor_bridge_wire.cpp
    project/editor_live_tools.cpp
    project/editor_window_tools.cpp
    project/editor_bridge_run.cpp
    project/closest_words.cpp
    project/scene_text.cpp
    project/scene_diff.cpp
    project/scene_revision.cpp
    project/asset_search.cpp
    project/search_command.cpp
    project/asset_settings_command.cpp
    project/lod_bake_command.cpp
    project/scene_snapshot.cpp
    project/scene_fingerprint.cpp
    project/scene_lookup.cpp
    project/scene_assignments.cpp
  project/prop_words.cpp
    project/component_words.cpp
    project/scene_edits.cpp
    project/prefab_edits.cpp
    project/project_json_files.cpp
    project/mcp_project_tools.cpp
    project/mcp_build_tool.cpp
    project/mcp_crash_tool.cpp
    project/mcp_record_tool.cpp
    project/mcp_import_settings_tool.cpp
    project/mcp_terrain_tool.cpp
    project/mcp_environment_tool.cpp
    project/mcp_net_tool.cpp
  project/mcp_material_tool.cpp
  project/material_fields.cpp
    project/net_run.cpp
    project/scene_command.cpp
    project/scene_prefab_words.cpp
    project/script_messages.cpp
    project/tool_play.cpp
    project/run_command.cpp
    project/input_playback.cpp
    project/run_input.cpp
    project/run_plan.cpp
    project/run_profile.cpp
    project/run_session.cpp
    project/runtime_query.cpp
  project/runtime_motion_query.cpp
    project/mcp_game_tools.cpp
    project/mcp_vcs_tools.cpp
    project/shot_command.cpp
    project/game_checks.cpp
  project/dialogue_checks.cpp
  project/text_checks.cpp
  project/quest_checks.cpp
  project/menu_checks.cpp
    project/game_tests.cpp
    project/check_command.cpp
    project/api_types.cpp
    project/api_reference.cpp
    project/api_reference_read.cpp
    project/api_rbs.cpp
    project/api_command.cpp
    project/crash_symbols.cpp
    project/symbolize_command.cpp
    project/assistant_guide.cpp
    project/error_hints.cpp
    project/project_texts.cpp)
  redgem_embed_texts(redgem_project project)
  # (The templates and the licenses are the tools' alone, as the prelude is the runtime's.)
  target_include_directories(redgem_project PRIVATE ${REDGEM_PROJECT_GENERATED_DIR})
  # What `redgem --version` says: the version in project() at the top of the build.
  target_compile_definitions(redgem_project PRIVATE REDGEM_VERSION="${redgem_VERSION}")
  target_link_libraries(redgem_project PUBLIC redgem_editor redgem_game_server)
  # (Public: what includes project/ruby_eval.hpp sees the same choice as what was built.)
  if(REDGEM_RUBY_EVAL)
    target_sources(redgem_project PRIVATE project/ruby_eval.cpp)
    target_compile_definitions(redgem_project PUBLIC REDGEM_RUBY_EVAL)
  endif()
  if(WIN32)
    target_link_libraries(redgem_project PRIVATE shell32 ole32 uuid)
  endif()
endif()

# Where the programs are put by `cmake --install build --component redgem`: all in bin/, and the
# players built for other systems in bin/runtimes/<system>/. A build looks for its player beside
# the program that builds (see project/game_build.hpp), so an installation works as the build
# folder does. (The component keeps the engine's programs apart from what the libraries it is
# built on install of their own: their headers and archives, which nobody running RedGem needs.)
include(GNUInstallDirs)
set(REDGEM_INSTALL_COMPONENT redgem)

if(ANDROID)
  # On Android the player is a library the system loads into a native activity; it plays the game
  # packed in the same APK (see app/android/android_main.cpp), and shows the system's keyboard for
  # its text fields (app/android/android_soft_keyboard.cpp). Its name is the one the packer writes into
  # the app (app/android/android_bundle.hpp).
  add_library(redgem SHARED app/android/android_main.cpp app/android/android_soft_keyboard.cpp)
  target_link_libraries(redgem PRIVATE redgem_runtime android log GLESv3)
  target_include_directories(redgem SYSTEM PRIVATE ${ANDROID_NDK}/sources/android/native_app_glue)
  target_link_options(redgem PRIVATE -u ANativeActivity_onCreate)
  redgem_finish_program(redgem)
else()
  # On Windows the programs carry the engine's icon: assets/player/redgem.ico, drawn from
  # branding/redgem-mark.svg at each size (rsvg-convert) and packed as PNGs. A build of a game with
  # an icon of its own puts the game's in the player's place (project/icons/exe_icon.hpp).
  set(REDGEM_ICON_SOURCES "")
  if(WIN32)
    enable_language(RC)
    set(REDGEM_ICON_FILE ${CMAKE_SOURCE_DIR}/assets/player/redgem.ico)
    set(REDGEM_ICON_SOURCES ${CMAKE_CURRENT_BINARY_DIR}/redgem_icon.rc)
    configure_file(${CMAKE_SOURCE_DIR}/cmake/redgem_icon.rc.in ${REDGEM_ICON_SOURCES} @ONLY)
    set_source_files_properties(${REDGEM_ICON_SOURCES} PROPERTIES OBJECT_DEPENDS ${REDGEM_ICON_FILE})
  endif()

  # redgem-player: what players receive. It plays the game in the folder beside it, and is made
  # of the runtime alone (tests/ships_no_tools.sh looks into the program that came out).
  add_executable(redgem_player app/player_main.cpp ${REDGEM_ICON_SOURCES})
  target_link_libraries(redgem_player PRIVATE redgem_runtime)
  # On Windows a game is a windowed program, with no console window behind it.
  set_target_properties(redgem_player PROPERTIES OUTPUT_NAME redgem-player WIN32_EXECUTABLE ON)
  if(WIN32)
    # A build puts a game's icon in a section it adds to its copy of the player, whose headers have
    # room for one more only when the debug sections the libraries bring are not there.
    target_link_options(redgem_player PRIVATE -Wl,--strip-debug)
  endif()
  redgem_finish_program(redgem_player)

  # redgem-relay: where games played over the internet meet. It runs on servers: it has no window
  # and links nothing that opens one.
  add_executable(redgem_relay net/rooms/relay_main.cpp)
  target_link_libraries(redgem_relay PRIVATE redgem_net)
  set_target_properties(redgem_relay PROPERTIES OUTPUT_NAME redgem-relay)
  redgem_finish_program(redgem_relay)

  # redgem-server: a game run on a server with nobody at it, for players to join. It is the runtime
  # and no tools; it never opens a window, so it needs no display and no graphics card.
  add_executable(redgem_server server/server_main.cpp)
  target_link_libraries(redgem_server PRIVATE redgem_game_server)
  set_target_properties(redgem_server PROPERTIES OUTPUT_NAME redgem-server)
  redgem_finish_program(redgem_server)

  # redgem: the editor, the project hub and the command line that makes and builds games.
  add_executable(redgem project/main.cpp ${REDGEM_ICON_SOURCES})
  target_link_libraries(redgem PRIVATE redgem_project)
  # (On Windows the editor opens with no console window behind it.)
  set_target_properties(redgem PROPERTIES WIN32_EXECUTABLE ON)
  redgem_finish_program(redgem)

  install(TARGETS redgem redgem_player redgem_relay redgem_server RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
          COMPONENT ${REDGEM_INSTALL_COMPONENT})
  # The players for other systems, when they were built (tools/windows/build_runtime.sh,
  # tools/android/build_runtime.sh put them beside this build's programs).
  install(DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/runtimes DESTINATION ${CMAKE_INSTALL_BINDIR}
          COMPONENT ${REDGEM_INSTALL_COMPONENT} USE_SOURCE_PERMISSIONS OPTIONAL)
endif()

# What games are tested with: a library and a program of their own (redgem-test), which nothing
# above links to. It is a tool for a developer's desk, so phones get none.
if(NOT ANDROID)
  add_subdirectory(testing)
endif()

# The oldest Android a game's app runs on is written once, in a file the build of the engine for
# Android (tools/android/build_runtime.sh) reads as well: the app's manifest and the engine inside
# it always agree.
file(STRINGS ${CMAKE_SOURCE_DIR}/tools/android/min_api.txt REDGEM_ANDROID_MIN_API LIMIT_COUNT 1)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/tools/android/min_api.txt)
set_source_files_properties(project/android/android_package_manifest.cpp PROPERTIES
  COMPILE_DEFINITIONS "REDGEM_ANDROID_MIN_API=${REDGEM_ANDROID_MIN_API}")

# The fonts are assembled into the binary (core/embed.hpp): rebuild when they change. The one
# texts are drawn with belongs to the renderer and is in every game; the code font is the editor's.
set(REDGEM_FONT_DIR ${CMAKE_SOURCE_DIR}/assets/editor/fonts)
set_source_files_properties(render/ui_font.cpp PROPERTIES
  COMPILE_DEFINITIONS "REDGEM_UI_FONT_FILE=\"${REDGEM_FONT_DIR}/InterVariable.ttf\""
  OBJECT_DEPENDS "${REDGEM_FONT_DIR}/InterVariable.ttf")
set_source_files_properties(editor/ui/embedded_fonts.cpp PROPERTIES
  COMPILE_DEFINITIONS "REDGEM_CODE_FONT_FILE=\"${REDGEM_FONT_DIR}/JetBrainsMono-Regular.ttf\""
  OBJECT_DEPENDS "${REDGEM_FONT_DIR}/JetBrainsMono-Regular.ttf")
