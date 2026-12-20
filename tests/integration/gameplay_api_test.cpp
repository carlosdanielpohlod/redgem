#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>

#include <mruby.h>
#include <mruby/string.h>

#include "app/engine.hpp"
#include "core/config.hpp"
#include "core/game_files.hpp"
#include "editor/document/scene_document.hpp"
#include "scene/props.hpp"
#include "test_support.hpp"
#include "temp_dirs.hpp"

using namespace redgem;
using redgem::test::fixture;

namespace {

constexpr int kFramesPerSecond = 60;
constexpr int kHalfSecond = kFramesPerSecond / 2;
constexpr float kClipSeconds = 2.0f;
constexpr float kClipDistance = 10.0f;
constexpr float kAjar = 6.0f;  // where the "Ajar" clip holds the door
constexpr float kStickHalfway = 0.5f;
constexpr int kFewestTweenCalls = 30;  // half a second of frames, give or take one, plus the start
constexpr int kMostTweenCalls = 32;
constexpr int kLongWait = kFramesPerSecond * 6;  // past the five-second timer
constexpr float kFieldInsideX = 20.0f;           // a point inside the text fields the tests draw
constexpr float kFieldInsideY = 20.0f;

// A camera, an object to hang behaviours on, and a door whose "Open" clip slides it along x.
SceneDesc small_scene() {
  SceneDesc desc;
  NodeDesc camera;
  camera.name = "Camera";
  camera.camera = CameraDesc{};
  NodeDesc host;
  host.name = "Host";
  NodeDesc door;
  door.name = "Door";
  desc.nodes = {camera, host, door};
  AnimationChannel slide;
  slide.node = 2;
  slide.times = {0.0f, kClipSeconds};
  slide.values = {0, 0, 0, kClipDistance, 0, 0};
  AnimationDesc open;
  open.name = "Open";
  open.duration = kClipSeconds;
  open.channels = {slide};
  desc.animations = {open};
  return desc;
}

// A save file of the test's own, removed when the test ends.
struct TempSave {
  std::filesystem::path dir = redgem::test::temp_root() / "redgem-gameplay-api-test";
  std::filesystem::path file = dir / "save.json";
  TempSave() { std::filesystem::remove_all(dir); }
  ~TempSave() { std::filesystem::remove_all(dir); }
};

// These tests cover gameplay and durable writes, whose fsync can stall on instrumented CI.
// Script deadlines are exercised separately in script_budget_test.cpp.
std::unique_ptr<Engine> gameplay_engine(std::unique_ptr<Engine> engine) {
  engine->scripts().vm().set_budget(std::chrono::milliseconds(0));
  return engine;
}

std::unique_ptr<Engine> engine_for(const SceneDesc& scene, const std::filesystem::path& save_file,
                                   Presenter* presenter = nullptr) {
  EngineOptions options;
  options.presenter = presenter;
  options.game_dir = fixture("games/sandbox");
  options.fixed_step = true;
  options.scene = &scene;
  options.save_file = save_file;
  auto created = Engine::create(options);
  if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  return gameplay_engine(std::move(std::get<std::unique_ptr<Engine>>(created)));
}

void frames(Engine& engine, int count) {
  for (int i = 0; i < count; ++i) engine.frame(config::kDefaultFixedDeltaSeconds);
}

std::string ruby(Engine& engine, const std::string& code) {
  const RubyResult result = engine.scripts().eval(code, "test.rb");
  REQUIRE_MESSAGE(result.ok, result.error);
  mrb_state* mrb = engine.scripts().vm().state();
  return RSTRING_PTR(mrb_obj_as_string(mrb, result.value));
}

bool fails(Engine& engine, const std::string& code) { return !engine.scripts().eval(code, "bad.rb").ok; }

float door_x(Engine& engine) { return engine.scene().at(engine.scene().find("Door")).local.position.x; }

}  // namespace

TEST_CASE("after runs a block once, later; every keeps running it; both can be cancelled") {
  const TempSave temp;
  const SceneDesc scene = small_scene();
  auto engine = engine_for(scene, temp.file);
  ruby(*engine, R"(
    $once = 0; $ticks = 0; $never = 0
    class Clockwork < Behaviour
      def start
        after(1.0) { $once += 1 }
        $ticker = every(0.2) { $ticks += 1 }
        after(0.5) { $never += 1 }.cancel
      end
    end
    Scene.find('Host').add_component(Clockwork)
  )");
  frames(*engine, kHalfSecond);
  CHECK(ruby(*engine, "[$once, $ticks, $never]") == "[0, 2, 0]");
  frames(*engine, kFramesPerSecond);
  CHECK(ruby(*engine, "[$once, $ticks, $never]") == "[1, 7, 0]");
  ruby(*engine, "$ticker.cancel");
  frames(*engine, kFramesPerSecond);
  CHECK(ruby(*engine, "[$once, $ticks, $ticker.cancelled?]") == "[1, 7, true]");
}

TEST_CASE("scripts reach every object of a scene, however many it has") {
  constexpr int kHugeScene = 140000;  // past the largest Ruby Array (131072): the wrapper cache once was one
  const TempSave temp;
  SceneDesc scene = small_scene();
  NodeDesc stone;
  stone.name = "Stone";
  scene.nodes.resize(kHugeScene, stone);
  scene.nodes.back().name = "LastStone";
  auto engine = engine_for(scene, temp.file);
  CHECK(ruby(*engine, "Scene.find('LastStone').transform.position.y") == "0.0");
  CHECK(ruby(*engine, "Scene.find('LastStone').id") == std::to_string(kHugeScene - 1));
}

