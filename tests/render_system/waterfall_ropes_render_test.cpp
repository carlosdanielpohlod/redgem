// A falling sheet's ropes (Waterfall.new's rope_spacing:, rope_length:, rope_irregularity:), seen
// head-on: as far apart across it as asked, as long down it as asked (short ones break off and start
// again on the way down), and uneven when irregular, not one regular stripe after another.
#include <doctest/doctest.h>
#include <raylib.h>

#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

#include "render_system/render_stage.hpp"
#include "scene/flowing_water.hpp"

using namespace redgem;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

constexpr int kSheetMaterial = 0;
constexpr int kRockMaterial = 1;
constexpr int kSide = 768;  // pixels across the pictures, and down
constexpr Vec3 kLip{0.0f, 7.0f, 0.0f};
constexpr Vec3 kFoot{0.0f, 0.0f, 1.5f};
constexpr float kSheetWidth = 7.0f;  // meters: its frayed sides well out of the band
constexpr Vec3 kEye{0.0f, 3.5f, 12.0f};
constexpr Vec3 kLookAt{0.0f, 3.5f, 0.0f};
constexpr float kFov = 0.7f;  // radians: the sheet fills the picture's middle
// The picture's band measured: well inside the sheet's sides, down its white lower part.
constexpr float kLeft = 0.34f;
constexpr float kRight = 0.66f;
constexpr float kTop = 0.35f;
constexpr float kBottom = 0.8f;
constexpr float kRowGap = 0.12f;  // of the picture's height: rows this far apart (about a meter) are compared
constexpr int kSmoothing = 2;     // pixels each side a row is averaged over (the ropes, not their fine strands),
constexpr int kBroad = 48;        // and each side the mean round it is taken over (wider than a wide rope)
constexpr std::size_t kRowStep = 4;
// What is asked of the ropes, and how much each must show.
constexpr float kWide = 2.0f;          // of the usual spacing
constexpr float kShort = 0.8f;         // meters: well under the drop
constexpr double kFewer = 0.8;         // of the usual ropes across: twice as far apart shows this few at most
constexpr double kLong = 0.55;         // how alike the usual ropes are a meter down at least (they run on: 0.68),
constexpr double kBroken = 0.45;       // short ones at most (they break off: 0.24),
constexpr double kLessRegular = 0.12;  // and how much less alike irregular ones are at least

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
  node.local.rotation = quat_look_rotation(normalize(Vec3{0.4f, -0.6f, -0.7f}), {0.0f, 0.0f, 1.0f});
  return node;
}

NodeDesc eye() {
  NodeDesc node = test::camera_at(kEye);
  node.camera->fov_y_radians = kFov;
  node.local.rotation = quat_look_rotation(kLookAt - kEye, Vec3::up());
  return node;
}

