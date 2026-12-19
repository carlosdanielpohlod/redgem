// How far trees look: a tree of a few hundred small leaves drawn as its mesh and as its impostor,
// at several distances and angles, against a flat sky. Each pixel's share of tree is read from
// how much darker than the sky it is (the tree is black and the sky flat), so that a soft edge
// counts as part of a pixel. The impostor covers as much of the sky as the mesh and in the same
// places; a copy cross-fading to its impostor shows nothing outside the mesh's outline (no larger,
// lighter ghost round its crown); and the tree's cover changes smoothly as the camera backs away
// through the cross-fade.
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <vector>

#include "render/gl_extras.hpp"
#include "render/render_config.hpp"
#include "render/quality.hpp"
#include "render_system/render_stage.hpp"
#include "temp_dirs.hpp"
#include "scene/props.hpp"

using namespace redgem;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

// --- The tree ---------------------------------------------------------------------------------

constexpr int kTreeMesh = 0;
constexpr int kTreeMaterial = 0;
constexpr int kLeaves = 700;
constexpr float kLeafSize = 0.45f;                     // meters from a leaf's middle to its corners
constexpr Vec3 kCrown{0.0f, 6.5f, 0.0f};               // the crown's middle, meters over the ground
constexpr Vec3 kCrownRadii{2.8f, 2.6f, 2.8f};          // its half widths
constexpr float kTrunkHalfWidth = 0.18f;               // meters
constexpr float kTrunkTop = 4.5f;                      // meters
constexpr std::uint32_t kSeed = 20261209u;             // the leaves' places: the same every run
constexpr std::uint32_t kRandomMultiplier = 1664525u;  // a linear congruential generator's numbers
constexpr std::uint32_t kRandomIncrement = 1013904223u;
constexpr float kRandomRange = 4294967296.0f;  // 2^32: a draw's range
constexpr std::size_t kCorners = 3;

struct Random {
  std::uint32_t state = kSeed;
  float unit() {  // 0..1
    state = state * kRandomMultiplier + kRandomIncrement;
    return static_cast<float>(state) / kRandomRange;
  }
  float span() { return unit() * 2.0f - 1.0f; }  // -1..1
  Vec3 inside_ball() {
    for (;;) {
      const Vec3 point{span(), span(), span()};
      if (dot(point, point) <= 1.0f) return point;
    }
  }
};

void add_triangle(PrimitiveDesc& part, Vec3 a, Vec3 b, Vec3 c) {
  const Vec3 n = normalize(cross(b - a, c - a));
  for (const Vec3 corner : {a, b, c}) {
    part.indices.push_back(static_cast<std::uint32_t>(part.positions.size() / kCorners));
    part.positions.insert(part.positions.end(), {corner.x, corner.y, corner.z});
    part.normals.insert(part.normals.end(), {n.x, n.y, n.z});
    part.texcoords.insert(part.texcoords.end(), {0.0f, 0.0f});
  }
}

void add_quad(PrimitiveDesc& part, Vec3 a, Vec3 b, Vec3 c, Vec3 d) {
  add_triangle(part, a, b, c);
  add_triangle(part, a, c, d);
}

// The trunk: four sides of a square post from the ground to kTrunkTop.
void add_trunk(PrimitiveDesc& part) {
  const float w = kTrunkHalfWidth;
  const Vec3 corners[] = {{-w, 0.0f, -w}, {w, 0.0f, -w}, {w, 0.0f, w}, {-w, 0.0f, w}};
  const Vec3 up{0.0f, kTrunkTop, 0.0f};
  constexpr std::size_t kSides = 4;
  for (std::size_t side = 0; side < kSides; ++side) {
    const Vec3 a = corners[side];
    const Vec3 b = corners[(side + 1) % kSides];
    add_quad(part, a, b, b + up, a + up);
  }
}

Vec3 scaled(Vec3 a, Vec3 b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }

// The crown: `leaves` small triangles turned every way, within an egg round kCrown.
void add_crown(PrimitiveDesc& part, int leaves) {
  Random random;
  for (int leaf = 0; leaf < leaves; ++leaf) {
    const Vec3 middle = kCrown + scaled(random.inside_ball(), kCrownRadii);
    const Vec3 a = middle + normalize(random.inside_ball()) * kLeafSize;
    const Vec3 b = middle + normalize(random.inside_ball()) * kLeafSize;
    const Vec3 c = middle + normalize(random.inside_ball()) * kLeafSize;
    add_triangle(part, a, b, c);
  }
}

MeshDesc tree_mesh(int leaves = kLeaves) {
  MeshDesc mesh;
  mesh.name = "Tree";
  PrimitiveDesc part;
  part.material = kTreeMaterial;
  add_trunk(part);
  add_crown(part, leaves);
  for (std::size_t i = 0; i < part.positions.size(); i += kCorners) mesh.bounds.include(vec3_from(&part.positions[i]));
  mesh.primitives = {part};
  return mesh;
}

// Black, reflecting nothing: lit or not, a pixel's darkness says how much of it the tree covers.
MaterialDesc tree_material() {
  MaterialDesc material;
  material.base_color = {0.0f, 0.0f, 0.0f, 1.0f};
  material.roughness = 1.0f;
  material.specular.factor = 0.0f;
  material.double_sided = true;
  return material;
}

// --- The stage --------------------------------------------------------------------------------

constexpr int kSide = 384;                    // pixels across the picture, and down
constexpr float kFovDegrees = 30.0f;          // the camera's, top to bottom
constexpr const char* kSkyColor = "#8ca0b4";  // the sky, flat: the same color everywhere
constexpr int kSettleFrames = 12;             // frames the temporal smoothing takes to settle
constexpr float kNever = std::numeric_limits<float>::infinity();
constexpr float kAlways = 1.0f;  // meters: the impostor takes over from here (kNearestImpostor)
constexpr float kFade = 6.0f;    // meters a level fades over
constexpr int kAtlas = kDefaultImpostorAtlas;

// Everything that would change a pixel apart from the tree is off: no light from the air, no haze,
// no glow, no darkened corners, the exposure fixed; edges smoothed with the frames before.
NodeDesc flat_environment() {
  namespace env = props::environment;
  NodeDesc node;
  node.name = "Environment";
  node.props = {{env::kSkyTop, std::string(kSkyColor)},
                {env::kSkyHorizon, std::string(kSkyColor)},
                {env::kGroundColor, std::string(kSkyColor)},
                {env::kAmbient, 0.0},
                {env::kAmbientOcclusion, 0.0},
                {env::kBloom, 0.0},
                {env::kFogDensity, 0.0},
                {env::kVignette, 0.0},
                {env::kGrain, 0.0},
                {env::kAberration, 0.0},
                {env::kAtmosphere, false},
                {env::kAutoExposure, false},
                {env::kAntialias, std::string(env::kTemporalAntialias)}};
  node.props[props::kEnvironment] = true;
  return node;
}

// Where the camera stands: `distance` meters from the crown's middle, `elevation` degrees over
// it (under it when below 0), looking at it.
struct Eye {
  float distance = 0.0f;
  float elevation = 0.0f;
};

NodeDesc camera_for(Eye eye) {
  const float tilt = degrees_to_radians(eye.elevation);
  const Vec3 position = kCrown + Vec3{0.0f, std::sin(tilt), std::cos(tilt)} * eye.distance;
  NodeDesc camera = test::camera_at(position);
  camera.local.rotation = quat_look_rotation(kCrown - position, Vec3::up());
  camera.camera->fov_y_radians = degrees_to_radians(kFovDegrees);
  return camera;
}

