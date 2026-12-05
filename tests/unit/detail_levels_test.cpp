#include "scene/detail_levels.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <set>
#include <vector>

#include "detail_meshes.hpp"

using namespace redgem;
using namespace redgem::detail_levels;

namespace {

constexpr int kCells = 24;  // 1152 triangles
constexpr float kHalfShare = 0.5f;
constexpr float kSlack = 1.05f;  // how far past the share asked a level may stay
constexpr std::size_t kPerTriangle = 3;
constexpr std::size_t kPerPosition = 3;
constexpr int kOpaque = 0;
constexpr int kBlended = 1;

std::size_t triangles_of(const MeshDesc& mesh) { return mesh.primitives.front().indices.size() / kPerTriangle; }

// The vertices on the sheet's outline: its first and last rows and columns.
std::set<std::uint32_t> outline(int cells) {
  std::set<std::uint32_t> vertices;
  const auto side = static_cast<std::uint32_t>(cells + 1);
  for (std::uint32_t at = 0; at < side; ++at) {
    vertices.insert({at, (side - 1) * side + at, at * side, at * side + side - 1});
  }
  return vertices;
}

std::vector<bool> materials() { return {false, true}; }  // the second is blended

}  // namespace

TEST_CASE("the simplifier wrapper reaches about the share asked, within its error") {
  const MeshDesc sheet = test::rolling_sheet(kCells);
  const Level open = simplified(sheet, kHalfShare, Simplifier::Open);
  REQUIRE(open.parts.size() == 1);
  CHECK(open.parts.front().size() % kPerTriangle == 0);
  CHECK(static_cast<float>(triangles(open)) <= static_cast<float>(triangles_of(sheet)) * kHalfShare * kSlack);
  CHECK(open.error >= 0.0f);
  CHECK(open.error <= kMostError);  // (the sheet is a meter across)
  // The sloppy one merges the vertices of a grid's cells: it lands near the share, not on it.
  const Level sloppy = simplified(sheet, kHalfShare, Simplifier::Sloppy);
  REQUIRE(sloppy.parts.size() == 1);
  CHECK(sloppy.parts.front().size() % kPerTriangle == 0);
  CHECK(triangles(sloppy) < triangles_of(sheet));
  CHECK(sloppy.error <= kMostError);
}

TEST_CASE("a picture's slide is weighed in meters, however small a piece of its texture it shows") {
  // A sheet showing a twentieth of its picture slides it as far across its surface as one showing
  // all of it: its level strays as much.
  constexpr float kPieceOfPicture = 0.05f;
  constexpr float kWobble = 0.02f;  // the picture is laid unevenly: moving a corner slides it
  constexpr float kWaves = 40.0f;
  MeshDesc whole = test::rolling_sheet(kCells);
  std::vector<float>& laid = whole.primitives.front().texcoords;
  for (std::size_t at = 0; at < laid.size(); at += 2) laid[at] += kWobble * std::sin(laid[at + 1] * kWaves);
  MeshDesc piece = whole;
  for (float& coordinate : piece.primitives.front().texcoords) coordinate *= kPieceOfPicture;
  const Level from_whole = simplified(whole, kHalfShare, Simplifier::Open);
  const Level from_piece = simplified(piece, kHalfShare, Simplifier::Open);
  CHECK(from_piece.error == doctest::Approx(from_whole.error).epsilon(0.05));
  CHECK(triangles(from_piece) == triangles(from_whole));
}

TEST_CASE("a locked border keeps every vertex of the outline where it is") {
  const MeshDesc sheet = test::rolling_sheet(kCells);
  const Level level = simplified(sheet, kHalfShare, Simplifier::Locked);
  const std::vector<std::uint32_t>& kept = level.parts.front();
  const std::set<std::uint32_t> used(kept.begin(), kept.end());
  for (const std::uint32_t vertex : outline(kCells)) CHECK(used.count(vertex) == 1);
  CHECK(triangles(level) < triangles_of(sheet));
}

