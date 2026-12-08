// Grass blades the graphics card shapes: their meshes, the blades of a picture, and the grid their
// patches are laid on.

#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <optional>
#include <set>
#include <utility>
#include <vector>

#include "render/blade_columns.hpp"
#include "scene/blade_levels.hpp"
#include "scene/blade_mesh.hpp"
#include "scene/scatter.hpp"

using namespace redgem;

namespace {

constexpr int kBlades = 7;
constexpr int kSegments = 4;
constexpr int kMaterial = 3;
constexpr std::size_t kPerPosition = 3;
constexpr float kRadius = 0.4f;
constexpr float kLongest = 0.9f;

BladeLook look_of(int blades, int segments) {
  BladeLook look;
  look.blades = blades;
  look.segments = segments;
  look.radius = kRadius;
  look.longest = kLongest;
  return look;
}

constexpr int kWidth = 8;
constexpr int kHeight = 10;
constexpr std::size_t kChannels = 4;
constexpr std::uint8_t kSolid = 255;
constexpr int kBladeColumn = 2;
constexpr int kShortColumn = 5;
constexpr int kBladeTop = 1;
constexpr int kBladeRows = 8;  // rows 1 to 8
constexpr int kShortRows = 1;  // too short to be a blade

// A picture clear but for a long blade down one column and a speck in another.
std::vector<std::uint8_t> picture() {
  std::vector<std::uint8_t> rgba(static_cast<std::size_t>(kWidth * kHeight) * kChannels, 0);
  const auto paint = [&rgba](int x, int y) {
    rgba[(static_cast<std::size_t>(y * kWidth + x)) * kChannels + 3] = kSolid;
  };
  for (int y = kBladeTop; y < kBladeTop + kBladeRows; ++y) paint(kBladeColumn, y);
  for (int y = 0; y < kShortRows; ++y) paint(kShortColumn, y);
  return rgba;
}

constexpr float kCell = 2.0f;
constexpr std::uint32_t kSeed = 5;

ScatterRequest field_box() {
  ScatterRequest request;
  request.low = {-4.0f, 0.0f, -2.0f};
  request.high = {4.0f, 0.0f, 2.0f};  // 4 x 2 cells of 2 m
  request.seed = kSeed;
  return request;
}

}  // namespace

TEST_CASE("a blade mesh holds each blade's vertices and triangles, its blades numbered in its positions") {
  const MeshDesc mesh = blade_mesh("Tuft blades", look_of(kBlades, kSegments), kMaterial);
  REQUIRE(mesh.primitives.size() == 1);
  const PrimitiveDesc& part = mesh.primitives.front();
  CHECK(part.material == kMaterial);
  CHECK(part.positions.size() / kPerPosition == kBlades * blade_vertices(kSegments));
  CHECK(part.indices.size() / 3 == kBlades * blade_triangles(kSegments));
  CHECK(primitive_shape_problem(part).empty());
  CHECK(mesh.blades.any());
  const BladeVertex root = blade_vertex(part, 0);
  CHECK(root.blade == 0);
  CHECK(root.along == doctest::Approx(0.0f));
  CHECK(root.side == doctest::Approx(-1.0f));
  const BladeVertex tip = blade_vertex(part, part.positions.size() / kPerPosition - 1);
  CHECK(tip.blade == kBlades - 1);
  CHECK(tip.along == doctest::Approx(1.0f));
  CHECK(tip.side == doctest::Approx(0.0f));
}

TEST_CASE("a one-segment blade is a single triangle to its tip") {
  CHECK(blade_vertices(1) == 3);
  CHECK(blade_triangles(1) == 1);
  CHECK(blade_triangles(kSegments) == 2 * (kSegments - 1) + 1);
}

TEST_CASE("a blade mesh's bounds hold every blade it may grow, and its segments stay within the limit") {
  const MeshDesc mesh = blade_mesh("Tuft blades", look_of(kBlades, kMostBladeSegments + 3), kMaterial);
  CHECK(mesh.blades.segments == kMostBladeSegments);
  CHECK(mesh.bounds.valid);
  CHECK(mesh.bounds.max.y == doctest::Approx(kLongest));
  const float reach = kRadius + kLongest + 0.5f * kBladeWidth;  // and half a blade's width
  CHECK(mesh.bounds.max.x == doctest::Approx(reach));
  CHECK(mesh.bounds.min.z == doctest::Approx(-reach));
}

