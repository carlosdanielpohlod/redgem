#include "render/impostor_atlas.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

#include "render/scatter_details.hpp"
#include "render/screen_levels.hpp"
#include "scene/impostor.hpp"
#include "scene/props.hpp"
#include "scene/scene.hpp"

using namespace redgem;
using namespace redgem::render_math;

namespace {

constexpr float kClose = 1e-5f;
constexpr int kAtlasSide = 256;
constexpr std::uint8_t kOpaque = 255;
constexpr std::uint8_t kMiddleDepth = 128;
constexpr std::uint8_t kRed = 200;
constexpr int kImpostor = kFirstImpostorMesh;
constexpr float kFade = 4.0f;
constexpr float kFar = 300.0f;
constexpr float kImpostorFrom = 150.0f;
constexpr float kLodFrom = 40.0f;

bool same(Vec3 a, Vec3 b) { return approx_equal(a, b, kClose); }

// A set of one mesh with a lighter one from kLodFrom, drawn to kFar, its impostor from `from`.
ScatterSet forest(float from) {
  ScatterSet set;
  set.mesh = 0;
  set.lods = {{1, kLodFrom, {}}};
  set.fade = kFade;
  set.visible_to = kFar;
  set.impostor.from = from;
  return set;
}

// An atlas's two textures, nothing drawn on them.
ImpostorPixels empty_pixels(const ImpostorAtlas& atlas) {
  const auto bytes = static_cast<std::size_t>(atlas.side) * static_cast<std::size_t>(atlas.side) * kImpostorChannels;
  ImpostorPixels pixels{std::vector<std::uint8_t>(bytes, 0), std::vector<std::uint8_t>(bytes, kMiddleDepth)};
  return pixels;
}

std::size_t texel_at(const ImpostorAtlas& atlas, int x, int y) {
  return (static_cast<std::size_t>(y) * static_cast<std::size_t>(atlas.side) + static_cast<std::size_t>(x)) *
         kImpostorChannels;
}

}  // namespace

TEST_CASE("an impostor atlas is a power of two from 256 to 4096 pixels across") {
  CHECK(impostor_atlas_allowed(kSmallestImpostorAtlas));
  CHECK(impostor_atlas_allowed(kDefaultImpostorAtlas));
  CHECK(impostor_atlas_allowed(kLargestImpostorAtlas));
  CHECK_FALSE(impostor_atlas_allowed(kSmallestImpostorAtlas / 2));
  CHECK_FALSE(impostor_atlas_allowed(kLargestImpostorAtlas * 2));
  CHECK_FALSE(impostor_atlas_allowed(1000));
}

TEST_CASE("an impostor's grid has 4 to 32 pictures a side, each at least 32 pixels across") {
  CHECK(impostor_views_allowed(kFewestImpostorViews, kSmallestImpostorAtlas));
  CHECK(impostor_views_allowed(kDefaultImpostorViews, kDefaultImpostorAtlas));
  CHECK(impostor_views_allowed(kMostImpostorViews, kLargestImpostorAtlas));
  CHECK_FALSE(impostor_views_allowed(kFewestImpostorViews - 1, kDefaultImpostorAtlas));
  CHECK_FALSE(impostor_views_allowed(kMostImpostorViews + 1, kLargestImpostorAtlas));
  CHECK_FALSE(impostor_views_allowed(kMostImpostorViews, kSmallestImpostorAtlas));  // 8 pixels a picture
  CHECK(fitted_impostor_views(kDefaultImpostorViews, kDefaultImpostorAtlas) == kDefaultImpostorViews);
  CHECK(fitted_impostor_views(kDefaultImpostorViews, kSmallestImpostorAtlas) ==
        kSmallestImpostorAtlas / kSmallestImpostorView);
  CHECK(impostor_views_allowed(fitted_impostor_views(kMostImpostorViews, kSmallestImpostorAtlas),
                               kSmallestImpostorAtlas));
}

