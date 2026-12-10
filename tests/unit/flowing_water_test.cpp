// Flowing water's paths, meshes and materials (scene/flow_path.hpp, scene/flowing_water.hpp), a
// waterfall's mist (scene/fall_mist.hpp), and rivers as water the columns under them are in
// (scene/water_volume.hpp).
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <vector>

#include "scene/fall_mist.hpp"
#include "scene/flow_path.hpp"
#include "scene/flowing_water.hpp"
#include "scene/water_geometry.hpp"
#include "scene/water_volume.hpp"

using namespace redgem;

namespace {

constexpr float kTolerance = 1e-3f;
constexpr float kSpacing = 0.5f;
constexpr float kWidth = 4.0f;
constexpr std::size_t kSpeed = 0;  // in TEXCOORD_1
constexpr std::size_t kWhite = 1;
constexpr std::size_t kAlong = 1;          // in TEXCOORD_0
constexpr std::size_t kRiverColumns = 11;  // vertices across a river: 9 on its surface, a skirt each side
constexpr std::size_t kSheetColumns = 17;  // across a falling sheet
constexpr std::size_t kSheetMiddle = 8;
constexpr float kSkirtDrop = 0.25f;
constexpr float kMostTurnDegrees = 10.0f;  // between one row of a sheet's middle and the next
constexpr std::size_t kLeastLipRows = 8;   // rows in the bend over a lip, from level to 60 degrees down
constexpr float kBentPitch = -0.866f;      // sin(60 degrees)
constexpr float kDegrees = 57.2958f;
constexpr float kHalfTurnedCosine = 0.8f;  // a face turned more than about 35 degrees from another
constexpr float kAboveFoot = 1.0f;         // meters: above where a sheet feathers out into its pool

// A river down a hillside: level, a steep drop, level again.
std::vector<FlowPoint> stepped_path() {
  return {{{0.0f, 10.0f, 0.0f}, kWidth},
          {{0.0f, 10.0f, 10.0f}, kWidth},
          {{0.0f, 6.0f, 14.0f}, kWidth},
          {{0.0f, 6.0f, 24.0f}, kWidth}};
}

float second_uv(const PrimitiveDesc& part, std::size_t vertex, std::size_t channel) {
  return part.texcoords1[vertex * 2 + channel];
}

float height_of(const PrimitiveDesc& part, std::size_t vertex) { return part.positions[vertex * 3 + 1]; }

Vec3 position_of(const PrimitiveDesc& part, std::size_t vertex) { return vec3_from(&part.positions[vertex * 3]); }

std::size_t vertex_count(const PrimitiveDesc& part) { return part.positions.size() / 3; }

// The middle of each row of a falling sheet, from its start down.
std::vector<Vec3> sheet_middle(const PrimitiveDesc& sheet) {
  std::vector<Vec3> middle;
  for (std::size_t row = 0; row * kSheetColumns < vertex_count(sheet); ++row)
    middle.push_back(position_of(sheet, row * kSheetColumns + kSheetMiddle));
  return middle;
}

// The sharpest turn (degrees) from one piece of a line to the next.
float sharpest_turn(const std::vector<Vec3>& line) {
  float sharpest = 0.0f;
  for (std::size_t i = 2; i < line.size(); ++i) {
    const float cosine = dot(normalize(line[i - 1] - line[i - 2]), normalize(line[i] - line[i - 1]));
    sharpest = std::max(sharpest, std::acos(std::clamp(cosine, -1.0f, 1.0f)) * kDegrees);
  }
  return sharpest;
}

// How many rows a sheet's middle takes to bend from level to 60 degrees down.
std::size_t rows_in_bend(const std::vector<Vec3>& line) {
  std::size_t rows = 0;
  for (std::size_t i = 1; i < line.size() && normalize(line[i] - line[i - 1]).y > kBentPitch; ++i) ++rows;
  return rows;
}

PrimitiveDesc sheet_of(const MeshDesc& mesh) { return mesh.primitives.front(); }

// The flow of the vertex nearest the middle of the river at `along` meters down it.
std::size_t middle_vertex_at(const PrimitiveDesc& part, float along) {
  std::size_t best = 0;
  float nearest = 1e9f;
  for (std::size_t vertex = 0; vertex < part.texcoords.size() / 2; ++vertex) {
    const float away = std::fabs(part.texcoords[vertex * 2 + kAlong] - along) + std::fabs(part.texcoords[vertex * 2]);
    if (away < nearest) {
      nearest = away;
      best = vertex;
    }
  }
  return best;
}

}  // namespace

