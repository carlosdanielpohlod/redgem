#pragma once

#include <mruby.h>

#include "scene/animation/limb_reach.hpp"
#include "scene/scene.hpp"
#include "script/bindings/binding_helpers.hpp"

namespace redgem::binding {

// Whether an object is another one, or under it.
inline bool is_part_of(const Scene& scene, ObjectId part, ObjectId whole) { return scene.would_cycle(whole, part); }

// The bone given, which must be the character or under it.
inline ObjectId character_part(mrb_state* mrb, ObjectId character, mrb_value bone) {
  const ObjectId id = alive_id(mrb, bone);
  if (is_part_of(scene(mrb), id, character)) return id;
  mrb_raise(mrb, E_ARGUMENT_ERROR, "the bone to turn must be part of the character");
}

// The hand or foot given, whose limb (the two bones over it) must be under the character.
inline ObjectId limb_end_arg(mrb_state* mrb, ObjectId character, mrb_value bone) {
  const ObjectId end = character_part(mrb, character, bone);
  const ObjectId root = limb_root(scene(mrb), end);
  const bool whole_limb = root != character && is_part_of(scene(mrb), root, character);
  if (!whole_limb) mrb_raise(mrb, E_ARGUMENT_ERROR, "the bone that reaches needs two bones of the character over it");
  return end;
}

}  // namespace redgem::binding