TEST_CASE("the hemi-octahedral grid has the top in its middle and the horizon round its edges") {
  const GridPoint top = hemi_octahedral(Vec3::up());
  CHECK(top.u == doctest::Approx(0.5f));
  CHECK(top.v == doctest::Approx(0.5f));
  CHECK(same(hemi_direction({0.5f, 0.5f}), Vec3::up()));
  for (const GridPoint edge : {GridPoint{0.0f, 0.3f}, GridPoint{1.0f, 0.7f}, GridPoint{0.2f, 1.0f}}) {
    CHECK(hemi_direction(edge).y == doctest::Approx(0.0f).epsilon(kClose));
  }
}

TEST_CASE("a direction comes back from its grid point, and one below the horizon is taken at it") {
  for (const Vec3 toward : {Vec3{0.3f, 0.8f, -0.5f}, Vec3{-0.9f, 0.1f, 0.2f}, Vec3{0.0f, 0.2f, 1.0f}}) {
    CHECK(same(hemi_direction(hemi_octahedral(toward)), normalize(toward)));
  }
  const Vec3 below{0.6f, -0.4f, 0.2f};
  CHECK(same(hemi_direction(hemi_octahedral(below)), normalize(Vec3{0.6f, 0.0f, 0.2f})));
}

TEST_CASE("a cell's share of the atlas is its whole pixels, when the pictures do not divide the side") {
  constexpr int kSide = 1024;
  constexpr int kViews = 12;  // 85 pixels a cell, 4 left over
  const ImpostorAtlas atlas{kViews, kSide};
  CHECK(cell_side(atlas) == kSide / kViews);
  CHECK(cell_share(atlas) == doctest::Approx(static_cast<float>(kSide / kViews) / kSide));
  CHECK(cell_share(atlas) < 1.0f / kViews);
}

TEST_CASE("a picture's clear edge grows with its cell, and its smaller copies stop before they mix pictures") {
  constexpr int kLargeSide = 2048;
  constexpr int kSmallSide = 256;
  constexpr int kSmallViews = 8;
  const ImpostorAtlas large{kDefaultImpostorViews, kLargeSide};  // 170 pixels a cell
  const ImpostorAtlas small{kSmallViews, kSmallSide};            // 32 pixels a cell
  CHECK(cell_padding(large) == cell_side(large) / kImpostorPaddingShare);
  CHECK(cell_padding(small) == kLeastImpostorPadding);
  for (const ImpostorAtlas& atlas : {large, small}) {
    CHECK((1 << deepest_atlas_level(atlas)) <= cell_padding(atlas));  // a texel within the clear edge
    CHECK((2 << deepest_atlas_level(atlas)) > cell_padding(atlas));   // and the next level's past it
  }
}

TEST_CASE("an impostor starts where a pixel of its pictures covers at most two of the screen's") {
  constexpr float kRadius = 3.0f;
  constexpr float kHeight = 720.0f;
  constexpr float kTan = 0.5f;
  const ImpostorAtlas fine{kDefaultImpostorViews, kDefaultImpostorAtlas};
  const ImpostorAtlas coarse{kDefaultImpostorViews, kDefaultImpostorAtlas / 2};
  const float from = sharp_impostor_from(fine, kRadius, kHeight, kTan);
  // There the sphere shows twice its picture's pixels across.
  const float shown = kRadius * kHeight / (from * kTan);
  CHECK(shown == doctest::Approx(static_cast<float>(picture_side(fine)) * kWidestImpostorTexel));
  CHECK(sharp_impostor_from(coarse, kRadius, kHeight, kTan) > from);               // a coarser one starts farther
  CHECK(sharp_impostor_from(fine, kRadius, kHeight * 2.0f, kTan) > from);          // and on a larger screen
  CHECK(sharp_impostor_from(fine, kRadius, 0.0f, kTan) == doctest::Approx(0.0f));  // no view yet: no limit
  // Reckoned for the height in steps, a window dragged a few pixels taller keeps it.
  CHECK(sharp_view_height(kSharpHeightStep * 3 + 1) == kSharpHeightStep * 3);
  CHECK(sharp_view_height(kSharpHeightStep * 4 - 1) == kSharpHeightStep * 3);
}