SceneDesc stage_scene(Eye eye) {
  SceneDesc desc;
  desc.materials = {tree_material()};
  desc.meshes = {tree_mesh()};
  desc.nodes = {camera_for(eye), flat_environment()};
  return desc;
}

// One tree at the ground's middle turned `turn` degrees about up, drawn as its impostor from
// `impostor_from` meters (never with kNever), fading over kFade meters.
ScatterSet tree_set(float turn, float impostor_from, int views) {
  ScatterSet set;
  set.mesh = kTreeMesh;
  set.fade = kFade;
  set.cast_shadow = false;
  set.impostor.from = impostor_from;
  set.impostor.atlas = kAtlas;
  set.impostor.views = views;
  set.places = {redgem::Transform{Vec3::zero(), quat_from_euler_degrees({0.0f, turn, 0.0f}), Vec3::one()}};
  return set;
}

// What one draw shows: from where, the tree turned how far, and from where it is an impostor.
struct Shot {
  Eye eye;
  float turn = 0.0f;
  float impostor_from = kNever;
  bool empty = false;  // the sky alone
};

Picture draw(RenderStage& stage, const Shot& shot, const std::string& name) {
  const SceneDesc desc = stage_scene(shot.eye);
  stage.upload(desc);
  Scene scene = Scene::from_desc(desc);
  if (!shot.empty) scene.scattered().add(tree_set(shot.turn, shot.impostor_from, kDefaultImpostorViews));
  for (int frame = 1; frame < kSettleFrames; ++frame) stage.draw(scene, name);
  return stage.draw(scene, name);
}

// --- Reading the pictures ---------------------------------------------------------------------

// Each pixel's share of tree (0 sky .. 1 tree), from how much darker than the sky it is.
struct Cover {
  int width = 0;
  int height = 0;
  std::vector<float> share;
  float at(int x, int y) const { return share[static_cast<std::size_t>(y * width + x)]; }
};

float brightness(::Color c) { return static_cast<float>(c.r + c.g + c.b); }

Cover cover_of(const Picture& picture, const Picture& sky) {
  Cover cover{picture.width, picture.height, std::vector<float>(picture.pixels.size(), 0.0f)};
  for (std::size_t i = 0; i < picture.pixels.size(); ++i) {
    const float clear = std::max(brightness(sky.pixels[i]), 1.0f);
    cover.share[i] = std::clamp(1.0f - brightness(picture.pixels[i]) / clear, 0.0f, 1.0f);
  }
  return cover;
}

// How many pixels' worth of sky the tree hides.
double total(const Cover& cover) {
  double sum = 0.0;
  for (const float share : cover.share) sum += share;
  return sum;
}

constexpr float kSeenShare = 0.1f;  // a pixel at least this much tree is part of the outline

// The pixels the tree is seen in, grown `grow` pixels every way.
std::vector<bool> outline(const Cover& cover, int grow) {
  std::vector<bool> inside(cover.share.size(), false);
  for (int y = 0; y < cover.height; ++y) {
    for (int x = 0; x < cover.width; ++x) {
      if (cover.at(x, y) < kSeenShare) continue;
      for (int dy = -grow; dy <= grow; ++dy) {
        for (int dx = -grow; dx <= grow; ++dx) {
          const int px = std::clamp(x + dx, 0, cover.width - 1);
          const int py = std::clamp(y + dy, 0, cover.height - 1);
          inside[static_cast<std::size_t>(py * cover.width + px)] = true;
        }
      }
    }
  }
  return inside;
}

// How many pixels' worth of tree lies outside `inside`.
double outside(const Cover& cover, const std::vector<bool>& inside) {
  double sum = 0.0;
  for (std::size_t i = 0; i < cover.share.size(); ++i) sum += inside[i] ? 0.0 : cover.share[i];
  return sum;
}

// The mean difference of two covers over the pixels `inside`, each first averaged over a square
// of kBlur pixels each way: a leaf a pixel off is not a different tree.
constexpr int kBlur = 1;
float blurred(const Cover& cover, int x, int y) {
  float sum = 0.0f;
  int count = 0;
  for (int dy = -kBlur; dy <= kBlur; ++dy) {
    for (int dx = -kBlur; dx <= kBlur; ++dx) {
      sum += cover.at(std::clamp(x + dx, 0, cover.width - 1), std::clamp(y + dy, 0, cover.height - 1));
      ++count;
    }
  }
  return sum / static_cast<float>(count);
}

float difference(const Cover& a, const Cover& b, const std::vector<bool>& inside) {
  double sum = 0.0;
  std::size_t count = 0;
  for (int y = 0; y < a.height; ++y) {
    for (int x = 0; x < a.width; ++x) {
      if (!inside[static_cast<std::size_t>(y * a.width + x)]) continue;
      sum += std::fabs(blurred(a, x, y) - blurred(b, x, y));
      ++count;
    }
  }
  return count == 0 ? 0.0f : static_cast<float>(sum / static_cast<double>(count));
}

std::string shot_name(const std::string& test, Eye eye, float turn) {
  return "impostor_fidelity_" + test + "_" + std::to_string(static_cast<int>(eye.distance)) + "m_" +
         std::to_string(static_cast<int>(eye.elevation)) + "up_" + std::to_string(static_cast<int>(turn)) + "turn";
}

// --- Far fidelity -----------------------------------------------------------------------------

constexpr float kFarDistances[] = {30.0f, 60.0f, 120.0f, 240.0f};
// Angles between the pictures' directions too: level, a little over the tree, and under its
// crown looking up.
struct Angle {
  float elevation = 0.0f;
  float turn = 0.0f;
};
constexpr Angle kAngles[] = {{0.0f, 0.0f}, {15.0f, 22.0f}, {-20.0f, 40.0f}};
constexpr float kCoverTolerance = 0.10f;  // share of the mesh's cover the impostor's may differ by
constexpr float kMostDifference = 0.15f;  // mean difference of the two pictures over the tree's box
// Seen from under the crown, the impostor shows its pictures taken from the horizon (none are taken
// from below): what only the crown's far side shows is missing near, so it may differ more.
constexpr float kMostDifferenceFromBelow = 0.2f;
float most_difference(const Angle& angle) {
  return angle.elevation < 0.0f ? kMostDifferenceFromBelow : kMostDifference;
}
constexpr int kBoxGrow = 2;  // pixels the box round the mesh's outline is grown by

struct Compared {
  double mesh = 0.0;
  double impostor = 0.0;
  float difference = 0.0f;
};

Compared compare(RenderStage& stage, const Picture& sky, Eye eye, float turn) {
  const Cover mesh = cover_of(draw(stage, {eye, turn, kNever}, shot_name("mesh", eye, turn)), sky);
  const Cover impostor = cover_of(draw(stage, {eye, turn, kAlways}, shot_name("impostor", eye, turn)), sky);
  return {total(mesh), total(impostor), difference(mesh, impostor, outline(mesh, kBoxGrow))};
}

// --- No ghost ---------------------------------------------------------------------------------

constexpr float kFadeDistances[] = {12.0f, 20.0f, 35.0f, 60.0f, 100.0f};
constexpr float kFadeElevations[] = {0.0f, -25.0f, -45.0f};  // level, and looking up from under the crown
constexpr int kGhostGrow = 3;        // pixels the mesh's outline is grown by: a soft edge is no ghost
constexpr double kMostGhost = 20.0;  // pixels of tree a cross-fade may show outside the mesh's outline
constexpr float kFadeTurn = 30.0f;

