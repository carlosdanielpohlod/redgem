// How far a scene read in the background has come (Game.loading_progress): said by the read on the
// loader's thread, then by the scene made ready over the frames; never going back; and the
// loading screen the engine draws meanwhile, with the scene's name and its bar.

#include <doctest/doctest.h>
#include <mruby.h>
#include <mruby/string.h>

#include <algorithm>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "app/engine.hpp"
#include "app/load_progress.hpp"
#include "app/scene_activation.hpp"
#include "app/scene_loader.hpp"
#include "core/config.hpp"
#include "core/image_header.hpp"
#include "core/safe_path.hpp"
#include "scene/props.hpp"
#include "test_support.hpp"

using namespace redgem;

namespace {
constexpr int kCrates = 400;          // far more bodies than one frame's share makes
constexpr double kWorkTick = 0.0005;  // each reading of the work clock: one piece of work done
constexpr int kFrameLimit = 100000;   // a load that never finishes fails instead of hanging
constexpr int kEnoughSteps = 3;       // different shares a load over many frames shows at least
constexpr float kCrateSpacing = 2.0f;
constexpr float kHalfDone = 0.5f;
constexpr float kLess = 0.2f;
constexpr const char* kLevel = "level2";

// A clock that only moves when it is read: the time activation takes is how often it asks.
struct WorkClock {
  double now = 0.0;
  Stopwatch::Reading reading() {
    return [this] { return now += kWorkTick; };
  }
};

LoadResult crates_level() {
  LoadResult result;
  result.ok = true;
  for (int i = 0; i < kCrates; ++i) {
    NodeDesc node;
    node.name = "Crate" + std::to_string(i);
    node.local.position = {kCrateSpacing * static_cast<float>(i), 0.0f, 0.0f};
    node.props[props::kBody] = std::string(props::kBodyStatic);
    result.scene.nodes.push_back(node);
  }
  return result;
}

std::unique_ptr<Engine> game(SceneLoader& loader, WorkClock& clock) {
  EngineOptions options;
  options.game_dir = test::fixture("games/sandbox");
  options.scene_loader = &loader;
  options.activation_time = clock.reading();
  auto created = Engine::create(options);
  REQUIRE(std::holds_alternative<std::unique_ptr<Engine>>(created));
  return std::move(std::get<std::unique_ptr<Engine>>(created));
}

std::string ruby(Engine& engine, const std::string& code) {
  const auto result = engine.scripts().eval(code, "load_progress_test.rb");
  REQUIRE_MESSAGE(result.ok, result.error);
  return RSTRING_PTR(mrb_obj_as_string(engine.scripts().vm().state(), result.value));
}

bool draws_text(Engine& engine, const std::string& text) {
  const auto& hud = engine.script_context().hud;
  return std::any_of(hud.begin(), hud.end(),
                     [&](const HudItem& item) { return item.kind == HudItem::Kind::Text && item.text == text; });
}

bool draws_a_box(Engine& engine) {
  const auto& hud = engine.script_context().hud;
  return std::any_of(hud.begin(), hud.end(), [](const HudItem& item) { return item.kind == HudItem::Kind::Rect; });
}

// What a load over many frames showed: whether it ever went back, how many different shares it
// said, and whether the engine's loading screen drew the scene's name and the bar each frame.
struct Watched {
  bool went_back = false;
  int steps = 0;
  bool screen_each_frame = true;
};

Watched watch_load(Engine& engine) {
  Watched watched;
  float last = load_progress::kNone;
  for (int i = 0; i < kFrameLimit && engine.scene_name() != kLevel; ++i) {
    engine.frame(config::kDefaultFixedDeltaSeconds);
    if (engine.scene_name() == kLevel) break;
    const float now = std::stof(ruby(engine, "Game.loading_progress"));
    watched.went_back = watched.went_back || now < last;
    watched.steps += now > last ? 1 : 0;
    watched.screen_each_frame = watched.screen_each_frame && draws_text(engine, kLevel) && draws_a_box(engine);
    last = now;
  }
  return watched;
}
}  // namespace