TEST_CASE("an object whose behaviours cannot be taken off it says so, and the game goes on") {
  const TempSave temp;
  const SceneDesc scene = small_scene();
  auto engine = engine_for(scene, temp.file);
  frames(*engine, 1);
  // A game's own code got in the way of the engine's bookkeeping.
  ruby(*engine, R"(
    class GameObject
      def __destroyed = raise("not letting go")
    end
    Scene.find('Door').destroy
  )");
  const int errors_before = engine->scripts().error_count();
  test::LogCapture log;
  frames(*engine, 1);
  CHECK(engine->scripts().error_count() == errors_before + 1);
  CHECK(log.contains("forgetting the destroyed 'Door'"));
  CHECK(log.contains("not letting go"));
  CHECK(engine->scene().find("Door") == kNoObject);  // destroyed all the same
  frames(*engine, kHalfSecond);
  CHECK(ruby(*engine, "Scene.find('Host').alive?") == "true");
}

TEST_CASE("the showcase's engine stays in its top gear, however fast the car goes") {
  const TempSave temp;
  const SceneDesc scene = small_scene();
  test::LogCapture quiet;  // (the game's own scene script finds nothing of its level here)
  EngineOptions options;
  options.game_dir = fixture("../../games/showcase");  // its scripts, on a scene that loads at once
  options.fixed_step = true;
  options.scene = &scene;
  options.save_file = temp.file;
  auto created = Engine::create(options);
  REQUIRE(std::holds_alternative<std::unique_ptr<Engine>>(created));
  Engine& engine = *std::get<std::unique_ptr<Engine>>(created);
  CHECK(ruby(engine, "[0.0, 8.9, 9.0, 22.9, 23.0, 30.4].map { |speed| EngineSound.gear(speed) }") ==
        "[1, 1, 2, 3, 4, 4]");
  // At the top gear's top speed and beyond it (and backwards): still the top gear, not the first.
  CHECK(ruby(engine, "[30.5, 31.0, 300.0, -300.0].map { |speed| EngineSound.gear(speed) }") == "[4, 4, 4, 4]");
  CHECK(ruby(engine, "EngineSound.gear(1000.0) == EngineSound::GEARS.size") == "true");
  // There the engine is at the top of its revs.
  CHECK(ruby(engine, "EngineSound.new.__send__(:revs, 300.0)") == "1.0");
}

TEST_CASE("a tween calls its block every frame, from 0 to exactly 1") {
  const TempSave temp;
  const SceneDesc scene = small_scene();
  auto engine = engine_for(scene, temp.file);
  ruby(*engine, R"(
    $smooth = []; $linear = []
    class Grower < Behaviour
      def start
        tween(0.5) { |t| $smooth << t }
        tween(0.5, ease: :linear) { |t| $linear << t }
      end
    end
    $grower = Scene.find('Host').add_component(Grower)
  )");
  frames(*engine, kFramesPerSecond);
  CHECK(ruby(*engine, "$smooth.size == $linear.size") == "true");
  CHECK(std::stoi(ruby(*engine, "$smooth.size")) >= kFewestTweenCalls);
  CHECK(std::stoi(ruby(*engine, "$smooth.size")) <= kMostTweenCalls);
  CHECK(ruby(*engine, "[$smooth.first, $linear.first, $smooth.last, $linear.last]") == "[0.0, 0.0, 1.0, 1.0]");
  CHECK(ruby(*engine, "$smooth == $smooth.sort && $linear == $linear.sort") == "true");  // only ever forwards
  // A smooth tween starts gently: behind a steady one early on, and level with it halfway.
  CHECK(ruby(*engine, "$smooth[4] < $linear[4]") == "true");
  CHECK(ruby(*engine, "half = $linear.index { |t| t >= 0.5 }; ($smooth[half] - $linear[half]).abs < 0.02") == "true");
  CHECK(fails(*engine, "$grower.tween(1.0, ease: :bouncy) { }"));
}

TEST_CASE("timers wait while the game is paused, and end with their object") {
  const TempSave temp;
  const SceneDesc scene = small_scene();
  auto engine = engine_for(scene, temp.file);
  ruby(*engine, R"(
    $ticks = 0
    class Ticker < Behaviour
      def start = every(0.1) { $ticks += 1 }
    end
    Scene.find('Host').add_component(Ticker)
  )");
  frames(*engine, kHalfSecond);
  const std::string before = ruby(*engine, "$ticks");
  CHECK(before != "0");
  ruby(*engine, "Time.scale = 0");
  frames(*engine, kFramesPerSecond);
  CHECK(ruby(*engine, "$ticks") == before);
  ruby(*engine, "Time.scale = 1; Scene.find('Host').destroy");
  frames(*engine, kFramesPerSecond);
  CHECK(ruby(*engine, "$ticks") == before);
}

TEST_CASE("timers started by a timer wait for the next frame, and cancel_timers calls them all off") {
  const TempSave temp;
  const SceneDesc scene = small_scene();
  auto engine = engine_for(scene, temp.file);
  ruby(*engine, R"(
    $chain = 0; $late = 0
    class Chain < Behaviour
      def start
        after(0.0) { $chain += 1; after(0.0) { $chain += 1 } }
        after(5.0) { $late += 1 }
      end
    end
    $chain_behaviour = Scene.find('Host').add_component(Chain)
  )");
  frames(*engine, 1);  // the behaviour starts and is updated for the first time
  CHECK(ruby(*engine, "$chain") == "1");
  frames(*engine, 1);
  CHECK(ruby(*engine, "$chain") == "2");
  ruby(*engine, "$chain_behaviour.cancel_timers");
  frames(*engine, kLongWait);
  CHECK(ruby(*engine, "$late") == "0");
}

