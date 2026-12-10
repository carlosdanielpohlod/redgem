// A waterfall's shape (Waterfall.new's profile:, its foam pool): seen from the side, a sheet given
// a profile hugs the stepped rock face it falls down; seen from the front, at 45 degrees and from
// the side, its foam pool meets the rock with no straight hard edge.
#include <doctest/doctest.h>
#include <raylib.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>

#include "render_system/render_stage.hpp"
#include "scene/flowing_water.hpp"

using namespace redgem;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

constexpr int kSheetMaterial = 0;
constexpr int kPoolMaterial = 1;
constexpr int kRockMaterial = 2;
constexpr int kWaterMaterial = 3;
constexpr int kSide = 512;  // pixels across the pictures, and down

// --- The scene ----------------------------------------------------------------------------------

NodeDesc environment() {
  NodeDesc node;
  node.name = "Environment";
  node.props = {{"environment", true},
                {"ambient", 1.0},
                {"shadows", 1.0},
                {"ambient_occlusion", 0.0},
                {"bloom", 0.0},
                {"vignette", 0.0},
                {"fog_density", 0.0},
                {"auto_exposure", false},
                {"sky_top", std::string("#245ba0")},
                {"sky_horizon", std::string("#6a8fc0")}};
  return node;
}

NodeDesc sun() {
  NodeDesc node;
  node.name = "Sun";
  node.light = LightDesc{};
  node.light->intensity = 3.0f;
  node.local.rotation = quat_look_rotation(normalize(Vec3{0.3f, -1.0f, -0.4f}), {0.0f, 0.0f, 1.0f});
  return node;
}

NodeDesc camera(Vec3 from, Vec3 to, float fov) {
  NodeDesc node = test::camera_at(from);
  node.camera->fov_y_radians = fov;
  node.local.rotation = quat_look_rotation(to - from, Vec3::up());
  return node;
}

MaterialDesc rock_material() {
  MaterialDesc rock;
  rock.name = "Rock";
  rock.base_color = {0.24f, 0.12f, 0.08f, 1.0f};
  rock.roughness = 0.9f;
  return rock;
}

// A scene with a camera, the sun and the sky, and the waterfall's materials; meshes follow.
SceneDesc stage_scene(const NodeDesc& eye) {
  SceneDesc desc;
  desc.materials = {flowing_material("Sheet", WaterFlow::Fall, FlowLook{}),
                    flowing_material("Pool", WaterFlow::Pool, FlowLook{}), rock_material(),
                    flowing_material("Pond", WaterFlow::River, FlowLook{})};
  desc.nodes = {eye, environment(), sun()};
  return desc;
}

void add_object(SceneDesc& desc, MeshDesc mesh, Vec3 at, Vec3 scale = Vec3::one()) {
  NodeDesc node;
  node.name = mesh.name;
  node.mesh = static_cast<int>(desc.meshes.size());
  node.local.position = at;
  node.local.scale = scale;
  desc.meshes.push_back(std::move(mesh));
  desc.nodes.push_back(node);
}

// A block of rock from `low` to `high` (its corners).
void add_rock(SceneDesc& desc, Vec3 low, Vec3 high) {
  add_object(desc, test::cube_mesh(kRockMaterial), (low + high) * 0.5f, high - low);
}

Picture draw(RenderStage& stage, const SceneDesc& desc, const std::string& name) {
  stage.set_clock(0.0);
  stage.upload(desc);
  return stage.draw(Scene::from_desc(desc), name);
}

int channels(::Color c) { return c.r + c.g + c.b; }
::Color pixel(const Picture& picture, int x, int y) {
  return picture
      .pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(picture.width) + static_cast<std::size_t>(x)];
}
int difference(const Picture& a, const Picture& b, int x, int y) {
  const ::Color p = pixel(a, x, y);
  const ::Color q = pixel(b, x, y);
  return std::abs(p.r - q.r) + std::abs(p.g - q.g) + std::abs(p.b - q.b);
}

// --- A sheet down a stepped face ----------------------------------------------------------------

