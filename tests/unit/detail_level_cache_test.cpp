#include "scene/detail_level_cache.hpp"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <string>

#include "core/platform.hpp"
#include "detail_meshes.hpp"
#include "temp_dirs.hpp"

using namespace redgem;
using namespace redgem::detail_level_cache;
using detail_levels::Level;

namespace {

constexpr int kCells = 16;
constexpr std::size_t kHexName = 16;  // digits of a file's name before its extension
constexpr float kNudge = 0.001f;
constexpr float kKeptError = 0.25f;

// A level of the sheet's first two triangles alone: one no simplifier would make.
Level first_triangles(const MeshDesc& mesh) {
  const std::vector<std::uint32_t>& all = mesh.primitives.front().indices;
  return {{{all.begin(), all.begin() + 6}}, kKeptError};
}

void write_text(const std::filesystem::path& file, const std::string& text) {
  std::ofstream out(file, std::ios::binary | std::ios::trunc);
  out << text;
}

}  // namespace

TEST_CASE("a mesh's key is the same for the same mesh and changes with what it holds") {
  const MeshDesc sheet = test::rolling_sheet(kCells);
  CHECK(mesh_key(sheet) == mesh_key(test::rolling_sheet(kCells)));
  MeshDesc moved = sheet;
  moved.primitives.front().positions[1] += kNudge;
  CHECK(mesh_key(moved) != mesh_key(sheet));
  MeshDesc turned = sheet;
  std::swap(turned.primitives.front().indices[0], turned.primitives.front().indices[1]);
  CHECK(mesh_key(turned) != mesh_key(sheet));
  MeshDesc renamed = sheet;
  renamed.name = "other";
  CHECK(mesh_key(renamed) == mesh_key(sheet));  // (where the mesh came from does not matter)
}

TEST_CASE("a mesh's file is named by its key") {
  const std::filesystem::path file = file_of("cache", 0xABCULL);
  CHECK(file.parent_path() == "cache");
  CHECK(file.extension() == kFileExtension);
  CHECK(file.stem().string().size() == kHexName);
  CHECK(file.stem().string() == "0000000000000abc");
}

TEST_CASE("levels written are read back for their mesh, and refused for another") {
  const test::TempDir folder = test::unique_temp_dir("lods");
  const MeshDesc sheet = test::rolling_sheet(kCells);
  const std::uint64_t key = mesh_key(sheet);
  CHECK_FALSE(read(folder, key, sheet).has_value());
  REQUIRE(write(folder, key, {first_triangles(sheet)}));
  const auto kept = read(folder, key, sheet);
  REQUIRE(kept.has_value());
  REQUIRE(kept->size() == 1);
  CHECK(kept->front().error == kKeptError);
  CHECK(kept->front().parts == first_triangles(sheet).parts);
  CHECK_FALSE(read(folder, key + 1, sheet).has_value());  // another key's file is not there
  const MeshDesc smaller = test::rolling_sheet(1);        // its corners are fewer than the level's
  std::filesystem::copy_file(file_of(folder, key), file_of(folder, mesh_key(smaller)));
  CHECK_FALSE(read(folder, mesh_key(smaller), smaller).has_value());
}

TEST_CASE("a file cut short or of another format is not read") {
  const test::TempDir folder = test::unique_temp_dir("lods");
  const MeshDesc sheet = test::rolling_sheet(kCells);
  const std::uint64_t key = mesh_key(sheet);
  REQUIRE(write(folder, key, {first_triangles(sheet)}));
  std::ifstream in(file_of(folder, key), std::ios::binary);
  const std::string bytes{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  write_text(file_of(folder, key), bytes.substr(0, bytes.size() - 1));
  CHECK_FALSE(read(folder, key, sheet).has_value());
  write_text(file_of(folder, key), "not levels");
  CHECK_FALSE(read(folder, key, sheet).has_value());
}

TEST_CASE("levels kept for a mesh are taken instead of being made again") {
  const test::TempDir folder = test::unique_temp_dir("lods");
  const MeshDesc sheet = test::rolling_sheet(kCells);
  const std::vector<Level> made = levels_of(sheet, folder);
  REQUIRE_FALSE(made.empty());
  CHECK(std::filesystem::exists(file_of(folder, mesh_key(sheet))));
  REQUIRE(write(folder, mesh_key(sheet), {first_triangles(sheet)}));
  const std::vector<Level> kept = levels_of(sheet, folder);
  REQUIRE(kept.size() == 1);
  CHECK(kept.front().error == kKeptError);
  CHECK(levels_of(sheet, {}).size() == made.size());  // no folder: made, and kept nowhere
}

TEST_CASE("the user's cache folder follows each desktop's custom") {
  using platform::Desktop;
  using platform::user_cache_dir_on;
  const std::filesystem::path home = test::temp_root() / "home";  // (absolute on every system)
  const std::filesystem::path named = test::temp_root() / "caches";
  CHECK(user_cache_dir_on(Desktop::Linux, home, named) == named / "redgem");
  CHECK(user_cache_dir_on(Desktop::Linux, home, {}) == home / ".cache" / "redgem");
  CHECK(user_cache_dir_on(Desktop::Linux, "relative", {}).empty());
  CHECK(user_cache_dir_on(Desktop::Mac, home, named) == home / "Library" / "Caches" / "RedGem");
  CHECK(user_cache_dir_on(Desktop::Windows, home, named) == named / "RedGem");
  CHECK(user_cache_dir_on(Desktop::Windows, home, {}).empty());
}