TEST_CASE("a timer can call off the others, and itself; a tiny interval does not run away") {
  const TempSave temp;
  const SceneDesc scene = small_scene();
  auto engine = engine_for(scene, temp.file);
  ruby(*engine, R"(
    $ticks = 0; $flood = 0
    class Quitter < Behaviour
      def start
        every(0.1) { $ticks += 1 }
        after(0.25) { cancel_timers }
      end
    end
    class Flood < Behaviour
      def start = every(0.000001) { $flood += 1 }
    end
    Scene.find('Host').add_component(Quitter)
    Scene.find('Door').add_component(Flood)
  )");
  frames(*engine, 1);
  CHECK(ruby(*engine, "$flood") == "8");  // a few times a frame at most
  frames(*engine, kFramesPerSecond);
  CHECK(ruby(*engine, "$ticks") == "2");
}

TEST_CASE("an interval shorter than a frame catches up within it; one of zero runs once a frame") {
  const TempSave temp;
  const SceneDesc scene = small_scene();
  auto engine = engine_for(scene, temp.file);
  ruby(*engine, R"(
    $thirds = 0; $frames = 0; $once = 0
    class Hurry < Behaviour
      def start
        every(Time.fixed_delta / 3.0 + 0.0001) { $thirds += 1 }
        every(0) { $frames += 1 }
        stopping = every(0) { $once += 1; stopping.cancel }
      end
    end
    Scene.find('Host').add_component(Hurry)
  )");
  frames(*engine, 1);
  CHECK(ruby(*engine, "[$thirds, $frames, $once]") == "[2, 1, 1]");
  frames(*engine, kHalfSecond);
  CHECK(ruby(*engine, "[$frames, $once]") == "[" + std::to_string(kHalfSecond + 1) + ", 1]");  // cancelled by itself
  CHECK(std::stoi(ruby(*engine, "$thirds")) > 2 * kHalfSecond);  // more than twice a frame, over time
}

TEST_CASE("what scripts save is there in the next run") {
  const TempSave temp;
  const SceneDesc scene = small_scene();
  {
    auto engine = engine_for(scene, temp.file);
    CHECK(ruby(*engine, "Save.get(:best).inspect") == "nil");
    CHECK(ruby(*engine, "Save.get(:best, 0)") == "0");
    ruby(*engine, "Save.set(:best, 1200); Save[:name] = 'Ana'; Save[:muted] = true; Save[:volume] = 0.5");
    CHECK(fails(*engine, "Save[:broken] = Float::INFINITY"));
    CHECK(ruby(*engine, "Save[:huge] = 1.0e300; Save[:huge]") == "1.0e+300");
    ruby(*engine, "Save.delete(:huge)");
    CHECK(fails(*engine, "Save[:thing] = Object.new"));  // what a message can carry, and nothing else
    ruby(*engine,
         "Save[:spawn] = Vector3.new(1, 2, 3); Save[:players] = { 'user-1' => { level: 3, items: [1, 2.5] } }");
    CHECK(ruby(*engine, "Save[:gone] = 1; Save[:gone] = nil; Save.keys.include?(:gone)") == "false");
  }
  auto engine = engine_for(scene, temp.file);
  CHECK(ruby(*engine, "[Save[:best], Save[:name], Save[:muted], Save[:volume]].inspect") ==
        "[1200, \"Ana\", true, 0.5]");
  CHECK(ruby(*engine, "Save.keys.inspect") == "[:best, :muted, :name, :players, :spawn, :volume]");
  CHECK(ruby(*engine, "Save[:spawn].inspect") == "Vector3(1.000, 2.000, 3.000)");
  // Hashes come back with String keys, whatever symbols the scripts use.
  CHECK(ruby(*engine, "[:level, :items]; Save[:players].inspect") ==
        "{\"user-1\" => {\"items\" => [1, 2.5], \"level\" => 3}}");
  ruby(*engine, "Save.delete(:name)");
  CHECK(ruby(*engine, "Save[:name].inspect") == "nil");
  ruby(*engine, "Save.clear");
  CHECK(ruby(*engine, "Save.keys.inspect") == "[]");
}

TEST_CASE("scripts read the gamepad, and the usual axes and actions follow it") {
  const TempSave temp;
  const SceneDesc scene = small_scene();
  auto engine = engine_for(scene, temp.file);
  ScriptedInputSource& input = engine->scripted_input();
  frames(*engine, 1);
  CHECK(ruby(*engine, "Input.gamepad?") == "false");
  CHECK(ruby(*engine, "Input.gamepad_axis(:left_x)") == "0.0");

  input.set_gamepad_axis(GamepadAxis::LeftX, kStickHalfway);
  input.set_gamepad_axis(GamepadAxis::RightTrigger, 1.0f);
  input.set_gamepad_button(GamepadButton::A, true);
  frames(*engine, 1);
  CHECK(ruby(*engine, "Input.gamepad?") == "true");
  CHECK(ruby(*engine, "[Input.gamepad_axis(:left_x), Input.axis(:horizontal), Input.gamepad_axis(:right_trigger)]") ==
        "[0.5, 0.5, 1.0]");
  CHECK(ruby(*engine,
             "[Input.gamepad_down?(:a), Input.gamepad_pressed?(:a), Input.action?(:jump), "
             "Input.action_pressed?(:jump), Input.gamepad_down?(:b)]") == "[true, true, true, true, false]");
  input.set_gamepad_button(GamepadButton::A, false);
  frames(*engine, 1);
  CHECK(ruby(*engine, "[Input.gamepad_released?(:a), Input.action?(:jump)]") == "[true, false]");
  CHECK(fails(*engine, "Input.gamepad_down?(:turbo)"));
  CHECK(fails(*engine, "Input.gamepad_axis(:middle)"));
}

