#pragma once

#include <mruby.h>

namespace redgem {

// Defines the native classes/modules the Ruby prelude builds upon.
void install_bindings(mrb_state* mrb);

// One for each file of natives, named after what it defines.
void install_vector3_bindings(mrb_state* mrb);
void install_game_object_bindings(mrb_state* mrb);
void install_object_state_bindings(mrb_state* mrb);
void install_shape_key_bindings(mrb_state* mrb);
void install_transform_bindings(mrb_state* mrb);
void install_scene_bindings(mrb_state* mrb);
void install_scatter_bindings(mrb_state* mrb);
void install_grass_bindings(mrb_state* mrb);
void install_camera_bindings(mrb_state* mrb);
void install_exposure_bindings(mrb_state* mrb);
void install_physics_bindings(mrb_state* mrb);
void install_rigidbody_bindings(mrb_state* mrb);
void install_physics_query_bindings(mrb_state* mrb);
void install_rewind_bindings(mrb_state* mrb);
void install_joint_bindings(mrb_state* mrb);
void install_light_bindings(mrb_state* mrb);
void install_navigation_bindings(mrb_state* mrb);
void install_water_bindings(mrb_state* mrb);
void install_flowing_water_bindings(mrb_state* mrb);
void install_environment_bindings(mrb_state* mrb);
void install_material_bindings(mrb_state* mrb);
void install_terrain_bindings(mrb_state* mrb);
void install_runtime_bindings(mrb_state* mrb);
void install_profile_bindings(mrb_state* mrb);
void install_debug_draw_bindings(mrb_state* mrb);
void install_loading_bindings(mrb_state* mrb);
void install_game_identity_bindings(mrb_state* mrb);
void install_ui_bindings(mrb_state* mrb);
void install_audio_bindings(mrb_state* mrb);
void install_input_bindings(mrb_state* mrb);
void install_input_action_bindings(mrb_state* mrb);
void install_animation_bindings(mrb_state* mrb);
void install_animation_graph_bindings(mrb_state* mrb);
void install_head_aim_bindings(mrb_state* mrb);
void install_limb_reach_bindings(mrb_state* mrb);
void install_foot_plant_bindings(mrb_state* mrb);
void install_particles_bindings(mrb_state* mrb);
void install_hitboxes_bindings(mrb_state* mrb);
void install_decals_bindings(mrb_state* mrb);
void install_save_bindings(mrb_state* mrb);
void install_save_slot_bindings(mrb_state* mrb);
void install_i18n_bindings(mrb_state* mrb);
void install_dialogue_bindings(mrb_state* mrb);
void install_quest_bindings(mrb_state* mrb);
void install_network_bindings(mrb_state* mrb);
void install_http_bindings(mrb_state* mrb);
void install_settings_bindings(mrb_state* mrb);

}  // namespace redgem