namespace {

constexpr int kAtlasColumns = 4;
constexpr int kAtlasRows = 2;
constexpr float kCardAspect = 0.5f;
constexpr float kCardWiden = 2.0f;
constexpr float kCardKept = 0.25f;  // of its cards a level keeps toward the next: the rest grow twice as long

BladeLook card_look(int cards, int segments) {
  BladeLook look = look_of(cards, segments);
  look.cards = {kAtlasColumns, kAtlasRows, kCardAspect, 0.0f, false, {}};
  return look;
}

}  // namespace

TEST_CASE("a card mesh holds two vertices at each segment's start and two at its tip, two triangles a segment") {
  const MeshDesc mesh = blade_mesh("Litter cards", card_look(kBlades, kSegments), kMaterial);
  REQUIRE(mesh.primitives.size() == 1);
  const PrimitiveDesc& part = mesh.primitives.front();
  CHECK(mesh.blades.draws_cards());
  CHECK(part.positions.size() / kPerPosition == kBlades * card_vertices(kSegments));
  CHECK(part.indices.size() / 3 == kBlades * card_triangles(kSegments));
  CHECK(primitive_shape_problem(part).empty());
  const std::size_t last = part.positions.size() / kPerPosition - 1;
  const BladeVertex root = blade_vertex(part, 0);
  CHECK(root.along == doctest::Approx(0.0f));
  CHECK(root.side == doctest::Approx(-1.0f));
  const BladeVertex tip = blade_vertex(part, last);
  CHECK(tip.blade == kBlades - 1);
  CHECK(tip.along == doctest::Approx(1.0f));
  CHECK(tip.side == doctest::Approx(1.0f));  // (a card's tip is as wide as its root)
  CHECK(blade_vertex(part, last - 1).side == doctest::Approx(-1.0f));
}

TEST_CASE("a one-segment card is a quad") {
  CHECK(card_vertices(1) == 4);
  CHECK(card_triangles(1) == 2);
  CHECK(card_triangles(kSegments) == 2 * kSegments);
}

TEST_CASE("a card mesh's bounds hold its longest, widest cards, grown as its level is and as it thins") {
  BladeLook look = card_look(kBlades, kSegments);
  look.widen = kCardWiden;
  look.kept = kCardKept;
  const MeshDesc mesh = blade_mesh("Litter cards", look, kMaterial);
  const float longest = kLongest * kCardWiden * 2.0f;  // (1 / sqrt(kCardKept): twice)
  CHECK(mesh.bounds.max.y == doctest::Approx(longest));
  CHECK(mesh.bounds.min.y == doctest::Approx(-longest));  // (curled into the ground)
  const float reach = kRadius + longest * (1.0f + 0.5f * kCardAspect);
  CHECK(mesh.bounds.max.x == doctest::Approx(reach));
  CHECK(mesh.bounds.min.z == doctest::Approx(-reach));
}

TEST_CASE("the blades of a picture are its long runs of solid texels, a column each") {
  const std::vector<std::uint8_t> rgba = picture();
  const auto columns = render_math::blade_columns(rgba.data(), kWidth, kHeight);
  REQUIRE(columns.size() == 1);
  CHECK(columns.front().u == doctest::Approx((kBladeColumn + 0.5f) / kWidth));
  CHECK(columns.front().v_tip == doctest::Approx(static_cast<float>(kBladeTop) / kHeight));
  CHECK(columns.front().v_root == doctest::Approx(static_cast<float>(kBladeTop + kBladeRows) / kHeight));
  CHECK(render_math::column_floats(columns).size() == render_math::kFloatsPerBladeColumn);
}

