// System test: a crown's leaves darken toward its heart and its underside (the environment's
// foliage_occlusion), lit only by the sky. A small test tree holds five cut-out leaves facing the
// camera, at its crown's top, middle, bottom and sides, so each is seen whole: with the strength
// on, the middle and bottom leaves are darker than the top one, drawn as a placed object, as a
// scattered copy and as its impostor alike; off, every leaf is lit the same, as before.
#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>

#include "render/frame_costs.hpp"
#include "render_system/render_stage.hpp"
#include "scene/impostor.hpp"
#include "scene/props.hpp"

using namespace redgem;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

// --- The tree ---------------------------------------------------------------------------------

constexpr int kLeafMaterial = 0;
constexpr int kBarkMaterial = 1;
constexpr Vec3 kCrown{0.0f, 3.0f, 0.0f};  // the crown's middle, meters over the ground
constexpr float kCrownReach = 1.5f;       // meters from its middle to the outer leaves' middles
constexpr float kLeafHalf = 0.3f;         // meters from a leaf's middle to its edges
constexpr float kTrunkHalfWidth = 0.1f;   // meters
constexpr float kTrunkTop = 1.2f;         // meters: up to the crown's underside
constexpr std::size_t kCoordinates = 3;
constexpr std::uint8_t kOpaque = 255;

void add_triangle(PrimitiveDesc& part, Vec3 a, Vec3 b, Vec3 c) {
  const Vec3 n = normalize(cross(b - a, c - a));
  for (const Vec3 corner : {a, b, c}) {
    part.indices.push_back(static_cast<std::uint32_t>(part.positions.size() / kCoordinates));
    part.positions.insert(part.positions.end(), {corner.x, corner.y, corner.z});
    part.normals.insert(part.normals.end(), {n.x, n.y, n.z});
    part.texcoords.insert(part.texcoords.end(), {0.0f, 0.0f});
  }
}

// A rectangle facing +z (toward the camera), from its lower left corner to its upper right one.
void add_rectangle(PrimitiveDesc& part, Vec3 low, Vec3 high) {
  const Vec3 right{high.x, low.y, low.z};
  const Vec3 left{low.x, high.y, low.z};
  add_triangle(part, low, right, high);
  add_triangle(part, low, high, left);
}

void add_square(PrimitiveDesc& part, Vec3 middle, float half) {
  const Vec3 corner{half, half, 0.0f};
  add_rectangle(part, middle - corner, middle + corner);
}

// The leaves' middles: the crown's top, middle, bottom, left and right, and two more at its upper
// left front and lower left back, so the crown is as deep as it is wide (none hides another).
constexpr Vec3 kTop{0.0f, kCrownReach, 0.0f};
constexpr Vec3 kSide{kCrownReach, 0.0f, 0.0f};
constexpr Vec3 kFront{0.0f, 0.0f, kCrownReach};
PrimitiveDesc crown() {
  PrimitiveDesc part;
  part.material = kLeafMaterial;
  for (const Vec3 offset :
       {kTop, Vec3::zero(), kTop * -1.0f, kSide, kSide * -1.0f, kTop - kSide + kFront, (kTop + kSide + kFront) * -1.0f})
    add_square(part, kCrown + offset, kLeafHalf);
  return part;
}

PrimitiveDesc trunk() {
  PrimitiveDesc part;
  part.material = kBarkMaterial;
  add_rectangle(part, {-kTrunkHalfWidth, 0.0f, 0.0f}, {kTrunkHalfWidth, kTrunkTop, 0.0f});
  return part;
}

MeshDesc tree_mesh() {
  MeshDesc mesh;
  mesh.name = "Test tree";
  mesh.primitives = {trunk(), crown()};
  for (const PrimitiveDesc& part : mesh.primitives) {
    for (std::size_t i = 0; i < part.positions.size(); i += kCoordinates)
      mesh.bounds.include(vec3_from(&part.positions[i]));
  }
  return mesh;
}

constexpr redgem::Color kLeafColor{0.6f, 0.9f, 0.5f, 1.0f};
constexpr redgem::Color kBarkColor{0.4f, 0.3f, 0.2f, 1.0f};

// Cut out by its picture, as a tree's leaves are: the engine finds it is foliage on its own.
MaterialDesc leaf_material() {
  MaterialDesc material;
  material.base_color = kLeafColor;
  material.base_color_image = 0;
  material.alpha_mode = AlphaMode::Mask;
  material.double_sided = true;
  material.roughness = 1.0f;
  material.specular.factor = 0.0f;
  return material;
}

