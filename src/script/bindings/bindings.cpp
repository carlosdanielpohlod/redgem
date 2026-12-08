#include "script/bindings/bindings.hpp"

#include "script/bindings/animation_sync.hpp"

namespace redgem {

namespace {

// The objects, where they are and how they are seen.
void install_object_bindings(mrb_state* mrb) {
  install_vector3_bindings(mrb);  // first: the others hand Vector3s out
  install_game_object_bindings(mrb);
  install_transform_bindings(mrb);
  install_scene_bindings(mrb);
  install_scatter_bindings(mrb);
  install_grass_bindings(mrb);
  install_camera_bindings(mrb);
  install_exposure_bindings(mrb);
}

// Bodies, the questions asked of them and the joints between them.
void install_physics_family_bindings(mrb_state* mrb) {
  install_physics_bindings(mrb);
  install_rigidbody_bindings(mrb);  // after the physics': it adds to Rigidbody and CharacterController
  install_physics_query_bindings(mrb);
  install_rewind_bindings(mrb);  // after the queries': it adds to Physics
  install_joint_bindings(mrb);   // after the queries': it adds to Physics
}

// What a game is made of: its objects and the world they are in.
void install_world_bindings(mrb_state* mrb) {
  install_object_bindings(mrb);
  install_physics_family_bindings(mrb);
  install_light_bindings(mrb);  // after GameObject's: it adds to that class
  install_navigation_bindings(mrb);
  install_water_bindings(mrb);
  install_flowing_water_bindings(mrb);
  install_environment_bindings(mrb);
  install_material_bindings(mrb);
  install_terrain_bindings(mrb);
}

void install_gameplay_bindings(mrb_state* mrb) {
  install_runtime_bindings(mrb);
  install_game_identity_bindings(mrb);  // after the runtime's: it adds to Game
  install_ui_bindings(mrb);
  install_audio_bindings(mrb);
  install_input_bindings(mrb);
  install_animation_bindings(mrb);  // after GameObject's: it adds to that class
  install_animation_sync_bindings(mrb);
  install_particles_bindings(mrb);
  install_hitboxes_bindings(mrb);
  install_decals_bindings(mrb);
  install_save_bindings(mrb);
  install_i18n_bindings(mrb);
  install_dialogue_bindings(mrb);
  install_quest_bindings(mrb);
}

}  // namespace

void install_bindings(mrb_state* mrb) {
  install_world_bindings(mrb);
  install_gameplay_bindings(mrb);
  install_network_bindings(mrb);
  install_http_bindings(mrb);
  install_settings_bindings(mrb);
}

}  // namespace redgem