TEST_CASE("a flow path is taken at even steps through its points, its ends included") {
  const std::vector<FlowSample> samples = sample_flow_path(stepped_path(), kSpacing);
  REQUIRE(samples.size() > 40);
  CHECK(approx_equal(samples.front().point, Vec3{0.0f, 10.0f, 0.0f}, kTolerance));
  CHECK(approx_equal(samples.back().point, Vec3{0.0f, 6.0f, 24.0f}, kTolerance));
  for (std::size_t i = 1; i < samples.size(); ++i) {
    CHECK(length(samples[i].point - samples[i - 1].point) == doctest::Approx(samples[1].distance).epsilon(0.05));
    CHECK(samples[i].distance > samples[i - 1].distance);
  }
}

TEST_CASE("a river's surface never climbs between points that only go down, and drops where they do") {
  const std::vector<FlowSample> samples = sample_flow_path(stepped_path(), kSpacing);
  float steepest = 0.0f;
  for (std::size_t i = 1; i < samples.size(); ++i) {
    CHECK(samples[i].point.y <= samples[i - 1].point.y + kTolerance);
    steepest = std::max(steepest, samples[i].drop);
  }
  CHECK(steepest > 0.5f);                    // the cascade
  CHECK(samples.front().drop < kTolerance);  // the level reach above it
}

TEST_CASE("a flow's across is level and to the right of the flow, and its along follows the slope") {
  const std::vector<FlowSample> samples = sample_flow_path(stepped_path(), kSpacing);
  for (const FlowSample& sample : samples) {
    CHECK(sample.across.y == doctest::Approx(0.0f));
    CHECK(length(sample.across) == doctest::Approx(1.0f));
    CHECK(dot(sample.across, sample.along) == doctest::Approx(0.0f).epsilon(kTolerance));
    CHECK(cross(sample.across, sample.along).y > 0.0f);  // their normal faces up
  }
}

TEST_CASE("a river runs faster and whiter down a steep step, and through a narrow, than where level") {
  RiverShape river{stepped_path(), 1.0f, 0.0f};
  const FlowSample level{{}, {0.0f, 0.0f, 1.0f}, {-1.0f, 0.0f, 0.0f}, kWidth, 0.0f, 0.0f};
  FlowSample steep = level;
  steep.drop = 1.0f;
  FlowSample narrow = level;
  narrow.width = kWidth / 2.0f;
  const FlowState calm = river_flow(river, level, kWidth);
  CHECK(calm.speed == doctest::Approx(1.0f));
  CHECK(calm.white == doctest::Approx(0.0f));
  CHECK(river_flow(river, steep, kWidth).speed > calm.speed * 3.0f);
  CHECK(river_flow(river, steep, kWidth).white == doctest::Approx(1.0f));
  CHECK(river_flow(river, narrow, kWidth).speed == doctest::Approx(2.0f));
  river.foam = 0.4f;
  CHECK(river_flow(river, level, kWidth).white == doctest::Approx(0.4f));
}

TEST_CASE("a river mesh carries its flow in its UV sets: meters across and along, speed and whiteness") {
  const RiverShape river{stepped_path(), 1.0f, 0.0f};
  const Vec3 origin{0.0f, 10.0f, 0.0f};
  const MeshDesc mesh = river_mesh("River", river, 3, origin);
  REQUIRE(mesh.primitives.size() == 1);
  const PrimitiveDesc& part = mesh.primitives.front();
  CHECK(part.material == 3);
  const std::size_t vertices = part.positions.size() / 3;
  REQUIRE(part.texcoords.size() == vertices * 2);
  REQUIRE(part.texcoords1.size() == vertices * 2);
  CHECK(part.indices.size() % 3 == 0);
  CHECK(height_of(part, 1) == doctest::Approx(0.0f));  // (from its origin, its first point)
  const std::size_t calm = middle_vertex_at(part, 2.0f);
  const std::size_t cascade = middle_vertex_at(part, 12.0f);
  CHECK(second_uv(part, cascade, kSpeed) > second_uv(part, calm, kSpeed));
  CHECK(second_uv(part, cascade, kWhite) > second_uv(part, calm, kWhite));
  CHECK(second_uv(part, 0, kWhite) >= 0.15f);  // a bank
  CHECK(mesh.bounds.valid);
  CHECK(mesh.bounds.min.y == doctest::Approx(-4.0f - kSkirtDrop).epsilon(kTolerance));
}

