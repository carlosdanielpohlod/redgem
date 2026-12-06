#pragma once

// What Scatter's and Grass's natives read from Ruby alike: the template copied, what copies stand
// on (a ground, and only its layer when one is named), their tints and the box they go in.
// Checked as every native's arguments are (see binding_helpers.hpp).

#include <mruby.h>

#include <cstddef>
#include <vector>

#include "core/math.hpp"
#include "scene/ground/terrain_layers.hpp"
#include "scene/scatter.hpp"
#include "scene/scene.hpp"
#include "scene/scene_desc.hpp"
#include "scene/transform.hpp"

namespace redgem::binding {

// The object whose mesh is copied: a GameObject, or the object of that name, with a mesh.
const GameObject& template_arg(mrb_state* mrb, mrb_value source);

// What copies stand on: where a ray straight down meets `object` (nothing where it meets something
// else first). An empty probe without one.
GroundProbe ground_of(mrb_state* mrb, mrb_value object);

// Where the ground's layer `layer` takes at least `least` of the spot (Scatter.place's layer:).
struct LayerFilter {
  const TerrainLayers* layers = nullptr;
  const MeshDesc* mesh = nullptr;
  Transform world;
  std::size_t layer = 0;
  float least = 0.0f;
};

// The probe, meeting the ground only where its layer takes enough of the spot.
GroundProbe on_layer(GroundProbe probe, const LayerFilter& filter);

// layer:, least: checked against the ground, before any copies are placed.
LayerFilter layer_filter(mrb_state* mrb, mrb_value ground, mrb_value layer, mrb_float least);

bool is_list(mrb_value value);

// A list of up to kMaxScatterTints colors (each [r, g, b] or a Vector3), or none for nil.
std::vector<Vec3> tints_arg(mrb_state* mrb, mrb_value list);

// The box between two corners, whichever way round they are given.
void set_box(mrb_state* mrb, ScatterRequest& request, mrb_value first, mrb_value second);

}  // namespace redgem::binding
