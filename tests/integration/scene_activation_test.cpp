#include <doctest/doctest.h>
#include <mruby.h>
#include <mruby/string.h>

#include <algorithm>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

#include "app/engine.hpp"
#include "app/scene_activation.hpp"
#include "app/scene_loader.hpp"
#include "core/config.hpp"
#include "core/image_header.hpp"
#include "navigation/navigation.hpp"
#include "core/safe_path.hpp"
#include "render/texture_loading.hpp"
#include "scene/props.hpp"
#include "test_support.hpp"

using namespace redgem;

namespace {
constexpr int kCrates = 600;          // far more bodies than one frame's share makes
constexpr double kWorkTick = 0.0005;  // each reading of the work clock: one piece of work done
constexpr int kFrameLimit = 100000;   // a load that never finishes fails instead of hanging
constexpr float kCrateSpacing = 2.0f;
constexpr const char* kLevel = "level2";  // (its scene script is the sandbox's)
constexpr float kFloorSide = 10.0f;
constexpr float kCellSize = 0.5f;
constexpr float kFloorHalfHeight = 0.5f;  // (its top at 0)

// A clock that only moves when it is read: the time activation takes is how often it asks.
struct WorkClock {
  double now = 0.0;
  int reads = 0;
  Stopwatch::Reading reading() {
    return [this] {
      ++reads;
      return now += kWorkTick;
    };
  }
};

NodeDesc crate(int number) {
  NodeDesc node;
  node.name = "Crate" + std::to_string(number);
  node.local.position = {kCrateSpacing * static_cast<float>(number), 0.0f, 0.0f};
  node.props[props::kBody] = std::string(props::kBodyStatic);
  node.props[props::kTag] = std::string("crate");
  return node;
}

// A big level: a counter of its crates, and the crates, each with a body.
LoadResult generated_level() {
  LoadResult result;
  result.ok = true;
  NodeDesc counter;
  counter.name = "Counter";
  counter.props[props::kScript] = std::string("crate_counter.rb");
  result.scene.nodes.push_back(counter);
  for (int i = 0; i < kCrates; ++i) result.scene.nodes.push_back(crate(i));
  return result;
}

std::unique_ptr<Engine> game(SceneLoader& loader, WorkClock& clock, bool fixed) {
  EngineOptions options;
  options.game_dir = test::fixture("games/sandbox");
  options.scene_loader = &loader;
  options.activation_time = clock.reading();
  options.fixed_step = fixed;
  auto created = Engine::create(options);
  REQUIRE(std::holds_alternative<std::unique_ptr<Engine>>(created));
  return std::move(std::get<std::unique_ptr<Engine>>(created));
}

std::string ruby(Engine& engine, const std::string& code) {
  const auto result = engine.scripts().eval(code, "scene_activation_test.rb");
  REQUIRE_MESSAGE(result.ok, result.error);
  return RSTRING_PTR(mrb_obj_as_string(engine.scripts().vm().state(), result.value));
}

void begin_loading(Engine& engine) {
  ruby(engine, std::string("$loading_draws = 0; Game.on_loading { $loading_draws += 1 }; Game.load_scene_async('") +
                   kLevel + "')");
}

bool every_crate_has_a_body(Engine& engine) {
  const auto crates = engine.scene().find_all_by_tag("crate");
  for (const ObjectId id : crates) {
    if (!engine.physics().has_object(id)) return false;
  }
  return crates.size() == static_cast<std::size_t>(kCrates);
}
// A 10 m floor: a level with a navigation grid of 400 columns.
SceneDesc floored_level() {
  SceneDesc desc;
  NodeDesc floor;
  floor.name = "Floor";
  floor.local.position = {0.0f, -kFloorHalfHeight, 0.0f};
  floor.local.scale = {kFloorSide, 1.0f, kFloorSide};
  floor.props[props::kCollider] = std::string("box");
  desc.nodes.push_back(floor);
  return desc;
}

NavSettings half_meter_cells() {
  NavSettings settings;
  settings.cell_size = kCellSize;
  settings.bake_on_load = true;
  return settings;
}

// Frames with no time to spare until it is all ready.
int frames_to_ready(SceneActivation& activation) {
  NullPresenter presenter(SurfaceSize{});
  int frames = 1;
  while (!activation.advance(FrameBudget({}, 0.0), presenter, kActivationUploadBytesPerFrame)) ++frames;
  return frames;
}

SceneActivation floored_activation(std::optional<NavSettings> navigation) {
  return SceneActivation(kLevel, floored_level(), create_jolt_physics_world({}), 0, navigation);
}
}  // namespace

TEST_CASE("a level that bakes navigation as it loads takes more frames, a column each, to the grid baked at once") {
  SceneActivation plain = floored_activation(std::nullopt);
  SceneActivation baking = floored_activation(half_meter_cells());
  const int plain_frames = frames_to_ready(plain);
  const int baking_frames = frames_to_ready(baking);
  NavBakeReport report;
  const std::optional<NavGrid> taken = baking.take_navigation(report);
  REQUIRE(taken.has_value());
  const NavGrid grid = taken.value_or(NavGrid{});
  CHECK(baking_frames >= plain_frames + report.columns);
  CHECK(report.frames == report.columns);
  Navigation at_once;
  at_once.configure(half_meter_cells());
  const std::unique_ptr<PhysicsWorld> world = baking.take_physics();
  CHECK(at_once.bake(*world).cells == grid.node_count());
  CHECK(at_once.grid().node_count() == grid.node_count());
  NavBakeReport none;
  CHECK_FALSE(plain.take_navigation(none).has_value());
}