TEST_CASE("a river's triangles face up") {
  const MeshDesc mesh = river_mesh("River", RiverShape{stepped_path(), 1.0f, 0.0f}, 0, {});
  const PrimitiveDesc& part = mesh.primitives.front();
  for (std::size_t i = 0; i < part.indices.size(); i += 3) {
    const Vec3 a = vec3_from(&part.positions[part.indices[i] * 3]);
    const Vec3 b = vec3_from(&part.positions[part.indices[i + 1] * 3]);
    const Vec3 c = vec3_from(&part.positions[part.indices[i + 2] * 3]);
    CHECK(cross(b - a, c - a).y > 0.0f);
  }
}

TEST_CASE("water thrown off a lip arcs out and down to its foot, falling ever faster") {
  FallShape fall;
  fall.points = {{0.0f, 10.0f, 0.0f}, {0.0f, 2.0f, 2.0f}};
  fall.width = 3.0f;
  const std::vector<FlowPoint> curve = fall_curve(fall);
  REQUIRE(curve.size() > 3);
  CHECK(curve.front().point.z < 0.0f);  // it starts on the water before the lip
  CHECK(curve[1].point.z < 0.0f);
  CHECK(approx_equal(curve[2].point, fall.points.front(), kTolerance));
  CHECK(approx_equal(curve.back().point, fall.points.back(), kTolerance));
  CHECK(curve[3].point.y > 10.0f - 8.0f / static_cast<float>(curve.size()));  // it leaves the lip near level
  CHECK(curve.back().width > fall.width);                                     // and spreads
  CHECK(fall_speed(1.0f, 0.0f) == doctest::Approx(1.0f));
  CHECK(fall_speed(0.0f, 5.0f) == doctest::Approx(std::sqrt(2.0f * 9.81f * 5.0f)));
}

TEST_CASE("a waterfall's mesh is its sheet, thinner at its edges, and a foam pool at its foot") {
  FallShape fall;
  fall.points = {{0.0f, 10.0f, 0.0f}, {0.0f, 2.0f, 2.0f}};
  fall.width = 3.0f;
  fall.pool = 2.5f;
  const MeshDesc mesh = fall_mesh("Fall", fall, 1, 2, fall.points.front());
  REQUIRE(mesh.primitives.size() == 2);
  const PrimitiveDesc& sheet = mesh.primitives[0];
  const PrimitiveDesc& pool = mesh.primitives[1];
  CHECK(sheet.material == 1);
  CHECK(pool.material == 2);
  const std::size_t row = kSheetColumns * 20;
  CHECK(second_uv(sheet, row, kWhite) == doctest::Approx(0.0f));  // edge, then middle of a row
  CHECK(second_uv(sheet, row + kSheetMiddle, kWhite) > 0.5f);
  const std::size_t last = sheet.positions.size() / 3 - 1;
  CHECK(second_uv(sheet, last, kSpeed) > second_uv(sheet, 0, kSpeed));
  CHECK(height_of(pool, 0) == doctest::Approx(-8.0f + 0.04f));                             // over the water at its foot
  CHECK(second_uv(pool, 0, kWhite) == doctest::Approx(1.0f));                              // white in its middle
  CHECK(second_uv(pool, pool.positions.size() / 3 - 1, kWhite) == doctest::Approx(0.0f));  // none at its rim
  fall.pool = 0.0f;
  CHECK(fall_mesh("Fall", fall, 1, 2, {}).primitives.size() == 1);
}

TEST_CASE("flowing materials are water that flows; sheets and pools are layers over water") {
  const MaterialDesc river = flowing_material("River", WaterFlow::River, FlowLook{});
  CHECK(river.water.enabled);
  CHECK(river.water.flow == WaterFlow::River);
  CHECK(river.double_sided);
  CHECK_FALSE(water_layer(WaterFlow::River));
  CHECK_FALSE(water_layer(WaterFlow::Still));
  CHECK(water_layer(WaterFlow::Fall));
  CHECK(water_layer(WaterFlow::Pool));
}

