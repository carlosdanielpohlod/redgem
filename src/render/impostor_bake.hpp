#pragma once

// Taking an impostor's pictures (render/impostor_atlas.hpp) on the graphics card: every part of a
// mesh drawn into each picture's cell of two textures at once, its color and cut-out into one, its
// normal and depth into the other, then read back. The same mesh and pictures give the same
// texels every time. Needs a window (the card).

#include <raylib.h>

#include <array>
#include <vector>

#include "render/impostor_atlas.hpp"

namespace redgem::render_detail {

// One part of a mesh as the bake draws it: its vertices (on the card) and how its material
// colors and cuts it.
struct BakePart {
  const Mesh* mesh = nullptr;
  unsigned int picture = 0;  // its base color texture (raylib's white texel for none)
  std::array<float, render_math::kImpostorChannels> color{1.0f, 1.0f, 1.0f, 1.0f};
  float cutoff = 0.0f;          // texels less opaque are left out
  float base_color_set = 0.0f;  // the UV set its picture reads
};

// The bake's shader and where it takes its values.
struct BakeProgram {
  Shader shader{};
  int view = -1;
  int sphere = -1;
  int toward = -1;
  int cutoff = -1;
  int base_color_set = -1;
};
BakeProgram load_bake_program();
void release(BakeProgram& program);

// Every picture of `atlas`, of the parts within `sphere`. Whatever was bound to draw into is bound
// again after.
render_math::ImpostorPixels bake_impostor(const BakeProgram& program, const std::vector<BakePart>& parts,
                                          const render_math::ImpostorSphere& sphere,
                                          const render_math::ImpostorAtlas& atlas);

}  // namespace redgem::render_detail
