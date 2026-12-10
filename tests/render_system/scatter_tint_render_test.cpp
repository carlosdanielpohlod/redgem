// System test: a scattered copy's own tint (Scatter.place's tints:) darkens it on every way it is
// drawn: as its mesh, as a cut-out leaf with vertex colors lit through from behind, and far off as
// a lighter level of detail and as an impostor, each as much as a mesh of its look would be that
// far off (the air between adds light no tint takes away).
#include <doctest/doctest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

#include "render/frame_costs.hpp"
#include "render/render_config.hpp"
#include "render_system/render_stage.hpp"

using namespace redgem;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

constexpr Vec3 kCamera{0.0f, 1.0f, 0.0f};
constexpr float kNear = 6.0f;            // meters out: the copy drawn as its mesh
constexpr float kFar = 24.0f;            // meters out: past where its lighter level or impostor takes over
constexpr float kLevelFrom = 12.0f;      // meters out where the lighter level or the impostor takes over
constexpr float kFade = 2.0f;            // meters over which levels cross-fade
constexpr float kSize = 2.0f;            // meters across the copy
constexpr Vec3 kDark{0.1f, 0.1f, 0.1f};  // the copy's tint
constexpr float kMostLeft = 0.35f;       // the tinted copy's brightness, as a share of the untinted's, at most
constexpr float kFarMostLeft = 0.5f;     // ... far off, where the air adds its own light
constexpr float kSameShare = 0.05f;      // how far a far level's share may be from a far mesh's
constexpr int kDifferent = 24;           // a channel this far off the empty picture's: something drawn
constexpr int kClearly = 32;             // a channel this far over the others: the lighter level's color
constexpr std::size_t kSomePixels = 50;
constexpr int kSettleFrames = 8;  // frames the temporal smoothing and the impostor bake take to settle
constexpr int kMesh = 0;
constexpr int kLighterMesh = 1;  // green: what shows it is drawn
constexpr int kImpostorAtlas = 512;
constexpr std::size_t kSurfaces = static_cast<std::size_t>(GpuPass::Surfaces);
constexpr std::size_t kCornersPerTriangle = 3;
constexpr float kCenter = 0.5f;
constexpr Vec3 kToSunAhead{0.0f, 0.5f, -1.0f};  // beyond the leaf: its light comes through it to the eye
constexpr Vec3 kToSunBehind{0.3f, 1.0f, 1.0f};  // over the eye's shoulder: the copies' faces lit
constexpr std::uint8_t kLeafRed = 120;          // the leaf's vertex color
constexpr std::uint8_t kLeafGreen = 220;
constexpr std::uint8_t kLeafBlue = 90;
constexpr std::uint8_t kOpaque = 255;
constexpr std::size_t kCoordinates = 3;

// How a copy is drawn: near as its mesh or as a leaf; far as its lighter level, its impostor, or as
// a mesh of the same look as either, to compare with.
enum class Drawn { Mesh, Leaf, Lighter, Impostor, FarMesh, FarLighterLook };

bool drawn_far(Drawn drawn) { return drawn != Drawn::Mesh && drawn != Drawn::Leaf; }

MaterialDesc material_of(redgem::Color color) {
  MaterialDesc material;
  material.base_color = color;
  return material;
}

// A cut-out, two-sided leaf's material: drawn as foliage, light coming through it.
MaterialDesc leaf_material() {
  MaterialDesc material = material_of({1.0f, 1.0f, 1.0f, 1.0f});
  material.base_color_image = 0;
  material.alpha_mode = AlphaMode::Mask;
  material.double_sided = true;
  material.foliage = true;
  return material;
}

// A ball whose vertices are colored as a fern's leaves are.
MeshDesc colored_ball() {
  MeshDesc mesh = test::shape_mesh(PrimitiveShape::Sphere, kMesh);
  PrimitiveDesc& part = mesh.primitives[0];
  const std::size_t vertices = part.positions.size() / kCoordinates;
  for (std::size_t i = 0; i < vertices; ++i)
    part.colors.insert(part.colors.end(), {kLeafRed, kLeafGreen, kLeafBlue, kOpaque});
  return mesh;
}

NodeDesc sun_toward(Vec3 to_sun) {
  NodeDesc sun;
  sun.name = "Sun";
  sun.light = LightDesc{};
  sun.light->intensity = config::kDefaultSunIntensity / config::kSunStrengthScale;
  sun.local.rotation = quat_look_rotation(-normalize(to_sun), Vec3::up());
  return sun;
}

SceneDesc stage_scene(Drawn drawn) {
  SceneDesc desc;
  const bool leaf = drawn == Drawn::Leaf;
  desc.materials = {leaf ? leaf_material() : material_of({0.8f, 0.8f, 0.8f, 1.0f}),
                    material_of({0.2f, 0.8f, 0.2f, 1.0f})};
  if (leaf) desc.images = {test::solid_picture(::Color{kOpaque, kOpaque, kOpaque, kOpaque})};
  desc.meshes = {leaf ? colored_ball() : test::shape_mesh(PrimitiveShape::Sphere, kMesh),
                 test::shape_mesh(PrimitiveShape::Sphere, kLighterMesh)};
  NodeDesc camera = test::camera_at(kCamera);
  camera.local.rotation = quat_look_rotation({0.0f, 0.0f, -1.0f}, Vec3::up());
  desc.nodes = {camera, sun_toward(leaf ? kToSunAhead : kToSunBehind)};
  return desc;
}