TEST_CASE("a river on a slope is water: its height follows the slope, and sheets are not") {
  SceneDesc desc;
  desc.materials = {flowing_material("River", WaterFlow::River, FlowLook{}),
                    flowing_material("Fall", WaterFlow::Fall, FlowLook{})};
  desc.meshes = {river_mesh("River", RiverShape{stepped_path(), 1.0f, 0.0f}, 0, {})};
  FallShape fall;
  fall.points = {{20.0f, 10.0f, 0.0f}, {20.0f, 2.0f, 3.0f}};
  desc.meshes.push_back(fall_mesh("Fall", fall, 1, 1, {}));
  for (int mesh = 0; mesh < 2; ++mesh) {
    NodeDesc node;
    node.mesh = mesh;
    desc.nodes.push_back(node);
  }
  const Scene scene = Scene::from_desc(desc);
  const std::vector<WaterSurface> surfaces = water_surfaces(scene, desc);
  REQUIRE(surfaces.size() == 1);
  const auto upper = water_column_at(surfaces, 0.0f, 5.0f);
  const auto middle = water_column_at(surfaces, 0.0f, 12.0f);
  const auto lower = water_column_at(surfaces, 0.0f, 20.0f);
  REQUIRE(upper);
  REQUIRE(middle);
  REQUIRE(lower);
  CHECK(upper->height == doctest::Approx(10.0f).epsilon(kTolerance));
  CHECK(lower->height == doctest::Approx(6.0f).epsilon(kTolerance));
  CHECK(middle->height < 9.5f);
  CHECK(middle->height > 6.5f);
  CHECK_FALSE(water_column_at(surfaces, 20.0f, 1.5f));
}

TEST_CASE("a body touching a river on its slope meets the water at the slope's height there") {
  SceneDesc desc;
  desc.materials = {flowing_material("River", WaterFlow::River, FlowLook{})};
  desc.meshes = {river_mesh("River", RiverShape{stepped_path(), 1.0f, 0.0f}, 0, {})};
  NodeDesc node;
  node.mesh = 0;
  desc.nodes.push_back(node);
  const Scene scene = Scene::from_desc(desc);
  const std::vector<WaterSurface> surfaces = water_surfaces(scene, desc);
  REQUIRE(surfaces.size() == 1);
  const auto level = water_surface_height(surfaces.front(), 0.0f, 12.0f);
  REQUIRE(level);
  const Bounds body{{-0.3f, *level - 0.3f, 11.7f}, {0.3f, *level + 0.3f, 12.3f}, true};
  const auto contact = water_contact_point(surfaces.front(), body);
  REQUIRE(contact);
  CHECK(contact->y == doctest::Approx(*level).epsilon(0.05));
}

TEST_CASE("a waterfall's sheet bends over its lip in a round curve, with no corner") {
  FallShape arc;
  arc.points = {{0.0f, 10.0f, 0.0f}, {0.0f, 2.0f, 2.0f}};
  arc.width = 3.0f;
  FallShape steep = arc;  // a near straight drop along a curve of its own
  steep.points = {{0.0f, 10.0f, 0.0f}, {0.0f, 9.0f, 0.4f}, {0.0f, 2.0f, 0.8f}};
  for (const FallShape& fall : {arc, steep}) {
    const std::vector<Vec3> middle = sheet_middle(sheet_of(fall_mesh("Fall", fall, 0, 0, {})));
    REQUIRE(middle.size() > 20);
    CHECK(std::fabs(normalize(middle[1] - middle[0]).y) < 0.1f);  // level where it starts on the water
    CHECK(sharpest_turn(middle) < kMostTurnDegrees);
    CHECK(rows_in_bend(middle) >= kLeastLipRows);
  }
}

