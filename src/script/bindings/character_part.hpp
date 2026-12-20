#pragma once

#include <mruby.h>

#include "scene/scene.hpp"
#include "script/bindings/binding_helpers.hpp"

namespace redgem::binding {

inline bool is_part_of(const Scene& scene, ObjectId part, ObjectId whole) {
  for (; part != kNoObject; part = scene.at(part).parent) {
    if (part == whole) return true;
  }
  return false;
}

// The bone given, which must be the character or under it.
inline ObjectId character_part(mrb_state* mrb, ObjectId character, mrb_value bone) {
  const ObjectId id = alive_id(mrb, bone);
  if (is_part_of(scene(mrb), id, character)) return id;
  mrb_raise(mrb, E_ARGUMENT_ERROR, "the bone to turn must be part of the character");
}

}  // namespace redgem::binding
