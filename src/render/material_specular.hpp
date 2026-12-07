#pragma once

// How strongly, and in what color, a material's dielectric part reflects (KHR_materials_specular
// and KHR_materials_ior), as the lit shader takes it. No window and no graphics card needed, so it
// can be tested.
//   - Head-on it reflects ((ior - 1) / (ior + 1))^2 of the light, tinted by its specular color
//     (and the color's map: the shader multiplies that in, then keeps each channel at most 1).
//   - The specular factor (and its map) scales all it reflects, at grazing angles too: 0 makes a
//     leaf or a cloth that shows no sheen at all.
// Metals reflect by their base color and ignore both, as glTF says.

#include "core/math.hpp"
#include "scene/scene_desc.hpp"

namespace redgem::render_math {

inline constexpr float kVacuumIor = 1.0f;  // reflects nothing head-on: the least index a surface has

// What a dielectric reflects head-on before its specular color map, per channel.
// (glTF's index 0 reflects all of it; any other under 1 is taken as 1, and none as glTF's 1.5.)
Vec3 dielectric_f0(const SpecularDesc& specular);
// How strongly the dielectric reflects at all: its specular factor, kept within 0 to 1.
float specular_weight(const SpecularDesc& specular);

}  // namespace redgem::render_math