TEST_CASE("a waterfall's crest is bowed, and its sheet fades to nothing at its edges and foot, and starts at 0 m") {
  FallShape fall;
  fall.points = {{0.0f, 10.0f, 0.0f}, {0.0f, 2.0f, 2.0f}};
  fall.width = 3.0f;
  const PrimitiveDesc sheet = sheet_of(fall_mesh("Fall", fall, 0, 0, {}));
  for (std::size_t column = 0; column < kSheetColumns; ++column)  // the shader fades it in from there
    CHECK(sheet.texcoords[column * 2 + 1] == doctest::Approx(0.0f));
  CHECK(second_uv(sheet, kSheetMiddle, kWhite) == doctest::Approx(1.0f));  // whole where it starts
  for (std::size_t row = 0; row * kSheetColumns < vertex_count(sheet); ++row) {
    CHECK(second_uv(sheet, row * kSheetColumns, kWhite) == doctest::Approx(0.0f));
    CHECK(second_uv(sheet, row * kSheetColumns + kSheetColumns - 1, kWhite) == doctest::Approx(0.0f));
  }
  const std::size_t foot = vertex_count(sheet) - kSheetColumns;  // feathered out into the pool
  for (std::size_t column = 0; column < kSheetColumns; ++column)
    CHECK(second_uv(sheet, foot + column, kWhite) == doctest::Approx(0.0f));
  const std::size_t lip = kSheetColumns * 8;
  const float edge = position_of(sheet, lip).z;
  const float quarter = position_of(sheet, lip + kSheetMiddle / 2).z;
  const float middle = position_of(sheet, lip + kSheetMiddle).z;
  CHECK(middle > quarter);  // a smooth bow, ahead in its middle
  CHECK(quarter > edge);
}

TEST_CASE("a waterfall's sides fray over a wide band that wanders down the fall, each side its own way") {
  FallShape fall;
  fall.points = {{0.0f, 10.0f, 0.0f}, {0.0f, 2.0f, 2.0f}};
  fall.width = 3.0f;
  fall.density = 1.0f;
  const PrimitiveDesc sheet = sheet_of(fall_mesh("Fall", fall, 0, 0, {}));
  const std::size_t rows = vertex_count(sheet) / kSheetColumns;
  const std::size_t inside = 1;  // a column in from each edge: still thinning out, not whole
  float least = 1.0f;
  float most = 0.0f;
  float apart = 0.0f;  // the most the two sides differ at one row
  for (std::size_t row = kLeastLipRows; row + kLeastLipRows < rows; ++row) {
    const float left = second_uv(sheet, row * kSheetColumns + inside, kWhite);
    const float right = second_uv(sheet, row * kSheetColumns + kSheetColumns - 1 - inside, kWhite);
    CHECK(left < second_uv(sheet, row * kSheetColumns + kSheetMiddle, kWhite));
    least = std::min(least, left);
    most = std::max(most, left);
    apart = std::max(apart, std::fabs(left - right));
  }
  CHECK(most - least > 0.15f);  // ragged down the fall, not a straight cut
  CHECK(apart > 0.1f);          // and the two sides unlike each other
}

TEST_CASE("a waterfall must lead away from its lip, so it has a way to bend over it") {
  CHECK(falls_away({{0.0f, 10.0f, 0.0f}, {0.0f, 2.0f, 1.0f}}));
  CHECK(falls_away({{0.0f, 10.0f, 0.0f}, {0.0f, 5.0f, 0.0f}, {1.0f, 2.0f, 0.0f}}));
  CHECK_FALSE(falls_away({{0.0f, 10.0f, 0.0f}, {0.0f, 2.0f, 0.0f}}));
}

TEST_CASE("a waterfall's foam pool is a soft round blob: its rim smooth, not a circle, and clear") {
  FallShape fall;
  fall.points = {{0.0f, 10.0f, 0.0f}, {0.0f, 2.0f, 2.0f}};
  fall.pool = 2.0f;
  const MeshDesc mesh = fall_mesh("Fall", fall, 0, 1, {});
  const PrimitiveDesc& pool = mesh.primitives[1];
  const Vec3 middle = position_of(pool, 0);
  std::vector<float> rim;
  for (std::size_t vertex = vertex_count(pool) - 49; vertex < vertex_count(pool); ++vertex) {
    rim.push_back(length(position_of(pool, vertex) - middle));
    CHECK(second_uv(pool, vertex, kWhite) == doctest::Approx(0.0f));
  }
  CHECK(*std::max_element(rim.begin(), rim.end()) > *std::min_element(rim.begin(), rim.end()) * 1.15f);
  for (std::size_t i = 1; i < rim.size(); ++i) CHECK(std::fabs(rim[i] - rim[i - 1]) < 0.1f * fall.pool);
}

