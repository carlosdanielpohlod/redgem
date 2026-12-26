#include "scene/scene_desc.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>

#include "scene/scene_config.hpp"

namespace redgem {
namespace {

constexpr std::size_t kColorImages = 3;  // base color, glow, reflection tint

bool whole_triangles_of(const std::vector<std::uint32_t>& indices, std::size_t vertex_count) {
  if (indices.size() % config::kVerticesPerTriangle != 0) return false;
  return std::all_of(indices.begin(), indices.end(),
                     [vertex_count](std::uint32_t index) { return index < vertex_count; });
}

}  // namespace

std::size_t release_picture_files(std::vector<ImageData>& images, std::size_t count) {
  std::size_t freed = 0;
  for (std::size_t i = 0; i < std::min(count, images.size()); ++i) {
    freed += images[i].encoded.capacity();
    std::vector<std::uint8_t>().swap(images[i].encoded);
    images[i].ktx2_transcoder.reset();  // it reads the bytes just let go
    images[i].released = true;
  }
  return freed;
}

std::string primitive_shape_problem(const PrimitiveDesc& primitive) {
  const std::size_t vertex_count = primitive.positions.size() / config::kFloatsPerPosition;
  if (vertex_count == 0) return "primitive has no vertices";
  const bool whole_vertices = primitive.positions.size() % config::kFloatsPerPosition == 0 &&
                              primitive.normals.size() == primitive.positions.size();
  if (!whole_vertices) return "primitive has vertices without a whole position and normal";
  if (!whole_triangles_of(primitive.indices, vertex_count)) return "primitive has invalid triangle indices";
  return {};
}

namespace {

// The pictures a material reads as sRGB colors: its base color, its glow and its reflection's tint.
std::array<int, kColorImages> color_images(const MaterialDesc& material) {
  return {material.base_color_image, material.emissive_image, material.specular.color_image};
}

bool shows_as_color(const MaterialDesc& material, int image) {
  const std::array<int, kColorImages> colors = color_images(material);
  return std::find(colors.begin(), colors.end(), image) != colors.end();
}

// Whether a material shows a picture as the colors of its cut-out: its base color, cut by its alpha.
bool cuts_out(const MaterialDesc& material, int image) {
  return material.alpha_mode == AlphaMode::Mask && material.base_color_image == image;
}

// How one material reads a picture.
PictureUse use_by(const MaterialDesc& material, int image) {
  if (cuts_out(material, image)) return PictureUse::CutOutColor;
  return shows_as_color(material, image) ? PictureUse::Color : PictureUse::Data;
}

// How a picture read both ways is read: a cut-out's colors only when every material showing it as
// a color cuts it out (one drawing it whole needs its plain colors), as numbers only when none
// shows it as a color.
PictureUse joined(PictureUse a, PictureUse b) {
  if (a == PictureUse::Data) return b;
  if (b == PictureUse::Data) return a;
  return a == b ? a : PictureUse::Color;
}

}  // namespace

PictureUse picture_use(const std::vector<MaterialDesc>& materials, int image) {
  PictureUse use = PictureUse::Data;
  for (const MaterialDesc& material : materials) use = joined(use, use_by(material, image));
  return use;
}

std::vector<PictureUse> picture_uses(const std::vector<MaterialDesc>& materials, std::size_t images) {
  std::vector<PictureUse> uses(images, PictureUse::Data);
  for (const MaterialDesc& material : materials) {
    for (const int image : color_images(material)) {
      if (!is_index_of(image, images)) continue;
      PictureUse& use = uses[static_cast<std::size_t>(image)];
      use = joined(use, use_by(material, image));
    }
  }
  return uses;
}

bool picture_shown(const std::vector<MaterialDesc>& materials, int image) {
  if (image == kNoIndex) return false;
  for (const MaterialDesc& material : materials) {
    // The same slots material_images renumbers, read instead of written.
    const ClearcoatDesc& coat = material.clearcoat;
    const int shown[] = {material.base_color_image,      material.metallic_roughness_image,
                         material.normal_image,          material.occlusion_image,
                         material.emissive_image,        coat.factor_image,
                         coat.roughness_image,           coat.normal_image,
                         material.specular.factor_image, material.specular.color_image,
                         material.skin_mask_image,       material.translucency_image};
    if (std::find(std::begin(shown), std::end(shown), image) != std::end(shown)) return true;
  }
  return false;
}

std::array<int*, kMaterialImages> material_images(MaterialDesc& material) {
  ClearcoatDesc& coat = material.clearcoat;
  return {&material.base_color_image,      &material.metallic_roughness_image,
          &material.normal_image,          &material.occlusion_image,
          &material.emissive_image,        &coat.factor_image,
          &coat.roughness_image,           &coat.normal_image,
          &material.specular.factor_image, &material.specular.color_image,
          &material.skin_mask_image,       &material.translucency_image};
}

bool reads_second_uv_set(const MaterialDesc& material) {
  const UvSets& sets = material.uv_sets;
  const int slots[] = {sets.base_color, sets.metallic_roughness, sets.normal, sets.occlusion, sets.emissive};
  return std::find(std::begin(slots), std::end(slots), kSecondUvSet) != std::end(slots);
}

bool fits_primitive(const MorphTarget& target, const PrimitiveDesc& primitive) {
  const bool turns_normals_alike = target.normals.empty() || target.normals.size() == primitive.positions.size();
  const bool turns_tangents_alike = target.tangents.empty() || target.tangents.size() == primitive.positions.size();
  return target.positions.size() == primitive.positions.size() && turns_normals_alike && turns_tangents_alike;
}

void keep_joints_within(PrimitiveDesc& primitive, std::size_t joints) {
  for (std::uint16_t& joint : primitive.joints) {
    if (joint >= joints) joint = 0;
  }
}

float maximum_spot_inner_cone(float outer) {
  // The degree pair was checked before conversion. Allow the last rounding step of a float.
  return std::nextafter(outer - kMinSpotConeGap, outer);
}

float minimum_spot_outer_cone(float inner) {
  const float sum = std::min(inner + kMinSpotConeGap, kMaxSpotOuterCone);
  return maximum_spot_inner_cone(sum) < inner ? std::nextafter(sum, kMaxSpotOuterCone) : sum;
}

void sanitize_spot_cones(LightDesc& light) {
  if (!is_spot_light(light)) return;
  const bool outer_valid = std::isfinite(light.outer_cone) && light.outer_cone > kSpotConeAxis;
  light.outer_cone =
      outer_valid ? std::clamp(light.outer_cone, kMinSpotConeGap, kMaxSpotOuterCone) : kDefaultSpotOuterCone;
  const float max_inner = maximum_spot_inner_cone(light.outer_cone);
  light.inner_cone =
      std::isfinite(light.inner_cone) ? std::clamp(light.inner_cone, kSpotConeAxis, max_inner) : kSpotConeAxis;
}

namespace {
bool is_valid_cone_pair(double inner, double outer) {
  // Decimal input and Ruby's boxed floats can lose a few low bits.
  constexpr double kRoundoff = 4.0 * std::numeric_limits<double>::epsilon() * kMaxSpotConeDegrees;
  const double minimum = inner + kMinSpotConeGapDegrees - kRoundoff;
  return inner >= 0.0 && outer >= minimum && outer <= kMaxSpotConeDegrees;
}

constexpr double kConeStepsPerDegree = 10'000;
constexpr double kConeGapSteps = kMinSpotConeGapDegrees * kConeStepsPerDegree;

double cone_degree_steps(float radians) { return std::round(radians / kSpotRadiansPerDegree * kConeStepsPerDegree); }
}  // namespace

bool set_spot_cone_degrees(LightDesc& light, double inner, double outer) {
  if (!is_spot_light(light) || !is_valid_cone_pair(inner, outer)) return false;
  light.inner_cone = static_cast<float>(inner * kSpotRadiansPerDegree);
  light.outer_cone = static_cast<float>(outer * kSpotRadiansPerDegree);
  sanitize_spot_cones(light);
  return true;
}

SpotConeDegrees spot_cone_degrees(const LightDesc& light) {
  const double outer = cone_degree_steps(light.outer_cone);
  const double inner = std::min(cone_degree_steps(light.inner_cone), outer - kConeGapSteps);
  return {inner / kConeStepsPerDegree, outer / kConeStepsPerDegree};
}

void Bounds::include(Vec3 point) {
  if (!valid) {
    min = max = point;
    valid = true;
    return;
  }
  min = {std::min(min.x, point.x), std::min(min.y, point.y), std::min(min.z, point.z)};
  max = {std::max(max.x, point.x), std::max(max.y, point.y), std::max(max.z, point.z)};
}

int SceneDesc::find_node(const std::string& name) const {
  for (std::size_t i = 0; i < nodes.size(); ++i) {
    if (nodes[i].name == name) return static_cast<int>(i);
  }
  return kNoIndex;
}

}  // namespace redgem