TEST_CASE("scripts pause, stop and replay the scene's animations by name") {
  const TempSave temp;
  const SceneDesc scene = small_scene();
  auto engine = engine_for(scene, temp.file);
  CHECK(ruby(*engine, "Animation.names.inspect") == "[\"Open\"]");
  CHECK(ruby(*engine, "Animation.duration(:Open)") == "2.0");
  frames(*engine, kHalfSecond);
  CHECK(door_x(*engine) == doctest::Approx(kClipDistance / 4.0f).epsilon(0.01));  // playing by itself
  CHECK(ruby(*engine, "Animation.playing?(:Open)") == "true");

  ruby(*engine, "Animation.pause(:Open)");
  frames(*engine, kHalfSecond);
  CHECK(door_x(*engine) == doctest::Approx(kClipDistance / 4.0f).epsilon(0.01));
  CHECK(ruby(*engine, "Animation.playing?('Open')") == "false");

  // Once, from the beginning: it ends on its last pose and stays there.
  ruby(*engine, "Animation.play(:Open, loop: false, restart: true)");
  frames(*engine, kFramesPerSecond * 3);
  CHECK(door_x(*engine) == doctest::Approx(kClipDistance));
  CHECK(ruby(*engine, "[Animation.playing?(:Open), Animation.time(:Open)]") == "[false, 2.0]");

  // Backwards and twice as fast: closed again after a second.
  ruby(*engine, "Animation.play(:Open, loop: false, speed: -2.0)");
  frames(*engine, kFramesPerSecond + 1);
  CHECK(door_x(*engine) == doctest::Approx(0.0f));

  // Stopped, the door is the script's to move.
  ruby(*engine, "Animation.stop(:Open); Scene.find('Door').transform.position = Vector3.new(-4, 0, 0)");
  frames(*engine, kHalfSecond);
  CHECK(door_x(*engine) == doctest::Approx(-4.0f));
  ruby(*engine, "Animation.seek(:Open, 1.0)");
  frames(*engine, 1);
  CHECK(door_x(*engine) == doctest::Approx(kClipDistance / 2.0f));
  CHECK(fails(*engine, "Animation.play(:Dance)"));
  CHECK(fails(*engine, "Animation.duration(:Dance)"));
}

TEST_CASE("an object plays a clip of its own, fading into it, with another mixed over it") {
  const TempSave temp;
  SceneDesc scene = small_scene();
  // A second clip for the door: "Ajar" holds it at a fixed place.
  AnimationChannel hold;
  hold.node = 2;
  hold.times = {0.0f, kClipSeconds};
  hold.values = {kAjar, 0, 0, kAjar, 0, 0};
  AnimationDesc ajar;
  ajar.name = "Ajar";
  ajar.duration = kClipSeconds;
  ajar.channels = {hold};
  scene.animations.push_back(ajar);
  auto engine = engine_for(scene, temp.file);
  ruby(*engine,
       "Animation.stop(:Ajar); Animation.pause(:Open); $door = Scene.find('Door')");  // the scene holds it shut
  frames(*engine, 1);
  CHECK(door_x(*engine) == doctest::Approx(0.0f));
  CHECK(ruby(*engine, "$door.animation.clip.inspect") == "nil");

  ruby(*engine, "$door.animation.play(:Ajar, fade: 1.0)");
  frames(*engine, kHalfSecond);
  CHECK(door_x(*engine) == doctest::Approx(kAjar / 2.0f).epsilon(0.05));  // halfway there
  frames(*engine, kFramesPerSecond);
  CHECK(door_x(*engine) == doctest::Approx(kAjar));
  CHECK(ruby(*engine, "[$door.animation.clip, $door.animation.playing?]") == "[\"Ajar\", true]");

  ruby(*engine, "$door.animation.mix(:Open, weight: 0.5, speed: 0.0)");  // Open's first pose: x = 0
  frames(*engine, 1);
  CHECK(door_x(*engine) == doctest::Approx(kAjar / 2.0f));
  ruby(*engine, "$door.animation.unmix; $door.animation.pause");
  frames(*engine, 1);
  CHECK(door_x(*engine) == doctest::Approx(kAjar));
  CHECK(ruby(*engine, "$door.animation.playing?") == "false");

  ruby(*engine, "$door.animation.follow_scene");
  frames(*engine, 1);
  CHECK(door_x(*engine) == doctest::Approx(0.0f));
  CHECK(fails(*engine, "$door.animation.play(:Dance)"));
  CHECK(fails(*engine, "$door.animation.mix(:Dance)"));
  // A behaviour reaches its object's animation directly.
  ruby(*engine, "class Opener < Behaviour; def start = animation.play(:Ajar); end; $door.add_component(Opener)");
  frames(*engine, 2);
  CHECK(door_x(*engine) == doctest::Approx(kAjar));
}