TEST_CASE("a picture without blades gives one column, the whole of it") {
  const std::vector<std::uint8_t> clear(static_cast<std::size_t>(kWidth * kHeight) * kChannels, 0);
  const auto columns = render_math::blade_columns(clear.data(), kWidth, kHeight);
  REQUIRE(columns.size() == 1);
  CHECK(columns.front().v_tip == doctest::Approx(0.0f));
  CHECK(columns.front().v_root == doctest::Approx(1.0f));
  CHECK(render_math::blade_columns(nullptr, 0, 0).size() == 1);
}

TEST_CASE("a picture with more blades than the shader takes keeps them spread over all of it") {
  constexpr int kWide = render_math::kMostBladeColumns * 3;
  std::vector<std::uint8_t> rgba(static_cast<std::size_t>(kWide * kHeight) * kChannels, kSolid);
  const auto columns = render_math::blade_columns(rgba.data(), kWide, kHeight);
  REQUIRE(columns.size() == render_math::kMostBladeColumns);
  CHECK(columns.front().u < 0.1f);
  CHECK(columns.back().u > 0.9f);
}

TEST_CASE("a grid of patches puts one in each cell, the same for the same seed") {
  const std::vector<Transform> places = grid_places(field_box(), kCell, {});
  REQUIRE(places.size() == 8);
  std::set<std::pair<int, int>> cells;
  for (const Transform& place : places) {
    cells.insert({static_cast<int>(std::floor((place.position.x + 4.0f) / kCell)),
                  static_cast<int>(std::floor((place.position.z + 2.0f) / kCell))});
  }
  CHECK(cells.size() == places.size());
  const std::vector<Transform> again = grid_places(field_box(), kCell, {});
  CHECK(again.front().position.x == doctest::Approx(places.front().position.x));
}

TEST_CASE("a grid leaves out the cells with no ground under them") {
  const GroundProbe west_only = [](Vec3 above, float) -> std::optional<GroundHit> {
    if (above.x > 0.0f) return std::nullopt;
    return GroundHit{{above.x, 0.0f, above.z}, Vec3::up()};
  };
  const std::vector<Transform> places = grid_places(field_box(), kCell, west_only);
  CHECK(places.size() == 4);
  for (const Transform& place : places) CHECK(place.position.x <= 0.0f);
}

TEST_CASE("a grid's cells divide the box evenly: no copies crowd its far edges") {
  ScatterRequest request = field_box();
  request.high.x = 6.0f;  // 10 m across: 11 cells of about 0.9 m
  constexpr float kAbout = 0.9f;
  const std::size_t cells = grid_cells(request, kAbout);
  const std::vector<Transform> places = grid_places(request, kAbout, {});
  CHECK(places.size() == cells);
  std::size_t on_edge = 0;
  for (const Transform& place : places) {
    CHECK(place.position.x >= request.low.x);
    CHECK(place.position.x <= request.high.x);
    on_edge += place.position.x == request.high.x ? 1 : 0;
  }
  CHECK(on_edge == 0);
}

TEST_CASE("a grid far too fine for any budget is counted without overflowing") {
  ScatterRequest request = field_box();
  request.low = {-1.0e9f, 0.0f, -1.0e9f};
  request.high = {1.0e9f, 0.0f, 1.0e9f};
  CHECK(grid_cells(request, 1.0e-3f) > kMaxScatteredCopies);
}

namespace {

constexpr float kFade = 6.0f;
constexpr float kEnd = 55.0f;
constexpr float kMid = 18.0f;
constexpr float kFar = 40.0f;
constexpr int kNearBlades = 60;

std::vector<BladeLevel> three_levels() {
  BladeLook near = look_of(kNearBlades, 5);
  BladeLook mid = look_of(kNearBlades / 2, 2);
  BladeLook far = look_of(kNearBlades / 4, 1);
  return {{near, 0.0f}, {mid, kMid}, {far, kFar}};
}

}  // namespace

