#pragma once

// How deep a leaf sits in its tree's crown, and how much of the sky's light it keeps for it (the
// environment's foliage_occlusion; the lit shader's crownShade, shaders/lit_crown.hpp). A real
// crown is dark in its heart and underneath, where other leaves hide the sky, and bright on its
// sunlit top shell. A leaf's place is read in the box round the mesh's leaves, in the mesh's own
// space, so every copy of a tree (placed or scattered, its mesh or its impostor) is shaded alike.

#include <string>
#include <vector>

#include "core/math.hpp"
#include "scene/scene_desc.hpp"

namespace redgem::render_math {

inline constexpr float kCrownDarkest = 0.2f;    // the sky's light a leaf at the crown's heart keeps, fully on
inline constexpr float kCrownUnderside = 0.4f;  // how open a leaf on the crown's underside is, of one on top
inline constexpr float kCrownSunShare = 0.3f;   // the share of the sky's darkening the sun's light takes too
// Of the crown's height: below its underside by this much, nothing is shaded (an impostor's trunk:
// the mesh's bark is not foliage).
inline constexpr float kCrownBelowFade = 0.1f;
inline constexpr float kCrownTiny = 1.0e-3f;  // meters: a crown's least half size
// A crown's half size each way is at least this share of its widest: a flat one (a fern's frond)
// is shaded across its face, and an impostor's depths, a little off, do not move it far.
inline constexpr float kCrownLeastShare = 0.25f;
// A crown is shaded only when it is at least this share as tall as it is wide: a patch of grass
// or ground cover, flat and wide, is no crown (its middle would darken).
inline constexpr float kCrownLeastHeight = 0.25f;

// The box round a mesh's parts that may be leaves (could_be_foliage), in its own space; the whole
// mesh's when none may be.
Bounds crown_box(const MeshDesc& mesh, const std::vector<MaterialDesc>& materials);
// The strength a material is shaded with: the environment's foliage_occlusion for foliage, none
// for everything else.
float crown_strength_of(const MaterialDesc& material, float foliage_occlusion);
// Whether leaves in `crown` are shaded by it: a box, tall enough (kCrownLeastHeight).
bool shaded_crown(const Bounds& crown);
// How far `crown` reaches from its middle each way, as leaves are placed in it (kCrownLeastShare);
// none for a crown that is not shaded (the lit shader then leaves its leaves alone).
Vec3 crown_reach(const Bounds& crown);
// Where `point` sits in `crown`: -1..1 from its middle each way (of its crown_reach).
Vec3 crown_point(const Bounds& crown, Vec3 point);
// How open to the sky a leaf at `point` (crown_point) is: 0 at the heart, 1 on the top shell.
float crown_openness(Vec3 point);
// The share of the sky's light a leaf at `point` keeps with `strength` (0 to 1).
float crown_shade(Vec3 point, float strength);
// The lit shader's constants for the above, as GLSL.
std::string crown_shade_constants();

}  // namespace redgem::render_math