TEST_CASE("scripts let out bursts of particles, which fly for a while and are gone") {
  const TempSave temp;
  const SceneDesc scene = small_scene();
  auto engine = engine_for(scene, temp.file);
  frames(*engine, 1);
  CHECK(ruby(*engine, "Particles.count") == "0");
  CHECK(ruby(*engine, "Particles.burst(Vector3.new(1, 2, 3))") == "12");
  CHECK(ruby(*engine,
             "Particles.burst([0, 0, 0], count: 30, color: :gold, glow: true, life: 0.2, size: 0.3, "
             "speed: 5, spread: 20, direction: Vector3.forward, gravity: 0, alpha: 128)") == "30");
  CHECK(ruby(*engine, "Particles.count") == "42");
  const std::vector<Particle>& particles = engine->script_context().particles->particles();
  REQUIRE(particles.size() == 42);
  CHECK_FALSE(particles.front().look.glow);
  CHECK_FALSE(particles.front().look.cast_shadow);
  CHECK(particles.front().position.y == doctest::Approx(2.0f));
  const Particle& spark = particles.back();
  CHECK(spark.look.glow);
  CHECK(spark.color_now().z == doctest::Approx(0.0f));  // gold has no blue
  CHECK(spark.alpha_now() == doctest::Approx(128.0f / 255.0f));
  CHECK(spark.velocity.z < 0.0f);  // forward is -z

  frames(*engine, kHalfSecond);  // the short-lived sparks are over, the others still falling
  CHECK(ruby(*engine, "Particles.count") == "12");
  CHECK(engine->script_context().particles->particles().front().position.y < 2.0f);
  frames(*engine, kFramesPerSecond);
  CHECK(ruby(*engine, "Particles.count") == "0");

  // With a picture from the game's images/ folder, each one turning.
  ruby(*engine, "Particles.burst(Vector3.zero, count: 3, image: :smoke, spin: 90)");
  CHECK(engine->script_context().particles->images() == std::vector<std::string>{"smoke"});
  CHECK(engine->script_context().particles->particles().back().look.image == 0);
  CHECK(engine->script_context().particles->particles().back().spin != 0.0f);

  CHECK(engine->script_context().particles->particles().back().angle != 0.0f);
  ruby(*engine, "Particles.burst(Vector3.zero, count: 1, image: :smoke, upright: true)");
  CHECK(engine->script_context().particles->particles().back().angle == 0.0f);

  ruby(*engine, "Particles.burst(Vector3.zero); Particles.clear");
  CHECK(ruby(*engine, "Particles.count") == "0");
  CHECK(fails(*engine, "Particles.burst(Vector3.zero, color: :plaid)"));
  CHECK(fails(*engine, "Particles.burst('here')"));
}

TEST_CASE("a burst's particles go through the sizes, colors and alphas it lists, and the cells of its sheet") {
  const TempSave temp;
  const SceneDesc scene = small_scene();
  auto engine = engine_for(scene, temp.file);
  frames(*engine, 1);
  ruby(*engine,
       "Particles.burst(Vector3.zero, count: 1, size: [0.2, 1.0], color: [:white, [0, 0, 0]], alpha: [0, 255, 0], "
       "image: :flames, frames: [4, 2], fps: 12, lit: true, soft: 0.5, cast_shadow: true, scatter: 0.6)");
  const Particle& flame = engine->script_context().particles->particles().back();
  CHECK(flame.look.size.count == 2);
  CHECK(flame.look.size.keys[1] == doctest::Approx(flame.look.size.keys[0] * 5.0f));
  CHECK(flame.look.color.count == 2);
  CHECK(flame.look.color.keys[1].x == doctest::Approx(0.0f));
  CHECK(flame.look.alpha.count == 3);
  CHECK(flame.look.alpha.keys[1] == doctest::Approx(1.0f));
  CHECK(flame.look.flipbook.frames() == 8);
  CHECK(flame.look.flipbook.fps == doctest::Approx(12.0f));
  CHECK(flame.look.lit);
  CHECK(flame.look.cast_shadow);
  CHECK(flame.look.soft == doctest::Approx(0.5f));
  CHECK(flame.look.scatter == doctest::Approx(0.6f));
  for (const char* wrong : {"size: [1, 2, 3, 4, 5, 6, 7, 8, 9]", "alpha: [0, 1, 2, 3, 4, 5, 6, 7, 8]", "size: []",
                            "size: -1", "alpha: [0, 300]", "color: [[0, 0]]", "frames: [0, 2]", "frames: [65, 1]",
                            "fps: -1", "soft: -0.5", "soft: 0.0 / 0.0", "scatter: -0.1", "scatter: 0.7"}) {
    CAPTURE(wrong);
    CHECK(fails(*engine, std::string("Particles.burst(Vector3.zero, ") + wrong + ")"));
  }
}

TEST_CASE("scripts change how bright a light shines and in what color, within what a light can be") {
  constexpr float kWatts = 40.0f;
  const TempSave temp;
  SceneDesc scene = small_scene();
  NodeDesc lamp;
  lamp.name = "Lamp";
  lamp.light = LightDesc{LightType::Point, Color{}, kWatts, 0.0f};
  scene.nodes.push_back(lamp);
  auto engine = engine_for(scene, temp.file);
  frames(*engine, 1);
  CHECK(ruby(*engine, "Scene.find('Host').light.inspect") == "nil");
  CHECK(ruby(*engine, "light = Scene.find('Lamp').light; [light.intensity, light.color].inspect") ==
        "[40.0, [255, 255, 255]]");
  ruby(*engine, "light = Scene.find('Lamp').light; light.intensity = 5; light.color = [255, 128, 0]");
  const LightDesc& shining = *engine->scene().at(engine->scene().find("Lamp")).light;
  CHECK(shining.intensity == doctest::Approx(5.0f));
  CHECK(shining.color.g == doctest::Approx(0.2195f).epsilon(0.01));  // linear light: 128 shown is about a fifth
  CHECK(shining.color.b == doctest::Approx(0.0f));
  CHECK(ruby(*engine, "Scene.find('Lamp').light.color.inspect") == "[255, 128, 0]");
  ruby(*engine, "Scene.find('Lamp').light.color = :orange");
  CHECK(ruby(*engine, "Scene.find('Lamp').light.color.inspect") == "[255, 161, 0]");
  for (const char* wrong : {"intensity = -1", "intensity = 0.0 / 0.0", "color = [256, 0, 0]", "color = :plaid"}) {
    CAPTURE(wrong);
    CHECK(fails(*engine, std::string("Scene.find('Lamp').light.") + wrong));
  }
  CHECK(shining.intensity == doctest::Approx(5.0f));
}

