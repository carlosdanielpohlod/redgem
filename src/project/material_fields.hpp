#pragma once

// A material's fields as MCP's `material` tool reads and sets them: each by its name, checked
// against its kind and range before anything changes (docs: mcp.md, Materials).
//
//   name                 the material's name (scripts find it by it: Material.set_emission)
//   base_color           "#rrggbb" as color pickers show it, or [r, g, b] or [r, g, b, a] linear 0..1
//   opacity              the base color's alpha, 0..1 (drawn as such when alpha_mode is blend or mask)
//   metallic, roughness  0..1
//   emission             "#rrggbb": the color it glows; emission_strength 0..1000 (0: none)
//   alpha_mode           opaque, mask or blend; alpha_cutoff 0..1 (mask)
//   dithered             true or false: a blended material's texels left out by a fine pattern of
//                        their alpha instead of mixed with what is behind (hair cards, fur; the
//                        material's custom property transparency = "dithered", for blend only)
//   double_sided         true or false
//   clearcoat            the coat's weight, 0..1; clearcoat_roughness 0..1
//   normal_scale         how strongly the normal picture bumps the surface, 0..100 (1: as drawn;
//                        glTF's normalTexture scale, kept only with a picture in the normal slot)
//   occlusion_strength   how strongly the occlusion picture darkens it, 0..1 (glTF's
//                        occlusionTexture strength, kept only with a picture in the occlusion slot)
//   water                true or false: drawn as a water surface (the material's custom property
//                        water); wave_height 0..10, wavelength 0.05..1000, wave_speed 0..10,
//                        absorption_red/green/blue 0..10, foam_width 0..10, refraction 0..0.1 and
//                        whitecaps 0..1
//                        tune it, as the scene file's custom properties of those names do

#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "scene/scene_desc.hpp"

namespace redgem::tools {

// Sets `value` as the field `key` of `material`. A wrong key or value throws
// std::invalid_argument saying what to change, leaving the material as it was.
void set_material_field(MaterialDesc& material, const std::string& key, const nlohmann::json& value);

// The fields, in the order the tool lists them.
std::vector<std::string> material_field_names();

// Each field as the tool shows it, "base_color = #6b4a30", in that order.
std::vector<std::string> material_field_lines(const MaterialDesc& material);

}  // namespace redgem::tools
