// Feet that find the ground by themselves (see Animator#plant_feet).

#include <mruby.h>
#include <mruby/array.h>

#include <vector>

#include "scene/animation/foot_plant.hpp"
#include "script/bindings/binding_helpers.hpp"
#include "script/bindings/bindings.hpp"
#include "script/bindings/character_part.hpp"
#include "script/bindings/physics_args.hpp"
#include "script/script_context.hpp"

namespace redgem {
namespace {

using namespace binding;

constexpr mrb_float kNoStep = 0.0;
constexpr mrb_float kFlat = 0.0;  // degrees
constexpr mrb_float kUpright = 90.0;

FootPlants& foot_plants(mrb_state* mrb) {
  return required(mrb, context(mrb).foot_plants, "Animator#plant_feet is only available while a game runs");
}

// The feet given: each under two bones, and all of them under the same hips.
std::vector<ObjectId> feet_arg(mrb_state* mrb, ObjectId character, mrb_value bones) {
  std::vector<ObjectId> feet;
  for (mrb_int i = 0; i < RARRAY_LEN(bones); ++i) {
    feet.push_back(limb_end_arg(mrb, character, mrb_ary_entry(bones, i)));
    const ObjectId hips = hips_of(scene(mrb), feet.back());
    const bool hang_together = hips != character && hips == hips_of(scene(mrb), feet.front());
    if (!hang_together) mrb_raise(mrb, E_ARGUMENT_ERROR, "the legs must hang from one bone, the hips");
  }
  if (feet.empty()) mrb_raise(mrb, E_ARGUMENT_ERROR, "there must be a foot to plant");
  return feet;
}

// GameObject#__plant_feet(bones, step, tilt, sole, layers)
mrb_value game_object_plant_feet(mrb_state* mrb, mrb_value self) {
  mrb_value bones;
  mrb_float step = kNoStep;
  mrb_float tilt = kFlat;
  mrb_value sole;
  mrb_value layers;
  mrb_get_args(mrb, "Affoo", &bones, &step, &tilt, &sole, &layers);
  const ObjectId character = alive_id(mrb, self);
  PlantOptions options;
  options.step = static_cast<float>(more_than(mrb, step, kNoStep, "step"));
  options.tilt = degrees_to_radians(static_cast<float>(from_to(mrb, tilt, kFlat, kUpright, "tilt")));
  if (!mrb_nil_p(sole)) options.sole = static_cast<float>(finite(mrb, mrb_as_float(mrb, sole)));
  options.layers = layer_mask_arg(mrb, layers);
  foot_plants(mrb).plant(scene(mrb), character, feet_arg(mrb, character, bones), options);
  return mrb_nil_value();
}

// GameObject#__lift_feet
mrb_value game_object_lift_feet(mrb_state* mrb, mrb_value self) {
  foot_plants(mrb).lift(scene(mrb), alive_id(mrb, self));
  return mrb_nil_value();
}

// GameObject#__feet_planted
mrb_value game_object_feet_planted(mrb_state* mrb, mrb_value self) {
  return mrb_bool_value(foot_plants(mrb).planted(scene(mrb), alive_id(mrb, self)));
}

}  // namespace

void install_foot_plant_bindings(mrb_state* mrb) {
  RClass* game_object = mrb_class_get(mrb, kGameObjectClass);
  mrb_define_method(mrb, game_object, "__plant_feet", game_object_plant_feet, MRB_ARGS_REQ(5));
  mrb_define_method(mrb, game_object, "__lift_feet", game_object_lift_feet, MRB_ARGS_NONE());
  mrb_define_method(mrb, game_object, "__feet_planted", game_object_feet_planted, MRB_ARGS_NONE());
}

}  // namespace redgem