TEST_CASE("a river's edges slope down under its banks, with no hard rim") {
  const PrimitiveDesc part = river_mesh("River", RiverShape{stepped_path(), 1.0f, 0.0f}, 0, {}).primitives.front();
  const std::size_t rows = vertex_count(part) / kRiverColumns;
  for (std::size_t row = 0; row < rows; ++row) {
    const std::size_t first = row * kRiverColumns;
    CHECK(height_of(part, first) == doctest::Approx(height_of(part, first + 1) - kSkirtDrop));
    CHECK(height_of(part, first + kRiverColumns - 1) ==
          doctest::Approx(height_of(part, first + kRiverColumns - 2) - kSkirtDrop));
  }
}

TEST_CASE("a waterfall's basin is calm round water at its foot: its rim irregular, its edge sunk under the bank") {
  MeshDesc mesh;
  const Vec3 foot{1.0f, 2.0f, 3.0f};
  add_basin(mesh, 4.0f, 7, foot);
  REQUIRE(mesh.primitives.size() == 1);
  const PrimitiveDesc& basin = mesh.primitives.front();
  CHECK(basin.material == 7);
  const Vec3 level = foot - Vec3{0.0f, kBasinSink, 0.0f};  // a little under the foot, under a river there
  CHECK(approx_equal(position_of(basin, 0), level, kTolerance));
  CHECK(second_uv(basin, 0, kSpeed) > 0.0f);  // it drifts out from its middle, slowly
  CHECK(second_uv(basin, 0, kSpeed) < 1.0f);
  const std::size_t ring = 49;  // vertices round a ring
  std::vector<float> rim;
  for (std::size_t vertex = vertex_count(basin) - 2 * ring; vertex < vertex_count(basin) - ring; ++vertex) {
    rim.push_back(length(position_of(basin, vertex) - foot));
    CHECK(height_of(basin, vertex) == doctest::Approx(level.y));
    CHECK(height_of(basin, vertex + ring) == doctest::Approx(level.y - kSkirtDrop));
    CHECK(second_uv(basin, vertex, kSpeed) == doctest::Approx(0.0f));  // still at its rim
  }
  CHECK(*std::max_element(rim.begin(), rim.end()) > *std::min_element(rim.begin(), rim.end()) * 1.15f);
  CHECK(mesh.bounds.max.x > foot.x + 3.0f);
  add_basin(mesh, 0.0f, 7, foot);
  CHECK(mesh.primitives.size() == 1);  // no basin of no radius
  CHECK_FALSE(water_layer(WaterFlow::Basin));
}

TEST_CASE("a waterfall's crest is rounded down at its sides, with no square corners") {
  FallShape fall;
  fall.points = {{0.0f, 10.0f, 0.0f}, {0.0f, 2.0f, 2.0f}};
  fall.width = 3.0f;
  const PrimitiveDesc sheet = sheet_of(fall_mesh("Fall", fall, 0, 0, {}));
  const std::size_t start = 0;  // the first row, on the water before the lip
  const float edge = height_of(sheet, start);
  const float quarter = height_of(sheet, start + kSheetMiddle / 2);
  const float middle = height_of(sheet, start + kSheetMiddle);
  CHECK(middle > quarter);
  CHECK(quarter > edge);
}

TEST_CASE("a waterfall's basin is drawn first, under its sheet and pool") {
  FallShape fall;
  fall.points = {{0.0f, 10.0f, 0.0f}, {0.0f, 2.0f, 2.0f}};
  fall.pool = 2.0f;
  MeshDesc mesh = fall_mesh("Fall", fall, 1, 2, {});
  add_basin(mesh, 4.0f, 3, fall.points.back());
  REQUIRE(mesh.primitives.size() == 3);
  CHECK(mesh.primitives[0].material == 3);
  CHECK(mesh.primitives[1].material == 1);
  CHECK(mesh.primitives[2].material == 2);
}

