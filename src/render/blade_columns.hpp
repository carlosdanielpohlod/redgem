#pragma once

// Where the blades of a grass picture run: the columns of its pixels holding a long, unbroken run
// of solid texels, each a blade standing up the picture. Grass blades shaped by the graphics card
// (render/shaders/grass_blades.hpp) each take one of them, so every blade shows a blade of the
// material's own picture, its colors and their changes along it. Pure: no window needed.

#include <cstddef>
#include <cstdint>
#include <vector>

#include "scene/blade_look.hpp"

namespace redgem::render_math {

inline constexpr int kMostBladeColumns = 32;
static_assert(kMostCellLooks <= kMostBladeColumns, "a card mesh's cells are held where a blade mesh's columns are");
inline constexpr std::size_t kFloatsPerBladeColumn = 3;  // u, v at the tip, v at the root
static_assert(kFloatsPerCellLook == kFloatsPerBladeColumn, "a cell's look takes a column's place");
// The least alpha a texel of a blade has, and the least share of the picture's height a run of
// them must cover to be a blade.
inline constexpr std::uint8_t kSolidAlpha = 128;
inline constexpr float kLeastBladeRun = 0.12f;

// One blade of a picture: its column (u, at the middle of its texels) and where it starts at the
// top (v_tip) and ends at the bottom (v_root), as texture coordinates (v down the picture).
struct BladeColumn {
  float u = 0.0f;
  float v_tip = 0.0f;
  float v_root = 1.0f;
};

// The blades of a picture of `width` x `height` RGBA bytes, its rows top first: each column's
// longest solid run, when it is long enough, at most kMostBladeColumns of them spread evenly over
// all there are. A picture with none (or no alpha worth the name) gives one column, all of it.
std::vector<BladeColumn> blade_columns(const std::uint8_t* rgba, int width, int height);

// The columns as the shader takes them: u, v at the tip and v at the root, one after the other.
std::vector<float> column_floats(const std::vector<BladeColumn>& columns);

}  // namespace redgem::render_math