TEST_CASE("a level made ready at once bakes its navigation grid with it") {
  SceneActivation activation = floored_activation(half_meter_cells());
  activation.make_world();
  NavBakeReport report;
  const std::optional<NavGrid> taken = activation.take_navigation(report);
  REQUIRE(taken.has_value());
  const NavGrid grid = taken.value_or(NavGrid{});
  CHECK(report.frames == 1);
  CHECK(grid.node_count() == static_cast<std::size_t>(report.columns));
}

TEST_CASE("a big level is made ready over many frames, none taking more than its share") {
  SceneLoader loader([](const auto&, const auto&) { return generated_level(); });
  WorkClock clock;
  auto engine = game(loader, clock, false);
  begin_loading(*engine);
  int loading_frames = 0;
  double longest = 0.0;
  while (engine->scene_name() != kLevel && loading_frames < kFrameLimit) {
    const int before = clock.reads;
    engine->frame(config::kDefaultFixedDeltaSeconds);
    ++loading_frames;
    // (The first reading starts the frame's share; each after it ends a piece of work.)
    const int pieces = std::max(clock.reads - before - 1, 0);
    longest = std::max(longest, pieces * kWorkTick);
  }
  REQUIRE(engine->scene_name() == kLevel);
  CHECK(loading_frames > 2);
  CHECK(longest <= kActivationSecondsPerFrame + kWorkTick);                      // the margin: the piece that ran over
  CHECK(ruby(*engine, "$loading_draws") == std::to_string(loading_frames - 1));  // all but the swap's
  CHECK(every_crate_has_a_body(*engine));
}

TEST_CASE("scripts of a level made ready over frames see all of its objects on their first update") {
  SceneLoader loader([](const auto&, const auto&) { return generated_level(); });
  WorkClock clock;
  auto engine = game(loader, clock, false);
  begin_loading(*engine);
  for (int i = 0; i < kFrameLimit && engine->scene_name() != kLevel; ++i)
    engine->frame(config::kDefaultFixedDeltaSeconds);
  REQUIRE(engine->scene_name() == kLevel);
  engine->frame(config::kDefaultFixedDeltaSeconds);
  CHECK(ruby(*engine, "$crates_seen") == std::to_string(kCrates));
  CHECK(ruby(*engine, "$level2_setup_in") == kLevel);
}

TEST_CASE("offline fixed-step runs make a big level ready in the frame its read ends, at once") {
  SceneLoader loader([](const auto&, const auto&) { return generated_level(); });
  WorkClock clock;
  auto engine = game(loader, clock, true);
  begin_loading(*engine);
  engine->frame(config::kDefaultFixedDeltaSeconds);
  CHECK(engine->scene_name() == "main");
  engine->frame(config::kDefaultFixedDeltaSeconds);
  CHECK(engine->scene_name() == kLevel);
  CHECK(ruby(*engine, "$loading_draws") == "1");
  CHECK(clock.reads == 0);  // no frame budget: the real time cannot change what happens
  CHECK(every_crate_has_a_body(*engine));
}

TEST_CASE("cancelling a level while it is made ready keeps the running scene") {
  SceneLoader loader([](const auto&, const auto&) { return generated_level(); });
  WorkClock clock;
  auto engine = game(loader, clock, false);
  begin_loading(*engine);
  for (int i = 0; i < kFrameLimit && clock.reads == 0; ++i) engine->frame(config::kDefaultFixedDeltaSeconds);
  REQUIRE(clock.reads > 0);  // the level is being made ready
  CHECK(ruby(*engine, "Game.cancel_scene_load") == "true");
  engine->frame(config::kDefaultFixedDeltaSeconds);
  CHECK(engine->scene_name() == "main");
  CHECK(ruby(*engine, "Game.loading?") == "false");
  CHECK(engine->scene().find("Hero") != kNoObject);
}

TEST_CASE("a scene read for a game that draws it has its pictures decoded in the background") {
  const auto bytes =
      read_file_up_to(std::filesystem::path(test::fixture("images")) / "sniff.png", kMaxEncodedImageBytes);
  REQUIRE(bytes.has_value());
  SceneLoader loader([&](const auto&, const auto&) {
    LoadResult result;
    result.ok = true;
    result.scene.images = {ImageData{*bytes, ".png"}};
    return result;
  });
  auto drawn = loader.submit(test::fixture("games/sandbox"), kLevel, true);
  auto undrawn = loader.submit(test::fixture("games/sandbox"), kLevel, false);
  drawn->wait_until_ready();
  undrawn->wait_until_ready();
  const auto decoded = drawn->take()->loaded.scene.decoded_images;
  REQUIRE(decoded.size() == 1);
  CHECK(decoded[0].width > 0);
  CHECK_FALSE(decoded[0].empty());
  CHECK_FALSE(decoded[0].unreadable);
  CHECK(undrawn->take()->loaded.scene.decoded_images.empty());
}

TEST_CASE("a picture that cannot be decoded in the background is marked so, and not tried again") {
  const DecodedPicture broken = render_detail::decode_scene_picture(ImageData{{1, 2, 3}, ".png"}, PictureUse::Color);
  CHECK(broken.unreadable);
  CHECK(broken.empty());
}

TEST_CASE("a KTX2 picture with its own mipmaps is left for the thread that knows the graphics card") {
  const auto bytes =
      read_file_up_to(std::filesystem::path(test::fixture("images")) / "etc1s_opaque.ktx2", kMaxEncodedImageBytes);
  REQUIRE(bytes.has_value());
  const DecodedPicture left = render_detail::decode_scene_picture(ImageData{*bytes, ".ktx2"}, PictureUse::Color);
  CHECK(left.empty());
  CHECK_FALSE(left.unreadable);
}