// --- Continuity -------------------------------------------------------------------------------

constexpr float kNearest = 15.0f;  // meters the sweep starts at
constexpr float kFarthest = 240.0f;
constexpr float kStep = 1.2f;  // times farther each step
constexpr float kSweepImpostorFrom = 50.0f;
constexpr float kSweepElevation = -10.0f;
constexpr float kSweepTurn = 15.0f;
constexpr float kMostJump = 0.05f;  // share the cover (scaled by the squared distance) may change by a step

// --- A forest ---------------------------------------------------------------------------------

constexpr int kForestWidth = 640;  // pixels: a wide picture, as a game's
constexpr int kForestHeight = 360;
constexpr int kForestColumns = 13;
constexpr int kForestRows = 24;
constexpr float kForestSpacing = 10.0f;  // meters between trees, before each is moved
constexpr float kForestJitter = 4.0f;    // meters each tree is moved at most, each way
constexpr float kForestStart = 15.0f;    // meters out the nearest row stands
constexpr float kForestImpostorFrom = 40.0f;
constexpr float kForestFade = 8.0f;
constexpr Vec3 kForestEye{0.0f, 1.7f, 0.0f};     // a person standing
constexpr Vec3 kForestLook{0.0f, 0.12f, -1.0f};  // a little up, at the crowns against the sky
constexpr float kForestGroundScale = 40.0f;      // the ground plane, 400 m across
constexpr int kForestGroundMesh = 1;
constexpr int kForestGroundMaterial = 1;
constexpr Vec3 kForestToSun{0.5f, 0.8f, 0.3f};
constexpr float kForestTurns = 360.0f;  // degrees a tree may be turned
constexpr float kSmallestTree = 0.8f;   // times the tree's size
constexpr float kLargestTree = 1.3f;
constexpr float kForestCoverTolerance = 0.10f;  // share of the meshes' changed pixels the impostors' may differ by
constexpr int kChanged = 12;                    // a channel this far off the empty picture's: something drawn

MaterialDesc green_leaves() {
  MaterialDesc material;
  material.base_color = {0.10f, 0.22f, 0.06f, 1.0f};
  material.roughness = 0.8f;
  material.double_sided = true;
  material.foliage = true;
  return material;
}

MaterialDesc ground_material() {
  MaterialDesc material;
  material.base_color = {0.22f, 0.18f, 0.12f, 1.0f};
  material.roughness = 1.0f;
  return material;
}

NodeDesc forest_sun(Vec3 to_sun = kForestToSun) {
  NodeDesc sun;
  sun.name = "Sun";
  sun.light = LightDesc{};
  sun.light->intensity = config::kDefaultSunIntensity / config::kSunStrengthScale;
  sun.local.rotation = quat_look_rotation(-normalize(to_sun), Vec3::up());
  return sun;
}

NodeDesc forest_environment() {
  NodeDesc node;
  node.name = "Environment";
  node.props = {{props::environment::kAntialias, std::string(props::environment::kTemporalAntialias)},
                {props::environment::kAutoExposure, false}};
  node.props[props::kEnvironment] = true;
  return node;
}

SceneDesc forest_scene() {
  SceneDesc desc;
  desc.materials = {green_leaves(), ground_material()};
  desc.meshes = {tree_mesh(), test::shape_mesh(PrimitiveShape::Plane, kForestGroundMaterial)};
  NodeDesc camera = test::camera_at(kForestEye);
  camera.local.rotation = quat_look_rotation(normalize(kForestLook), Vec3::up());
  NodeDesc ground;
  ground.name = "Ground";
  ground.mesh = kForestGroundMesh;
  ground.local.scale = Vec3::one() * kForestGroundScale;
  desc.nodes = {camera, ground, forest_sun(), forest_environment()};
  return desc;
}

// The trees' places: rows going away from the camera, each tree moved, turned and sized at random.
std::vector<redgem::Transform> forest_places() {
  Random random;
  std::vector<redgem::Transform> places;
  const float half = kForestSpacing * static_cast<float>(kForestColumns - 1) * kHalf;
  for (int row = 0; row < kForestRows; ++row) {
    for (int column = 0; column < kForestColumns; ++column) {
      const Vec3 place{column * kForestSpacing - half + random.span() * kForestJitter, 0.0f,
                       -kForestStart - row * kForestSpacing + random.span() * kForestJitter};
      const float size = kSmallestTree + random.unit() * (kLargestTree - kSmallestTree);
      places.push_back(
          {place, quat_from_euler_degrees({0.0f, random.unit() * kForestTurns, 0.0f}), Vec3::one() * size});
    }
  }
  return places;
}

Picture draw_forest(RenderStage& stage, float impostor_from, bool empty, const std::string& name) {
  const SceneDesc desc = forest_scene();
  stage.upload(desc);
  Scene scene = Scene::from_desc(desc);
  ScatterSet set = tree_set(0.0f, impostor_from, kDefaultImpostorViews);
  set.fade = kForestFade;
  set.cast_shadow = true;
  set.places = forest_places();
  if (!empty) scene.scattered().add(set);
  for (int frame = 1; frame < kSettleFrames; ++frame) stage.draw(scene, name);
  return stage.draw(scene, name);
}

bool changed(::Color a, ::Color b) {
  return std::abs(a.r - b.r) > kChanged || std::abs(a.g - b.g) > kChanged || std::abs(a.b - b.b) > kChanged;
}

std::size_t changed_pixels(const Picture& picture, const Picture& empty) {
  std::size_t count = 0;
  for (std::size_t i = 0; i < picture.pixels.size(); ++i) count += changed(picture.pixels[i], empty.pixels[i]) ? 1 : 0;
  return count;
}

// --- Bloom against a bright sky --------------------------------------------------------------

constexpr double kDayBloom = 0.35;        // the usual environment's
constexpr double kDimAmbient = 0.3;       // the sky's light under the crowns: dark against the sky
constexpr int kTreeShade = 60;            // a pixel this much darker than the empty sky is tree
constexpr int kEdgeBand = 4;              // pixels: a tree pixel this near the sky is on a crown's edge
constexpr float kMostBrightening = 2.0f;  // channel levels bloom may lighten the crowns by, on average
constexpr float kMostEdgeGlow = 3.0f;     // ... and their edges, where a halo would show

// A sky picture of a bright, even overcast: in linear light 4 (white is 1), as a photographed sky
// is. Radiance's format: each texel 128 / 256 times 2 to the power of its exponent less 128.
constexpr int kOvercastWide = 16;  // texels
constexpr int kOvercastHigh = 8;
constexpr unsigned char kOvercastMantissa = 128;
constexpr unsigned char kOvercastExponent = 131;
constexpr const char* kOvercastName = "overcast";
std::filesystem::path overcast_sky() {
  const std::filesystem::path images = test::temp_root() / "redgem_impostor_overcast";
  std::filesystem::create_directories(images);
  std::ofstream out(images / (std::string(kOvercastName) + ".hdr"), std::ios::binary);
  out << "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y " << kOvercastHigh << " +X " << kOvercastWide << "\n";
  const unsigned char texel[] = {kOvercastMantissa, kOvercastMantissa, kOvercastMantissa, kOvercastExponent};
  for (int at = 0; at < kOvercastWide * kOvercastHigh; ++at)
    out.write(reinterpret_cast<const char*>(texel), sizeof(texel));
  return images;
}

