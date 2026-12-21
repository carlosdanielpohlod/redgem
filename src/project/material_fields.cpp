#include "project/material_fields.hpp"

#include <algorithm>
#include <array>
#include <optional>
#include <stdexcept>

#include "project/closest_words.hpp"
#include "project/scene_text.hpp"
#include "scene/property.hpp"

namespace redgem::tools {
namespace {

using nlohmann::json;

constexpr float kNone = 0.0f;
constexpr float kWhole = 1.0f;
constexpr float kBrightestGlow = 1000.0f;   // as Material.set_emission takes it
constexpr float kStrongestNormal = 100.0f;  // as a terrain layer's normal_scale is capped
// Water's ranges, as the scene file's custom properties are held to them (docs/levels.md, Water
// surfaces): wave_height, wave_speed, each absorption and foam_width to 10, wavelength 0.05 to
// 1000 meters, refraction to 0.1, whitecaps to 1.
constexpr float kMostWater = 10.0f;
constexpr float kShortestWavelength = 0.05f;
constexpr float kLongestWavelength = 1000.0f;
constexpr float kMostRefraction = 0.1f;
constexpr int kDecimals = 3;
constexpr std::size_t kRgb = 3;
constexpr std::size_t kRgba = 4;
constexpr std::size_t kRed = 0, kGreen = 1, kBlue = 2, kAlpha = 3;
constexpr std::size_t kNearestNames = 3;
constexpr const char* kOpaque = "opaque";
constexpr const char* kMask = "mask";
constexpr const char* kBlend = "blend";

struct Range {
  float least;
  float most;
};
constexpr Range kUnit{kNone, kWhole};
constexpr Range kWaterRange{kNone, kMostWater};
constexpr Range kWavelengthRange{kShortestWavelength, kLongestWavelength};

std::string range_text(Range range) {
  return number_text(range.least, kDecimals) + " to " + number_text(range.most, kDecimals);
}

bool within(double number, Range range) { return number >= range.least && number <= range.most; }

float number_in(const std::string& key, const json& value, Range range) {
  if (value.is_number() && within(value.get<double>(), range)) return value.get<float>();
  throw std::invalid_argument(key + " takes a number from " + range_text(range) + ", not " + value.dump());
}

bool flag(const std::string& key, const json& value) {
  if (value.is_boolean()) return value.get<bool>();
  throw std::invalid_argument(key + " takes true or false, not " + value.dump());
}

// "#rrggbb" in sRGB, as color pickers show it, read as the linear color it is.
std::optional<Vec3> hex_of(const json& value) {
  return value.is_string() ? parse_hex_color(value.get<std::string>()) : std::nullopt;
}

bool is_channel_list(const json& value) { return value.is_array() && (value.size() == kRgb || value.size() == kRgba); }

Color color_from_list(const std::string& key, const json& value, float alpha) {
  std::array<float, kRgba> channels{kNone, kNone, kNone, alpha};
  for (std::size_t at = 0; at < value.size(); ++at) channels[at] = number_in(key, value[at], kUnit);
  return {channels[kRed], channels[kGreen], channels[kBlue], channels[kAlpha]};
}

void set_base_color(MaterialDesc& material, const json& value) {
  constexpr const char* kKey = "base_color";
  if (const auto hex = hex_of(value)) {
    material.base_color = {hex->x, hex->y, hex->z, material.base_color.a};
    return;
  }
  if (!is_channel_list(value))
    throw std::invalid_argument(std::string(kKey) +
                                " takes \"#rrggbb\" or [r, g, b] or [r, g, b, a] from 0 to 1, not " + value.dump());
  material.base_color = color_from_list(kKey, value, material.base_color.a);
}

// How strongly it glows (its brightest channel) and in what color.
float glow_strength(const MaterialDesc& material) {
  return std::max({material.emissive.x, material.emissive.y, material.emissive.z});
}

Vec3 glow_color(const MaterialDesc& material) {
  const float strength = glow_strength(material);
  return strength > kNone ? material.emissive / strength : Vec3::zero();
}

void set_emission(MaterialDesc& material, const json& value) {
  const auto hex = hex_of(value);
  if (!hex) throw std::invalid_argument("emission takes \"#rrggbb\" as color pickers show it, not " + value.dump());
  const float strength = glow_strength(material);
  material.emissive = *hex * (strength > kNone ? strength : kWhole);
}

void set_emission_strength(MaterialDesc& material, const json& value) {
  const float strength = number_in("emission_strength", value, {kNone, kBrightestGlow});
  const bool has_color = glow_strength(material) > kNone;
  if (!has_color && strength > kNone)
    throw std::invalid_argument("emission_strength needs a color to glow in: give emission too, as \"#ffffff\"");
  material.emissive = glow_color(material) * strength;
}

std::optional<AlphaMode> alpha_mode_named(const json& value) {
  const std::string mode = value.is_string() ? value.get<std::string>() : std::string();
  if (mode == kOpaque) return AlphaMode::Opaque;
  if (mode == kMask) return AlphaMode::Mask;
  if (mode == kBlend) return AlphaMode::Blend;
  return std::nullopt;
}

void set_alpha_mode(MaterialDesc& material, const json& value) {
  const auto mode = alpha_mode_named(value);
  if (!mode) throw std::invalid_argument("alpha_mode is opaque, mask or blend, not " + value.dump());
  material.alpha_mode = *mode;
}

std::string alpha_mode_text(AlphaMode mode) {
  if (mode == AlphaMode::Mask) return kMask;
  return mode == AlphaMode::Blend ? kBlend : kOpaque;
}

constexpr std::size_t kLongestName = 128;

bool fits_as_name(const json& value) {
  if (!value.is_string()) return false;
  const std::string& name = value.get_ref<const std::string&>();
  return !name.empty() && name.size() <= kLongestName;
}

std::string name_of(const json& value) {
  if (!fits_as_name(value))
    throw std::invalid_argument("name takes a text of 1 to " + std::to_string(kLongestName) + " characters, not " +
                                value.dump());
  return value.get<std::string>();
}

std::string unit_text(float number) { return number_text(number, kDecimals); }

std::string flag_text(bool value) { return value ? "true" : "false"; }

// One field: its name, how a value is set, and how it shows.
struct Field {
  const char* key;
  void (*set)(MaterialDesc&, const json&);
  std::string (*show)(const MaterialDesc&);
};

constexpr std::size_t kFieldCount = 25;
constexpr std::array<Field, kFieldCount> kFields = {{
    {"name", [](MaterialDesc& m, const json& v) { m.name = name_of(v); },
     [](const MaterialDesc& m) { return property_text(PropertyValue{m.name}); }},
    {"base_color", set_base_color,
     [](const MaterialDesc& m) { return hex_color({m.base_color.r, m.base_color.g, m.base_color.b}); }},
    {"opacity", [](MaterialDesc& m, const json& v) { m.base_color.a = number_in("opacity", v, kUnit); },
     [](const MaterialDesc& m) { return unit_text(m.base_color.a); }},
    {"metallic", [](MaterialDesc& m, const json& v) { m.metallic = number_in("metallic", v, kUnit); },
     [](const MaterialDesc& m) { return unit_text(m.metallic); }},
    {"roughness", [](MaterialDesc& m, const json& v) { m.roughness = number_in("roughness", v, kUnit); },
     [](const MaterialDesc& m) { return unit_text(m.roughness); }},
    {"emission", set_emission, [](const MaterialDesc& m) { return hex_color(glow_color(m)); }},
    {"emission_strength", set_emission_strength, [](const MaterialDesc& m) { return unit_text(glow_strength(m)); }},
    {"alpha_mode", set_alpha_mode, [](const MaterialDesc& m) { return alpha_mode_text(m.alpha_mode); }},
    {"alpha_cutoff", [](MaterialDesc& m, const json& v) { m.alpha_cutoff = number_in("alpha_cutoff", v, kUnit); },
     [](const MaterialDesc& m) { return unit_text(m.alpha_cutoff); }},
    {"dithered", [](MaterialDesc& m, const json& v) { m.dithered = flag("dithered", v); },
     [](const MaterialDesc& m) { return flag_text(m.dithered); }},
    {"double_sided", [](MaterialDesc& m, const json& v) { m.double_sided = flag("double_sided", v); },
     [](const MaterialDesc& m) { return flag_text(m.double_sided); }},
    {"clearcoat", [](MaterialDesc& m, const json& v) { m.clearcoat.factor = number_in("clearcoat", v, kUnit); },
     [](const MaterialDesc& m) { return unit_text(m.clearcoat.factor); }},
    {"clearcoat_roughness",
     [](MaterialDesc& m, const json& v) { m.clearcoat.roughness = number_in("clearcoat_roughness", v, kUnit); },
     [](const MaterialDesc& m) { return unit_text(m.clearcoat.roughness); }},
    {"normal_scale",
     [](MaterialDesc& m, const json& v) { m.normal_scale = number_in("normal_scale", v, {kNone, kStrongestNormal}); },
     [](const MaterialDesc& m) { return unit_text(m.normal_scale); }},
    {"occlusion_strength",
     [](MaterialDesc& m, const json& v) { m.occlusion_strength = number_in("occlusion_strength", v, kUnit); },
     [](const MaterialDesc& m) { return unit_text(m.occlusion_strength); }},
    {"water", [](MaterialDesc& m, const json& v) { m.water.enabled = flag("water", v); },
     [](const MaterialDesc& m) { return flag_text(m.water.enabled); }},
    {"wave_height",
     [](MaterialDesc& m, const json& v) { m.water.wave_height = number_in("wave_height", v, kWaterRange); },
     [](const MaterialDesc& m) { return unit_text(m.water.wave_height); }},
    {"wavelength",
     [](MaterialDesc& m, const json& v) { m.water.wavelength = number_in("wavelength", v, kWavelengthRange); },
     [](const MaterialDesc& m) { return unit_text(m.water.wavelength); }},
    {"wave_speed", [](MaterialDesc& m, const json& v) { m.water.speed = number_in("wave_speed", v, kWaterRange); },
     [](const MaterialDesc& m) { return unit_text(m.water.speed); }},
    {"absorption_red",
     [](MaterialDesc& m, const json& v) { m.water.absorption.x = number_in("absorption_red", v, kWaterRange); },
     [](const MaterialDesc& m) { return unit_text(m.water.absorption.x); }},
    {"absorption_green",
     [](MaterialDesc& m, const json& v) { m.water.absorption.y = number_in("absorption_green", v, kWaterRange); },
     [](const MaterialDesc& m) { return unit_text(m.water.absorption.y); }},
    {"absorption_blue",
     [](MaterialDesc& m, const json& v) { m.water.absorption.z = number_in("absorption_blue", v, kWaterRange); },
     [](const MaterialDesc& m) { return unit_text(m.water.absorption.z); }},
    {"foam_width", [](MaterialDesc& m, const json& v) { m.water.foam_width = number_in("foam_width", v, kWaterRange); },
     [](const MaterialDesc& m) { return unit_text(m.water.foam_width); }},
    {"refraction",
     [](MaterialDesc& m, const json& v) { m.water.refraction = number_in("refraction", v, {kNone, kMostRefraction}); },
     [](const MaterialDesc& m) { return unit_text(m.water.refraction); }},
    {"whitecaps",
     [](MaterialDesc& m, const json& v) { m.water.whitecaps = number_in("whitecaps", v, {kNone, kWhole}); },
     [](const MaterialDesc& m) { return unit_text(m.water.whitecaps); }},
}};

const std::array<Field, kFieldCount>& fields() { return kFields; }

const Field& field_named(const std::string& key) {
  const auto& all = fields();
  const auto found = std::find_if(all.begin(), all.end(), [&key](const Field& field) { return field.key == key; });
  if (found != all.end()) return *found;
  const auto near = closest_words(key, material_field_names(), kNearestNames);
  const std::string hint = near.empty() ? "; list shows them" : "; did you mean " + joined(near) + "?";
  throw std::invalid_argument("a material has no field " + key + hint);
}

}  // namespace

void set_material_field(MaterialDesc& material, const std::string& key, const json& value) {
  MaterialDesc changed = material;
  field_named(key).set(changed, value);
  material = changed;
}

std::vector<std::string> material_field_names() {
  std::vector<std::string> names;
  for (const Field& field : fields()) names.emplace_back(field.key);
  return names;
}

std::vector<std::string> material_field_lines(const MaterialDesc& material) {
  std::vector<std::string> lines;
  for (const Field& field : fields()) lines.push_back(std::string(field.key) + " = " + field.show(material));
  return lines;
}

}  // namespace redgem::tools