TEST_CASE("a waterfall's sides are round like thick water's: their faces turn out toward their own side") {
  FallShape fall;
  fall.points = {{0.0f, 10.0f, 0.0f}, {0.0f, 2.0f, 2.0f}};
  fall.width = 3.0f;
  const PrimitiveDesc sheet = sheet_of(fall_mesh("Fall", fall, 0, 0, {}));
  const std::size_t row = kSheetColumns * 40;  // well down the fall
  const auto normal = [&sheet](std::size_t vertex) { return vec3_from(&sheet.normals[vertex * 3]); };
  const Vec3 middle = normal(row + kSheetMiddle);
  const Vec3 left = normal(row);
  const Vec3 right = normal(row + kSheetColumns - 1);
  CHECK(dot(left, middle) < kHalfTurnedCosine);  // turned well round, each its own way
  CHECK(dot(right, middle) < kHalfTurnedCosine);
  CHECK(dot(left - middle, right - middle) < 0.0f);
  CHECK(dot(normal(row + kSheetMiddle / 2), middle) == doctest::Approx(1.0f).epsilon(kTolerance));  // flat between
  const Vec3 across = position_of(sheet, row + kSheetColumns - 1) - position_of(sheet, row);
  CHECK(dot(right - left, across) > 0.0f);  // out toward its sides
}

TEST_CASE("a waterfall's density is how solid its sheet stays down to its foot") {
  FallShape fall;
  fall.points = {{0.0f, 10.0f, 0.0f}, {0.0f, 2.0f, 2.0f}};
  const auto above_foot = [&fall] {
    const PrimitiveDesc sheet = sheet_of(fall_mesh("Fall", fall, 0, 0, {}));
    const float foot = sheet.texcoords.back();
    return second_uv(sheet, middle_vertex_at(sheet, foot - kAboveFoot), kWhite);
  };
  fall.density = 1.0f;
  const float whole = above_foot();
  fall.density = kSheetDensity;
  const float usual = above_foot();
  fall.density = 0.1f;
  const float broken = above_foot();
  CHECK(whole > 0.9f);
  CHECK(usual < whole);
  CHECK(usual > 0.7f);
  CHECK(broken < 0.3f);
}

TEST_CASE("a falling sheet's material carries how soon it takes in air") {
  FallShape fall;
  fall.aeration = 2.0f;
  const MaterialDesc sheet = sheet_material("Sheet", fall, FlowLook{});
  CHECK(sheet.water.flow == WaterFlow::Fall);
  CHECK(sheet.water.aeration == doctest::Approx(2.0f));
  CHECK(flowing_material("River", WaterFlow::River, FlowLook{}).water.aeration == doctest::Approx(kSheetAeration));
}

TEST_CASE("a falling sheet's material carries how far its spray wets; a river's wets nothing") {
  FallShape fall;
  fall.wet = 3.0f;
  CHECK(sheet_material("Sheet", fall, FlowLook{}).water.wet == doctest::Approx(3.0f));
  CHECK(sheet_material("Sheet", FallShape{}, FlowLook{}).water.wet == doctest::Approx(kSheetWet));
  CHECK(flowing_material("River", WaterFlow::River, FlowLook{}).water.wet == doctest::Approx(0.0f));
}

TEST_CASE("a waterfall's mist made fainter has its puffs that much more see-through all their lives") {
  constexpr float kFainter = 0.25f;
  constexpr float kLived = 0.3f;  // of a puff's life: once it has faded in
  const OverLife<float> usual = fall_mist().burst.look.alpha;
  const OverLife<float> faint = fall_mist(kFainter).burst.look.alpha;
  REQUIRE(usual.at(kLived) > 0.0f);
  CHECK(faint.count == usual.count);
  CHECK(faint.at(kLived) == doctest::Approx(usual.at(kLived) * kFainter));
  CHECK(fall_mist(0.0f).burst.look.alpha.at(kLived) == doctest::Approx(0.0f));
  CHECK(fall_mist().rate == doctest::Approx(fall_mist(kFainter).rate));
}

namespace {

// A fall down a stepped face: down 3 m, out 1 m over a ledge, down 3 m more, as wide as each step says.
FallShape stepped_fall() {
  FallShape fall;
  fall.points = {{0.0f, 9.0f, 0.0f}, {0.0f, 0.0f, 2.2f}};
  fall.width = 2.0f;
  fall.profile = {{0.3f, 0.2f, 0.0f}, {2.9f, 0.2f, 3.0f}, {2.9f, 1.2f, 0.0f}, {5.9f, 1.2f, 2.4f}, {5.9f, 2.2f, 0.0f}};
  return fall;
}

float nearest_to(const std::vector<Vec3>& line, Vec3 point) {
  float nearest = 1e9f;
  for (const Vec3& at : line) nearest = std::min(nearest, length(at - point));
  return nearest;
}

constexpr float kHugged = 0.12f;     // meters: the most a hugging sheet's middle is off a step
constexpr std::size_t kQuarter = 4;  // a column halfway from a sheet's edge to its middle

}  // namespace

