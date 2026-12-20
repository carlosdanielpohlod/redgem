// Limb natives: a hand or foot put on a point by the two bones over it (see Animator#reach).

#include <mruby.h>

#include <optional>

#include "scene/animation/limb_reach.hpp"
#include "script/bindings/binding_helpers.hpp"
#include "script/bindings/bindings.hpp"
#include "script/bindings/character_part.hpp"
#include "script/script_context.hpp"

namespace redgem {
namespace {

using namespace binding;

constexpr mrb_float kNoWeight = 0.0;
constexpr mrb_float kFullWeight = 1.0;

LimbReaches& limb_reaches(mrb_state* mrb) {
  return required(mrb, context(mrb).limb_reaches, "Animator#reach is only available while a game runs");
}

// The hand or foot given, whose limb (the two bones over it) must be under the character.
ObjectId limb_end_arg(mrb_state* mrb, ObjectId character, mrb_value bone) {
  const ObjectId end = character_part(mrb, character, bone);
  const ObjectId root = limb_root(scene(mrb), end);
  const bool whole_limb = root != character && is_part_of(scene(mrb), root, character);
  if (!whole_limb) mrb_raise(mrb, E_ARGUMENT_ERROR, "the bone that reaches needs two bones of the character over it");
  return end;
}

std::optional<Vec3> optional_vec3(mrb_state* mrb, mrb_value value) {
  if (mrb_nil_p(value)) return std::nullopt;
  return to_vec3(mrb, value);
}

void aim_at(mrb_state* mrb, ReachGoal& goal, ObjectId end, mrb_value target) {
  if (!is_game_object(mrb, target)) {
    goal.point = to_vec3(mrb, target);
    return;
  }
  const ObjectId object = alive_id(mrb, target);
  if (is_part_of(scene(mrb), object, limb_root(scene(mrb), end))) {
    mrb_raise(mrb, E_ARGUMENT_ERROR, "a limb cannot reach for a part of itself");
  }
  goal.object = scene(mrb).handle(object);
}

// GameObject#__reach(bone, target, pole, rotation, weight)
mrb_value game_object_reach(mrb_state* mrb, mrb_value self) {
  mrb_value bone;
  mrb_value target;
  mrb_value pole;
  mrb_value rotation;
  mrb_float weight = kFullWeight;
  mrb_get_args(mrb, "oooof", &bone, &target, &pole, &rotation, &weight);
  const ObjectId end = limb_end_arg(mrb, alive_id(mrb, self), bone);
  ReachGoal goal;
  aim_at(mrb, goal, end, target);
  goal.pole = optional_vec3(mrb, pole);
  if (const auto degrees = optional_vec3(mrb, rotation)) goal.rotation = quat_from_euler_degrees(*degrees);
  goal.weight = static_cast<float>(from_to(mrb, weight, kNoWeight, kFullWeight, "weight"));
  limb_reaches(mrb).reach(scene(mrb), end, goal);
  return mrb_nil_value();
}

// GameObject#__let_go(bone)
mrb_value game_object_let_go(mrb_state* mrb, mrb_value self) {
  const ObjectId end = character_part(mrb, alive_id(mrb, self), single_arg(mrb));
  limb_reaches(mrb).release(scene(mrb), end);
  return mrb_nil_value();
}

// GameObject#__reaching(bone)
mrb_value game_object_reaching(mrb_state* mrb, mrb_value self) {
  const ObjectId end = character_part(mrb, alive_id(mrb, self), single_arg(mrb));
  return mrb_bool_value(limb_reaches(mrb).reaching(scene(mrb), end));
}

}  // namespace

void install_limb_reach_bindings(mrb_state* mrb) {
  RClass* game_object = mrb_class_get(mrb, kGameObjectClass);
  mrb_define_method(mrb, game_object, "__reach", game_object_reach, MRB_ARGS_REQ(5));
  mrb_define_method(mrb, game_object, "__let_go", game_object_let_go, MRB_ARGS_REQ(1));
  mrb_define_method(mrb, game_object, "__reaching", game_object_reaching, MRB_ARGS_REQ(1));
}

}  // namespace redgem