TEST_CASE("an object's impostor_views property is made as fine as its atlas holds") {
  constexpr double kFrom = 100.0;
  constexpr double kSmallAtlas = 512.0;
  constexpr double kTooMany = 32.0;
  constexpr int kSmallAtlasViews = 512 / kSmallestImpostorView;
  SceneDesc desc;
  NodeDesc tree;
  tree.name = "Tree";
  tree.props = {{props::kImpostorFrom, kFrom}, {props::kImpostorAtlas, kSmallAtlas}, {props::kImpostorViews, kTooMany}};
  desc.nodes = {tree};
  const Scene scene = Scene::from_desc(desc);
  const ImpostorDesc& impostor = scene.at(scene.find("Tree")).impostor;
  CHECK(impostor.on());
  CHECK(impostor.atlas == static_cast<int>(kSmallAtlas));
  CHECK(impostor.views == kSmallAtlasViews);
}

TEST_CASE("the atlas lays its pictures out cell by cell, each kept clear along its edges") {
  const ImpostorAtlas atlas{kDefaultImpostorViews, kAtlasSide};
  CHECK(cell_side(atlas) == kAtlasSide / kDefaultImpostorViews);
  const CellView view = frame_view(atlas, 3, 5);
  CHECK(view.x == 3 * cell_side(atlas) + cell_padding(atlas));
  CHECK(view.y == 5 * cell_side(atlas) + cell_padding(atlas));
  CHECK(view.side == cell_side(atlas) - 2 * cell_padding(atlas));
  CHECK(cell_inset(atlas) == doctest::Approx(static_cast<float>(cell_padding(atlas)) / cell_side(atlas)));
  CHECK(same(frame_direction(atlas, 0, 0), hemi_direction({0.0f, 0.0f})));
  CHECK(
      same(frame_direction(atlas, kDefaultImpostorViews - 1, kDefaultImpostorViews - 1), hemi_direction({1.0f, 1.0f})));
}

TEST_CASE("a picture's basis is right-handed and faces its eye, the top's included") {
  for (const Vec3 toward : {Vec3{0.0f, 0.0f, 1.0f}, Vec3{0.4f, 0.7f, 0.2f}, Vec3::up()}) {
    const ViewBasis basis = view_basis(toward);
    CHECK(same(basis.toward, normalize(toward)));
    CHECK(same(cross(basis.right, basis.up), basis.toward));
    CHECK(dot(basis.right, basis.up) == doctest::Approx(0.0f).epsilon(kClose));
  }
  const ViewBasis front = view_basis({0.0f, 0.0f, 1.0f});
  CHECK(same(front.right, {1.0f, 0.0f, 0.0f}));
  CHECK(same(front.up, Vec3::up()));
}

TEST_CASE("a copy is drawn with the three pictures nearest its eye, their weights adding up to 1") {
  const ImpostorAtlas atlas;
  const Vec3 on_frame = frame_direction(atlas, 2, 6);
  const auto exact = nearest_frames(atlas, on_frame);
  float total = 0.0f;
  for (const FrameWeight& frame : exact) total += frame.weight;
  CHECK(total == doctest::Approx(1.0f));
  const bool found = (exact[0].column == 2 && exact[0].row == 6 && exact[0].weight == doctest::Approx(1.0f)) ||
                     (exact[1].column == 2 && exact[1].row == 6) || (exact[2].column == 2 && exact[2].row == 6);
  CHECK(found);
  const Vec3 between = normalize(frame_direction(atlas, 2, 6) + frame_direction(atlas, 3, 6));
  for (const FrameWeight& frame : nearest_frames(atlas, between)) {
    CHECK(frame.weight >= -kClose);
    CHECK(frame.column >= 2);
    CHECK(frame.column <= 3);
  }
}