// Three walls of rock, each 3 m high, each a meter further out than the one over it (toward +z),
// the lip at the top of the first. The sheet's profile keeps it kClearance out from each wall and
// over each ledge.
constexpr float kWall = 3.0f;   // meters: each wall's height
constexpr float kLedge = 1.0f;  // and how far each ledge reaches out
constexpr int kWalls = 3;
constexpr float kRockWidth = 6.0f;  // meters across (along x)
constexpr float kRockDepth = 4.0f;  // how far back each block goes
constexpr float kClearance = 0.15f;
constexpr float kSheetWidth = 2.0f;
constexpr Vec3 kLip{0.0f, kWall * kWalls, 0.0f};

// Seen from the side, far off and narrow, so a meter is as many pixels at every height.
constexpr float kSideDistance = 40.0f;
constexpr float kSideFov = 0.42f;  // radians
constexpr float kSideHeight = kWall * kWalls * 0.5f;
constexpr int kSeen = 40;       // a pixel this unlike the sky beside it is the rock
constexpr int kSheetSeen = 12;  // and one this unlike the rock alone is the sheet (thin, seen edge-on)
// Rows of the picture to measure: each wall's span but for this far from its top and bottom.
constexpr float kAwayFromLedges = 0.5f;
constexpr float kMostGap = 0.35f;    // meters the sheet may be out from the wall (its clearance, its bow
                                     // and its thickness, seen from the side)
constexpr float kFewMisses = 0.02f;  // of the rows: where it is hidden in the rock or far from it

// The wall `index` (0 the top one): its face's z and its bottom's height.
float wall_face(int index) { return kLedge * static_cast<float>(index); }
float wall_bottom(int index) { return kWall * static_cast<float>(kWalls - 1 - index); }

void add_stepped_face(SceneDesc& desc) {
  for (int wall = 0; wall < kWalls; ++wall) {
    const float face = wall_face(wall);
    add_rock(desc, {-kRockWidth * 0.5f, 0.0f, face - kRockDepth}, {kRockWidth * 0.5f, wall_bottom(wall) + kWall, face});
  }
}

// Over the lip, then down each wall kClearance out from it and out over its ledge to the next one.
std::vector<FallStep> stepped_profile() {
  std::vector<FallStep> profile{{kClearance * 2.0f, kClearance, 0.0f}};  // over the lip and down
  for (int wall = 0; wall + 1 < kWalls; ++wall) {
    const float down = kLip.y - wall_bottom(wall) - kClearance;
    profile.push_back({down, wall_face(wall) + kClearance, 0.0f});
    profile.push_back({down, wall_face(wall + 1) + kClearance, 0.0f});
  }
  return profile;
}

SceneDesc stepped_scene(bool with_sheet) {
  const Vec3 eye{kSideDistance, kSideHeight, wall_face(1)};
  SceneDesc desc = stage_scene(camera(eye, {0.0f, kSideHeight, wall_face(1)}, kSideFov));
  desc.materials[kSheetMaterial].water.aeration = kMostAeration;  // white: it shows edge-on
  add_stepped_face(desc);
  if (!with_sheet) return desc;
  FallShape fall;
  fall.points = {kLip, {0.0f, 0.0f, wall_face(kWalls - 1) + kClearance}};
  fall.profile = stepped_profile();
  fall.width = kSheetWidth;
  fall.density = 1.0f;
  add_object(desc, fall_mesh("Fall", fall, kSheetMaterial, kPoolMaterial, kLip), kLip);
  return desc;
}

float pixels_per_meter() { return static_cast<float>(kSide) / (2.0f * kSideDistance * std::tan(kSideFov * 0.5f)); }

// The picture's row at `height` meters, seen from the side.
int row_at(float height) {
  return static_cast<int>(static_cast<float>(kSide) * 0.5f - (height - kSideHeight) * pixels_per_meter());
}

// Seen from the side (looking down -x), out from the rock (+z) is to the left. The rock's edge in a
// row: the first pixel from the left where the picture of it alone is unlike the sky beside it.
int rock_edge(const Picture& rock, int y) {
  const int sky = channels(pixel(rock, 0, y));
  for (int x = 0; x < rock.width; ++x)
    if (std::abs(channels(pixel(rock, x, y)) - sky) > kSeen) return x;
  return rock.width;
}