TEST_CASE("scripts change both spotlight cone angles atomically in degrees") {
  constexpr float kInner = 15.0f;
  constexpr float kOuter = 90.0f;
  const TempSave temp;
  SceneDesc scene = small_scene();
  NodeDesc spot;
  spot.name = "Spot";
  spot.light = LightDesc{LightType::Spot, Color{}};
  scene.nodes.push_back(spot);
  NodeDesc bulb;
  bulb.name = "Bulb";
  bulb.light = LightDesc{LightType::Point, Color{}};
  scene.nodes.push_back(bulb);
  auto engine = engine_for(scene, temp.file);
  frames(*engine, 1);
  ruby(*engine, "Scene.find('Spot').light.set_cone(inner: 15, outer: 90)");
  CHECK(ruby(*engine, "Scene.find('Spot').light.cone_angles[1].inspect") == "90.0");
  CHECK_FALSE(fails(*engine, "Scene.find('Spot').light.set_cone(inner: 30, outer: 30.1)"));
  CHECK_FALSE(fails(*engine, "Scene.find('Spot').light.set_cone(inner: 0.4, outer: 0.5)"));
  ruby(*engine, "Scene.find('Spot').light.set_cone(inner: 15, outer: 90)");
  CHECK(ruby(*engine, "Scene.find('Bulb').light.cone_angles.inspect") == "nil");
  CHECK(fails(*engine, "Scene.find('Bulb').light.set_cone(inner: 10, outer: 20)"));
  for (const char* args : {"inner: 30, outer: 30", "inner: -1, outer: 20", "inner: 0, outer: 0", "inner: 20, outer: 91",
                           "inner: 0, outer: 0.01", "inner: 0, outer: 0.0 / 0.0"}) {
    CAPTURE(args);
    CHECK(fails(*engine, std::string("Scene.find('Spot').light.set_cone(") + args + ")"));
  }
  const auto& light = engine->scene().at(engine->scene().find("Spot")).light;
  REQUIRE(light.has_value());
  CHECK(radians_to_degrees(light->inner_cone) == doctest::Approx(kInner));
  CHECK(radians_to_degrees(light->outer_cone) == doctest::Approx(kOuter));
}

TEST_CASE("a light brighter than white shows its color as a script can give it back") {
  constexpr Color kBrighterThanWhite{2.0f, 0.5f, -0.25f, 1.0f};  // linear light, past either end (0.5: sRGB 188)
  const TempSave temp;
  SceneDesc scene = small_scene();
  NodeDesc lamp;
  lamp.name = "Lamp";
  lamp.light = LightDesc{LightType::Point, kBrighterThanWhite, 1.0f, 0.0f};
  scene.nodes.push_back(lamp);
  auto engine = engine_for(scene, temp.file);
  frames(*engine, 1);
  CHECK(ruby(*engine, "Scene.find('Lamp').light.color.inspect") == "[255, 188, 0]");
  CHECK_FALSE(fails(*engine, "light = Scene.find('Lamp').light; light.color = light.color"));
}

TEST_CASE("particles stay put while the game is paused") {
  const TempSave temp;
  const SceneDesc scene = small_scene();
  auto engine = engine_for(scene, temp.file);
  frames(*engine, 1);
  ruby(*engine, "Particles.burst(Vector3.zero, life: 0.3); Time.scale = 0");
  frames(*engine, kFramesPerSecond);
  CHECK(ruby(*engine, "Particles.count") == "12");
  CHECK(engine->script_context().particles->particles().front().age == doctest::Approx(0.0f));
}

TEST_CASE("scripts read what is typed, and a text field keeps it") {
  const TempSave temp;
  const SceneDesc scene = small_scene();
  auto engine = engine_for(scene, temp.file);
  ScriptedInputSource& input = engine->scripted_input();
  const std::string field = "$name = UI.text_field($name, x: 10, y: 10, width: 300, height: 40, max_length: 6)";
  ruby(*engine, "$name = ''");
  input.type_text("Ana");
  frames(*engine, 1);
  CHECK(ruby(*engine, "Input.text") == "Ana");
  CHECK(ruby(*engine, field) == "Ana");
  input.type_text("");
  frames(*engine, 1);
  CHECK(ruby(*engine, "Input.text") == "");
  CHECK(ruby(*engine, field) == "Ana");
  CHECK(engine->script_context().hud.size() == 2);  // the box and its text
  input.set_key(Key::Backspace, true);
  frames(*engine, 1);
  CHECK(ruby(*engine, field) == "An");
  input.set_key(Key::Backspace, false);
  input.type_text("tonia");  // more than fits
  frames(*engine, 1);
  CHECK(ruby(*engine, field) == "Antoni");
}

TEST_CASE("a text field shows what an input method is composing, apart from its text") {
  const TempSave temp;
  const SceneDesc scene = small_scene();
  auto engine = engine_for(scene, temp.file);
  ScriptedInputSource& input = engine->scripted_input();
  const std::string field = "$name = UI.text_field($name, x: 10, y: 10, width: 300, height: 40)";
  ruby(*engine, "$name = ''");
  input.set_composition({"かな", 6});
  frames(*engine, 1);
  CHECK(ruby(*engine, "Input.composition") == "かな");
  CHECK(ruby(*engine, field) == "");  // not yet the field's text
  bool shown = false;
  for (const auto& item : engine->script_context().hud) shown = shown || item.text == "かな_";
  CHECK(shown);
  input.set_composition({});
  input.type_text("仮名");  // the commit, as typed text
  frames(*engine, 1);
  CHECK(ruby(*engine, "Input.composition") == "");
  CHECK(ruby(*engine, field) == "仮名");
}

