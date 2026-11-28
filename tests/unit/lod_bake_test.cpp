// `redgem assets <game> --bake`: a model made as the editor imports it, levels of detail included,
// written as a GLB of its own outside the editor.

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <variant>

#include "core/exit_codes.hpp"
#include "core/import_settings.hpp"
#include "editor/document/scene_document.hpp"
#include "project/search_command.hpp"
#include "scene/props.hpp"
#include "scene/shapes/primitives.hpp"
#include "temp_dirs.hpp"

using namespace redgem;
namespace fs = std::filesystem;

namespace {

constexpr const char* kModel = "models/ball.glb";
constexpr const char* kBall = "Ball";

// A game with a ball model (one sphere mesh) and a sound, gone with the test.
class BallGame {
 public:
  explicit BallGame(const std::string& name) : dir_(redgem::test::temp_root() / ("redgem_lod_bake_" + name)) {
    fs::remove_all(dir_);
    fs::create_directories(dir_ / "models");
    fs::create_directories(dir_ / "sounds");
    std::ofstream(dir_ / "scene.glb") << "glb";
    std::ofstream(dir_ / "sounds/hit.wav") << "wav";
    write_ball();
  }
  ~BallGame() { fs::remove_all(dir_); }
  BallGame(const BallGame&) = delete;
  BallGame& operator=(const BallGame&) = delete;
  std::string dir() const { return dir_.string(); }
  // The baked file's scene; fails the test when it cannot be opened.
  SceneDesc baked(const std::string& file) const {
    auto opened = SceneDocument::open(dir_ / file);
    if (const auto* error = std::get_if<std::string>(&opened)) FAIL(*error);
    return std::get<SceneDocument>(opened).desc();
  }
  void write_ball() const {
    SceneDocument ball = SceneDocument::create_empty(dir_ / kModel);
    ball.add_primitive(PrimitiveShape::Sphere, kBall, redgem::Color{}, kNoIndex);
    std::string error;
    REQUIRE_MESSAGE(ball.save(error), error);
  }
  void copy_model_to(const std::string& file) const {
    fs::create_directories((dir_ / file).parent_path());
    fs::copy_file(dir_ / kModel, dir_ / file);
  }
  bool has(const std::string& file) const { return fs::exists(dir_ / file); }

 private:
  fs::path dir_;
};

bool has_node(const SceneDesc& scene, const std::string& name) { return scene.find_node(name) != kNoIndex; }

std::string level(int number) { return std::string(kBall) + " LOD " + std::to_string(number); }

}  // namespace

TEST_CASE("redgem assets --bake writes the model with the levels of detail a field asks for") {
  BallGame game("fields");
  const auto result = tools::run_assets_command({game.dir(), "--bake", kModel, "lod_levels=2"});
  REQUIRE_MESSAGE(result.exit_code == kExitSuccess, result.err);
  CHECK(result.out.find("prefabs/ball.glb") != std::string::npos);
  CHECK(result.out.find("triangles") != std::string::npos);
  const SceneDesc baked = game.baked("prefabs/ball.glb");
  CHECK(has_node(baked, level(1)));
  CHECK(has_node(baked, level(2)));
  const NodeDesc& ball = baked.nodes.at(static_cast<std::size_t>(baked.find_node(kBall)));
  CHECK(get_number(ball.props, props::kScreenSizeFrom).has_value());
  CHECK_FALSE(game.has(std::string(kModel) + import_settings::kSidecarSuffix));  // (for this bake only)
}

TEST_CASE("redgem assets --bake follows the model's sidecar, and --out names the file") {
  BallGame game("sidecar");
  REQUIRE(tools::run_assets_command({game.dir(), "--settings", kModel, "lod_levels=1"}).exit_code == kExitSuccess);
  const auto result = tools::run_assets_command({game.dir(), "--bake", kModel, "--out", "baked/ball_lod.glb"});
  REQUIRE_MESSAGE(result.exit_code == kExitSuccess, result.err);
  const SceneDesc baked = game.baked("baked/ball_lod.glb");
  CHECK(has_node(baked, level(1)));
  CHECK_FALSE(has_node(baked, level(2)));
}

TEST_CASE("redgem assets --bake without levels asked for writes the model as it is, and says so") {
  BallGame game("plain");
  const auto result = tools::run_assets_command({game.dir(), "--bake", kModel});
  REQUIRE_MESSAGE(result.exit_code == kExitSuccess, result.err);
  CHECK(result.out.find("lod_levels") != std::string::npos);
  CHECK_FALSE(has_node(game.baked("prefabs/ball.glb"), level(1)));
}

TEST_CASE("redgem assets --bake keeps the model's folder, and writes over a file only with --replace") {
  BallGame game("replace");
  REQUIRE(tools::run_assets_command({game.dir(), "--bake", kModel}).exit_code == kExitSuccess);
  CHECK(tools::run_assets_command({game.dir(), "--bake", kModel, "lod_levels=1"}).exit_code != kExitSuccess);
  CHECK_FALSE(has_node(game.baked("prefabs/ball.glb"), level(1)));
  const auto replaced = tools::run_assets_command({game.dir(), "--bake", kModel, "--replace", "lod_levels=1"});
  REQUIRE_MESSAGE(replaced.exit_code == kExitSuccess, replaced.err);
  CHECK(has_node(game.baked("prefabs/ball.glb"), level(1)));
  game.copy_model_to("models/rocks/ball.glb");
  REQUIRE(tools::run_assets_command({game.dir(), "--bake", "models/rocks/ball.glb"}).exit_code == kExitSuccess);
  CHECK(game.has("prefabs/rocks/ball.glb"));
}

TEST_CASE("redgem assets --bake never writes over its model or the scene, and goes alone") {
  BallGame game("guarded");
  for (const char* out : {kModel, "scene.glb"}) {
    CAPTURE(out);
    CHECK(tools::run_assets_command({game.dir(), "--bake", kModel, "--out", out, "--replace"}).exit_code !=
          kExitSuccess);
  }
  CHECK(tools::run_assets_command({game.dir(), "--bake", kModel, "--settings", kModel}).exit_code != kExitSuccess);
  CHECK(tools::run_assets_command({game.dir(), "--out", "prefabs/x.glb", "ball"}).exit_code != kExitSuccess);
  CHECK_FALSE(game.has("prefabs/x.glb"));
}

TEST_CASE("redgem assets --bake refuses what is no model, a file outside the game and a bad field") {
  BallGame game("refused");
  CHECK(tools::run_assets_command({game.dir(), "--bake", "models/none.glb"}).exit_code != kExitSuccess);
  CHECK(tools::run_assets_command({game.dir(), "--bake", "sounds/hit.wav"}).exit_code != kExitSuccess);
  CHECK(tools::run_assets_command({game.dir(), "--bake", kModel, "--out", "../ball.glb"}).exit_code != kExitSuccess);
  CHECK(tools::run_assets_command({game.dir(), "--bake", kModel, "--out", "prefabs/ball.TXT"}).exit_code !=
        kExitSuccess);
  CHECK(tools::run_assets_command({game.dir(), "--bake", kModel, "lod_levels=9"}).exit_code != kExitSuccess);
  CHECK_FALSE(game.has("prefabs/ball.glb"));
}