TEST_CASE("a bake's view fills the picture with the sphere, depths 0 nearest its eye") {
  const ImpostorSphere sphere{{1.0f, 2.0f, 3.0f}, 2.0f};
  const ViewBasis basis = view_basis({0.0f, 0.0f, 1.0f});
  const Matrix view = bake_view(sphere, basis);
  const auto apply = [&view](Vec3 p) {
    return Vec3{view.m0 * p.x + view.m4 * p.y + view.m8 * p.z + view.m12,
                view.m1 * p.x + view.m5 * p.y + view.m9 * p.z + view.m13,
                view.m2 * p.x + view.m6 * p.y + view.m10 * p.z + view.m14};
  };
  CHECK(same(apply(sphere.center), Vec3::zero()));
  CHECK(same(apply(sphere.center + basis.right * sphere.radius), {1.0f, 0.0f, 0.0f}));
  CHECK(same(apply(sphere.center + basis.toward * sphere.radius), {0.0f, 0.0f, -1.0f}));
}

TEST_CASE("an impostor's sphere reaches the mesh's farthest vertex, or its bounds' corner") {
  Bounds bounds;
  bounds.include({-1.0f, 0.0f, -1.0f});
  bounds.include({1.0f, 4.0f, 1.0f});
  const std::vector<float> vertices{0.0f, 4.0f, 0.0f, 0.5f, 2.0f, 0.0f};
  const ImpostorSphere sphere = impostor_sphere(bounds, {vertices.data()}, {2});
  CHECK(same(sphere.center, {0.0f, 2.0f, 0.0f}));
  CHECK(sphere.radius == doctest::Approx(2.0f));
  CHECK(impostor_sphere(bounds, {}, {}).radius == doctest::Approx(length(bounds.half_extents())));
}

TEST_CASE("texels a picture left empty take its cell's mean color and the normal toward its eye") {
  const ImpostorAtlas atlas{kDefaultImpostorViews, kAtlasSide};
  ImpostorPixels pixels = empty_pixels(atlas);
  const CellView view = frame_view(atlas, 1, 0);
  const std::size_t drawn = texel_at(atlas, view.x + 1, view.y + 1);
  pixels.color[drawn] = kRed;
  pixels.color[drawn + 3] = kOpaque;
  fill_background(pixels, atlas);
  const std::size_t empty = texel_at(atlas, view.x + 4, view.y + 4);
  CHECK(pixels.color[empty] == kRed);
  CHECK(pixels.color[empty + 3] == 0);  // (still empty: it is cut out)
  const Vec3 normal{pixels.surface[empty] / 255.0f * 2.0f - 1.0f, pixels.surface[empty + 1] / 255.0f * 2.0f - 1.0f,
                    pixels.surface[empty + 2] / 255.0f * 2.0f - 1.0f};
  CHECK(approx_equal(normal, frame_direction(atlas, 1, 0), 0.01f));
  CHECK(pixels.surface[empty + 3] == kMiddleDepth);
}

TEST_CASE("the impostor's quad has its corners at its UVs, counter-clockwise") {
  const PrimitiveDesc quad = impostor_quad();
  REQUIRE(quad.texcoords.size() == 8);
  CHECK(quad.indices.size() == 6);
  CHECK(quad.texcoords[2] == 1.0f);  // the second corner is to the right of the first
  CHECK(quad.texcoords[5] == 1.0f);  // the third above it
}

TEST_CASE("impostor meshes are numbered past any scene's") {
  CHECK(is_impostor_mesh(impostor_mesh(0)));
  CHECK(impostor_number(impostor_mesh(7)) == 7);
  CHECK_FALSE(is_impostor_mesh(1000));
}

TEST_CASE("a set's impostor is its last level, from its distance, cross-fading with the level before") {
  const std::vector<DrawnLevel> levels = drawn_levels(forest(kImpostorFrom), 1.0f, 0.5f, kFullReach, kImpostor);
  REQUIRE(levels.size() == 3);
  const DrawnLevel& before = levels[1];
  const DrawnLevel& impostor = levels[2];
  CHECK(impostor.mesh == kImpostor);
  CHECK(impostor.made);
  CHECK(impostor.source == 1);  // drawn from the last own level's records
  CHECK(impostor.span.from == doctest::Approx(kImpostorFrom));
  CHECK(impostor.span.to == doctest::Approx(kFar));
  CHECK(impostor.span.switch_in);
  CHECK(before.span.to == doctest::Approx(kImpostorFrom + kFade));
  CHECK(before.span.switch_out);
}

