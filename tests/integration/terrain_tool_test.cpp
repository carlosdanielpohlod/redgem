// MCP's terrain tool: a terrain's layers file read and written, checked as the game reads it,
// painted by its rules, and brushed one layer at a time.

#include <doctest/doctest.h>

#include <filesystem>
#include <stdexcept>
#include <string>

#include "app/terrain_files.hpp"
#include "project/mcp_tools.hpp"
#include "scene/ground/splat_map.hpp"
#include "temp_dirs.hpp"
#include "test_support.hpp"

using namespace redgem;
using namespace redgem::tools;
using mcp::Json;
namespace fs = std::filesystem;

namespace {

constexpr const char* kTool = "terrain";
constexpr int kSplatSize = 16;

class GameCopy {
 public:
  GameCopy() {
    fs::remove_all(dir_);
    fs::copy(REDGEM_PLATFORMER_DIR, dir_, fs::copy_options::recursive);
  }
  ~GameCopy() { fs::remove_all(dir_); }
  GameCopy(const GameCopy&) = delete;
  GameCopy& operator=(const GameCopy&) = delete;

  const fs::path& dir() const { return dir_; }
  mcp::Options options(bool read_only = false) const { return {dir_, read_only, {}}; }
  Json call(const Json& args) const { return mcp::invoke(options(), kTool, args); }

 private:
  fs::path dir_ = test::temp_root() / "redgem_terrain_tool";
};

std::string text_of(const Json& result) { return result["content"][0]["text"]; }
bool has(const Json& result, const std::string& part) { return text_of(result).find(part) != std::string::npos; }

Json beach() {
  return {{"splat_size", kSplatSize},
          {"layers", {{{"name", "sand"}}, {{"name", "grass"}}}},
          {"rules", {{{"layer", "sand"}}, {{"layer", "grass"}, {"strength", 0.75}}}}};
}

Json write_beach(Json content = beach()) {
  return {{"action", "set_layers"}, {"name", "beach"}, {"content", std::move(content)}};
}

}  // namespace

TEST_CASE("terrain set_layers writes a layers file the game reads, and refuses one it cannot") {
  const GameCopy game;
  CHECK(text_of(game.call({{"action", "layers"}})).empty());
  Json broken = beach();
  broken["rules"] = {{{"layer", "snow"}}};
  CHECK_THROWS_WITH_AS(game.call(write_beach(broken)), doctest::Contains("not written"), std::invalid_argument);
  CHECK_FALSE(fs::exists(game.dir() / "terrains" / "beach.json"));
  CHECK(has(game.call(write_beach()), "terrains/beach.json"));
  CHECK(text_of(game.call({{"action", "layers"}})) == "beach\n");
  CHECK(has(game.call({{"action", "layers"}, {"name", "beach"}}), "grass"));
  CHECK_THROWS_WITH_AS(game.call(write_beach()), doctest::Contains("confirm=true"), std::invalid_argument);
  CHECK_THROWS_AS(game.call({{"action", "layers"}, {"name", "../scene"}}), std::invalid_argument);
}

TEST_CASE("terrain paint paints the layers an object names, and reads them by the object") {
  const GameCopy game;
  game.call(write_beach());
  CHECK(game.call({{"action", "paint"}, {"object", "Ground"}})["isError"] == true);  // it names no layers yet
  CHECK_THROWS_AS(game.call({{"action", "layers"}, {"object", "Ground"}}), std::invalid_argument);
  const Json named =
      mcp::invoke(game.options(), "scene_edit",
                  {{"action", "set"}, {"object", "Ground"}, {"assignments", {"prop.terrain_layers=beach"}}});
  REQUIRE_FALSE(named["isError"].get<bool>());
  CHECK(has(game.call({{"action", "layers"}, {"object", "Ground"}}), "terrains/beach.json"));
  const Json painted = game.call({{"action", "paint"}, {"object", "Ground"}});
  CHECK_FALSE(painted["isError"].get<bool>());
  CHECK(has(painted, "terrains/beach.splat0.png"));
  CHECK(fs::exists(game.dir() / "terrains" / "beach.splat0.png"));
  CHECK_THROWS_AS(game.call({{"action", "layers"}, {"object", "Ground"}, {"name", "beach"}}), std::invalid_argument);
  Json swapped = write_beach();
  swapped["confirm"] = true;
  swapped["content"]["layers"] = {{{"name", "grass"}}, {{"name", "sand"}}};
  CHECK(has(game.call(swapped), "paint it again"));
  CHECK_FALSE(fs::exists(game.dir() / "terrains" / "beach.splat0.png"));
}