// The usual post-processing under that sky (overcast_sky's), its bloom as given.
NodeDesc overcast_environment(double bloom) {
  namespace env = props::environment;
  NodeDesc node;
  node.name = "Environment";
  node.props = {{env::kAntialias, std::string(env::kTemporalAntialias)},
                {env::kSkyImage, std::string(kOvercastName)},
                {env::kAmbient, kDimAmbient},
                {env::kBloom, bloom}};
  node.props[props::kEnvironment] = true;
  return node;
}

// The forest under an overcast sky, without the sun (no trees when `empty`), its bloom as given, the crowns against
// the sky.
Picture draw_overcast(RenderStage& stage, double bloom, bool empty, const std::string& name) {
  SceneDesc desc = forest_scene();
  desc.nodes.back() = overcast_environment(bloom);
  // (No sun through an overcast: the crowns are lit by the sky alone, dark against it.)
  const auto lit = [](const NodeDesc& node) { return node.light.has_value(); };
  desc.nodes.erase(std::remove_if(desc.nodes.begin(), desc.nodes.end(), lit), desc.nodes.end());
  stage.upload(desc);
  Scene scene = Scene::from_desc(desc);
  ScatterSet set = tree_set(0.0f, kForestImpostorFrom, kDefaultImpostorViews);
  set.fade = kForestFade;
  set.places = forest_places();
  if (!empty) scene.scattered().add(set);
  for (int frame = 1; frame < kSettleFrames; ++frame) stage.draw(scene, name);
  return stage.draw(scene, name);
}

int level(::Color c) { return (c.r + c.g + c.b) / 3; }

bool is_tree(const Picture& plain, const Picture& sky, std::size_t i) {
  return level(sky.pixels[i]) - level(plain.pixels[i]) >= kTreeShade;
}

// Whether a pixel of sky lies within kEdgeBand of pixel `i`.
bool near_sky(const Picture& plain, const Picture& sky, std::size_t i) {
  const int x = static_cast<int>(i) % plain.width;
  const int y = static_cast<int>(i) / plain.width;
  for (int dy = -kEdgeBand; dy <= kEdgeBand; ++dy) {
    for (int dx = -kEdgeBand; dx <= kEdgeBand; ++dx) {
      const int nx = std::clamp(x + dx, 0, plain.width - 1);
      const int ny = std::clamp(y + dy, 0, plain.height - 1);
      if (!is_tree(plain, sky, static_cast<std::size_t>(ny * plain.width + nx))) return true;
    }
  }
  return false;
}

// How much bloom lightens the pixels that are tree: all of them, and those on the crowns' edges, on
// average (the frames' dither changes single pixels either way; a halo lifts them all).
struct Brightening {
  double all = 0.0;
  double edges = 0.0;
};
Brightening brightening(const Picture& bloomed, const Picture& plain, const Picture& sky) {
  double sums[2] = {0.0, 0.0};
  double counts[2] = {0.0, 0.0};
  for (std::size_t i = 0; i < plain.pixels.size(); ++i) {
    if (!is_tree(plain, sky, i)) continue;
    const int lighter = level(bloomed.pixels[i]) - level(plain.pixels[i]);
    const int band = near_sky(plain, sky, i) ? 1 : 0;
    sums[band] += lighter;
    counts[band] += 1.0;
  }
  const double trees = std::max(1.0, counts[0] + counts[1]);
  return {(sums[0] + sums[1]) / trees, sums[1] / std::max(1.0, counts[1])};
}

// The sun's disc in the middle of a flat sky, with the usual post-processing, its bloom as given.
constexpr int kSunGlowLevels = 3;           // a pixel this much lighter with bloom glows
constexpr std::size_t kLeastSunGlow = 400;  // pixels: a ring a few pixels wide round the disc
Picture draw_sun(RenderStage& stage, double bloom, const std::string& name) {
  SceneDesc desc;
  NodeDesc camera = test::camera_at(Vec3::zero());
  camera.local.rotation = quat_look_rotation(normalize(kForestToSun), Vec3::up());
  camera.camera->fov_y_radians = degrees_to_radians(kFovDegrees);
  NodeDesc environment = forest_environment();
  environment.props[props::environment::kBloom] = bloom;
  desc.nodes = {camera, forest_sun(), environment};
  stage.upload(desc);
  Scene scene = Scene::from_desc(desc);
  for (int frame = 1; frame < kSettleFrames; ++frame) stage.draw(scene, name);
  return stage.draw(scene, name);
}

}  // namespace

TEST_CASE("bloom does not spread a bright overcast sky over the dark crowns in front of it") {
  RenderStage stage(kForestWidth, kForestHeight);
  stage.set_images_dir(overcast_sky());
  const Picture sky = draw_overcast(stage, 0.0, true, "impostor_bloom_sky");
  const Picture plain = draw_overcast(stage, 0.0, false, "impostor_bloom_off");
  const Picture bloomed = draw_overcast(stage, kDayBloom, false, "impostor_bloom_on");
  const Brightening seen = brightening(bloomed, plain, sky);
  MESSAGE("bloom lightens the crowns by " << seen.all << " levels, their edges by " << seen.edges);
  CHECK(seen.all <= kMostBrightening);
  CHECK(seen.edges <= kMostEdgeGlow);
}

TEST_CASE("bloom still glows round the sun's disc") {
  RenderStage stage(kSide, kSide);
  const Picture plain = draw_sun(stage, 0.0, "impostor_bloom_sun_off");
  const Picture bloomed = draw_sun(stage, kDayBloom, "impostor_bloom_sun_on");
  std::size_t lit = 0;
  for (std::size_t i = 0; i < plain.pixels.size(); ++i)
    lit += level(bloomed.pixels[i]) - level(plain.pixels[i]) >= kSunGlowLevels ? 1 : 0;
  MESSAGE(lit << " pixels round the sun glow");
  CHECK(lit >= kLeastSunGlow);
}

namespace {

// A set whose far level is a red copy of the tree, from kFarLevelFrom, and whose impostor is asked
// for from kAskedImpostor on a coarse atlas: sharp only from about 60 m.
constexpr int kFarLevelMesh = 1;
constexpr int kFarLevelMaterial = 1;
constexpr float kFarLevelFrom = 30.0f;
constexpr float kAskedImpostor = 35.0f;
constexpr int kCoarseAtlas = 512;
constexpr int kCoarseViews = 8;    // 64 pixels a picture
constexpr float kBetween = 45.0f;  // meters: past the impostor asked for, before where it is sharp
constexpr int kRedOver = 60;       // a pixel this much redder than green shows the far level

Picture draw_far_level(RenderStage& stage, const std::string& name) {
  SceneDesc desc = stage_scene({kBetween, 0.0f});
  desc.materials.push_back(test::glowing_material(redgem::Color{1.0f, 0.0f, 0.0f, 1.0f}, 1.0f));
  MeshDesc far = tree_mesh();
  far.primitives.front().material = kFarLevelMaterial;
  desc.meshes.push_back(far);
  stage.upload(desc);
  Scene scene = Scene::from_desc(desc);
  ScatterSet set = tree_set(0.0f, kAskedImpostor, kCoarseViews);
  set.impostor.atlas = kCoarseAtlas;
  set.lods = {{kFarLevelMesh, kFarLevelFrom, {}}};
  scene.scattered().add(set);
  for (int frame = 1; frame < kSettleFrames; ++frame) stage.draw(scene, name);
  return stage.draw(scene, name);
}

}  // namespace