MaterialDesc bark_material() {
  MaterialDesc material;
  material.base_color = kBarkColor;
  return material;
}

// --- The stage --------------------------------------------------------------------------------

constexpr float kDistance = 12.0f;    // meters from the camera to the crown's middle: its impostor is sharp there
constexpr float kFovDegrees = 30.0f;  // the camera's, top to bottom
constexpr const char* kSkyColor = "#a0b4c8";
constexpr int kSettleFrames = 8;  // frames the temporal smoothing and the impostor bake take to settle
constexpr float kFade = 0.5f;     // meters a level fades over
constexpr int kImpostorAtlas = kDefaultImpostorAtlas;  // with the fewest pictures: each sharp near
constexpr float kFullOcclusion = 1.0f;
constexpr std::size_t kSurfaces = static_cast<std::size_t>(GpuPass::Surfaces);

// Only the sky lights the leaves, flat and the same from everywhere.
PropertyMap flat_sky() {
  namespace env = props::environment;
  return {{env::kSkyTop, std::string(kSkyColor)},
          {env::kSkyHorizon, std::string(kSkyColor)},
          {env::kGroundColor, std::string(kSkyColor)},
          {env::kAmbient, 1.0},
          {env::kAtmosphere, false}};
}

// Nothing else changes a pixel.
void without_effects(PropertyMap& props) {
  namespace env = props::environment;
  for (const char* key :
       {env::kAmbientOcclusion, env::kBloom, env::kFogDensity, env::kVignette, env::kGrain, env::kAberration})
    props[key] = 0.0;
  props[env::kAutoExposure] = false;
}

NodeDesc sky_lit_environment(std::optional<float> foliage_occlusion) {
  NodeDesc node;
  node.name = "Environment";
  node.props = flat_sky();
  without_effects(node.props);
  if (foliage_occlusion) node.props[props::environment::kFoliageOcclusion] = static_cast<double>(*foliage_occlusion);
  node.props[props::kEnvironment] = true;
  return node;
}

NodeDesc dark_sun() {
  NodeDesc sun;
  sun.name = "Sun";
  sun.light = LightDesc{};
  sun.light->intensity = 0.0f;
  return sun;
}

NodeDesc camera() {
  NodeDesc node = test::camera_at(kCrown + Vec3{0.0f, 0.0f, kDistance});
  node.local.rotation = quat_look_rotation({0.0f, 0.0f, -1.0f}, Vec3::up());
  CameraDesc lens;
  lens.fov_y_radians = degrees_to_radians(kFovDegrees);
  node.camera = lens;
  return node;
}

// How the tree is drawn: placed by hand, or scattered, near as its mesh or as its impostor.
enum class Drawn { Placed, Scattered, Impostor };

NodeDesc placed_tree() {
  NodeDesc tree;
  tree.name = "Tree";
  tree.mesh = 0;
  return tree;
}

SceneDesc stage_scene(Drawn drawn, std::optional<float> foliage_occlusion) {
  SceneDesc desc;
  desc.materials = {leaf_material(), bark_material()};
  desc.images = {test::solid_picture(::Color{kOpaque, kOpaque, kOpaque, kOpaque})};
  desc.meshes = {tree_mesh()};
  desc.nodes = {camera(), dark_sun(), sky_lit_environment(foliage_occlusion)};
  if (drawn == Drawn::Placed) desc.nodes.push_back(placed_tree());
  return desc;
}

ScatterSet scattered_tree(Drawn drawn) {
  ScatterSet set;
  set.mesh = 0;
  set.fade = kFade;
  set.cast_shadow = false;
  if (drawn == Drawn::Impostor) {
    set.impostor.from = kNearestImpostor;
    set.impostor.atlas = kImpostorAtlas;
    set.impostor.views = kFewestImpostorViews;
  }
  set.places = {redgem::Transform{}};
  return set;
}

// The picture, and the triangles its surfaces cost (an impostor's quad costs fewer than the tree).
struct Frame {
  Picture picture;
  double triangles = 0.0;
};

