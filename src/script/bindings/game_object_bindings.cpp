// GameObject natives.

#include <algorithm>

#include <mruby.h>
#include <mruby/array.h>
#include <mruby/hash.h>
#include <mruby/string.h>

#include "scene/props.hpp"
#include "script/bindings/binding_helpers.hpp"
#include "script/bindings/bindings.hpp"
#include "script/script_host.hpp"

namespace redgem {
namespace {

using namespace binding;

constexpr const char* kSetParent = "GameObject#parent=";  // what errors of re-parenting start with

mrb_value property_value(mrb_state* mrb, const PropertyValue& value) {
  if (const auto* flag = std::get_if<bool>(&value)) return mrb_bool_value(*flag);
  if (const auto* number = std::get_if<double>(&value)) return mrb_float_value(mrb, *number);
  return text_value(mrb, std::get<std::string>(value));
}

// Still there, and not about to be destroyed.
bool is_staying(const Scene& objects, ObjectId id) { return id != kNoObject && !objects.at(id).pending_destroy; }

mrb_value game_object_alive(mrb_state* mrb, mrb_value self) {
  return mrb_bool_value(is_staying(scene(mrb), scene(mrb).resolve(wrapped_handle(mrb, self))));
}

// Destroying what is already gone does nothing (request_destroy ignores kNoObject).
mrb_value game_object_destroy(mrb_state* mrb, mrb_value self) {
  scene(mrb).request_destroy(scene(mrb).resolve(wrapped_handle(mrb, self)));
  return mrb_nil_value();
}

mrb_value game_object_props(mrb_state* mrb, mrb_value self) {
  const GameObject& object = alive_object(mrb, self);
  mrb_value hash = mrb_hash_new(mrb);
  for (const auto& [key, value] : object.props) set_entry(mrb, hash, key.c_str(), property_value(mrb, value));
  return hash;
}

mrb_value game_object_stable_id(mrb_state* mrb, mrb_value self) {
  const auto& identity = alive_object(mrb, self).stable_id;
  return identity.empty() ? mrb_nil_value() : text_value(mrb, identity);
}

bool level_of_detail(const GameObject& object) { return object.props.count(props::kLodLevel) > 0; }

// A level of detail made as the game loaded (only where it is drawn): not one of the scene's own
// objects, so scripts do not see it among an object's children.
bool made_level(const GameObject& object) { return object.screen_level.made && level_of_detail(object); }

// Sets what `apply` sets on the object and on its levels of detail (its children drawn in its
// place from farther off), so that they look as it does at every distance.
template <typename Apply>
void set_with_levels(mrb_state* mrb, mrb_value self, Apply apply) {
  GameObject& object = alive_object(mrb, self);
  apply(object);
  for (const ObjectId child : object.children) {
    GameObject& level = scene(mrb).at(child);
    if (level_of_detail(level)) apply(level);
  }
}

mrb_value game_object_visible(mrb_state* mrb, mrb_value self) {
  return mrb_bool_value(alive_object(mrb, self).visible);
}

mrb_value game_object_set_visible(mrb_state* mrb, mrb_value self) {
  const bool visible = bool_arg(mrb);
  set_with_levels(mrb, self, [visible](GameObject& object) { object.visible = visible; });
  return mrb_bool_value(visible);
}

mrb_value game_object_view_model(mrb_state* mrb, mrb_value self) {
  return mrb_bool_value(alive_object(mrb, self).view_model);
}

mrb_value game_object_set_view_model(mrb_state* mrb, mrb_value self) {
  const bool view_model = bool_arg(mrb);
  alive_object(mrb, self).view_model = view_model;
  return mrb_bool_value(view_model);
}

mrb_value game_object_tint(mrb_state* mrb, mrb_value self) { return vec3_value(mrb, alive_object(mrb, self).tint); }

mrb_value game_object_set_tint(mrb_state* mrb, mrb_value self) {
  const mrb_value color = single_arg(mrb);
  const Vec3 tint = to_vec3(mrb, color);
  set_with_levels(mrb, self, [tint](GameObject& object) { object.tint = tint; });
  return color;
}

mrb_value game_object_glow(mrb_state* mrb, mrb_value self) {
  return mrb_float_value(mrb, alive_object(mrb, self).glow);
}

mrb_value game_object_set_glow(mrb_state* mrb, mrb_value self) {
  const float glow = std::clamp(static_cast<float>(float_arg(mrb)), 0.0f, props::kBrightestGlow);
  set_with_levels(mrb, self, [glow](GameObject& object) { object.glow = glow; });
  return mrb_float_value(mrb, glow);
}

mrb_value game_object_animation_offset(mrb_state* mrb, mrb_value self) {
  return mrb_float_value(mrb, alive_object(mrb, self).animation_offset);
}

mrb_value game_object_set_animation_offset(mrb_state* mrb, mrb_value self) {
  const mrb_float seconds = float_arg(mrb);
  alive_object(mrb, self).animation_offset = static_cast<float>(seconds);
  return mrb_float_value(mrb, seconds);
}

mrb_value game_object_parent(mrb_state* mrb, mrb_value self) {
  return object_or_nil(mrb, alive_object(mrb, self).parent);
}

// An object was moved in the world with what it carries: their bodies that physics moves go along
// (see bodies::follow_write), as when a script sets a position.
void tell_moved(mrb_state* mrb, ObjectId id) {
  const ScriptContext& ctx = context(mrb);
  if (!ctx.on_transform_written) return;
  ctx.on_transform_written(id, TransformWrite::Position);
  for (const ObjectId child : scene(mrb).at(id).children) tell_moved(mrb, child);
}

// An object marked as a wheel (prop `wheel`) that is under another one.
bool is_mounted_wheel(const GameObject& object) {
  return object.parent != kNoObject && get_bool(object.props, props::kWheel).value_or(false);
}

// A wheel that physics turns and places with its vehicle (a `wheel` child of a vehicle body).
bool is_vehicle_wheel(mrb_state* mrb, ObjectId id) {
  const GameObject& object = scene(mrb).at(id);
  if (!is_mounted_wheel(object)) return false;
  PhysicsWorld* physics = context(mrb).physics;
  return physics != nullptr && physics->body_type(object.parent) == BodyType::Vehicle;
}

// Refuses a move in the hierarchy that cannot be: under itself or what it carries, or a wheel off
// its vehicle.
void refuse_impossible_parent(mrb_state* mrb, mrb_value self, mrb_value parent, ObjectId id, ObjectId above) {
  if (scene(mrb).would_cycle(id, above))
    mrb_raisef(mrb, E_ARGUMENT_ERROR, "%s %v cannot go under itself or what it carries (%v)", kSetParent, self, parent);
  if (is_vehicle_wheel(mrb, id))
    mrb_raisef(mrb, E_ARGUMENT_ERROR, "%s %v is a wheel of its vehicle: it stays on it", kSetParent, self);
}

// GameObject#__set_parent(parent or nil, keep_world): see ruby/engine/game_object.rb.
mrb_value game_object_set_parent(mrb_state* mrb, mrb_value self) {
  mrb_value parent;
  mrb_bool keep_world = true;
  mrb_get_args(mrb, "ob", &parent, &keep_world);
  const ObjectId id = placeable_id(mrb, self, kSetParent);
  const ObjectId above = mrb_nil_p(parent) ? kNoObject : placeable_id(mrb, parent, kSetParent);
  refuse_impossible_parent(mrb, self, parent, id, above);
  scene(mrb).set_parent(id, above, keep_world);
  if (!keep_world) tell_moved(mrb, id);
  return parent;
}

mrb_value game_object_children(mrb_state* mrb, mrb_value self) {
  const GameObject& object = alive_object(mrb, self);
  mrb_value children = mrb_ary_new(mrb);
  for (const ObjectId child : object.children) {
    const bool shown = scene(mrb).is_alive(child) && !made_level(scene(mrb).at(child));
    if (shown) mrb_ary_push(mrb, children, object_or_nil(mrb, child));
  }
  return children;
}

// What the physics world takes the object for.
BodyType body_type_of(mrb_state* mrb, mrb_value self) { return context(mrb).physics->body_type(alive_id(mrb, self)); }

mrb_value game_object_has_character(mrb_state* mrb, mrb_value self) {
  return mrb_bool_value(body_type_of(mrb, self) == BodyType::Character);
}

mrb_value game_object_has_vehicle(mrb_state* mrb, mrb_value self) {
  return mrb_bool_value(body_type_of(mrb, self) == BodyType::Vehicle);
}

// What a Rigidbody can be asked about: a body that forces or scripts move.
bool is_rigid_body(BodyType type) {
  return type == BodyType::Dynamic || type == BodyType::Kinematic || type == BodyType::Vehicle;
}

mrb_value game_object_has_rigidbody(mrb_state* mrb, mrb_value self) {
  return mrb_bool_value(is_rigid_body(body_type_of(mrb, self)));
}

mrb_value game_object_add_component(mrb_state* mrb, mrb_value self) {
  const mrb_value klass = single_arg(mrb);
  return script_host(mrb).add_behaviour(alive_id(mrb, self), klass);
}

// GameObject#__notify(:on_interact, actor): see ScriptHost::notify.
mrb_value game_object_notify(mrb_state* mrb, mrb_value self) {
  mrb_sym method = 0;
  mrb_value argument = mrb_nil_value();
  mrb_get_args(mrb, "no", &method, &argument);
  script_host(mrb).notify(alive_id(mrb, self), mrb_sym_name(mrb, method), argument);
  return mrb_nil_value();
}

// Loads the game script a missing constant should come from (see ruby/engine/kernel.rb).
mrb_value kernel_require_class(mrb_state* mrb, mrb_value) {
  return mrb_bool_value(script_host(mrb).require_class(name_arg(mrb)));
}

void install_identity_bindings(RClass* game_object, mrb_state* mrb) {
  mrb_define_method(mrb, game_object, "alive?", game_object_alive, MRB_ARGS_NONE());
  mrb_define_method(mrb, game_object, "destroy", game_object_destroy, MRB_ARGS_NONE());
  mrb_define_method(mrb, game_object, "props", game_object_props, MRB_ARGS_NONE());
  mrb_define_method(mrb, game_object, "stable_id", game_object_stable_id, MRB_ARGS_NONE());
  mrb_define_method(mrb, game_object, "parent", game_object_parent, MRB_ARGS_NONE());
  mrb_define_method(mrb, game_object, "__set_parent", game_object_set_parent, MRB_ARGS_REQ(2));
  mrb_define_method(mrb, game_object, "children", game_object_children, MRB_ARGS_NONE());
}

void install_look_bindings(RClass* game_object, mrb_state* mrb) {
  mrb_define_method(mrb, game_object, "visible", game_object_visible, MRB_ARGS_NONE());
  mrb_define_method(mrb, game_object, "visible=", game_object_set_visible, MRB_ARGS_REQ(1));
  mrb_define_method(mrb, game_object, "view_model?", game_object_view_model, MRB_ARGS_NONE());
  mrb_define_method(mrb, game_object, "view_model=", game_object_set_view_model, MRB_ARGS_REQ(1));
  mrb_define_method(mrb, game_object, "tint", game_object_tint, MRB_ARGS_NONE());
  mrb_define_method(mrb, game_object, "tint=", game_object_set_tint, MRB_ARGS_REQ(1));
  mrb_define_method(mrb, game_object, "glow", game_object_glow, MRB_ARGS_NONE());
  mrb_define_method(mrb, game_object, "glow=", game_object_set_glow, MRB_ARGS_REQ(1));
  mrb_define_method(mrb, game_object, "animation_offset", game_object_animation_offset, MRB_ARGS_NONE());
  mrb_define_method(mrb, game_object, "animation_offset=", game_object_set_animation_offset, MRB_ARGS_REQ(1));
}

void install_component_bindings(RClass* game_object, mrb_state* mrb) {
  mrb_define_method(mrb, game_object, "__add_component", game_object_add_component, MRB_ARGS_REQ(1));
  mrb_define_method(mrb, game_object, "__notify", game_object_notify, MRB_ARGS_REQ(2));
  mrb_define_module_function(mrb, mrb->kernel_module, "__require_class", kernel_require_class, MRB_ARGS_REQ(1));
  mrb_define_method(mrb, game_object, "__has_character?", game_object_has_character, MRB_ARGS_NONE());
  mrb_define_method(mrb, game_object, "__has_rigidbody?", game_object_has_rigidbody, MRB_ARGS_NONE());
  mrb_define_method(mrb, game_object, "__has_vehicle?", game_object_has_vehicle, MRB_ARGS_NONE());
}

}  // namespace

void install_game_object_bindings(mrb_state* mrb) {
  RClass* game_object = mrb_define_class(mrb, kGameObjectClass, mrb->object_class);
  install_identity_bindings(game_object, mrb);
  install_look_bindings(game_object, mrb);
  install_component_bindings(game_object, mrb);
  install_object_state_bindings(mrb);
  install_shape_key_bindings(mrb);
}

}  // namespace redgem