TEST_CASE("an impostor that starts farther, where it is sharp, does not leave the far level drawn over the gap") {
  RenderStage stage(kSide, kSide);
  const Picture seen = draw_far_level(stage, "impostor_far_level_gap");
  std::size_t red = 0;
  for (const ::Color c : seen.pixels) red += c.r > c.g + kRedOver ? 1 : 0;
  MESSAGE(red << " pixels of the far level at " << kBetween << " m");
  CHECK(red == 0);
}

TEST_CASE("a forest whose far trees are impostors hides as much of the sky and ground as one of meshes") {
  RenderStage stage(kForestWidth, kForestHeight);
  const Picture empty = draw_forest(stage, kNever, true, "impostor_forest_empty");
  const std::size_t meshes = changed_pixels(draw_forest(stage, kNever, false, "impostor_forest_meshes"), empty);
  const std::size_t impostors =
      changed_pixels(draw_forest(stage, kForestImpostorFrom, false, "impostor_forest_impostors"), empty);
  MESSAGE("forest pixels: as meshes " << meshes << ", with impostors " << impostors);
  REQUIRE(meshes > 0);
  const auto off = std::fabs(static_cast<double>(impostors) - static_cast<double>(meshes));
  CHECK(off <= static_cast<double>(meshes) * kForestCoverTolerance);
}

namespace {

// Mesa's software renderer (llvmpipe) draws the mesh at 240 m, 15 degrees up (a crown some 20 pixels
// across) about 6 pixels of cover thinner than a graphics card, losing a few of its edge pixels;
// the impostor it draws is the card's to the pixel. That one check of the cover is left out there
// (KNOWN_LIMITATIONS.md), the rest kept.
constexpr const char* kSoftwareRenderer = "llvmpipe";
constexpr float kThinnedDistance = 240.0f;
constexpr float kThinnedElevation = 15.0f;
bool drawn_by_software() {
  return render_detail::device_description().renderer.find(kSoftwareRenderer) != std::string::npos;
}
bool edge_rasterization_differs(float distance, const Angle& angle) {
  return distance == kThinnedDistance && angle.elevation == kThinnedElevation && drawn_by_software();
}

}  // namespace

TEST_CASE("a far tree's impostor covers the sky as its mesh does, at every distance and angle") {
  RenderStage stage(kSide, kSide);
  const Picture sky = draw(stage, {{kFarDistances[0], 0.0f}, 0.0f, kNever, true}, "impostor_fidelity_sky");
  for (const float distance : kFarDistances) {
    for (const Angle angle : kAngles) {
      const Compared seen = compare(stage, sky, {distance, angle.elevation}, angle.turn);
      INFO(distance << " m, " << angle.elevation << " degrees up, turned " << angle.turn << ": the mesh covers "
                    << seen.mesh << " pixels, the impostor " << seen.impostor << ", mean difference "
                    << seen.difference);
      MESSAGE(distance << " m, " << angle.elevation << " up: mesh " << seen.mesh << ", impostor " << seen.impostor
                       << ", difference " << seen.difference);
      REQUIRE(seen.mesh > 0.0);
      if (!edge_rasterization_differs(distance, angle))
        CHECK(std::fabs(seen.impostor - seen.mesh) <= seen.mesh * kCoverTolerance);
      CHECK(seen.difference <= most_difference(angle));
    }
  }
}

TEST_CASE("a tree cross-fading to its impostor shows nothing outside its mesh's outline") {
  RenderStage stage(kSide, kSide);
  const Picture sky = draw(stage, {{kFadeDistances[0], 0.0f}, 0.0f, kNever, true}, "impostor_fidelity_fade_sky");
  for (const float distance : kFadeDistances) {
    for (const float elevation : kFadeElevations) {
      const Eye eye{distance, elevation};
      const Cover mesh = cover_of(draw(stage, {eye, kFadeTurn, kNever}, shot_name("fade_mesh", eye, kFadeTurn)), sky);
      const float midway = distance - kFade * kHalf;  // half way through the cross-fade
      const Cover fading = cover_of(draw(stage, {eye, kFadeTurn, midway}, shot_name("fading", eye, kFadeTurn)), sky);
      const double ghost = outside(fading, outline(mesh, kGhostGrow));
      INFO(distance << " m, " << elevation << " degrees up: " << ghost << " pixels of tree outside the mesh's "
                    << total(mesh));
      MESSAGE(distance << " m, " << elevation << " degrees up: ghost " << ghost << " of " << total(mesh));
      CHECK(ghost <= kMostGhost);
    }
  }
}

TEST_CASE("a tree's cover changes smoothly as the camera backs away through its cross-fade") {
  RenderStage stage(kSide, kSide);
  const Picture sky = draw(stage, {{kNearest, 0.0f}, 0.0f, kNever, true}, "impostor_fidelity_sweep_sky");
  double before = 0.0;
  for (float distance = kNearest; distance <= kFarthest; distance *= kStep) {
    const Eye eye{distance, kSweepElevation};
    const Cover seen = cover_of(draw(stage, {eye, kSweepTurn, kSweepImpostorFrom}, shot_name("sweep", eye, 0)), sky);
    const double scaled_cover = total(seen) * static_cast<double>(distance * distance);
    INFO(distance << " m: cover " << total(seen) << ", times the squared distance " << scaled_cover << " (before "
                  << before << ")");
    MESSAGE(distance << " m: cover times the squared distance " << scaled_cover);
    if (before > 0.0) CHECK(std::fabs(scaled_cover - before) <= before * kMostJump);
    before = scaled_cover;
  }
}