TEST_CASE("a text field asks a touch screen for its keyboard while it is drawn, and a tap says so") {
  const TempSave temp;
  const SceneDesc scene = small_scene();
  auto engine = engine_for(scene, temp.file);
  ScriptedInputSource& input = engine->scripted_input();
  const std::string field = "UI.text_field('', x: 10, y: 10, width: 300, height: 40)";
  ruby(*engine, field);
  frames(*engine, 1);
  CHECK(input.text_input_requested().field_shown);
  CHECK_FALSE(input.text_input_requested().field_tapped);
  frames(*engine, 1);  // that frame drew no field: the next is told none is there
  CHECK_FALSE(input.text_input_requested().field_shown);
  input.move_mouse(kFieldInsideX, kFieldInsideY);
  input.set_mouse_button(MouseButton::Left, true);
  frames(*engine, 1);
  input.set_mouse_button(MouseButton::Left, false);
  frames(*engine, 1);
  ruby(*engine, field);  // the tap ends over it this frame
  frames(*engine, 1);
  CHECK(input.text_input_requested().field_tapped);
}

TEST_CASE("scripts see whether a touch screen's keyboard covers the screen") {
  const TempSave temp;
  const SceneDesc scene = small_scene();
  auto engine = engine_for(scene, temp.file);
  frames(*engine, 1);
  CHECK(ruby(*engine, "UI.keyboard_visible?") == "false");
  engine->scripted_input().set_soft_keyboard_shown(true);
  frames(*engine, 1);
  CHECK(ruby(*engine, "UI.keyboard_visible?") == "true");
}

TEST_CASE("scripts start continuous emitters that follow an object and stop independently") {
  const TempSave temp;
  const SceneDesc scene = small_scene();
  NullPresenter presenter({320, 240});
  auto engine = engine_for(scene, temp.file, &presenter);
  frames(*engine, 1);
  ruby(*engine,
       "$jet = Particles.emitter(Scene.find('Host'), rate: 60, speed: 0, gravity: 0, life: 60, "
       "offset: [1, 0, 0], color: :gold, cast_shadow: true)");
  CHECK(ruby(*engine, "$jet.active?") == "true");
  frames(*engine, 1);
  REQUIRE(engine->script_context().particles->particles().size() == 1);
  CHECK(engine->script_context().particles->particles().front().position.x == doctest::Approx(1));
  CHECK(engine->script_context().particles->particles().front().look.cast_shadow);
  ruby(*engine,
       "class EmitterMover < Behaviour; def update(_dt); transform.position = [8, 0, 0]; end; end; "
       "Scene.find('Host').add_component(EmitterMover)");
  frames(*engine, 1);
  REQUIRE(engine->script_context().particles->particles().size() == 2);
  CHECK(engine->script_context().particles->particles().back().position.x == doctest::Approx(9));
  ruby(*engine, "Time.scale = 0");
  frames(*engine, kFramesPerSecond);
  CHECK(ruby(*engine, "Particles.count") == "2");
  ruby(*engine, "Time.scale = 1; $jet.stop");
  CHECK(ruby(*engine, "$jet.active?") == "false");
  CHECK(ruby(*engine, "$jet.stop") == "false");
  frames(*engine, 1);
  CHECK(ruby(*engine, "Particles.count") == "2");
}

TEST_CASE("scripts clear continuous emitters and cannot stop a newer emitter using an old handle") {
  const TempSave temp;
  const SceneDesc scene = small_scene();
  NullPresenter presenter({320, 240});
  auto engine = engine_for(scene, temp.file, &presenter);
  frames(*engine, 1);
  ruby(*engine,
       "$old = Particles.emitter(Scene.find('Host')); Particles.clear; "
       "$new = Particles.emitter(Scene.find('Host'))");
  CHECK(ruby(*engine, "$old.active?") == "false");
  CHECK(ruby(*engine, "$old.stop") == "false");
  CHECK(ruby(*engine, "$new.active?") == "true");
  ruby(*engine, "Scene.find('Host').destroy");
  frames(*engine, 1);
  CHECK(ruby(*engine, "$new.active?") == "false");
}

TEST_CASE("scripts refuse invalid continuous emitters through the same burst argument checks") {
  const TempSave temp;
  const SceneDesc scene = small_scene();
  NullPresenter presenter({320, 240});
  auto engine = engine_for(scene, temp.file, &presenter);
  frames(*engine, 1);
  for (const auto* options : {"rate: 0", "rate: -1", "rate: 4097", "rate: Float::INFINITY", "count: 2",
                              "offset: 'here'", "color: :plaid", "life: -1", "frames: [0, 1]"})
    CHECK(fails(*engine, std::string("Particles.emitter(Scene.find('Host'), ") + options + ")"));
  CHECK(fails(*engine, "Particles.emitter(nil)"));
  CHECK(fails(*engine, "Particles.emitter(7)"));
  CHECK(ruby(*engine, "Particles.count") == "0");
}