MaterialDesc rock_material() {
  MaterialDesc rock;
  rock.name = "Rock";
  rock.base_color = {0.05f, 0.04f, 0.035f, 1.0f};
  rock.roughness = 0.9f;
  return rock;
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

// A whole sheet down a dark cliff, its ropes as asked.
SceneDesc sheet_scene(const SheetRopes& ropes) {
  SceneDesc desc;
  desc.materials = {flowing_material("Sheet", WaterFlow::Fall, FlowLook{}), rock_material()};
  desc.materials[kSheetMaterial].water.ropes = ropes;
  desc.nodes = {eye(), environment(), sun()};
  FallShape fall;
  fall.points = {kLip, kFoot};
  fall.width = kSheetWidth;
  fall.density = 1.0f;
  add_object(desc, fall_mesh("Fall", fall, kSheetMaterial, kSheetMaterial, kLip), kLip);
  add_object(desc, test::cube_mesh(kRockMaterial), {0.0f, 3.0f, -1.5f}, {20.0f, 12.0f, 2.0f});
  return desc;
}

Picture draw(RenderStage& stage, const SheetRopes& ropes, const std::string& name) {
  const SceneDesc desc = sheet_scene(ropes);
  stage.set_clock(0.0);
  stage.upload(desc);
  return stage.draw(Scene::from_desc(desc), name);
}

// --- What the ropes look like ---------------------------------------------------------------------

int channels(::Color c) { return c.r + c.g + c.b; }

// The mean brightness of the pixels of row `y` within `reach` of `x`.
double mean_around(const Picture& picture, int y, int x, int reach) {
  double sum = 0.0;
  for (int near = -reach; near <= reach; ++near)
    sum += channels(picture.pixels[static_cast<std::size_t>(y * picture.width + x + near)]);
  return sum / (2 * reach + 1);
}

// A row of the band across the sheet: its ropes, each pixel averaged with its neighbors (not their
// fine strands), less the mean round it (not the light's slow change across the sheet).
std::vector<double> row_across(const Picture& picture, int y) {
  const int left = static_cast<int>(kLeft * static_cast<float>(picture.width));
  const int right = static_cast<int>(kRight * static_cast<float>(picture.width));
  std::vector<double> row;
  for (int x = left; x < right; ++x)
    row.push_back(mean_around(picture, y, x, kSmoothing) - mean_around(picture, y, x, kBroad));
  return row;
}

// The rows of the band, `kRowStep` apart.
std::vector<int> band_rows(const Picture& picture) {
  std::vector<int> rows;
  const auto height = static_cast<float>(picture.height);
  for (int y = static_cast<int>(kTop * height); y < static_cast<int>(kBottom * height); y += kRowStep)
    rows.push_back(y);
  return rows;
}

// Where a row turns from darker to lighter than round it: the left edge of each rope.
std::vector<std::size_t> rope_edges(const std::vector<double>& row) {
  std::vector<std::size_t> edges;
  for (std::size_t x = 1; x < row.size(); ++x)
    if (row[x - 1] < 0.0 && row[x] >= 0.0) edges.push_back(x);
  return edges;
}

double correlation(const std::vector<double>& a, const std::vector<double>& b) {
  double ab = 0.0;
  double aa = 0.0;
  double bb = 0.0;
  for (std::size_t i = 0; i < a.size(); ++i) {
    ab += a[i] * b[i];
    aa += a[i] * a[i];
    bb += b[i] * b[i];
  }
  return ab / std::sqrt(aa * bb + 1e-9);
}

// How alike the sheet is a meter further down (1: each rope runs on unchanged, a regular stripe).
double alike_further_down(const Picture& picture) {
  const int gap = static_cast<int>(kRowGap * static_cast<float>(picture.height));
  double sum = 0.0;
  int count = 0;
  for (const int y : band_rows(picture)) {
    if (y + gap >= static_cast<int>(kBottom * static_cast<float>(picture.height))) break;
    sum += correlation(row_across(picture, y), row_across(picture, y + gap));
    ++count;
  }
  return sum / count;
}

// How many ropes a row of the band crosses, on average.
double ropes_across(const Picture& picture) {
  const std::vector<int> rows = band_rows(picture);
  double ropes = 0.0;
  for (const int y : rows) ropes += static_cast<double>(rope_edges(row_across(picture, y)).size());
  return ropes / static_cast<double>(rows.size());
}

}  // namespace

TEST_CASE("a falling sheet's ropes are as far apart and as long as asked, and uneven when irregular") {
  RenderStage stage(kSide, kSide);
  const Picture usual = draw(stage, SheetRopes{}, "waterfall_ropes_usual");
  const Picture wide =
      draw(stage, SheetRopes{kSheetRopeSpacing * kWide, kSheetRopeLength, 0.0f}, "waterfall_ropes_wide");
  const Picture short_ropes = draw(stage, SheetRopes{kSheetRopeSpacing, kShort, 0.0f}, "waterfall_ropes_short");
  const Picture irregular =
      draw(stage, SheetRopes{kSheetRopeSpacing, kSheetRopeLength, 1.0f}, "waterfall_ropes_irregular");
  CHECK(ropes_across(wide) < ropes_across(usual) * kFewer);
  CHECK(alike_further_down(usual) > kLong);
  CHECK(alike_further_down(short_ropes) < kBroken);
  CHECK(alike_further_down(irregular) < alike_further_down(usual) - kLessRegular);
}