namespace {

// --- Crowns on a coarse grid ------------------------------------------------------------------

// The impostor's grids whose three nearest pictures lie far round the crown from each other: few
// pictures a side, or a large atlas given fewer than the usual.
struct Grid {
  int atlas = 0;
  int views = 0;
};
constexpr Grid kCoarseGrids[] = {{kAtlas, 6}, {kAtlas, 4}, {kLargestImpostorAtlas, 8}};
constexpr Eye kCrownEye{40.0f, 10.0f};       // between the pictures of each grid
constexpr float kCrownTurn = 20.0f;          // degrees, the same
constexpr const char* kPaleSky = "#e8e8e8";  // near white, as an overcast
constexpr double kPaleSkyAmbient = 0.3;      // the sky's light, under the sun's
constexpr int kInsideGrow = 2;               // pixels every way that are all tree, inside the crown
constexpr double kMostPale = 0.06;           // share of the inside the impostor may show sky in
constexpr std::size_t kLeastInside = 1000;   // pixels: the crown's inside is most of its 100 across

// The flat environment (no haze, glow...) under a near white sky, lit by the sun.
SceneDesc pale_sky_scene() {
  SceneDesc desc = stage_scene(kCrownEye);
  desc.materials = {green_leaves()};
  NodeDesc environment = flat_environment();
  for (const char* key :
       {props::environment::kSkyTop, props::environment::kSkyHorizon, props::environment::kGroundColor})
    environment.props[key] = std::string(kPaleSky);
  environment.props[props::environment::kAmbient] = kPaleSkyAmbient;
  desc.nodes.back() = environment;
  desc.nodes.push_back(forest_sun());
  return desc;
}

// The tree on `grid`, an impostor from `impostor_from` meters (never with kNever); the sky alone
// when `empty`.
Picture draw_crown(RenderStage& stage, Grid grid, float impostor_from, bool empty, const std::string& name) {
  const SceneDesc desc = pale_sky_scene();
  stage.upload(desc);
  Scene scene = Scene::from_desc(desc);
  ScatterSet set = tree_set(kCrownTurn, impostor_from, grid.views);
  set.impostor.atlas = grid.atlas;
  if (!empty) scene.scattered().add(set);
  for (int frame = 1; frame < kSettleFrames; ++frame) stage.draw(scene, name);
  return stage.draw(scene, name);
}

// Whether every pixel within kInsideGrow of (x, y) shows the mesh's tree, not the sky.
bool inside_crown(const Picture& mesh, const Picture& sky, int x, int y) {
  for (int dy = -kInsideGrow; dy <= kInsideGrow; ++dy) {
    for (int dx = -kInsideGrow; dx <= kInsideGrow; ++dx) {
      const int px = std::clamp(x + dx, 0, mesh.width - 1);
      const int py = std::clamp(y + dy, 0, mesh.height - 1);
      const auto i = static_cast<std::size_t>(py * mesh.width + px);
      if (!changed(mesh.pixels[i], sky.pixels[i])) return false;
    }
  }
  return true;
}

std::vector<std::size_t> crown_inside(const Picture& mesh, const Picture& sky) {
  std::vector<std::size_t> inside;
  for (int y = 0; y < mesh.height; ++y) {
    for (int x = 0; x < mesh.width; ++x) {
      if (inside_crown(mesh, sky, x, y)) inside.push_back(static_cast<std::size_t>(y * mesh.width + x));
    }
  }
  return inside;
}

struct Rgb {
  double r = 0.0;
  double g = 0.0;
  double b = 0.0;
};

double squared_distance(::Color c, Rgb to) {
  const double r = c.r - to.r;
  const double g = c.g - to.g;
  const double b = c.b - to.b;
  return r * r + g * g + b * b;
}

Rgb rgb(::Color c) { return {static_cast<double>(c.r), static_cast<double>(c.g), static_cast<double>(c.b)}; }

// The mean color of the mesh's crown inside.
Rgb mean_color(const Picture& mesh, const std::vector<std::size_t>& inside) {
  Rgb sum;
  for (const std::size_t i : inside) {
    sum.r += mesh.pixels[i].r;
    sum.g += mesh.pixels[i].g;
    sum.b += mesh.pixels[i].b;
  }
  const auto count = static_cast<double>(std::max<std::size_t>(inside.size(), 1));
  return {sum.r / count, sum.g / count, sum.b / count};
}

// How much of the crown's inside the impostor shows pale (nearer the sky's color there than the
// mesh's crown's mean color), and how many pixels that inside is.
struct Pale {
  double share = 0.0;
  std::size_t inside = 0;
};
Pale pale_inside(const Picture& impostor, const Picture& mesh, const Picture& sky) {
  const std::vector<std::size_t> inside = crown_inside(mesh, sky);
  const Rgb leaves = mean_color(mesh, inside);
  std::size_t pale = 0;
  for (const std::size_t i : inside) {
    const ::Color seen = impostor.pixels[i];
    pale += squared_distance(seen, rgb(sky.pixels[i])) < squared_distance(seen, leaves) ? 1 : 0;
  }
  const auto count = static_cast<double>(std::max<std::size_t>(inside.size(), 1));
  return {static_cast<double>(pale) / count, inside.size()};
}

std::string crown_name(const std::string& what, Grid grid) {
  return "impostor_crown_" + what + "_" + std::to_string(grid.atlas) + "_" + std::to_string(grid.views);
}

}  // namespace

TEST_CASE("a far crown's impostor on a coarse grid shows no pale blotches of sky inside it") {
  RenderStage stage(kSide, kSide);
  const Picture sky = draw_crown(stage, kCoarseGrids[0], kNever, true, "impostor_crown_sky");
  const Picture mesh = draw_crown(stage, kCoarseGrids[0], kNever, false, "impostor_crown_mesh");
  for (const Grid grid : kCoarseGrids) {
    const Picture impostor = draw_crown(stage, grid, kAlways, false, crown_name("impostor", grid));
    const Pale pale = pale_inside(impostor, mesh, sky);
    INFO(grid.views << " pictures a side on a " << grid.atlas << " atlas: " << pale.share << " of the crown's "
                    << pale.inside << " pixels pale");
    MESSAGE(grid.views << " a side, atlas " << grid.atlas << ": pale share " << pale.share);
    REQUIRE(pale.inside >= kLeastInside);
    CHECK(pale.share <= kMostPale);
  }
}

namespace {

// --- A far crown's look -----------------------------------------------------------------------

constexpr Eye kLookEye{60.0f, 20.0f};      // a crown seen from a hill, its impostor's pictures shrunk
constexpr Eye kFarLookEye{120.0f, 15.0f};  // farther: each pixel a few of its pictures' texels
constexpr float kLookTurn = 20.0f;         // degrees: between the pictures of the grid
constexpr int kLookViews = 8;
constexpr int kOneSample = 0;          // the environment's msaa: one sample a pixel
constexpr int kSeveralSamples = 4;     // ... and several, alpha to coverage on
constexpr int kLookSettleFrames = 24;  // frames the temporal smoothing takes to settle a crown
// Share of the mesh's brightness the impostor's may differ by, the sun high in front, and from off
// the eye's side (where the leaves its texels stand for are taken to face every way round their
// mean: the mesh's own leaves face some ways more than others). The mesh's leaves keep the shade
// of the nearest texel where two surfaces meet, instead of none, so the crown reads a little
// darker than its impostor, whose shade is even across it: 3.0% measured, sun high in front.
constexpr double kMostLevelOff = 0.035;
constexpr double kMostAsideLevelOff = 0.05;
constexpr double kMostGrainGained = 1.1;  // times the impostor's grain with one sample a pixel

// The tree's green leaves in the sun, under the usual sky, smoothed with the frames before, drawn
// with `samples` samples a pixel.
SceneDesc look_scene(Eye eye, int samples, Vec3 to_sun = kForestToSun) {
  SceneDesc desc = stage_scene(eye);
  desc.materials = {green_leaves()};
  NodeDesc environment = forest_environment();
  environment.props[props::environment::kMsaa] = static_cast<double>(samples);
  desc.nodes.back() = environment;
  desc.nodes.push_back(forest_sun(to_sun));
  return desc;
}

// The tree of `desc` as its mesh (kNever) or its impostor (kAlways), or none when `empty`,
// casting its shadow unless `unshadowed`.
Picture draw_tree_in(RenderStage& stage, const SceneDesc& desc, float impostor_from, bool empty,
                     const std::string& name, bool unshadowed = false) {
  stage.upload(desc);
  Scene scene = Scene::from_desc(desc);
  ScatterSet set = tree_set(kLookTurn, impostor_from, kLookViews);
  set.cast_shadow = !unshadowed;
  if (!empty) scene.scattered().add(set);
  for (int frame = 1; frame < kLookSettleFrames; ++frame) stage.draw(scene, name);
  return stage.draw(scene, name);
}

Picture draw_look(RenderStage& stage, Eye eye, int samples, float impostor_from, bool empty, const std::string& name) {
  return draw_tree_in(stage, look_scene(eye, samples), impostor_from, empty, name);
}

// The pixels the tree changes from the picture without it, but for the picture's edge.
std::vector<std::size_t> tree_pixels(const Picture& tree, const Picture& empty) {
  std::vector<std::size_t> pixels;
  for (int y = 1; y < tree.height - 1; ++y) {
    for (int x = 1; x < tree.width - 1; ++x) {
      const std::size_t i =
          static_cast<std::size_t>(y) * static_cast<std::size_t>(tree.width) + static_cast<std::size_t>(x);
      if (changed(tree.pixels[i], empty.pixels[i])) pixels.push_back(i);
    }
  }
  return pixels;
}

double mean_level(const Picture& picture, const std::vector<std::size_t>& pixels) {
  double sum = 0.0;
  for (const std::size_t i : pixels) sum += level(picture.pixels[i]);
  return sum / static_cast<double>(std::max<std::size_t>(pixels.size(), 1));
}

// How far a pixel's brightness is from the mean of the 3 x 3 pixels round it (itself among them).
double grain_at(const Picture& picture, std::size_t i) {
  const auto width = static_cast<std::size_t>(picture.width);
  constexpr double kAround = 9.0;
  double around = 0.0;
  for (const std::size_t row : {i - width, i, i + width}) {
    for (const std::size_t at : {row - 1, row, row + 1}) around += level(picture.pixels[at]);
  }
  return std::fabs(level(picture.pixels[i]) - around / kAround);
}

// The mean grain over `pixels`: a dither's stipple left in the picture raises it.
double grain(const Picture& picture, const std::vector<std::size_t>& pixels) {
  double sum = 0.0;
  for (const std::size_t i : pixels) sum += grain_at(picture, i);
  return sum / static_cast<double>(std::max<std::size_t>(pixels.size(), 1));
}

}  // namespace