// The furthest out the sheet shows in a row (the first pixel from the left unlike the rock alone),
// or -1 where it does not show in front of the rock.
int sheet_edge(const Picture& rock, const Picture& sheet, int y, int edge) {
  for (int x = 0; x < edge; ++x)
    if (difference(sheet, rock, x, y) > kSheetSeen) return x;
  return -1;
}

// Of the rows down each wall, the share where the sheet is hidden or more than kMostGap out.
float missed_rows(const Picture& rock, const Picture& sheet) {
  int rows = 0;
  int missed = 0;
  for (int wall = 0; wall < kWalls; ++wall) {
    const float bottom = wall_bottom(wall) + kAwayFromLedges;
    for (int y = row_at(bottom + kWall - kAwayFromLedges * 2.0f); y <= row_at(bottom); ++y) {
      const int edge = rock_edge(rock, y);
      const int out = sheet_edge(rock, sheet, y, edge);
      const bool far = out < 0 || static_cast<float>(edge - out) > kMostGap * pixels_per_meter();
      ++rows;
      if (far) ++missed;
    }
  }
  return static_cast<float>(missed) / static_cast<float>(std::max(rows, 1));
}

}  // namespace

TEST_CASE("a waterfall given a profile hugs the stepped rock face it falls down") {
  RenderStage stage(kSide, kSide);
  const Picture rock = draw(stage, stepped_scene(false), "waterfall_steps_rock");
  const Picture sheet = draw(stage, stepped_scene(true), "waterfall_steps_sheet");
  const float missed = missed_rows(rock, sheet);
  MESSAGE("rows away from the rock: ", missed);
  CHECK(missed < kFewMisses);
}