TEST_CASE("continuous emitters are inactive local effects without a presenter") {
  const TempSave temp;
  const SceneDesc scene = small_scene();
  auto engine = engine_for(scene, temp.file);
  frames(*engine, 1);
  CHECK(ruby(*engine, "Particles.emitter(Scene.find('Host'), rate: 4096).active?") == "false");
  frames(*engine, kFramesPerSecond);
  CHECK(ruby(*engine, "Particles.count") == "0");
  CHECK(ruby(*engine, "512.times { Particles.emitter(Scene.find('Host')) }; Particles.count") == "0");
}

TEST_CASE("Ruby two dimensional animation graphs install and reject incomplete grids") {
  const TempSave temp;
  const auto scene = small_scene();
  auto engine = engine_for(scene, temp.file);
  ruby(*engine,
       "$grid = Animation::Graph.new(initial: :move, parameters: { x: 0.5, y: 0.5 }); "
       "$grid.blend_2d(:move, parameters: [:x, :y], "
       "clips: [[[0,0], 'Open'], [[1,0], 'Open'], [[0,1], 'Open'], [[1,1], 'Open']]); "
       "Scene.find('Door').animation.use($grid)");
  CHECK(ruby(*engine, "Scene.find('Door').animation.state") == "move");
  CHECK(fails(*engine,
              "$bad = Animation::Graph.new(initial: :move, parameters: {x: 0.0, y: 0.0}); "
              "$bad.blend_2d(:move, parameters: [:x, :y], clips: [[[0,0], 'Open']]); "
              "Scene.find('Door').animation.use($bad)"));
}

TEST_CASE("Ruby two dimensional animation graphs require a parameter pair") {
  const TempSave temp;
  const auto scene = small_scene();
  auto engine = engine_for(scene, temp.file);
  CHECK(fails(*engine, "Animation::Graph.new(initial: :move).blend_2d(:move, parameters: :x, clips: [])"));
  CHECK(fails(*engine, "Animation::Graph.new(initial: :move).blend_2d(:move, parameters: [:x], clips: [])"));
}

TEST_CASE("Ruby spawns a nested rigid prefab from an archive and shares its mesh assets") {
  const TempSave temporary;
  struct UnmountGame {
    ~UnmountGame() { game_files::unmount(); }
  };
  const UnmountGame unmount;
  const auto folder = temporary.dir / config::kPrefabsDirName;
  std::filesystem::create_directories(folder);
  auto prefab = SceneDocument::create_empty(folder / "crate.glb");
  const int root = prefab.add_primitive(PrimitiveShape::Cube, "Crate", {});
  prefab.add_primitive(PrimitiveShape::Cube, "Lid", {}, root);
  std::string error;
  REQUIRE_MESSAGE(prefab.save(error), error);
  const auto outer_file = folder / "outer.glb";
  auto outer = SceneDocument::create_empty(outer_file);
  const int placement = outer.add_empty("LinkedCrate");
  outer.set_prop(placement, props::kPrefabFile, std::string("prefabs/crate.glb"));
  REQUIRE_MESSAGE(outer.save(error), error);
  {
    const auto archive_file = temporary.dir / "built.rgpak";
    const std::vector<ArchiveInput> inputs = {archive_input_from_file("prefabs/outer.glb", outer_file),
                                              archive_input_from_file("prefabs/crate.glb", folder / "crate.glb")};
    REQUIRE_MESSAGE(write_game_archive(archive_file, inputs, ArchiveCompression::None, error), error);
    auto archive = GameArchive::open(archive_file, error);
    REQUIRE_MESSAGE(archive.has_value(), error);
    std::filesystem::remove_all(folder);
    game_files::mount(temporary.dir, std::move(*archive));
  }

  const auto scene = small_scene();
  EngineOptions options;
  options.game_dir = temporary.dir;
  options.fixed_step = true;
  options.scene = &scene;
  auto started = Engine::create(options);
  REQUIRE(std::holds_alternative<std::unique_ptr<Engine>>(started));
  auto engine = gameplay_engine(std::move(std::get<std::unique_ptr<Engine>>(started)));
  CHECK(ruby(*engine, "Scene.spawn_prefab('outer.glb', name: 'First', physics: false).name") == "First");
  CHECK(ruby(*engine, "Scene.spawn_prefab('outer.glb', name: 'Second', physics: false).name") == "Second");
  const auto& world = engine->scene();
  const auto first = world.find("First");
  const auto second = world.find("Second");
  REQUIRE(first != kNoObject);
  REQUIRE(second != kNoObject);
  CHECK(world.at(first).mesh == world.at(second).mesh);
  REQUIRE(world.at(first).children.size() == 1);
  CHECK(world.at(world.at(first).children.front()).name == "Lid");

  const auto count = world.alive_ids().size();
  CHECK_FALSE(engine->scripts().eval("Scene.spawn_prefab('../crate.glb')", "test.rb").ok);
  CHECK_FALSE(engine->scripts().eval("Scene.spawn_prefab('missing.glb')", "test.rb").ok);
  CHECK(world.alive_ids().size() == count);
}

TEST_CASE("props gives an object's custom properties with Symbol keys, to its behaviours too") {
  constexpr double kHeadDamage = 120.0;
  const TempSave temp;
  SceneDesc scene = small_scene();
  scene.nodes[1].props = {{"damage", kHeadDamage}, {"region", std::string("head")}};
  auto engine = engine_for(scene, temp.file);
  CHECK(ruby(*engine, "Scene.find('Host').props.keys.sort.inspect") == "[:damage, :region]");
  CHECK(ruby(*engine, "Scene.find('Host').props[:region]") == "head");
  ruby(*engine, "class Peek < Behaviour; end; $peek = Scene.find('Host').add_component(Peek)");
  CHECK(ruby(*engine, "$peek.props.keys.sort.inspect") == "[:damage, :region]");
}