TEST_CASE("a level loaded over many frames says how far it has come, never going back, under the loading screen") {
  SceneLoader loader([](const auto&, const auto&) { return crates_level(); });
  WorkClock clock;
  auto engine = game(loader, clock);
  CHECK(ruby(*engine, "Game.loading_progress") == "0.0");
  ruby(*engine, std::string("Game.load_scene_async('") + kLevel + "')");
  engine->frame(config::kDefaultFixedDeltaSeconds);  // (the request is taken at the end of the frame)
  REQUIRE(ruby(*engine, "Game.loading?") == "true");
  const Watched watched = watch_load(*engine);
  REQUIRE(engine->scene_name() == kLevel);
  CHECK_FALSE(watched.went_back);
  CHECK(watched.steps >= kEnoughSteps);
  CHECK(watched.screen_each_frame);
  CHECK(engine->script_context().loading_progress == doctest::Approx(load_progress::kAll));
  CHECK(ruby(*engine, "Game.loading_progress") == "0.0");  // nothing is loading now
  // (A network game holds the world after this machine's load, until the others have the level.)
  CHECK(ruby(*engine, "Game.__hold(true); Game.loading_progress") == "1.0");
  ruby(*engine, "Game.__hold(false)");
}

TEST_CASE("a background read says it is done once it is, and what it said never goes back") {
  SceneLoader loader([](const auto&, const auto&) { return crates_level(); });
  auto load = loader.submit(test::fixture("games/sandbox"), kLevel);
  load->wait_until_ready();
  CHECK(load->progress() == doctest::Approx(load_progress::kAll));
  SceneLoad slot;
  slot.report(kHalfDone);
  slot.report(kLess);
  CHECK(slot.progress() == doctest::Approx(kHalfDone));
}

TEST_CASE("a fallback nothing shows is not decoded, and one a material shows is") {
  const auto bytes =
      read_file_up_to(std::filesystem::path(test::fixture("images")) / "sniff.png", kMaxEncodedImageBytes);
  REQUIRE(bytes.has_value());
  SceneDesc scene;
  scene.images = {ImageData{*bytes, ".png"}, ImageData{*bytes, ".png"}};
  scene.images[0].unshown_fallback = true;  // its texture shows its KTX2 picture instead
  MaterialDesc material;
  material.base_color_image = 1;
  scene.materials = {material};
  decode_scene_pictures(scene);
  REQUIRE(scene.decoded_images.size() == 2);
  CHECK(scene.decoded_images[0].empty());
  CHECK_FALSE(scene.decoded_images[0].unreadable);
  CHECK_FALSE(scene.decoded_images[1].empty());
  // Shown after all (as in the editor): it is decoded like any other picture.
  scene.materials[0].base_color_image = 0;
  decode_scene_pictures(scene);
  CHECK_FALSE(scene.decoded_images[0].empty());
}

TEST_CASE("decoding a scene's pictures says the share decoded after each") {
  const auto bytes =
      read_file_up_to(std::filesystem::path(test::fixture("images")) / "sniff.png", kMaxEncodedImageBytes);
  REQUIRE(bytes.has_value());
  SceneDesc scene;
  scene.images = {ImageData{*bytes, ".png"}, ImageData{*bytes, ".png"}};
  std::vector<float> said;
  decode_scene_pictures(scene, [&](float share) { said.push_back(share); });
  REQUIRE(said.size() == 2);
  CHECK(said[0] == doctest::Approx(kHalfDone));
  CHECK(said[1] == doctest::Approx(load_progress::kAll));
}

TEST_CASE("a scene made ready a share a frame is all ready once it says so") {
  SceneActivation activation(kLevel, crates_level().scene, create_jolt_physics_world({}), 0);
  NullPresenter presenter(SurfaceSize{});
  CHECK(activation.progress(presenter) < load_progress::kAll);
  float last = activation.progress(presenter);
  bool went_back = false;
  while (!activation.advance(FrameBudget({}, 0.0), presenter, kActivationUploadBytesPerFrame)) {
    went_back = went_back || activation.progress(presenter) < last;
    last = activation.progress(presenter);
  }
  CHECK_FALSE(went_back);
  CHECK(activation.progress(presenter) == doctest::Approx(load_progress::kAll));
}

TEST_CASE("the menu's Restart loads the scene again in the background, under the loading screen") {
  SceneLoader loader([](const auto&, const auto&) { return crates_level(); });
  WorkClock clock;
  auto engine = game(loader, clock);
  ruby(*engine, "$menu = Scene.objects.first.add_component(GameMenu, start_open: false)");
  engine->frame(config::kDefaultFixedDeltaSeconds);
  ruby(*engine, "$menu.show(:pause); $menu.restart");
  CHECK(ruby(*engine, "Game.loading_scene") == "main");
  CHECK(ruby(*engine, "$menu.open?") == "false");  // (a load that fails leaves the game going on)
  engine->frame(config::kDefaultFixedDeltaSeconds);
  CHECK(engine->scene_name() == "main");
  CHECK(ruby(*engine, "Game.loading?") == "true");
}