namespace {

// --- A foam pool against a cliff ----------------------------------------------------------------

// A cliff whose face is at z = 0, a pond in front of it, and a pool round the foot of a fall just
// out from it: more than half of the pool reaches back into the rock.
constexpr float kPool = 3.0f;
constexpr Vec3 kFoot{0.0f, 0.0f, 0.5f};
constexpr Vec3 kPoolLip{0.0f, 6.0f, 0.0f};
constexpr float kViewFov = 0.9f;
constexpr float kViewDistance = 11.0f;
constexpr float kViewHeight = 4.0f;
constexpr int kFoamSeen = 60;         // a pixel this much brighter with the pool than without is its foam
constexpr int kHardStep = 90;         // and one this much brighter than the next pixel is a hard edge
constexpr float kRhoStep = 1.5f;      // pixels: a line's bins
constexpr int kAngles = 180;          // one a degree
constexpr int kSomeFoam = 2000;       // pixels of foam: the pool shows
constexpr int kLongestStraight = 60;  // pixels of hard edge on one line (the rock cut one 200 long)

// How far out from the pool's middle the cliff's face (z = 0) stands each way.
std::vector<float> cliff_stops() {
  std::vector<float> stops;
  for (int way = 0; way <= kPoolDirections; ++way) {
    const Vec3 direction = pool_direction(way);
    stops.push_back(direction.z < 0.0f ? kFoot.z / -direction.z : kNoPoolStop);
  }
  return stops;
}

// A pool against a cliff, seen from `yaw` round it: on a pond (its bed 0.8 m down), or on dry level
// rock just under it.
SceneDesc pool_scene(float yaw, bool with_pool, bool dry = false) {
  const Vec3 eye{std::sin(yaw) * kViewDistance, kViewHeight, std::cos(yaw) * kViewDistance};
  SceneDesc desc = stage_scene(camera(eye, kFoot, kViewFov));
  add_rock(desc, {-8.0f, -2.0f, -4.0f}, {8.0f, 7.0f, 0.0f});
  const RiverShape pond{{{{0.0f, 0.0f, -2.0f}, 12.0f}, {{0.0f, 0.0f, 9.0f}, 12.0f}}, 0.3f, 0.0f};
  if (!dry) add_object(desc, river_mesh("Pond", pond, kWaterMaterial, {}), {});
  add_rock(desc, {-8.0f, -2.5f, -4.0f}, {8.0f, dry ? 0.0f : -0.8f, 10.0f});  // the pond's bed, or the ground
  if (!with_pool) return desc;
  FallShape fall;
  fall.points = {kPoolLip, kFoot};
  fall.pool = kPool;
  fall.pool_stops = cliff_stops();  // (in a game, the physics finds them)
  MeshDesc mesh = fall_mesh("Fall", fall, kSheetMaterial, kPoolMaterial, {});
  mesh.primitives.erase(mesh.primitives.begin());  // the pool alone: its outline is what is measured
  add_object(desc, std::move(mesh), {});
  return desc;
}

bool foam(const Picture& pooled, const Picture& bare, int x, int y) {
  return channels(pixel(pooled, x, y)) - channels(pixel(bare, x, y)) > kFoamSeen;
}

int foam_pixels(const Picture& pooled, const Picture& bare) {
  int count = 0;
  for (int y = 0; y < pooled.height; ++y)
    for (int x = 0; x < pooled.width; ++x) count += foam(pooled, bare, x, y) ? 1 : 0;
  return count;
}

// Whether the foam's outline is hard at (x, y): foam there, none at a pixel beside it, and much
// brighter than it.
bool hard_outline(const Picture& pooled, const Picture& bare, int x, int y) {
  if (!foam(pooled, bare, x, y)) return false;
  constexpr std::array<std::array<int, 2>, 4> kBeside{{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};
  for (const auto& step : kBeside) {
    const int nx = x + step[0];
    const int ny = y + step[1];
    if (foam(pooled, bare, nx, ny)) continue;
    if (channels(pixel(pooled, x, y)) - channels(pixel(pooled, nx, ny)) > kHardStep) return true;
  }
  return false;
}

// The most hard outline pixels on one straight line (a Hough transform over them).
int longest_straight_edge(const Picture& pooled, const Picture& bare) {
  const float diagonal = std::hypot(static_cast<float>(pooled.width), static_cast<float>(pooled.height));
  const int bins = static_cast<int>(2.0f * diagonal / kRhoStep) + 1;
  std::vector<int> votes(static_cast<std::size_t>(kAngles * bins), 0);
  for (int y = 1; y + 1 < pooled.height; ++y) {
    for (int x = 1; x + 1 < pooled.width; ++x) {
      if (!hard_outline(pooled, bare, x, y)) continue;
      for (int angle = 0; angle < kAngles; ++angle) {
        const float theta = static_cast<float>(angle) * kPi / static_cast<float>(kAngles);
        const float rho = static_cast<float>(x) * std::cos(theta) + static_cast<float>(y) * std::sin(theta);
        const int bin = static_cast<int>((rho + diagonal) / kRhoStep);
        ++votes[static_cast<std::size_t>(angle * bins + bin)];
      }
    }
  }
  return *std::max_element(votes.begin(), votes.end());
}

constexpr std::array<float, 3> kYaws{0.0f, 0.785f, 1.45f};  // front, 45 degrees, the side
constexpr std::array<const char*, 3> kYawNames{"front", "45", "side"};

}  // namespace

TEST_CASE("a waterfall's foam pool meets the rock with no straight hard edge, seen from any side") {
  RenderStage stage(kSide, kSide);
  for (std::size_t view = 0; view < kYaws.size(); ++view) {
    const std::string name = std::string("waterfall_pool_edge_") + kYawNames[view];
    const Picture bare = draw(stage, pool_scene(kYaws[view], false), name + "_bare");
    const Picture pooled = draw(stage, pool_scene(kYaws[view], true), name);
    const int straight = longest_straight_edge(pooled, bare);
    MESSAGE(std::string(kYawNames[view]), ": ", straight, " pixels of hard edge on one line");
    CHECK(straight < kLongestStraight);
  }
}

TEST_CASE("a waterfall's foam pool on dry level ground shows as much as on a pond") {
  RenderStage stage(kSide, kSide);
  const int pond = foam_pixels(draw(stage, pool_scene(kYaws[0], true), "waterfall_pool_pond"),
                               draw(stage, pool_scene(kYaws[0], false), "waterfall_pool_pond_bare"));
  const int dry = foam_pixels(draw(stage, pool_scene(kYaws[0], true, true), "waterfall_pool_dry"),
                              draw(stage, pool_scene(kYaws[0], false, true), "waterfall_pool_dry_bare"));
  CHECK(pond > kSomeFoam);
  CHECK(dry > pond / 2);
}
