#pragma once

// Which objects make up a character (an object and what is under it, or a spawned copy as a
// whole), as the clips of the scene, which name the scene's own nodes, reach them.

#include "scene/scene.hpp"

namespace redgem {

// Whether `object` hangs, however far down, from `ancestor`.
bool descends_from(const Scene& scene, ObjectId object, ObjectId ancestor);
// The object the character shows the scene's node `original` as: the node itself, or its copy
// inside the copy `character` is the root of; kNoObject when it has none.
ObjectId shown_as(const Scene& scene, ObjectId original, ObjectId character);
// Whether `object` is `character` or one of its parts.
bool part_of(const Scene& scene, ObjectId object, ObjectId character);

}  // namespace redgem