TEST_CASE("a far crown's impostor is lit as dark as its mesh, not paler") {
  RenderStage stage(kSide, kSide);
  const Picture empty = draw_look(stage, kLookEye, kOneSample, kNever, true, "impostor_look_empty");
  const Picture mesh = draw_look(stage, kLookEye, kOneSample, kNever, false, "impostor_look_mesh");
  const Picture impostor = draw_look(stage, kLookEye, kOneSample, kAlways, false, "impostor_look_impostor");
  const std::vector<std::size_t> pixels = tree_pixels(mesh, empty);
  const double meshes = mean_level(mesh, pixels);
  const double impostors = mean_level(impostor, pixels);
  MESSAGE("crown brightness: mesh " << meshes << ", impostor " << impostors);
  REQUIRE(!pixels.empty());
  CHECK(std::fabs(impostors - meshes) <= meshes * kMostLevelOff);
}

namespace {

// Suns off the eye's side: across the view (the eye on the tree's +Z side), behind the crown, and low
// in front of it. The leaves under a far pixel face every way: some of them catch a sun from the
// side, which their mean normal (facing the eye) does not.
constexpr Vec3 kSunsOffAxis[] = {{1.0f, 0.35f, 0.0f}, {0.3f, 0.35f, -1.0f}, {-0.4f, 0.3f, 1.0f}};
constexpr float kSunNameScale = 10.0f;  // a sun's x and z, in tenths, in its pictures' names

double crown_level(RenderStage& stage, Vec3 to_sun, float impostor_from, const std::vector<std::size_t>& pixels) {
  const std::string name = std::string("impostor_look_aside_") + (impostor_from == kNever ? "mesh_" : "impostor_") +
                           std::to_string(static_cast<int>(to_sun.x * kSunNameScale)) + "_" +
                           std::to_string(static_cast<int>(to_sun.z * kSunNameScale));
  const Picture tree = draw_tree_in(stage, look_scene(kLookEye, kOneSample, to_sun), impostor_from, false, name);
  return mean_level(tree, pixels);
}

}  // namespace

TEST_CASE("a far crown's impostor is lit as its mesh under a sun from the side, behind or low in front") {
  RenderStage stage(kSide, kSide);
  const Picture empty = draw_look(stage, kLookEye, kOneSample, kNever, true, "impostor_look_empty");
  const Picture mesh = draw_look(stage, kLookEye, kOneSample, kNever, false, "impostor_look_mesh");
  const std::vector<std::size_t> pixels = tree_pixels(mesh, empty);
  REQUIRE(!pixels.empty());
  for (const Vec3 to_sun : kSunsOffAxis) {
    CAPTURE(to_sun.x);
    CAPTURE(to_sun.z);
    const double meshes = crown_level(stage, to_sun, kNever, pixels);
    const double impostors = crown_level(stage, to_sun, kAlways, pixels);
    MESSAGE("crown brightness: mesh " << meshes << ", impostor " << impostors);
    CHECK(std::fabs(impostors - meshes) <= meshes * kMostAsideLevelOff);
  }
}

TEST_CASE("a far impostor drawn with several samples a pixel keeps no stipple the smoothing cannot average") {
  RenderStage stage(kSide, kSide);
  stage.set_quality(preset_caps(QualityPreset::High));  // (lets the picture have several samples)
  const Picture empty = draw_look(stage, kFarLookEye, kOneSample, kNever, true, "impostor_grain_empty");
  const Picture one = draw_look(stage, kFarLookEye, kOneSample, kAlways, false, "impostor_grain_one_sample");
  const Picture several =
      draw_look(stage, kFarLookEye, kSeveralSamples, kAlways, false, "impostor_grain_several_samples");
  const std::vector<std::size_t> pixels = tree_pixels(one, empty);
  const double plain = grain(one, pixels);
  const double sampled = grain(several, pixels);
  MESSAGE("crown grain: one sample a pixel " << plain << ", several " << sampled);
  REQUIRE(!pixels.empty());
  CHECK(sampled <= plain * kMostGrainGained);
}

