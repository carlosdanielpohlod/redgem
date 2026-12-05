// Levels of detail made as a scene loads (scene/auto_lods.hpp): an object, and scattered copies
// of it, are drawn with the full mesh up close and with a lighter level farther off, and the
// lighter level looks like the mesh it stands in for.
#include <doctest/doctest.h>

#include <cmath>
#include <cstdlib>
#include <string>

#include "detail_meshes.hpp"
#include "render_system/render_stage.hpp"
#include "scene/auto_lods.hpp"
#include "scene/props.hpp"
#include "scene/scene_config.hpp"

using namespace redgem;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

constexpr int kRings = 48;  // the sphere's 9216 triangles
constexpr float kRadius = 1.0f;
constexpr int kFullMaterial = 0;
constexpr int kLevelMaterial = 1;
constexpr float kGlow = 2.0f;
constexpr Vec3 kCamera{0.0f, 0.0f, 0.0f};
constexpr Vec3 kAway{0.0f, 0.0f, -1.0f};  // where the sphere is put, from the camera
constexpr float kNearShare = 0.5f;        // of the first switch's distance: the full mesh alone
constexpr float kCenter = 0.5f;
constexpr int kClearly = 32;
// Drawn in place of the full mesh, a level may change this share of the pixels the sphere covers.
constexpr float kMostChanged = 0.03f;
// ... and each channel of a pixel by this much on average over the picture.
constexpr float kMostMeanChange = 1.0f;

bool over(int channel, int other, int another) { return channel > other + kClearly && channel > another + kClearly; }
bool red(::Color c) { return over(c.r, c.g, c.b); }
bool green(::Color c) { return over(c.g, c.r, c.b); }

float tan_half_fov() { return std::tan(degrees_to_radians(config::kDefaultFovYDegrees) * kHalf); }

// The sphere's scene with its levels made, each level drawn green when `marked` (red otherwise,
// as the full mesh is), the sphere `distance` meters in front of the camera.
SceneDesc sphere_scene(float distance, bool levels, bool marked) {
  SceneDesc desc;
  desc.materials = {test::glowing_material({1.0f, 0.0f, 0.0f, 1.0f}, kGlow),
                    test::glowing_material({0.0f, 1.0f, 0.0f, 1.0f}, kGlow)};
  desc.meshes = {test::sphere_mesh(kRings, kRadius, kFullMaterial)};
  NodeDesc sphere;
  sphere.name = "Sphere";
  sphere.mesh = 0;
  sphere.local.position = kAway * distance;
  desc.nodes = {sphere, test::camera_at(kCamera)};
  desc.nodes.back().local.rotation = quat_look_rotation(kAway, Vec3::up());
  if (levels) auto_lods::add_levels(desc, {});
  for (std::size_t mesh = 1; marked && mesh < desc.meshes.size(); ++mesh) {
    for (PrimitiveDesc& part : desc.meshes[mesh].primitives) part.material = kLevelMaterial;
  }
  return desc;
}

// How far the sphere is when its size on screen is `size`.
float distance_at(double size) { return kRadius * std::sqrt(3.0f) / (static_cast<float>(size) * tan_half_fov()); }

// The middle of the first lighter level's distances, clear of both its cross-fades.
float first_level_middle() {
  const SceneDesc desc = sphere_scene(1.0f, true, false);
  const NodeDesc& level = desc.nodes[static_cast<std::size_t>(desc.nodes.front().children.front())];
  const float from = distance_at(get_number(level.props, props::kScreenSizeTo).value_or(1.0));
  const float to = distance_at(get_number(level.props, props::kScreenSizeFrom).value_or(0.0));
  return std::isfinite(to) ? (from + to) * kHalf : from * kTwo;
}

Picture draw_sphere(RenderStage& stage, float distance, bool levels, bool marked, const std::string& name) {
  const SceneDesc desc = sphere_scene(distance, levels, marked);
  stage.upload(desc);
  return stage.draw(Scene::from_desc(desc), name);
}

}  // namespace

TEST_CASE("a loaded mesh's levels draw the full mesh up close and a lighter one farther off") {
  RenderStage stage;
  const float middle = first_level_middle();
  const Picture near = draw_sphere(stage, middle * kNearShare, true, true, "auto_lod_near");
  CHECK(red(near.at(kCenter, kCenter)));
  CHECK(near.find(green).count == 0);
  const Picture far = draw_sphere(stage, middle, true, true, "auto_lod_far");
  CHECK(green(far.at(kCenter, kCenter)));
  CHECK(far.find(red).count == 0);
}

TEST_CASE("a lighter level drawn where it takes over looks like the full mesh") {
  RenderStage stage;
  const float middle = first_level_middle();
  const Picture full = draw_sphere(stage, middle, false, false, "auto_lod_full");
  const Picture level = draw_sphere(stage, middle, true, false, "auto_lod_level");
  REQUIRE(full.pixels.size() == level.pixels.size());
  const auto covered = static_cast<float>(full.find(red).count);
  REQUIRE(covered > 0.0f);
  std::size_t changed = 0;
  float change = 0.0f;
  for (std::size_t at = 0; at < full.pixels.size(); ++at) {
    const int difference = std::abs(full.pixels[at].r - level.pixels[at].r);
    change += static_cast<float>(difference);
    if (difference > kClearly) ++changed;
  }
  CHECK(static_cast<float>(changed) <= covered * kMostChanged);
  CHECK(change / static_cast<float>(full.pixels.size()) <= kMostMeanChange);
}

TEST_CASE("scattered copies of a template are drawn with its levels too") {
  RenderStage stage;
  const float middle = first_level_middle();
  SceneDesc desc = sphere_scene(middle, true, true);
  desc.nodes.front().props[props::kPrefab] = true;  // the template: not drawn itself
  stage.upload(desc);
  Scene scene = Scene::from_desc(desc);
  ScatterSet set;
  set.mesh = 0;
  set.details = scatter_details(scene, scene.at(0));
  REQUIRE_FALSE(set.details.empty());
  set.places = {redgem::Transform{kAway * middle, {}, Vec3::one()}};
  scene.scattered().add(set);
  const Picture far = stage.draw(scene, "auto_lod_scattered");
  CHECK(green(far.at(kCenter, kCenter)));
  CHECK(far.find(red).count == 0);
}