TEST_CASE("only rigid, drawn-through-nothing and heavy enough meshes get levels") {
  MeshDesc sheet = test::rolling_sheet(kCells, kOpaque);
  CHECK(simplifiable(sheet, materials()));
  CHECK_FALSE(simplifiable(test::rolling_sheet(kCells, kBlended), materials()));
  CHECK_FALSE(simplifiable(test::rolling_sheet(2, kOpaque), materials()));  // eight triangles
  sheet.primitives.front().joints.assign(sheet.primitives.front().positions.size() / kPerPosition * 4, 0);
  CHECK_FALSE(simplifiable(sheet, materials()));
}

TEST_CASE("each level is lighter than the one before and close to the mesh") {
  const MeshDesc sheet = test::rolling_sheet(kCells);
  const std::vector<Level> levels = make_levels(sheet);
  REQUIRE(levels.size() >= 2);
  std::size_t before = triangles_of(sheet);
  for (const Level& level : levels) {
    CHECK(triangles(level) < before);
    CHECK(level.error <= kMostError);
    CHECK(area_share(sheet, level) >= kLeastArea);
    before = triangles(level);
  }
}

TEST_CASE("a level that loses much of what the mesh covers is dropped") {
  const MeshDesc sheet = test::rolling_sheet(kCells);
  Level half;
  const std::vector<std::uint32_t>& all = sheet.primitives.front().indices;
  half.parts.push_back({all.begin(), all.begin() + static_cast<std::ptrdiff_t>(all.size() / 2)});
  CHECK(area_share(sheet, half) == doctest::Approx(kHalfShare).epsilon(0.05));
  CHECK_FALSE(acceptable(sheet, half, triangles_of(sheet)));
  Level lost;
  lost.parts.emplace_back();
  CHECK_FALSE(acceptable(sheet, lost, triangles_of(sheet)));
}

TEST_CASE("a level's switch is where its error comes to the screen's limit") {
  constexpr float kRadius = 2.0f;
  constexpr float kError = 0.01f;
  CHECK(std::isinf(switch_screen_size(0.0f, kRadius)));
  const float size = switch_screen_size(kError, kRadius);
  // Covering `size` of the view's height, the sphere's diameter spans size / kMostScreenError
  // pixels' worth of the screen's limit: the error is then exactly at it.
  CHECK(kError / (kTwo * kRadius) * size == doctest::Approx(kMostScreenError));
  CHECK(switch_screen_size(kError * 2.0f, kRadius) == doctest::Approx(size / 2.0f));
}

TEST_CASE("a level's mesh keeps only the vertices it uses, and the source's bounds") {
  const MeshDesc sheet = test::rolling_sheet(kCells);
  const Level level = simplified(sheet, kHalfShare, Simplifier::Open);
  const MeshDesc made = level_mesh(sheet, level, 1);
  CHECK(made.name == "sheet LOD 1");
  REQUIRE(made.primitives.size() == 1);
  const PrimitiveDesc& part = made.primitives.front();
  CHECK(part.indices.size() == level.parts.front().size());
  CHECK(part.positions.size() < sheet.primitives.front().positions.size());
  CHECK(part.texcoords.size() / 2 == part.positions.size() / kPerPosition);
  const std::uint32_t largest = *std::max_element(part.indices.begin(), part.indices.end());
  CHECK(largest + 1 == part.positions.size() / kPerPosition);
  CHECK(made.bounds.min.x == sheet.bounds.min.x);
  CHECK(made.bounds.max.y == sheet.bounds.max.y);
}

TEST_CASE("a sphere's texture seam stays whole in its levels") {
  constexpr int kRings = 24;
  const MeshDesc sphere = test::sphere_mesh(kRings, 1.0f);
  const std::vector<Level> levels = make_levels(sphere);
  REQUIRE_FALSE(levels.empty());
  for (const Level& level : levels) {
    // Every corner of the seam the level keeps has its twin across it (the same place, the
    // other end of the picture) kept too, or the picture would tear there.
    std::set<std::uint32_t> used(level.parts.front().begin(), level.parts.front().end());
    const auto around = static_cast<std::uint32_t>(kRings * 2);
    for (std::uint32_t ring = 1; ring < static_cast<std::uint32_t>(kRings); ++ring) {
      const std::uint32_t start = ring * (around + 1);
      CHECK(used.count(start) == used.count(start + around));
    }
  }
}
