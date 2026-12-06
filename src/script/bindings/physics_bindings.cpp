// CharacterController, Rigidbody and Vehicle natives: moving bodies around (the rest of what
// scripts do to rigid bodies is in rigidbody_bindings.cpp, the Physics module's queries in
// physics_query_bindings.cpp).

#include <mruby.h>
#include <mruby/hash.h>

#include <algorithm>
#include <optional>

#include "core/math.hpp"

#include "script/bindings/binding_helpers.hpp"
#include "script/bindings/bindings.hpp"

namespace redgem {
namespace {

using namespace binding;

PhysicsWorld& physics(mrb_state* mrb) { return *context(mrb).physics; }

// --- CharacterController ---------------------------------------------------------------

// Who told the character to walk last: the behaviour running now, or code outside any behaviour
// (a scene script's, a test's), which no behaviour's failure stops.
void note_walker(ScriptContext& context, ObjectId id) {
  if (context.running_behaviour == nullptr) {
    context.character_walkers.erase(id);
  } else {
    context.character_walkers[id] = context.running_behaviour;
  }
}

mrb_value character_move(mrb_state* mrb, mrb_value self) {
  const mrb_value velocity = single_arg(mrb);
  const ObjectId id = alive_id(mrb, self);
  physics(mrb).set_character_move(id, to_vec3(mrb, velocity));
  note_walker(context(mrb), id);
  return mrb_nil_value();
}

mrb_value character_jump(mrb_state* mrb, mrb_value self) {
  const mrb_float speed = float_arg(mrb);
  physics(mrb).character_jump(alive_id(mrb, self), static_cast<float>(speed));
  return mrb_nil_value();
}

mrb_value character_grounded(mrb_state* mrb, mrb_value self) {
  return mrb_bool_value(physics(mrb).character_grounded(alive_id(mrb, self)));
}

// A character's new capsule: positive measures, and a height of at least its width.
mrb_value character_resize(mrb_state* mrb, mrb_value self) {
  mrb_float height = 0.0, radius = 0.0;
  mrb_get_args(mrb, "ff", &height, &radius);
  more_than(mrb, radius, 0.0, "radius");
  at_least(mrb, height, radius / kHalf, "height");  // (twice the radius)
  const float h = static_cast<float>(height), r = static_cast<float>(radius);
  return mrb_bool_value(physics(mrb).resize_character(alive_id(mrb, self), h, r));
}

// The character's object is where its character is at once, as after a step.
void follow_character(mrb_state* mrb, ObjectId id) {
  if (const auto state = physics(mrb).character_state(id)) scene(mrb).set_world_position(id, state->position);
}

// CharacterController#state: {position:, velocity:, grounded:}.
mrb_value character_state(mrb_state* mrb, mrb_value self) {
  const std::optional<CharacterState> state = physics(mrb).character_state(alive_id(mrb, self));
  if (!state) return mrb_nil_value();
  const mrb_value hash = mrb_hash_new(mrb);
  set_entry(mrb, hash, "position", vec3_value(mrb, state->position));
  set_entry(mrb, hash, "velocity", vec3_value(mrb, state->velocity));
  set_entry(mrb, hash, "grounded", mrb_bool_value(state->grounded));
  return hash;
}

// CharacterController#__set_state(position, velocity): true when it was put there.
mrb_value character_set_state(mrb_state* mrb, mrb_value self) {
  mrb_value position;
  mrb_value velocity;
  mrb_get_args(mrb, "oo", &position, &velocity);
  const ObjectId id = alive_id(mrb, self);
  const bool placed = physics(mrb).set_character_state(id, to_vec3(mrb, position), to_vec3(mrb, velocity));
  if (placed) follow_character(mrb, id);
  return mrb_bool_value(placed);
}

// How a replayed step moves: `move` (horizontal), and a jump at `speed` when it `jumps`.
CharacterStep replayed_step(mrb_state* mrb, mrb_value move, mrb_bool jumps, mrb_float speed) {
  CharacterStep step;
  const Vec3 given = to_vec3(mrb, move);
  step.move = {given.x, 0.0f, given.z};  // (horizontal, as CharacterController#move)
  if (jumps) step.jump = static_cast<float>(finite(mrb, speed));
  return step;
}

// CharacterController#__simulate(seconds, move, jumps, speed): true when it stepped.
mrb_value character_simulate(mrb_state* mrb, mrb_value self) {
  mrb_float seconds = 0.0, speed = 0.0;
  mrb_value move;
  mrb_bool jumps = false;
  mrb_get_args(mrb, "fobf", &seconds, &move, &jumps, &speed);
  more_than(mrb, seconds, 0.0, "seconds");
  const ObjectId id = alive_id(mrb, self);
  const bool stepped =
      physics(mrb).simulate_character(id, static_cast<float>(seconds), replayed_step(mrb, move, jumps, speed));
  if (stepped) follow_character(mrb, id);
  return mrb_bool_value(stepped);
}

mrb_value body_velocity(mrb_state* mrb, mrb_value self) {
  return vec3_value(mrb, physics(mrb).velocity(alive_id(mrb, self)));
}

// --- Rigidbody ---------------------------------------------------------------------------

mrb_value rigidbody_set_velocity(mrb_state* mrb, mrb_value self) {
  const mrb_value velocity = single_arg(mrb);
  physics(mrb).set_velocity(alive_id(mrb, self), to_vec3(mrb, velocity));
  return velocity;
}

mrb_value rigidbody_add_impulse(mrb_state* mrb, mrb_value self) {
  const mrb_value impulse = single_arg(mrb);
  physics(mrb).add_impulse(alive_id(mrb, self), to_vec3(mrb, impulse));
  return mrb_nil_value();
}

// --- Vehicle -------------------------------------------------------------------------------

constexpr float kMinAxisInput = -1.0f;
constexpr float kMaxInput = 1.0f;
constexpr float kMinPedalInput = 0.0f;

// Driving inputs are clamped, not refused: an analog stick may read a little past full.
float clamped(mrb_state* mrb, mrb_float value, float low, float high) {
  return std::clamp(static_cast<float>(finite(mrb, value)), low, high);
}

mrb_value vehicle_drive(mrb_state* mrb, mrb_value self) {
  mrb_float throttle = 0.0, steering = 0.0, brake = 0.0, handbrake = 0.0;
  mrb_get_args(mrb, "ffff", &throttle, &steering, &brake, &handbrake);
  VehicleInput input;
  input.throttle = clamped(mrb, throttle, kMinAxisInput, kMaxInput);
  input.steering = clamped(mrb, steering, kMinAxisInput, kMaxInput);
  input.brake = clamped(mrb, brake, kMinPedalInput, kMaxInput);
  input.handbrake = clamped(mrb, handbrake, kMinPedalInput, kMaxInput);
  physics(mrb).set_vehicle_input(alive_id(mrb, self), input);
  return mrb_nil_value();
}

mrb_value vehicle_speed(mrb_state* mrb, mrb_value self) {
  return mrb_float_value(mrb, physics(mrb).vehicle_forward_speed(alive_id(mrb, self)));
}

void install_body_bindings(mrb_state* mrb) {
  RClass* character = mrb_define_class(mrb, "CharacterController", mrb->object_class);
  mrb_define_method(mrb, character, "move", character_move, MRB_ARGS_REQ(1));
  mrb_define_method(mrb, character, "jump", character_jump, MRB_ARGS_REQ(1));
  mrb_define_method(mrb, character, "grounded?", character_grounded, MRB_ARGS_NONE());
  mrb_define_method(mrb, character, "__resize", character_resize, MRB_ARGS_REQ(2));
  mrb_define_method(mrb, character, "velocity", body_velocity, MRB_ARGS_NONE());
  mrb_define_method(mrb, character, "state", character_state, MRB_ARGS_NONE());
  mrb_define_method(mrb, character, "__set_state", character_set_state, MRB_ARGS_REQ(2));
  mrb_define_method(mrb, character, "__simulate", character_simulate, MRB_ARGS_REQ(4));

  RClass* rigidbody = mrb_define_class(mrb, "Rigidbody", mrb->object_class);
  mrb_define_method(mrb, rigidbody, "velocity", body_velocity, MRB_ARGS_NONE());
  mrb_define_method(mrb, rigidbody, "velocity=", rigidbody_set_velocity, MRB_ARGS_REQ(1));
  mrb_define_method(mrb, rigidbody, "add_impulse", rigidbody_add_impulse, MRB_ARGS_REQ(1));
}

void install_vehicle_bindings(mrb_state* mrb) {
  RClass* vehicle = mrb_define_class(mrb, "Vehicle", mrb->object_class);
  mrb_define_method(mrb, vehicle, "__drive", vehicle_drive, MRB_ARGS_REQ(4));
  mrb_define_method(mrb, vehicle, "speed", vehicle_speed, MRB_ARGS_NONE());
  mrb_define_method(mrb, vehicle, "velocity", body_velocity, MRB_ARGS_NONE());
}

}  // namespace

void install_physics_bindings(mrb_state* mrb) {
  install_body_bindings(mrb);
  install_vehicle_bindings(mrb);
}

}  // namespace redgem
