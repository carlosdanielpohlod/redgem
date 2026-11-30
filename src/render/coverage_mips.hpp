#pragma once

// Cut-out pictures (leaves, grass, fences: a material whose alpha mode is Mask) keep their coverage
// in their smaller copies. A smaller copy averages its texels' alpha, so a thin blade's texels fall
// under the cutoff and far foliage thins out to nothing. Here each smaller copy's alpha is scaled so
// that as large a share of its texels passes the cutoff as of the full picture's.
// No graphics card needed, so it can be tested.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "scene/scene_desc.hpp"

namespace redgem::render_math {

// The cutoff a picture is tested against when it is a cut-out's; nothing when it is no cut-out's.
using AlphaCutoff = std::optional<float>;

// The cutoff the scene's picture `image` is drawn with: the lowest of the cut-out materials whose
// base color it is (it keeps the most of itself for them all); nothing when none is a cut-out.
AlphaCutoff cutoff_of_picture(const std::vector<MaterialDesc>& materials, std::size_t image);

// The share of `texels` RGBA8 texels whose alpha passes `cutoff` (alpha at least the cutoff).
double share_passing(const std::uint8_t* rgba, std::size_t texels, float cutoff);

// A mip chain of RGBA8 levels one after the other (the full picture first, each next one half as
// wide and high, at least 1), `levels` of them: each smaller level's alpha scaled (never past
// opaque) so its share passing `cutoff` is the full picture's.
void keep_alpha_coverage(std::uint8_t* chain, int width, int height, int levels, float cutoff);

}  // namespace redgem::render_math