TEST_CASE("a waterfall given a profile runs straight through its steps, as wide at each as it says") {
  const FallShape fall = stepped_fall();
  const PrimitiveDesc sheet = sheet_of(fall_mesh("Fall", fall, 0, 0, fall.points.front()));
  const std::vector<Vec3> middle = sheet_middle(sheet);
  for (std::size_t step = 1; step < fall.profile.size(); ++step) {
    const Vec3 at{0.0f, -fall.profile[step].down, fall.profile[step].out};  // from the lip
    CHECK(nearest_to(middle, at) < kHugged);
  }
  const Vec3 halfway_down{0.0f, -1.6f, 0.2f};  // straight down the first wall, not bowed out from it
  CHECK(nearest_to(middle, halfway_down) < kHugged * 0.5f);
  const std::vector<FlowPoint> curve = fall_curve(fall);
  REQUIRE(curve.size() == fall.profile.size() + 4);  // the start before the lip, the lip, the steps, the foot
  CHECK(curve[4].width == doctest::Approx(3.0f));
  CHECK(curve[6].width == doctest::Approx(2.4f));
  CHECK(curve[5].width > fall.width);  // spreading by itself where a step gives no width
}

TEST_CASE("a waterfall's sides reach in and out down the fall, and fray more the further it has fallen") {
  FallShape fall;
  fall.points = {{0.0f, 10.0f, 0.0f}, {0.0f, 2.0f, 2.0f}};
  fall.width = 3.0f;
  fall.density = 1.0f;
  const PrimitiveDesc sheet = sheet_of(fall_mesh("Fall", fall, 0, 0, {}));
  const std::size_t rows = vertex_count(sheet) / kSheetColumns;
  float least = 1e9f;
  float most = 0.0f;
  for (std::size_t row = kLeastLipRows; row + kLeastLipRows < rows; ++row) {
    const Vec3 middle = position_of(sheet, row * kSheetColumns + kSheetMiddle);
    const float reach = std::fabs(position_of(sheet, row * kSheetColumns).x - middle.x);  // the left edge
    const float straight = std::fabs(position_of(sheet, row * kSheetColumns + kQuarter).x - middle.x) * 2.0f;
    least = std::min(least, reach / straight);
    most = std::max(most, reach / straight);
  }
  CHECK(most - least > 0.08f);  // its side no straight line
  const std::size_t inside = 2;
  const float high = second_uv(sheet, kLeastLipRows * kSheetColumns + inside, kWhite);
  const float low = second_uv(sheet, (rows - kLeastLipRows) * kSheetColumns + inside, kWhite);
  CHECK(low < high);
}

TEST_CASE("a waterfall's foam pool fades out softly before what stands in it, and is whole where nothing does") {
  FallShape fall;
  fall.points = {{0.0f, 10.0f, 0.0f}, {0.0f, 2.0f, 2.0f}};
  fall.pool = 3.0f;
  const auto whites = [&fall] {
    const PrimitiveDesc pool = fall_mesh("Fall", fall, 0, 1, {}).primitives[1];
    std::vector<float> white;
    for (std::size_t vertex = 0; vertex < vertex_count(pool); ++vertex)
      white.push_back(second_uv(pool, vertex, kWhite));
    return white;
  };
  const std::vector<float> open = whites();
  fall.pool_stops.assign(kPoolDirections + 1, kNoPoolStop);
  CHECK(whites() == open);  // nothing standing in it: as it was
  const float rock = 2.0f;  // farther out than the widest soft fade, so the middle stays whole
  fall.pool_stops.assign(kPoolDirections + 1, rock);
  const std::vector<float> walled = whites();
  const PrimitiveDesc pool = fall_mesh("Fall", fall, 0, 1, {}).primitives[1];
  const Vec3 middle = position_of(pool, 0);
  for (std::size_t vertex = 0; vertex < vertex_count(pool); ++vertex) {
    const float out = length(position_of(pool, vertex) - middle);
    if (out >= rock) CHECK(walled[vertex] == doctest::Approx(0.0f));         // none past the rock
    if (out < 0.1f) CHECK(walled[vertex] == doctest::Approx(open[vertex]));  // its middle whole
  }
}