Frame draw(Drawn drawn, std::optional<float> foliage_occlusion, const std::string& name) {
  RenderStage stage;
  stage.set_clock(0.0);
  const SceneDesc desc = stage_scene(drawn, foliage_occlusion);
  stage.upload(desc);
  Scene scene = Scene::from_desc(desc);
  if (drawn != Drawn::Placed) scene.scattered().add(scattered_tree(drawn));
  for (int frame = 1; frame < kSettleFrames; ++frame) stage.draw(scene, name);
  stage.set_gpu_timing(true);
  Frame last{stage.draw(scene, name)};
  last.triangles = stage.gpu_timings().last.triangles[kSurfaces];
  return last;
}

// --- Reading the leaves -----------------------------------------------------------------------

constexpr float kCenter = 0.5f;
// How far across the picture's height the outer leaves' middles are from its middle.
float outer_share() {
  const float half_height = kDistance * std::tan(degrees_to_radians(kFovDegrees) * kHalf);  // meters seen
  return kCrownReach * kHalf / half_height;
}

int luma(::Color c) { return c.r + c.g + c.b; }

// Each leaf's brightness (of 765).
struct Leaves {
  int top = 0;
  int middle = 0;
  int bottom = 0;
  int side = 0;
};

Leaves leaves_of(const Frame& frame) {
  const Picture& picture = frame.picture;
  const float out = outer_share();
  return Leaves{luma(picture.at(kCenter, kCenter - out)), luma(picture.at(kCenter, kCenter)),
                luma(picture.at(kCenter, kCenter + out)), luma(picture.at(kCenter + out, kCenter))};
}

constexpr int kLeafSeen = 120;          // a leaf lit by the sky is at least this bright (the sky's own is more)
constexpr int kSame = 6;                // brightnesses this close are the same
constexpr float kDarkHeart = 0.75f;     // the middle leaf, as a share of the top one's brightness, at most
constexpr float kDarkUnder = 0.9f;      // the bottom leaf's, at most
constexpr float kSameDarkening = 0.1f;  // how far the impostor's middle share may be from the mesh's

bool lit_alike(int a, int b) { return std::abs(a - b) <= kSame; }

float share(int part, int whole) { return static_cast<float>(part) / static_cast<float>(whole); }

}  // namespace

TEST_CASE("without foliage_occlusion every leaf of a crown is lit the same, as before") {
  const Leaves unsaid = leaves_of(draw(Drawn::Placed, std::nullopt, "crown_shade_unsaid"));
  const Leaves off = leaves_of(draw(Drawn::Placed, 0.0f, "crown_shade_off"));
  REQUIRE(unsaid.top > kLeafSeen);
  CHECK(lit_alike(unsaid.middle, unsaid.top));
  CHECK(lit_alike(unsaid.bottom, unsaid.top));
  CHECK(off.top == unsaid.top);
  CHECK(off.middle == unsaid.middle);
  CHECK(off.bottom == unsaid.bottom);
}

TEST_CASE("foliage_occlusion darkens a placed tree's crown toward its heart and its underside") {
  const Leaves leaves = leaves_of(draw(Drawn::Placed, kFullOcclusion, "crown_shade_placed"));
  REQUIRE(leaves.top > kLeafSeen);
  CHECK(share(leaves.middle, leaves.top) < kDarkHeart);
  CHECK(share(leaves.bottom, leaves.top) < kDarkUnder);
  CHECK(leaves.middle < leaves.side);
}

TEST_CASE("foliage_occlusion darkens a scattered tree's crown, and its impostor's as much") {
  const Frame mesh_frame = draw(Drawn::Scattered, kFullOcclusion, "crown_shade_scattered");
  const Frame impostor_frame = draw(Drawn::Impostor, kFullOcclusion, "crown_shade_impostor");
  REQUIRE(impostor_frame.triangles < mesh_frame.triangles);  // (the impostor is what is drawn)
  const Leaves mesh = leaves_of(mesh_frame);
  const Leaves impostor = leaves_of(impostor_frame);
  REQUIRE(mesh.top > kLeafSeen);
  REQUIRE(impostor.top > kLeafSeen);
  CHECK(share(mesh.middle, mesh.top) < kDarkHeart);
  CHECK(share(mesh.bottom, mesh.top) < kDarkUnder);
  CHECK(share(impostor.middle, impostor.top) < kDarkHeart);
  CHECK(share(impostor.bottom, impostor.top) < kDarkUnder);
  CHECK(impostor.middle < impostor.side);
  CHECK(std::abs(share(impostor.middle, impostor.top) - share(mesh.middle, mesh.top)) < kSameDarkening);
}