// One copy, tinted `tint`, drawn as `drawn` says.
ScatterSet one_copy(Drawn drawn, Vec3 tint) {
  ScatterSet set;
  set.mesh = drawn == Drawn::FarLighterLook ? kLighterMesh : kMesh;
  set.fade = kFade;
  if (drawn == Drawn::Lighter) set.lods = {{kLighterMesh, kLevelFrom}};
  if (drawn == Drawn::Impostor) {
    set.impostor.from = kLevelFrom;
    set.impostor.atlas = kImpostorAtlas;
  }
  const float distance = drawn_far(drawn) ? kFar : kNear;
  set.places = {redgem::Transform{{0.0f, kCamera.y, -distance}, {}, Vec3::one() * kSize}};
  set.tints = {tint};
  return set;
}

// The picture, and the triangles its surfaces cost.
struct Frame {
  Picture picture;
  double triangles = 0.0;
};

Frame draw(Drawn drawn, bool with_copy, Vec3 tint, const std::string& name) {
  RenderStage stage;
  stage.set_clock(0.0);
  const SceneDesc desc = stage_scene(drawn);
  stage.upload(desc);
  Scene scene = Scene::from_desc(desc);
  if (with_copy) scene.scattered().add(one_copy(drawn, tint));
  for (int frame = 1; frame < kSettleFrames; ++frame) stage.draw(scene, name);
  stage.set_gpu_timing(true);
  Frame last{stage.draw(scene, name)};
  last.triangles = stage.gpu_timings().last.triangles[kSurfaces];
  return last;
}

int luma(::Color c) { return c.r + c.g + c.b; }

bool channel_differs(int a, int b) { return std::abs(a - b) > kDifferent; }

bool differs(::Color a, ::Color b) {
  return channel_differs(a.r, b.r) || channel_differs(a.g, b.g) || channel_differs(a.b, b.b);
}

bool green(::Color c) { return c.g > c.r + kClearly && c.g > c.b + kClearly; }

// The tinted copy's brightness as a share of the untinted one's, where the untinted one is drawn;
// and the untinted one's frame.
struct Tinted {
  float share = 1.0f;
  Frame plain;
};

Tinted tinted(Drawn drawn, const std::string& name) {
  const Picture empty = draw(drawn, false, Vec3::one(), name + "_empty").picture;
  Tinted result{1.0f, draw(drawn, true, Vec3::one(), name + "_plain")};
  const Picture dark = draw(drawn, true, kDark, name + "_tinted").picture;
  const Picture& plain = result.plain.picture;
  double plain_sum = 0.0;
  double dark_sum = 0.0;
  std::size_t pixels = 0;
  for (std::size_t i = 0; i < plain.pixels.size(); ++i) {
    if (!differs(plain.pixels[i], empty.pixels[i])) continue;
    plain_sum += luma(plain.pixels[i]);
    dark_sum += luma(dark.pixels[i]);
    ++pixels;
  }
  REQUIRE(pixels > kSomePixels);
  result.share = static_cast<float>(dark_sum / plain_sum);
  return result;
}

double ball_triangles() {
  return static_cast<double>(test::shape_mesh(PrimitiveShape::Sphere, kMesh).primitives.front().indices.size() /
                             kCornersPerTriangle);
}

}  // namespace

TEST_CASE("a scattered copy's tint darkens it drawn as its mesh") {
  CHECK(tinted(Drawn::Mesh, "scatter_tint_mesh").share < kMostLeft);
}

TEST_CASE("a scattered copy's tint darkens a cut-out leaf with vertex colors, the light through it too") {
  CHECK(tinted(Drawn::Leaf, "scatter_tint_leaf").share < kMostLeft);
}

TEST_CASE("a scattered copy's tint darkens its lighter level as much as a mesh of its look that far off") {
  const Tinted lighter = tinted(Drawn::Lighter, "scatter_tint_lighter");
  REQUIRE(green(lighter.plain.picture.at(kCenter, kCenter)));  // (the lighter level is what is drawn)
  const float mesh = tinted(Drawn::FarLighterLook, "scatter_tint_far_lighter_look").share;
  REQUIRE(mesh < kFarMostLeft);
  CHECK(std::abs(lighter.share - mesh) < kSameShare);
}

TEST_CASE("a scattered copy's tint darkens its impostor as much as its mesh that far off") {
  const Tinted impostor = tinted(Drawn::Impostor, "scatter_tint_impostor");
  REQUIRE(impostor.plain.triangles < ball_triangles());  // (the impostor is what is drawn)
  const float mesh = tinted(Drawn::FarMesh, "scatter_tint_far_mesh").share;
  REQUIRE(mesh < kFarMostLeft);
  CHECK(std::abs(impostor.share - mesh) < kSameShare);
}