TEST_CASE("terrain brush paints one layer into the saved weights, keeping what paint made") {
  const GameCopy game;
  game.call(write_beach());
  const Json brush = {{"action", "brush"}, {"object", "Ground"}, {"layer", "sand"}, {"center", {0, -4}}, {"radius", 3}};
  CHECK_THROWS_WITH_AS(game.call(brush), doctest::Contains("names no layers"), std::invalid_argument);
  const Json named =
      mcp::invoke(game.options(), "scene_edit",
                  {{"action", "set"}, {"object", "Ground"}, {"assignments", {"prop.terrain_layers=beach"}}});
  REQUIRE_FALSE(named["isError"].get<bool>());
  const Json painted = game.call({{"action", "paint"}, {"object", "Ground"}});
  REQUIRE_FALSE(painted["isError"].get<bool>());  // the rules leave grass at 0.75 everywhere
  Json snow = brush;
  snow["layer"] = "snow";
  CHECK_THROWS_WITH_AS(game.call(snow), doctest::Contains("no layer snow"), std::invalid_argument);
  Json no_center = brush;
  no_center.erase("center");
  CHECK_THROWS_WITH_AS(game.call(no_center), doctest::Contains("brush needs center"), std::invalid_argument);
  Json distant = brush;
  distant["center"] = {100, 100};
  distant["radius"] = 1;
  CHECK_THROWS_WITH_AS(game.call(distant), doctest::Contains("changed no weights"), std::invalid_argument);
  Json faint = brush;
  faint["strength"] = 0;
  CHECK_THROWS_AS(game.call(faint), std::invalid_argument);
  const Json brushed = game.call(brush);
  CHECK_FALSE(brushed["isError"].get<bool>());
  CHECK(has(brushed, "painted sand on Ground"));
  CHECK(has(brushed, "texels changed"));
  CHECK(has(brushed, "terrains/beach.splat0.png"));
  std::string error;
  const auto layers = read_terrain_files(game.dir(), "beach", TerrainReading::Weights, error);
  REQUIRE(layers.has_value());
  // The middle of the ground (its place in the scene is 0, -4) went all the way to sand, and a
  // corner the brush never reached kept the grass the rules painted.
  CHECK(splat_weights_at(layers->splat, 0.5f, 0.5f)[0] > 0.9f);
  CHECK(splat_weights_at(layers->splat, 0.0f, 0.0f)[1] > 0.7f);
  CHECK_THROWS_AS(mcp::invoke(game.options(true), kTool, brush), std::invalid_argument);
}

TEST_CASE("terrain reads only the layers files of terrains/, whatever an object names") {
  const GameCopy game;
  const Json named =
      mcp::invoke(game.options(), "scene_edit",
                  {{"action", "set"}, {"object", "Ground"}, {"assignments", {"prop.terrain_layers=../game"}}});
  REQUIRE_FALSE(named["isError"].get<bool>());
  CHECK_THROWS_AS(game.call({{"action", "layers"}, {"object", "Ground"}}), std::invalid_argument);
}

TEST_CASE("read-only terrain only reads the layers") {
  const GameCopy game;
  CHECK_THROWS_AS(mcp::invoke(game.options(true), kTool, write_beach()), std::invalid_argument);
  CHECK_FALSE(fs::exists(game.dir() / "terrains"));
}