namespace {

// --- A far crown of cut-out leaves ------------------------------------------------------------

constexpr Eye kCardsEye{60.0f, 15.0f};  // far: each leaf a few pixels, read from its picture's small copies
constexpr int kLeafPicture = 0;
constexpr int kLeafPictureSide = 256;  // texels across the leaf's picture
constexpr float kCardCutoff = 0.3f;    // (its small copies cover about half: over it)
// Share of the impostor's brightness the far mesh's may differ by: the 5% every impostor's light
// is held to. (A crown's edge is no longer dimmed by the empty texels round it, which brought the
// sun from the side within 5%, and this crown, under the sun high in front, to some 3% brighter.)
constexpr double kMostCardsLevelOff = 0.05;
const ::Color kLeafTexel{120, 170, 70, 255};  // a pale leaf: its picture's surround darkens it a lot
const ::Color kAroundLeaf{0, 0, 0, 0};        // round the leaf: black, cut out
constexpr float kLeafCenter = 0.5f;           // the leaf's middle, down its picture
constexpr float kTexelMiddle = 0.5f;          // a texel's middle, from its corner

ImageData png_of(const Image& image) {
  constexpr const char* kPng = ".png";
  int count = 0;
  unsigned char* bytes = ExportImageToMemory(image, kPng, &count);
  ImageData data{{bytes, bytes + count}, kPng};
  MemFree(bytes);
  return data;
}

// Whether the texel at (`u`, `v`) of the leaf's picture is on the leaf: a triangle from its left
// edge's ends to its right edge's middle, the same either way up.
bool on_leaf(float u, float v) { return u <= 1.0f - 2.0f * std::fabs(v - kLeafCenter); }

// A leaf's picture: the leaf as its card's triangle shows it, on a black surround cut out round it
// (as a scanned leaf's often is), which only its smaller copies reach.
ImageData leaf_picture() {
  Image image = GenImageColor(kLeafPictureSide, kLeafPictureSide, kAroundLeaf);
  const auto side = static_cast<float>(kLeafPictureSide);
  for (int y = 0; y < kLeafPictureSide; ++y) {
    for (int x = 0; x < kLeafPictureSide; ++x) {
      if (on_leaf((static_cast<float>(x) + kTexelMiddle) / side, (static_cast<float>(y) + kTexelMiddle) / side))
        ImageDrawPixel(&image, x, y, kLeafTexel);
    }
  }
  ImageData data = png_of(image);
  UnloadImage(image);
  return data;
}

// The leaves' material: its picture's colors, cut out by its alpha.
MaterialDesc cut_out_leaves() {
  MaterialDesc material = green_leaves();
  material.base_color = {1.0f, 1.0f, 1.0f, 1.0f};
  material.base_color_image = kLeafPicture;
  material.alpha_mode = AlphaMode::Mask;
  material.alpha_cutoff = kCardCutoff;
  return material;
}

// The tree, each leaf showing the leaf's triangle of its picture (the trunk its corner: cut out
// far away, in the mesh and its impostor alike, and outside the crown measured).
MeshDesc card_tree_mesh() {
  MeshDesc mesh = tree_mesh();
  PrimitiveDesc& part = mesh.primitives[0];
  constexpr std::size_t kUvFloats = 2;
  constexpr std::size_t kTrunkSides = 4;
  constexpr std::size_t kCornersASide = 6;  // two triangles
  constexpr std::size_t kTrunkCorners = kTrunkSides * kCornersASide;
  const float leaf_uvs[] = {0.0f, 0.0f, 0.0f, 1.0f, 1.0f, kLeafCenter};  // a leaf's three corners (on_leaf)
  for (std::size_t corner = kTrunkCorners; corner < part.texcoords.size() / kUvFloats; ++corner) {
    const std::size_t of_leaf = corner % kCorners;
    part.texcoords[corner * kUvFloats] = leaf_uvs[of_leaf * kUvFloats];
    part.texcoords[corner * kUvFloats + 1] = leaf_uvs[of_leaf * kUvFloats + 1];
  }
  return mesh;
}

// The cut-out tree in the sun alone, under a flat sky with no haze: its pixels' brightness is
// its leaves' color as it is drawn.
SceneDesc cards_scene(Eye eye) {
  SceneDesc desc = stage_scene(eye);
  desc.nodes.push_back(forest_sun());
  desc.materials = {cut_out_leaves()};
  desc.meshes = {card_tree_mesh()};
  desc.images = {leaf_picture()};
  return desc;
}

}  // namespace

TEST_CASE("a far crown of cut-out leaves is as bright as its impostor, not darkened by what lies round its leaves") {
  RenderStage stage(kSide, kSide);
  const Picture empty = draw_tree_in(stage, cards_scene(kCardsEye), kNever, true, "impostor_cards_empty");
  const Picture mesh = draw_tree_in(stage, cards_scene(kCardsEye), kNever, false, "impostor_cards_mesh");
  const Picture impostor = draw_tree_in(stage, cards_scene(kCardsEye), kAlways, false, "impostor_cards_impostor");
  const std::vector<std::size_t> pixels = crown_inside(impostor, empty);  // (no sky through its holes)
  const double meshes = mean_level(mesh, pixels);
  const double impostors = mean_level(impostor, pixels);
  MESSAGE("crown brightness: far mesh " << meshes << ", impostor " << impostors);
  REQUIRE(!pixels.empty());
  CHECK(std::fabs(meshes - impostors) <= impostors * kMostCardsLevelOff);
}

namespace {

// --- A crown in its own shadow ---------------------------------------------------------------

// A crown in the sun from the side, its own shadow on it: a few leaves the sun shines through the
// gaps between onto most of them, or the full crown, whose far half from the sun its near half
// shades. The impostor's shadow, cast from where its pictures show the leaves, shades it as much as
// the mesh's own: not only what lies past a flat cut through the crown's middle (the near half,
// most of what the eye sees, left unshaded), nor in a hard edge along that cut.
constexpr int kSparseLeaves = 160;
constexpr int kCrownsLeaves[] = {kSparseLeaves, kLeaves};
constexpr Eye kShadeEyes[] = {{30.0f, 10.0f}, {60.0f, 10.0f}, {90.0f, 10.0f}};
constexpr Vec3 kSideToSun{1.0f, 0.35f, 0.0f};  // across the eye's view, a little over the crown
constexpr std::size_t kEnvironmentNode = 1;    // (stage_scene's: after the camera)
constexpr double kFullShadow = 1.0;            // the sun's shadows black but for the sky's light
constexpr double kShadeCascades = 4.0;         // fine enough for a leaf's shadow 90 m out
constexpr double kShadeReach = 200.0;          // meters: the sun's shadows reach past the tree
constexpr double kMostShadeOff = 0.03;         // of the light the shadow leaves, the impostor's may differ by

struct Shade {
  Eye eye;
  int leaves = 0;
};

SceneDesc shade_scene(Shade shade) {
  SceneDesc desc = look_scene(shade.eye, kOneSample);
  desc.meshes = {tree_mesh(shade.leaves)};
  desc.nodes.back().local.rotation = quat_look_rotation(-normalize(kSideToSun), Vec3::up());
  NodeDesc& environment = desc.nodes[kEnvironmentNode];
  environment.props[props::environment::kShadows] = kFullShadow;
  environment.props[props::environment::kShadowDistance] = kShadeReach;
  environment.props[props::environment::kShadowCascades] = kShadeCascades;
  return desc;
}

std::string shade_name(const std::string& what, Shade shade) {
  return "impostor_shade_" + what + "_" + std::to_string(shade.leaves) + "_" +
         std::to_string(static_cast<int>(shade.eye.distance)) + "m";
}

// How much the crown's own shadow darkens it: its brightness over `pixels` with the shadow, over
// that without.
double shaded_share(RenderStage& stage, Shade shade, float impostor_from, const std::vector<std::size_t>& pixels) {
  const std::string name = shade_name(impostor_from == kNever ? "mesh" : "impostor", shade);
  const Picture shadowed = draw_tree_in(stage, shade_scene(shade), impostor_from, false, name);
  const Picture unshadowed = draw_tree_in(stage, shade_scene(shade), impostor_from, false, name + "_unshadowed", true);
  return mean_level(shadowed, pixels) / std::max(mean_level(unshadowed, pixels), 1.0);
}

}  // namespace

TEST_CASE("a crown's impostor shades itself as much as its mesh, not as a flat cut through its middle") {
  RenderStage stage(kSide, kSide);
  for (const int leaves : kCrownsLeaves) {
    for (const Eye eye : kShadeEyes) {
      const Shade shade{eye, leaves};
      const Picture sky = draw_tree_in(stage, shade_scene(shade), kNever, true, shade_name("empty", shade));
      const Picture mesh = draw_tree_in(stage, shade_scene(shade), kNever, false, shade_name("mesh", shade));
      const std::vector<std::size_t> pixels = tree_pixels(mesh, sky);
      REQUIRE(!pixels.empty());
      const double meshes = shaded_share(stage, shade, kNever, pixels);
      const double impostors = shaded_share(stage, shade, kAlways, pixels);
      MESSAGE(leaves << " leaves, " << eye.distance << " m: share of the light its own shadow leaves: mesh " << meshes
                     << ", impostor " << impostors);
      CHECK(std::fabs(impostors - meshes) <= kMostShadeOff);
    }
  }
}