TEST_CASE(
    "each level thins over the second half of its own distances toward the next, and is drawn as it at the switch") {
  std::vector<BladeLevel> levels = three_levels();
  thin_levels(levels, kEnd, kFade);
  const BladeLook& near = levels[0].look;
  CHECK(near.thin_from == doctest::Approx(kMid * kThinStart));
  CHECK(near.thin_to == doctest::Approx(kMid));
  CHECK(near.thins_to_switch);
  CHECK(near.kept == doctest::Approx(0.5f));
  CHECK(near.next_segments == 2);
  const BladeLook& mid = levels[1].look;
  CHECK(mid.thin_from == doctest::Approx(kMid + kFade + (kFar - kMid - kFade) * kThinStart));
  CHECK(mid.thin_to == doctest::Approx(kFar));
  CHECK(mid.widen == doctest::Approx(std::sqrt(2.0f)));
  CHECK(levels[2].look.widen == doctest::Approx(2.0f));
}

TEST_CASE("the last level thins out to none over the field's last fade, and not without one") {
  std::vector<BladeLevel> levels = three_levels();
  thin_levels(levels, kEnd, kFade);
  const BladeLook& far = levels.back().look;
  CHECK(far.thin_from == doctest::Approx(kEnd - kFade));
  CHECK(far.thin_to == doctest::Approx(kEnd));
  CHECK_FALSE(far.thins_to_switch);
  CHECK(far.kept == doctest::Approx(0.0f));
  CHECK(far.next_segments == 0);
  std::vector<BladeLevel> unfaded = three_levels();
  thin_levels(unfaded, kEnd, 0.0f);
  CHECK(unfaded.back().look.kept == doctest::Approx(1.0f));
}

TEST_CASE("drawn nearer by the quality, a level thins nearer: toward a switch all of it, toward the end by as much") {
  std::vector<BladeLevel> levels = three_levels();
  thin_levels(levels, kEnd, kFade);
  constexpr float kReach = 0.5f;
  const ThinSpan near = thin_span(levels.front().look, kReach);
  CHECK(near.from == doctest::Approx(kMid * kThinStart * kReach));
  CHECK(near.to == doctest::Approx(kMid * kReach));
  const ThinSpan last = thin_span(levels.back().look, kReach);
  CHECK(last.to == doctest::Approx(kEnd * kReach));
  CHECK(last.from == doctest::Approx(kEnd * kReach - kFade));
}

TEST_CASE("a blade mesh's bounds hold its seed stems and tufts") {
  BladeLook look = look_of(kBlades, kSegments);
  look.stems = 0.5f;
  look.stem_length = 1.5f;
  look.tufts = 3;
  look.tuft_radius = 0.1f;
  const MeshDesc mesh = blade_mesh("Tuft blades", look, kMaterial);
  CHECK(mesh.bounds.max.y == doctest::Approx(kLongest * 1.5f));
  CHECK(mesh.bounds.max.x >= kRadius + 0.1f + kLongest * 1.5f);
}

TEST_CASE("a blade mesh's bounds hold its stems' spikelets") {
  BladeLook look = look_of(kBlades, kSegments);
  look.stems = 0.5f;
  look.stem_length = 1.5f;
  look.spikelets = 4;
  look.spikelet_length = 0.2f;
  const MeshDesc mesh = blade_mesh("Panicles", look, kMaterial);
  CHECK(mesh.bounds.max.y == doctest::Approx(kLongest * 1.5f * 1.2f));
}

TEST_CASE("a removed field's blade meshes are emptied, but not one another set still draws, nor any other mesh") {
  BladeLook look;
  look.blades = 4;
  SceneDesc desc;
  desc.meshes = {blade_mesh("Base", look, 0), blade_mesh("Level", look, 0), blade_mesh("Shared", look, 0),
                 MeshDesc{"Plain", {PrimitiveDesc{}}, {}, {}, {}}};
  ScatterSet gone;
  gone.mesh = 0;
  gone.lods = {ScatterLod{1, 0.0f, {}}, ScatterLod{2, 0.0f, {}}, ScatterLod{3, 0.0f, {}}};
  ScatterSet kept;
  kept.mesh = 2;
  empty_unused_blade_meshes(desc, {kept}, gone);
  CHECK(desc.meshes[0].primitives.empty());
  CHECK_FALSE(desc.meshes[0].blades.any());
  CHECK(desc.meshes[1].primitives.empty());
  CHECK_FALSE(desc.meshes[2].primitives.empty());  // (the kept set draws it)
  CHECK_FALSE(desc.meshes[3].primitives.empty());  // (no blades: not the field's own)
}
