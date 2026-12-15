// What the first frame of a scene shows: its scripts' `start` has run before it is drawn, so an
// object a script hides as it starts is never seen, whether the game starts on the scene or a
// script loads it (at once or in the background).
#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <variant>
#include <vector>

#include "app/engine.hpp"
#include "app/scene_files.hpp"
#include "core/config.hpp"
#include "temp_dirs.hpp"
#include "test_support.hpp"

using namespace redgem;

namespace {

constexpr const char* kLevel = "level2";
constexpr const char* kMarker = "Level2Marker";  // the object of level2 whose script hides it
constexpr int kFrameLimit = 1000;                // a load that never shows fails instead of hanging
constexpr int kTextWidth = 8;
constexpr int kScreenWidth = 640;
constexpr int kScreenHeight = 360;

// The sandbox's level2 marker hides itself as it starts.
constexpr const char* kHidingMarker = R"(
class Level2Marker < Behaviour
  def start
    $level2_started = true
    game_object.visible = false
  end
end
)";

// What each frame showed of the marker: not there, or there and shown or hidden.
enum class Seen { Absent, Shown, Hidden };

class MarkerWatcher final : public Presenter {
 public:
  SurfaceSize surface_size() const override { return {kScreenWidth, kScreenHeight}; }
  int text_width(const std::string& text, int) const override { return static_cast<int>(text.size()) * kTextWidth; }
  void capture_cursor(bool) override {}
  void present(const FrameView& view) override {
    const ObjectId marker = view.scene.find(kMarker);
    if (marker == kNoObject) {
      frames.push_back(Seen::Absent);
      return;
    }
    frames.push_back(view.scene.shown(marker) ? Seen::Shown : Seen::Hidden);
  }
  bool open() const override { return true; }
  float frame_seconds() const override { return config::kDefaultFixedDeltaSeconds; }
  void apply_display(const DisplaySettings&) override {}

  // How the marker was in the first frame that had it.
  Seen first_with_marker() const {
    for (const Seen seen : frames) {
      if (seen != Seen::Absent) return seen;
    }
    return Seen::Absent;
  }

  std::vector<Seen> frames;
};

// The sandbox, with a marker that hides itself as it starts.
std::filesystem::path hiding_sandbox(const test::TempDir& dir) {
  const std::filesystem::path game = dir.path() / "sandbox";
  std::filesystem::copy(test::fixture("games/sandbox"), game, std::filesystem::copy_options::recursive);
  std::ofstream(game / "scripts" / "level2_marker.rb") << kHidingMarker;
  return game;
}

// The game's options, started on `desc`, its scene called `scene` (as the editor plays one).
EngineOptions options_for(const std::filesystem::path& game, Presenter& presenter, const std::string& scene,
                          const SceneDesc& desc) {
  EngineOptions options;
  options.game_dir = game;
  options.presenter = &presenter;
  options.fixed_step = true;
  options.scene_name = scene;
  options.scene = &desc;
  return options;
}

std::unique_ptr<Engine> start(const std::filesystem::path& game, Presenter& presenter, const std::string& scene) {
  const SceneDesc desc = read_scene(game, scene).value_or(SceneDesc{});
  REQUIRE_FALSE(desc.nodes.empty());
  auto created = Engine::create(options_for(game, presenter, scene, desc));
  if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  return std::move(std::get<std::unique_ptr<Engine>>(created));
}

void ruby(Engine& engine, const std::string& code) {
  const RubyResult result = engine.scripts().eval(code, "first_frame_test.rb");
  REQUIRE_MESSAGE(result.ok, result.error);
}

// Frames until one shows the marker (or the limit).
void run_until_marker_shows(Engine& engine, const MarkerWatcher& watcher) {
  for (int frame = 0; frame < kFrameLimit && watcher.first_with_marker() == Seen::Absent; ++frame) {
    engine.frame(config::kDefaultFixedDeltaSeconds);
  }
}

}  // namespace

TEST_CASE("an object a script hides as its scene starts is hidden in the scene's first frame") {
  const test::TempDir dir = test::unique_temp_dir("first_frame");
  const std::filesystem::path game = hiding_sandbox(dir);

  SUBCASE("the game starts on the scene") {
    MarkerWatcher watcher;
    auto engine = start(game, watcher, kLevel);
    run_until_marker_shows(*engine, watcher);
    CHECK(watcher.first_with_marker() == Seen::Hidden);
  }
  SUBCASE("a script loads the scene") {
    MarkerWatcher watcher;
    auto engine = start(game, watcher, config::kMainSceneName);
    ruby(*engine, std::string("Game.load_scene('") + kLevel + "')");
    run_until_marker_shows(*engine, watcher);
    CHECK(watcher.first_with_marker() == Seen::Hidden);
  }
  SUBCASE("a script loads the scene in the background") {
    MarkerWatcher watcher;
    auto engine = start(game, watcher, config::kMainSceneName);
    ruby(*engine, std::string("Game.load_scene_async('") + kLevel + "')");
    run_until_marker_shows(*engine, watcher);
    CHECK(watcher.first_with_marker() == Seen::Hidden);
  }
}