TEST_CASE("an impostor moved out to where it is sharp takes its last level out as far, keeping its length") {
  constexpr float kMoved = 30.0f;
  const ScatterSet moved = impostor_moved_out(forest(kImpostorFrom), kImpostorFrom + kMoved);
  CHECK(moved.impostor.from == doctest::Approx(kImpostorFrom + kMoved));
  CHECK(moved.lods.front().from == doctest::Approx(kLodFrom + kMoved));
  // An impostor that waited for its last level to fade in moves on from where it started.
  constexpr float kLateLevel = kImpostorFrom - 1.0f;  // fades in till past the impostor asked for
  ScatterSet late = forest(kImpostorFrom);
  late.lods.front().from = kLateLevel;
  const ScatterSet late_moved = impostor_moved_out(late, kImpostorFrom + kMoved);
  CHECK(impostor_from(late_moved) == doctest::Approx(kImpostorFrom + kMoved));
  CHECK(late_moved.lods.front().from + kFade == doctest::Approx(kImpostorFrom + kMoved));
  // Not moved nearer than it asked: as it was.
  const ScatterSet kept = impostor_moved_out(forest(kImpostorFrom), kImpostorFrom - kMoved);
  CHECK(kept.impostor.from == doctest::Approx(kImpostorFrom));
  CHECK(kept.lods.front().from == doctest::Approx(kLodFrom));
}

TEST_CASE("a set's impostor waits for its last level to fade in, and is left out where it would not fit") {
  const float early = kLodFrom + 1.0f;
  const std::vector<DrawnLevel> late = drawn_levels(forest(early), 1.0f, 0.5f, kFullReach, kImpostor);
  CHECK(late.back().span.from == doctest::Approx(kLodFrom + kFade));
  CHECK(drawn_levels(forest(kFar), 1.0f, 0.5f, kFullReach, kImpostor).back().mesh == 1);
  CHECK(drawn_levels(forest(kImpostorFrom), 1.0f, 0.5f).back().mesh == 1);  // none baked
  CHECK(drawn_levels(forest(std::numeric_limits<float>::infinity()), 1.0f, 0.5f, kFullReach, kImpostor).size() == 2);
}

TEST_CASE("an object's range is split where its impostor takes over") {
  ImpostorDesc impostor;
  const DrawnRange whole{0.0f, kFar};
  CHECK_FALSE(split_at_impostor(whole, impostor).impostor);
  impostor.from = kImpostorFrom;
  const ImpostorSplit split = split_at_impostor(whole, impostor);
  REQUIRE(split.impostor);
  const float fade = kImpostorFrom * kImpostorFadeShare;
  CHECK(split.mesh.to == doctest::Approx(kImpostorFrom + fade));
  CHECK(split.mesh.switch_out);
  CHECK(split.impostor->from == doctest::Approx(kImpostorFrom));
  CHECK(split.impostor->to == doctest::Approx(kFar));
  CHECK(split.impostor->fade == doctest::Approx(fade));
  CHECK(split.impostor->switch_in);
  impostor.from = kFar;
  CHECK_FALSE(split_at_impostor(whole, impostor).impostor);
}

TEST_CASE("a level that took over from a nearer one keeps its fade toward its impostor") {
  ImpostorDesc impostor;
  impostor.from = kImpostorFrom;
  const DrawnRange level{kLodFrom, kFar, kFade, true, false};
  const ImpostorSplit split = split_at_impostor(level, impostor);
  REQUIRE(split.impostor);
  CHECK(split.mesh.fade == doctest::Approx(kFade));
  CHECK(split.impostor->fade == doctest::Approx(kFade));
  CHECK(split.mesh.to == doctest::Approx(kImpostorFrom + kFade));
}
