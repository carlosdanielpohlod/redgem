#include <doctest/doctest.h>

#include <mruby.h>
#include <mruby/string.h>
#include <nlohmann/json.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>

#include "app/scene_files.hpp"
#include "app/touch_circles.hpp"
#include "app/engine.hpp"
#include "app/game_data_location.hpp"
#include "core/config.hpp"
#include "core/exit_codes.hpp"
#include "app/user_settings.hpp"
#include "app/window_presenter.hpp"
#include "net/socket/socket.hpp"
#include "net/wire.hpp"
#include "script/script_config.hpp"
#include "testing/recording_audio.hpp"
#include "test_support.hpp"
#include "temp_dirs.hpp"

using namespace redgem;
using redgem::test::fixture;

namespace {

constexpr int kOneSecondOfFrames = 60;
constexpr int kSettleFrames = 120;
constexpr int kJumpRiseFrames = 10;
constexpr int kBrokenRunFrames = 10;
constexpr int kStartupFrames = 3;
constexpr float kPositionTolerance = 0.05f;
constexpr float kMinWalkDistance = 3.0f;
constexpr float kMinJumpHeight = 0.5f;
constexpr float kCrateRestHeight = 0.5f;  // half of the 1m crate above ground level 0
constexpr float kLiftSpeed = 1.0f;        // tests/fixtures/games/sandbox/scripts/lift.rb
constexpr float kTeleportX = -2.0f;
constexpr float kTeleportMinY = 5.0f;
constexpr float kFallenBelowY = -5.0f;
constexpr int kExpectedBehaviours = 9;    // probe, coin, lift, family, kid, gc_stress, sensor, spawner, broken
constexpr int kExpectedScriptErrors = 2;  // the missing script and the broken one
constexpr float kPushSpeed = 5.0f;
constexpr float kQuarterTurnDegrees = 90.0f;
constexpr float kPastQuarterTurns[] = {135.0f, -150.0f, 179.0f, 30.0f};  // headings rotation.y reads wrong
constexpr float kYawTolerance = 0.001f;                                  // of the heading
constexpr float kTeleportHeadroom = 1.0f;

// The sandbox game shown by nobody, a fixed step each frame, playing through `audio` when one is given.
std::unique_ptr<Engine> sandbox(AudioSystem* audio = nullptr) {
  EngineOptions options;
  options.game_dir = fixture("games/sandbox");
  options.fixed_step = true;
  options.audio = audio;
  auto created = Engine::create(options);
  if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  return std::move(std::get<std::unique_ptr<Engine>>(created));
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

// How many behaviours run in the game, counted where a game would count them.
int behaviour_count(Engine& engine) {
  return std::stoi(ruby(engine, "Scene.objects.inject(0) { |total, object| total + object.behaviours.size }"));
}

Vec3 position_of(Engine& engine, const std::string& name) {
  const ObjectId id = engine.scene().find(name);
  REQUIRE(id != kNoObject);
  return engine.scene().world_transform(id).position;
}

// --- A join nobody answers, on a clock the test moves -------------------------------------------

// Seconds of real time between two frames: a sixteenth, which floats hold exactly, so that polls
// add up to a timeout exactly.
constexpr double kNetworkPoll = 0.0625;
// Polls that take a join past its timeout, and polls that stop one short of it: a capped poll
// (config::kMaxFrameSeconds) in place of one of those would take it past.
constexpr int kPastJoinTimeoutPolls = static_cast<int>((net::kJoinTimeoutSeconds + 1.0) / kNetworkPoll);
constexpr int kShortOfJoinTimeoutPolls = static_cast<int>(net::kJoinTimeoutSeconds / kNetworkPoll) - 1;
constexpr double kStartupSeconds = 60.0;  // a slow start or a slow load, longer than any timeout
constexpr const char* kSecondScene = "level2";

// Something that takes the connection and never answers: a listening socket nobody polls.
net::Socket silent_listener() {
  std::string error;
  net::Socket silent = net::Socket::listen_on(0, error);
  REQUIRE_MESSAGE(silent.valid(), error);
  return silent;
}

// The sandbox, its network's real time read from `clock`, joining `silent`.
std::unique_ptr<Engine> joining(const net::Socket& silent, Stopwatch::Reading clock) {
  EngineOptions options;
  options.game_dir = fixture("games/sandbox");
  options.fixed_step = true;
  options.network_time = std::move(clock);
  auto created = Engine::create(options);
  if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  std::unique_ptr<Engine> engine = std::move(std::get<std::unique_ptr<Engine>>(created));
  ruby(*engine, "$reasons = []; Network.on_fail { |reason| $reasons << reason }");
  ruby(*engine, "Network.join('127.0.0.1', port: " + std::to_string(silent.local_port()) + ")");
  return engine;
}

// `count` frames, each kNetworkPoll seconds of real time after the one before.
void frames_apart(Engine& engine, double& now, int count) {
  for (int i = 0; i < count; ++i) {
    now += kNetworkPoll;
    frames(engine, 1);
  }
}

bool still_joining(Engine& engine) { return ruby(engine, "[Network.connecting?, $reasons].inspect") == "[true, []]"; }

bool in_level2(const Engine* engine) { return engine != nullptr && engine->scene_name() == kSecondScene; }

}  // namespace

TEST_CASE("sandbox attaches behaviours and reports the missing script") {
  test::LogCapture capture;
  auto engine = sandbox();
  CHECK(behaviour_count(*engine) == kExpectedBehaviours);
  CHECK(engine->scripts().error_count() == 1);
  CHECK(capture.contains("does_not_exist.rb"));
}

TEST_CASE("start runs before the first update and callbacks keep running") {
  auto engine = sandbox();
  frames(*engine, kStartupFrames);
  const std::string expected = std::to_string(kStartupFrames);
  CHECK(ruby(*engine, "$probe[:started]") == "true");
  CHECK(ruby(*engine, "$probe[:updates]") == expected);
  CHECK(ruby(*engine, "$probe[:fixed_updates]") == expected);
  CHECK(ruby(*engine, "Time.frame") == expected);
}

TEST_CASE("a failing behaviour is disabled and the game keeps going") {
  test::LogCapture capture;
  auto engine = sandbox();
  frames(*engine, kBrokenRunFrames);
  CHECK(ruby(*engine, "$broken_calls") == "1");
  CHECK(capture.contains("boom from Broken"));
  CHECK(engine->scripts().error_count() == kExpectedScriptErrors);
  CHECK(ruby(*engine, "$probe[:updates]") == std::to_string(kBrokenRunFrames));
}

TEST_CASE("a character whose behaviour fails stops walking, whatever it was told before") {
  constexpr int kHalfSecond = 30;
  constexpr float kStandsStill = 0.1f;  // meters it may still slide once stopped
  auto engine = sandbox();
  frames(*engine, kOneSecondOfFrames);
  engine->scripted_input().set_key(Key::D, true);
  frames(*engine, kHalfSecond);
  ruby(*engine, "Probe.class_eval { def update(_dt) = raise('stuck') }");
  frames(*engine, 1);
  const float stopped_at = position_of(*engine, "Hero").x;
  frames(*engine, kOneSecondOfFrames);
  engine->scripted_input().release_all();
  CHECK(std::fabs(position_of(*engine, "Hero").x - stopped_at) < kStandsStill);
}

TEST_CASE("a character keeps walking when a behaviour that never walked it fails") {
  constexpr int kHalfSecond = 30;
  auto engine = sandbox();
  frames(*engine, kOneSecondOfFrames);
  ruby(*engine, "$hero = Scene.find('Hero'); $hero.character.move(Vector3.new(3, 0, 0))");
  ruby(*engine, "Probe.class_eval { def update(_dt) = raise('stuck') }");
  frames(*engine, 1);
  const float went_from = position_of(*engine, "Hero").x;
  frames(*engine, kHalfSecond);
  CHECK(position_of(*engine, "Hero").x > went_from + 1.0f);
}

TEST_CASE("a character walked from another object stops when that object is destroyed") {
  constexpr int kHalfSecond = 30;
  constexpr float kStandsStill = 0.1f;  // meters it may still slide once stopped
  auto engine = sandbox();
  frames(*engine, kOneSecondOfFrames);
  ruby(*engine,
       "class Driver < Behaviour; def update(_dt) = Scene.find('Hero').character.move(Vector3.new(3, 0, 0)); end");
  ruby(*engine, "Scene.find('Crate').add_component(Driver)");
  frames(*engine, kHalfSecond);
  ruby(*engine, "Scene.find('Crate').destroy");
  frames(*engine, 1);
  const float stopped_at = position_of(*engine, "Hero").x;
  frames(*engine, kHalfSecond);
  CHECK(std::fabs(position_of(*engine, "Hero").x - stopped_at) < kStandsStill);
}

TEST_CASE("dynamic bodies fall and land") {
  auto engine = sandbox();
  frames(*engine, kSettleFrames);
  CHECK(position_of(*engine, "Crate").y == doctest::Approx(kCrateRestHeight).epsilon(kPositionTolerance));
}

TEST_CASE("the character walks with input, hits the coin trigger and the coin is destroyed") {
  auto engine = sandbox();
  frames(*engine, kOneSecondOfFrames);
  CHECK(ruby(*engine, "$probe[:collisions].include?('Ground')") == "true");
  const float start_x = position_of(*engine, "Hero").x;

  engine->scripted_input().set_key(Key::D, true);
  frames(*engine, kOneSecondOfFrames);
  engine->scripted_input().release_all();

  CHECK(position_of(*engine, "Hero").x > start_x + kMinWalkDistance);
  CHECK(ruby(*engine, "$probe[:triggers].first") == "enter:Coin");
  CHECK(ruby(*engine, "$coin_touched_by") == "Hero");
  CHECK(ruby(*engine, "$coin_destroyed") == "true");
  CHECK(engine->scene().find("Coin") == kNoObject);
  CHECK(ruby(*engine, "Scene.find_all(:coin).size") == "0");
}

TEST_CASE("a script keeps a character's state, puts it back, and steps the character alone") {
  auto engine = sandbox();
  frames(*engine, kOneSecondOfFrames);
  ruby(*engine, "$hero = Scene.find('Hero'); $saved = $hero.character.state");
  CHECK(ruby(*engine, "$saved[:grounded]") == "true");
  ruby(
      *engine,
      "$hero.character.state = { position: $saved[:position] + Vector3.new(0, 3, 0), velocity: Vector3.new(0, 0, 0) }");
  // (Its object is there at once, as after a step.)
  CHECK(position_of(*engine, "Hero").y == doctest::Approx(std::stof(ruby(*engine, "$saved[:position].y + 3"))));
  CHECK(ruby(*engine, "$hero.character.state[:grounded]") == "false");
  CHECK(ruby(*engine, "$hero.character.simulate(Time.fixed_delta)") == "true");
  CHECK_FALSE(engine->scripts().eval("$hero.character.simulate(0)", "zero.rb").ok);
  CHECK(ruby(*engine, "$hero.character.state[:velocity].y < 0") == "true");
  ruby(*engine, "$hero.character.state = $saved");
  CHECK(ruby(*engine, "$hero.character.state[:grounded]") == "true");
}

TEST_CASE("jumping leaves the ground") {
  auto engine = sandbox();
  frames(*engine, kOneSecondOfFrames);
  const float ground_y = position_of(*engine, "Hero").y;
  engine->scripted_input().set_key(Key::Space, true);
  frames(*engine, 1);
  engine->scripted_input().release_all();
  frames(*engine, kJumpRiseFrames);
  CHECK(position_of(*engine, "Hero").y > ground_y + kMinJumpHeight);
  CHECK(ruby(*engine, "Scene.find('Hero').character.grounded?") == "false");
  CHECK(ruby(*engine, "$probe[:collision_exits].include?('Ground')") == "true");
}

TEST_CASE("turning while walking keeps the jump going") {
  auto engine = sandbox();
  frames(*engine, kOneSecondOfFrames);
  const float ground_y = position_of(*engine, "Hero").y;
  engine->scripted_input().set_key(Key::D, true);  // probe.rb faces the movement every frame
  engine->scripted_input().set_key(Key::Space, true);
  frames(*engine, 1);
  engine->scripted_input().set_key(Key::Space, false);
  frames(*engine, kJumpRiseFrames);
  engine->scripted_input().release_all();
  CHECK(position_of(*engine, "Hero").y > ground_y + kMinJumpHeight);
}

TEST_CASE("rotating a moving rigidbody keeps its velocity") {
  auto engine = sandbox();
  frames(*engine, kSettleFrames);
  ruby(*engine, "$crate = Scene.find('Crate'); $crate.rigidbody.velocity = Vector3.new(" + std::to_string(kPushSpeed) +
                    ", 0, 0)");
  ruby(*engine, "$crate.transform.rotation = Vector3.new(0, " + std::to_string(kQuarterTurnDegrees) + ", 0)");
  CHECK(std::stof(ruby(*engine, "$crate.rigidbody.velocity.x")) == doctest::Approx(kPushSpeed));
}

TEST_CASE("a transform's yaw is the heading it was turned to, past a quarter turn too") {
  auto engine = sandbox();
  for (const float heading : kPastQuarterTurns) {
    CAPTURE(heading);
    ruby(*engine, "$crate = Scene.find('Crate'); $crate.transform.rotation = Vector3.new(0, " +
                      std::to_string(heading) + ", 0)");
    CHECK(std::stof(ruby(*engine, "$crate.transform.yaw")) == doctest::Approx(heading).epsilon(kYawTolerance));
  }
}

TEST_CASE("looking up or down does not change a transform's yaw") {
  auto engine = sandbox();
  ruby(*engine, "$crate = Scene.find('Crate'); $crate.transform.rotation = Vector3.new(" +
                    std::to_string(kQuarterTurnDegrees) + ", " + std::to_string(kPastQuarterTurns[0]) + ", 0)");
  CHECK(std::stof(ruby(*engine, "$crate.transform.yaw")) ==
        doctest::Approx(kPastQuarterTurns[0]).epsilon(kYawTolerance));
}

TEST_CASE("kinematic platforms move from scripts") {
  auto engine = sandbox();
  const float start_y = position_of(*engine, "Lift").y;
  frames(*engine, kOneSecondOfFrames);
  CHECK(position_of(*engine, "Lift").y == doctest::Approx(start_y + kLiftSpeed).epsilon(kPositionTolerance));
}

TEST_CASE("scripts teleport physics objects by assigning the position") {
  auto engine = sandbox();
  frames(*engine, 1);
  ruby(*engine, "Scene.find('Hero').transform.position = Vector3.new(" + std::to_string(kTeleportX) + ", " +
                    std::to_string(kTeleportMinY + kTeleportHeadroom) + ", 0)");
  frames(*engine, 1);
  const Vec3 hero = position_of(*engine, "Hero");
  CHECK(hero.x == doctest::Approx(kTeleportX).epsilon(kPositionTolerance));
  CHECK(hero.y > kTeleportMinY);
}

TEST_CASE("props, tags and lookups are visible from Ruby") {
  auto engine = sandbox();
  CHECK(ruby(*engine, "Scene.find('Hero').props[:speed]") == "4.0");
  CHECK(ruby(*engine, "Scene.find('Crate').tag") == "crate");
  CHECK(ruby(*engine, "Scene.find('Crate').rigidbody.nil?") == "false");
  CHECK(ruby(*engine, "Scene.find('Ground').rigidbody.nil?") == "true");
  CHECK(ruby(*engine, "Camera.main.name") == "Camera");
  CHECK(ruby(*engine, "Scene.find('Hero').get_component(Probe).class") == "Probe");
  CHECK(ruby(*engine, "Scene.find('Hero') == Scene.find('Hero')") == "true");
}

TEST_CASE("children destroyed with their parent still see it in on_destroy") {
  auto engine = sandbox();
  frames(*engine, 1);
  ruby(*engine, "Scene.find('Family').destroy");
  frames(*engine, 1);
  CHECK(ruby(*engine, "$kid_saw_parent") == "Family");
  CHECK(ruby(*engine, "$kid_saw_family") == "Family");  // the parent's components are still attached
  CHECK(engine->scene().find("Kid") == kNoObject);
  CHECK(engine->scripts().error_count() == kExpectedScriptErrors);
}

TEST_CASE("natives reject invalid objects with Ruby errors instead of crashing") {
  test::LogCapture capture;
  auto engine = sandbox();
  const RubyResult result = engine->scripts().eval(
      "GameObject.allocate.tap { |o| o.instance_variable_set(:@id, 9999); o.instance_variable_set(:@serial, 1) "
      "}.visible",
      "bad.rb");
  CHECK_FALSE(result.ok);
  CHECK(result.error.find("9999") != std::string::npos);
  const RubyResult destroyed =
      engine->scripts().eval("kid = Scene.find('Kid'); kid.destroy; $kid_ref = kid", "destroy.rb");
  REQUIRE(destroyed.ok);
  frames(*engine, 1);
  CHECK_FALSE(engine->scripts().eval("$kid_ref.transform.position", "dead.rb").ok);
  CHECK(ruby(*engine, "$kid_ref.alive?") == "false");
}

TEST_CASE("static geometry does not fire triggers") {
  auto engine = sandbox();
  frames(*engine, kSettleFrames);
  CHECK(ruby(*engine, "$sensor_hits.inspect") == "[]");
}

TEST_CASE("moving a static body from a script moves its collider") {
  auto engine = sandbox();
  frames(*engine, kOneSecondOfFrames);
  ruby(*engine, "g = Scene.find('Ground'); g.transform.position = g.transform.position - Vector3.up * 100");
  frames(*engine, kOneSecondOfFrames);
  CHECK(position_of(*engine, "Hero").y < kFallenBelowY);
}

TEST_CASE("objects survive garbage collection every frame") {
  auto engine = sandbox();  // the GcStress behaviour runs GC.start in every callback
  frames(*engine, kSettleFrames);
  CHECK(ruby(*engine, "Scene.find('Hero').get_component(Probe).class") == "Probe");
  CHECK(ruby(*engine, "Scene.objects.map(&:name).include?('Crate')") == "true");
}

// What C++ calls (the behaviours) and looks objects up in (the wrappers) is rooted by the engine
// itself: a script dropping its own references to them and collecting frees none of it.
TEST_CASE("a script letting go of what the engine keeps frees nothing the engine still uses") {
  auto engine = sandbox();
  frames(*engine, 1);
  // A bullet spawned from an update: its behaviour is made inside a callback, so nothing but what
  // keeps behaviours alive holds it once the callback is over.
  ruby(*engine, "$spawner_on = true");
  frames(*engine, 1);
  ruby(*engine, "$spawner_on = false");
  ruby(*engine,
       "$__redgem_objects = nil; Scene.objects.each { |o| o.instance_variable_get(:@behaviours).clear }; GC.start");
  // (A freed object can go on answering until its slot is reused: what the collector kept says more.)
  CHECK(ruby(*engine, "ObjectSpace.each_object(Bullet) {}") == "1");
  const int updates_before = std::stoi(ruby(*engine, "$probe[:updates]"));
  frames(*engine, kOneSecondOfFrames);  // GcStress collects in every callback meanwhile
  CHECK(std::stoi(ruby(*engine, "$probe[:updates]")) == updates_before + kOneSecondOfFrames);
  CHECK(ruby(*engine, "$bullet_starts") == "1");
  CHECK(ruby(*engine, "Scene.find('Hero').name") == "Hero");
}

// Nor can a script find what the engine keeps by walking every object there is and empty it.
TEST_CASE("what the engine keeps cannot be found through ObjectSpace and emptied") {
  auto engine = sandbox();
  frames(*engine, 1);
  ruby(*engine, "$spawner_on = true");
  frames(*engine, 1);
  ruby(*engine, "$spawner_on = false");
  ruby(*engine,
       "ObjectSpace.each_object(Hash) { |h| h.clear unless h.frozen? }; "
       "ObjectSpace.each_object(Array) { |a| a.clear unless a.frozen? }; GC.start");
  CHECK(ruby(*engine, "ObjectSpace.each_object(Bullet) {}") == "1");
  frames(*engine, kOneSecondOfFrames);  // GcStress collects in every callback meanwhile
  CHECK(ruby(*engine, "$bullet_starts") == "1");
}

// The engine's own modules looked up by name: one a script replaced is the script's error. (Run
// on the interpreter itself, past the host's check, which would put them back at once: the
// lookups must hold up for as long as a method's change lasts, until the frame ends.)
TEST_CASE("a script that replaces the Network or HTTP module gets errors, not the end of the game") {
  test::LogCapture capture;
  auto engine = sandbox();
  frames(*engine, 1);
  const int errors = engine->scripts().error_count();
  REQUIRE(engine->scripts().vm().eval("Network = 5; HTTP = 5", "replace.rb").ok);
  engine->scripts().dispatch(net::NetworkEvent::of(net::NetworkEvent::Kind::PeerJoined, 2));
  engine->scripts().dispatch(net::HttpResult{});
  REQUIRE(engine->scripts().vm().eval("Game.load_scene('level2')", "load.rb").ok);
  frames(*engine, 1);
  CHECK(engine->scene_name() == "level2");
  CHECK(engine->scripts().error_count() > errors);
  CHECK(ruby(*engine, "Network.is_a?(Module) && HTTP.is_a?(Module)") == "true");  // put back by the frame
}

// A game's code that sets the engine's constants is told so, and the engine goes on with its own.
TEST_CASE("a script that sets an engine constant gets a clear error, and the constant is put back") {
  test::LogCapture capture;
  auto engine = sandbox();
  const RubyResult replaced = engine->scripts().eval("Vector3 = 5", "game.rb");
  CHECK_FALSE(replaced.ok);
  CHECK(replaced.error.find("EngineConstantError") != std::string::npos);
  CHECK(replaced.error.find("Vector3") != std::string::npos);
  CHECK(ruby(*engine, "Vector3.new(1, 2, 3).y == 2") == "true");
  const RubyResult removed = engine->scripts().eval("Object.send(:remove_const, :Scene); GC.start", "game.rb");
  CHECK_FALSE(removed.ok);
  CHECK(ruby(*engine, "Scene.is_a?(Module)") == "true");
  // Set from inside a method while the frame runs: reported, and put back by the frame's end.
  frames(*engine, 1);  // (the sandbox's broken behaviour reports its own error on its first frame)
  const int errors = engine->scripts().error_count();
  REQUIRE(engine->scripts().vm().eval("Object.const_set(:HTTP, nil)", "behaviour.rb").ok);
  frames(*engine, 1);
  CHECK(engine->scripts().error_count() == errors + 1);
  CHECK(capture.contains("put back: HTTP"));
  CHECK(ruby(*engine, "HTTP.is_a?(Module)") == "true");
  // A game's own constants are its own to change.
  CHECK(ruby(*engine, "MY_SPEED = 1; Object.send(:remove_const, :MY_SPEED); MY_SPEED = 2") == "2");
}

// The constants inside the engine's classes and modules are watched as the top level's are.
TEST_CASE("a script that sets a constant inside an engine module gets a clear error, and it is put back") {
  test::LogCapture capture;
  auto engine = sandbox();
  const std::string players = ruby(*engine, "Input::PLAYERS");
  const RubyResult replaced = engine->scripts().eval("module Input; PLAYERS = 99; end", "game.rb");
  CHECK_FALSE(replaced.ok);
  CHECK(replaced.error.find("EngineConstantError") != std::string::npos);
  CHECK(replaced.error.find("Input::PLAYERS") != std::string::npos);
  CHECK(ruby(*engine, "Input::PLAYERS") == players);
  const RubyResult removed = engine->scripts().eval("Input.send(:remove_const, :PLAYERS); GC.start", "game.rb");
  CHECK_FALSE(removed.ok);
  CHECK(removed.error.find("Input::PLAYERS") != std::string::npos);
  CHECK(ruby(*engine, "Input::PLAYERS") == players);
  // Set from inside a method while the frame runs: reported, and put back by the frame's end.
  frames(*engine, 1);  // (the sandbox's broken behaviour reports its own error on its first frame)
  const int errors = engine->scripts().error_count();
  REQUIRE(engine->scripts().vm().eval("Network.const_set(:MAX_INPUT_BYTES, 1)", "behaviour.rb").ok);
  frames(*engine, 1);
  CHECK(engine->scripts().error_count() == errors + 1);
  CHECK(capture.contains("put back: Network::MAX_INPUT_BYTES"));
  CHECK(ruby(*engine, "Network::MAX_INPUT_BYTES > 1") == "true");
  // Reading them, and a game's own constants inside its own classes, are no error; nor is a
  // second of ordinary frames, in which the engine uses its constants as they are.
  CHECK(ruby(*engine, "class Pocket; COINS = 3; end; class Pocket; COINS = 4; end; Pocket::COINS") == "4");
  frames(*engine, kOneSecondOfFrames);
  CHECK(engine->scripts().error_count() == errors + 1);
}

// The serial says which object a wrapper stands for; a script writing something else there gets
// a new wrapper, not a number read out of whatever it wrote.
TEST_CASE("a wrapper whose serial a script replaced stands for nothing") {
  auto engine = sandbox();
  frames(*engine, 1);
  ruby(*engine, "$old_hero = Scene.find('Hero'); $old_hero.instance_variable_set(:@serial, 'not a number'); GC.start");
  CHECK(ruby(*engine, "Scene.find('Hero').equal?($old_hero)") == "false");
  CHECK(ruby(*engine, "Scene.find('Hero').name") == "Hero");
}

// Contacts come from C++, outside any Ruby call: the GameObjects made for them must not pile up
// on the GC arena, which nothing else would empty while the game runs.
TEST_CASE("contacts between objects leave the GC arena as they found it") {
  auto engine = sandbox();
  mrb_state* mrb = engine->scripts().vm().state();
  const int arena = mrb_gc_arena_save(mrb);
  const std::vector<ObjectId> ids = engine->scene().alive_ids();
  for (const ObjectId id : ids) engine->scripts().dispatch(ContactEvent{id, ids.front(), ContactPhase::Enter, false});
  CHECK(mrb_gc_arena_save(mrb) == arena);
}

TEST_CASE("a game's Ruby has nothing of what tests are written with") {
  // This program links the engine alone, as the one games ship as does: what tests use comes from
  // another library (src/testing), which a game never runs with.
  auto engine = sandbox();
  for (const char* name : {"TestInput", "SystemTest", "RedGemTest"}) {
    CAPTURE(name);
    CHECK(ruby(*engine, std::string("Object.const_defined?(:") + name + ")") == "false");
  }
  CHECK_FALSE(engine->scripts().eval("TestInput.set(:a, true)", "input.rb").ok);
  CHECK(ruby(*engine, "$__redgem_system_test.nil?") == "true");
}

TEST_CASE("an engine told to step fixedly plays the same game whatever time passes") {
  constexpr float kStall = 0.5f;  // a frame that took half a second
  EngineOptions options;
  options.game_dir = fixture("games/sandbox");
  options.fixed_step = true;
  ScriptedInputSource input;
  options.input = &input;
  auto created = Engine::create(options);
  REQUIRE(std::holds_alternative<std::unique_ptr<Engine>>(created));
  Engine& engine = *std::get<std::unique_ptr<Engine>>(created);
  for (int i = 0; i < kOneSecondOfFrames; ++i) engine.frame(kStall);
  CHECK(engine.script_context().time.elapsed ==
        doctest::Approx(kOneSecondOfFrames * config::kDefaultFixedDeltaSeconds));
}

TEST_CASE("only fixed_step selects fixed stepping: without it the game follows the time it is given") {
  constexpr float kHalfStep = config::kDefaultFixedDeltaSeconds / 2.0f;
  constexpr int kFrames = 20;
  EngineOptions options;
  options.game_dir = fixture("games/sandbox");  // (no input, no presenter, no audio: none of them decides)
  auto created = Engine::create(options);
  REQUIRE(std::holds_alternative<std::unique_ptr<Engine>>(created));
  Engine& engine = *std::get<std::unique_ptr<Engine>>(created);
  for (int i = 0; i < kFrames; ++i) engine.frame(kHalfStep);
  CHECK(engine.script_context().time.elapsed == doctest::Approx(kFrames * kHalfStep).epsilon(0.1));
}

TEST_CASE("a join waits for its answer on the real clock, however fast a game nobody shows plays its frames") {
  constexpr int kPastJoinTimeoutFrames = static_cast<int>(2.0f * net::kJoinTimeoutSeconds) * kOneSecondOfFrames;
  const net::Socket silent = silent_listener();
  double now = 0.0;  // the real time, as the engine reads it
  auto engine = joining(silent, [&now] { return now; });
  frames(*engine, kPastJoinTimeoutFrames);  // ten seconds of frames in no time at all
  CHECK(still_joining(*engine));
  frames_apart(*engine, now, kPastJoinTimeoutPolls);
  CHECK(ruby(*engine, "[Network.connecting?, $reasons].inspect") ==
        "[false, [\"" + std::string(net::kNoAnswer) + "\"]]");
}

TEST_CASE("a long stall counts as one long frame for the network: it does not run a join's time out") {
  const net::Socket silent = silent_listener();
  double now = 0.0;
  auto engine = joining(silent, [&now] { return now; });
  now += net::kJoinTimeoutSeconds + kNetworkPoll;
  frames(*engine, 1);
  CHECK(still_joining(*engine));
}

TEST_CASE("the time a game takes to start is not the network's: a join asked for then waits as long as any") {
  const net::Socket silent = silent_listener();
  double now = 0.0;
  bool started = false;  // the first reading is the engine's, as it is made; the game starts a while later
  auto engine = joining(silent, [&now, &started] {
    const double reading = started ? now + kStartupSeconds : now;
    started = true;
    return reading;
  });
  frames_apart(*engine, now, kShortOfJoinTimeoutPolls);
  CHECK(still_joining(*engine));
}

TEST_CASE("the time a scene takes to load is not the network's: a join goes on waiting as long as any") {
  const net::Socket silent = silent_listener();
  double now = 0.0;
  const Engine* seen = nullptr;  // the scene loads in no time; the clock says it took a while
  auto engine = joining(silent, [&now, &seen] { return in_level2(seen) ? now + kStartupSeconds : now; });
  seen = engine.get();
  ruby(*engine, "Game.load_scene('level2')");
  frames(*engine, 1);
  REQUIRE(in_level2(seen));
  frames_apart(*engine, now, kShortOfJoinTimeoutPolls);
  CHECK(still_joining(*engine));
}

TEST_CASE("the input a program hands the engine is what the game reads") {
  EngineOptions options;
  options.game_dir = fixture("games/sandbox");
  ScriptedInputSource input;
  options.input = &input;
  auto created = Engine::create(options);
  REQUIRE(std::holds_alternative<std::unique_ptr<Engine>>(created));
  Engine& engine = *std::get<std::unique_ptr<Engine>>(created);
  input.set_key(Key::A, true);
  engine.frame(config::kDefaultFixedDeltaSeconds);
  CHECK(ruby(engine, "Input.down?(:a)") == "true");
}

TEST_CASE("prefabs stay inert until spawned, then get physics and scripts") {
  constexpr int kFallFrames = 60;
  constexpr float kSpawnHeight = 6.0f;
  auto engine = sandbox();
  frames(*engine, 1);
  CHECK(ruby(*engine, "Scene.find_all(:bullet).size") == "0");  // the template is not a live bullet
  CHECK(ruby(*engine, "$bullet_starts.inspect") == "nil");      // and runs no script
  const ObjectId prefab = engine->scene().find("Bullet");
  CHECK_FALSE(engine->physics().has_object(prefab));

  ruby(*engine, "$shot = Scene.spawn('Bullet', position: Vector3.new(2, " + std::to_string(kSpawnHeight) + ", 0))");
  frames(*engine, kFallFrames);
  CHECK(ruby(*engine, "$bullet_starts") == "1");
  CHECK(ruby(*engine, "Scene.find_all(:bullet).size") == "1");
  CHECK(std::stof(ruby(*engine, "$shot.transform.position.y")) < kSpawnHeight - 1.0f);  // it fell: physics works
  CHECK(engine->scene().world_transform(prefab).position.y > 0.0f);                     // the template did not move
}

TEST_CASE("objects spawned from inside update start on the next frame") {
  constexpr int kSpawnFrames = 20;
  auto engine = sandbox();
  frames(*engine, 1);
  ruby(*engine, "$spawner_on = true");
  frames(*engine, kSpawnFrames);
  ruby(*engine, "$spawner_on = false");
  frames(*engine, 1);
  CHECK(ruby(*engine, "Scene.find_all(:bullet).size") == std::to_string(kSpawnFrames));
  CHECK(ruby(*engine, "$bullet_starts") == std::to_string(kSpawnFrames));
  CHECK(engine->scripts().error_count() == kExpectedScriptErrors);
}

TEST_CASE("fixed_update is called only on behaviours that have one of their own") {
  auto engine = sandbox();
  frames(*engine, 1);
  ruby(*engine, R"(
    $base_calls = 0
    class Behaviour
      def fixed_update(_dt) = $base_calls += 1  # what a behaviour without one would get
    end
    module Steps
      def fixed_update(_dt) = $mixed_in_calls = ($mixed_in_calls || 0) + 1
    end
    class Quiet < Behaviour; end
    class Stepping < Behaviour
      include Steps
    end
    Scene.spawn('Bullet', physics: false).add_component(Quiet)
    Scene.spawn('Bullet', physics: false).add_component(Stepping)
  )");
  frames(*engine, kStartupFrames);
  CHECK(ruby(*engine, "$base_calls") == "0");
  CHECK(std::stoi(ruby(*engine, "$mixed_in_calls")) >= kStartupFrames - 1);
}

TEST_CASE("a contact reaches its objects' behaviours, in the order they came, after others were destroyed") {
  auto engine = sandbox();
  frames(*engine, 1);
  ruby(*engine, R"(
    $heard = []
    class Ear < Behaviour
      def on_trigger_enter(other) = $heard << [prop(:label), other.name]
    end
    $doomed = 3.times.map { Scene.spawn('Bullet', physics: false).tap { |o| o.add_component(Ear, label: :doomed) } }
    $a = Scene.spawn('Bullet', physics: false)
    $a.add_component(Ear, label: :first)
    $a.add_component(Ear, label: :second)
    $b = Scene.spawn('Bullet', physics: false)
  )");
  frames(*engine, 1);
  ruby(*engine, "$doomed.each(&:destroy)");  // the behaviours before $a's go
  frames(*engine, 1);
  ContactEvent touch;
  touch.self = std::stoi(ruby(*engine, "$a.id"));
  touch.other = std::stoi(ruby(*engine, "$b.id"));
  touch.trigger = true;
  touch.phase = ContactPhase::Enter;
  engine->scripts().dispatch(touch);
  CHECK(ruby(*engine, "$heard.inspect") == R"([[:first, "Bullet"], [:second, "Bullet"]])");
}

TEST_CASE("a kept GameObject stands for its own object only, even once its slot holds a new one") {
  auto engine = sandbox();
  frames(*engine, 1);
  ruby(*engine, "$old = Scene.spawn('Bullet', physics: false); $old_transform = $old.transform");
  ruby(*engine, "$old.destroy");
  frames(*engine, 1);
  ruby(*engine, "$new = Scene.spawn('Bullet', physics: false)");
  REQUIRE(ruby(*engine, "$new.id == $old.id") == "true");  // the slot was used again
  CHECK(ruby(*engine, "$old.alive?") == "false");
  CHECK(ruby(*engine, "$old == $new") == "false");
  CHECK(ruby(*engine, "$old.name") == "Bullet");  // still readable
  CHECK_FALSE(engine->scripts().eval("$old.transform.position", "stale.rb").ok);
  CHECK_FALSE(engine->scripts().eval("$old_transform.position = Vector3.zero", "stale.rb").ok);
  CHECK(ruby(*engine, "$old.destroy; $new.alive?") == "true");  // destroying it again leaves the new one be
  const RubyResult moved = engine->scripts().eval("$old_transform.position", "stale.rb");
  CHECK(moved.error.find("was destroyed") != std::string::npos);
}

TEST_CASE("a GameObject kept in a global across a scene switch stands for nothing in the new scene") {
  auto engine = sandbox();
  frames(*engine, 1);
  ruby(*engine, "$hero = Scene.find('Hero'); Game.load_scene('level2')");
  frames(*engine, 1);
  CHECK(ruby(*engine, "$hero.alive?") == "false");
  CHECK(ruby(*engine, "$hero.name") == "Hero");
  CHECK_FALSE(engine->scripts().eval("$hero.transform.position", "stale.rb").ok);
}

TEST_CASE("spawning and destroying for a long time does not grow the scene or the scripts") {
  constexpr int kRounds = 300;
  auto engine = sandbox();
  frames(*engine, 1);
  ruby(*engine, "def churn = 5.times { Scene.spawn('Bullet', physics: false).destroy }");
  ruby(*engine, "churn");
  frames(*engine, 1);
  const std::size_t slots = engine->scene().size();
  for (int i = 0; i < kRounds; ++i) {
    ruby(*engine, "churn");
    frames(*engine, 1);
  }
  CHECK(engine->scene().size() == slots);
  CHECK(engine->scripts().error_count() == kExpectedScriptErrors);
}

TEST_CASE("a game whose scene cannot be read says so before any window is opened") {
  const std::filesystem::path game = redgem::test::temp_root() / "redgem_engine_broken_scene";
  std::filesystem::remove_all(game);
  std::filesystem::create_directories(game);
  std::ofstream(game / config::kSceneFileName) << "this is no scene";
  CHECK(std::holds_alternative<std::string>(read_game_scene(game)));
  CHECK(std::holds_alternative<SceneDesc>(read_game_scene(fixture("games/sandbox"))));
  test::LogCapture log;
  GameWindowOptions options;
  options.game_dir = game;
  CHECK(play_in_window(options) == kExitFailure);
  CHECK(log.count(log::Level::Error) == 1);
  CHECK(log.contains(config::kSceneFileName));
  // A window says which graphics card it opened on: none did.
  CHECK_FALSE(log.contains("graphics card"));
  CHECK(log.count(log::Level::Info) == 0);
  ScriptedInputSource input;
  CHECK(play_in_window(options, input) == kExitFailure);  // the same for a screen with devices of its own
  CHECK_FALSE(log.contains("graphics card"));
  std::filesystem::remove_all(game);
}

TEST_CASE("a game whose id cannot be used still plays, and is told") {
  const std::filesystem::path game = redgem::test::temp_root() / "redgem_engine_bad_id";
  std::filesystem::remove_all(game);
  std::filesystem::copy(fixture("games/sandbox"), game, std::filesystem::copy_options::recursive);
  std::ofstream(game / kGameSettingsFile) << R"({"id": "Not An Id"})";
  test::LogCapture log;
  EngineOptions options;
  options.game_dir = game;
  options.fixed_step = true;
  auto created = Engine::create(options);
  REQUIRE(std::holds_alternative<std::unique_ptr<Engine>>(created));
  CHECK(log.contains("game.json: id must look like"));
  std::filesystem::remove_all(game);
}

TEST_CASE("Game.title is what the game is called: its folder's name unless game.json says another") {
  auto engine = sandbox();
  CHECK(ruby(*engine, "Game.title") == "sandbox");
}

// The sandbox game, copied with the game.json given, made by nobody's window.
std::unique_ptr<Engine> sandbox_saying(const std::filesystem::path& game, const std::string& json) {
  std::filesystem::remove_all(game);
  std::filesystem::copy(fixture("games/sandbox"), game, std::filesystem::copy_options::recursive);
  std::ofstream(game / kGameSettingsFile) << json;
  EngineOptions options;
  options.game_dir = game;
  options.fixed_step = true;
  auto created = Engine::create(options);
  if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  return std::move(std::get<std::unique_ptr<Engine>>(created));
}

TEST_CASE("Game.version is the version game.json gives the game, nil when it gives none") {
  CHECK(ruby(*sandbox(), "Game.version.inspect") == "nil");
  const std::filesystem::path game = redgem::test::temp_root() / "redgem_engine_version";
  CHECK(ruby(*sandbox_saying(game, R"({"version": "1.4.0-beta.2"})"), "Game.version") == "1.4.0-beta.2");
  test::LogCapture log;
  // One that is not a version is none, and the log says why.
  CHECK(ruby(*sandbox_saying(game, R"({"version": "1.4"})"), "Game.version.inspect") == "nil");
  CHECK(log.contains("game.json: version must be a version like 1.2.0"));
  std::filesystem::remove_all(game);
}

TEST_CASE("a game played by nobody's window shows no splash picture, and plays all the same") {
  const std::filesystem::path game = redgem::test::temp_root() / "redgem_engine_loading_picture";
  test::LogCapture log;
  auto engine = sandbox_saying(game, R"({"splash": "images/missing.png"})");
  frames(*engine, 1);
  CHECK_FALSE(log.contains("splash picture"));  // (not even looked for: there is nothing to show it on)
  std::filesystem::remove_all(game);
}

TEST_CASE("Game.load_scene switches scenes at the end of the frame and keeps Ruby globals") {
  auto engine = sandbox();
  frames(*engine, 1);
  CHECK(ruby(*engine, "Game.scene_name") == "main");
  ruby(*engine, "$lives = 3; Game.load_scene('level2')");
  CHECK(engine->scene().find("Hero") != kNoObject);  // still the old scene until the frame ends
  frames(*engine, 1);
  CHECK(engine->scene_name() == "level2");
  CHECK(engine->scene().find("Hero") == kNoObject);
  CHECK(engine->scene().find("Level2Marker") != kNoObject);
  frames(*engine, 1);
  CHECK(ruby(*engine, "$level2_started") == "true");
  CHECK(ruby(*engine, "$lives") == "3");
  CHECK(ruby(*engine, "Game.scene_name") == "level2");
  CHECK_FALSE(engine->scripts().eval("Game.load_scene('nowhere')", "bad_scene.rb").ok);
  ruby(*engine, "Game.load_scene('main')");
  frames(*engine, 1);
  CHECK(engine->scene().find("Hero") != kNoObject);
}

TEST_CASE("a scene name too long for the system is a scene that is not there, not the end of the game") {
  auto engine = sandbox();
  frames(*engine, 1);
  // (Past what a file's name may be: the system refuses to look, which used to throw out of the native.)
  for (const char* name : {"'s' * 100000", "('a/' * 3000) + 'b'"}) {
    CAPTURE(name);
    const auto result = engine->scripts().eval(std::string("Game.load_scene(") + name + ")", "long_scene.rb");
    CHECK_FALSE(result.ok);
    CHECK(result.error.find("no scene named") != std::string::npos);
  }
  frames(*engine, 1);
  CHECK(engine->scene_name() == "main");
}

TEST_CASE("sounds are looked up in the game's sounds folder") {
  constexpr float kHalfVolume = 0.5f;
  testing::RecordingAudio recording;  // made first: the engine plays through it until its end
  auto engine = sandbox(&recording);
  CHECK(ruby(*engine, "Audio.play(:beep)") == "1");  // its handle
  CHECK(ruby(*engine, "Audio.play(:nope).nil?") == "true");
  CHECK(ruby(*engine, "Audio.music('beep', loop: false)") == "true");
  CHECK(recording.played() == std::vector<std::string>{"beep"});
  CHECK(recording.music() == "beep");
  // Music can be bent while it plays (an engine's note following the car's speed).
  ruby(*engine, "Audio.music_pitch = 1.5; Audio.music_volume = 0.25");
  CHECK(recording.music_pitch() == doctest::Approx(1.5f));
  CHECK(recording.music_volume() == doctest::Approx(0.25f));
  CHECK_FALSE(engine->scripts().eval("Audio.music_pitch = 0", "bad_pitch.rb").ok);
  ruby(*engine, "Audio.stop_music; Audio.volume = " + std::to_string(kHalfVolume));
  CHECK_FALSE(recording.music().has_value());
  CHECK(recording.master_volume() == doctest::Approx(kHalfVolume));
}

TEST_CASE("an engine without an audio of its options is silent") {
  auto engine = sandbox();
  const int errors_before = engine->scripts().error_count();
  CHECK(ruby(*engine, "Audio.play(:beep).nil?") == "true");
  CHECK(ruby(*engine, "Audio.music('beep', loop: false)") == "false");
  ruby(*engine, "Audio.music_pitch = 1.5; Audio.stop_music; Audio.volume = 0.5");  // asked of nobody: no harm
  CHECK(engine->scripts().error_count() == errors_before);
}

TEST_CASE("the frames-per-second counter is for whoever asks for it") { CHECK_FALSE(GameWindowOptions{}.show_fps); }

TEST_CASE("the scene's animations play: bones move over time and loop") {
  constexpr int kHalfSecondFrames = 30;
  constexpr float kMinTurn = 0.2f;  // of the quaternion's x: the upper bone bends around X
  const std::filesystem::path game = redgem::test::temp_root() / "redgem_animated_game";
  std::filesystem::remove_all(game);
  std::filesystem::create_directories(game);
  std::filesystem::copy_file(fixture("skinned.glb"), game / "scene.glb");
  EngineOptions options;
  options.game_dir = game;
  options.fixed_step = true;
  auto created = Engine::create(options);
  if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  Engine& engine = *std::get<std::unique_ptr<Engine>>(created);
  const ObjectId upper = engine.scene().find("Upper");
  REQUIRE(upper != kNoObject);
  const Quat rest = engine.scene().at(upper).local.rotation;
  for (int i = 0; i < kHalfSecondFrames; ++i) engine.frame(config::kDefaultFixedDeltaSeconds);
  const Quat bent = engine.scene().at(upper).local.rotation;
  CHECK(std::fabs(bent.x - rest.x) > kMinTurn);
  // The clip lasts one second: half a second later it starts over.
  for (int i = 0; i < kHalfSecondFrames + 1; ++i) engine.frame(config::kDefaultFixedDeltaSeconds);
  CHECK(std::fabs(engine.scene().at(upper).local.rotation.x - rest.x) < kMinTurn);
  std::filesystem::remove_all(game);
}

TEST_CASE("a touch screen's controls reach the renderer as plain circles, the stick's ring under the rest") {
  TouchLayout layout;
  layout.stick_base = {100.0f, 500.0f, 90.0f, true};  // (a finger on the ring does not light it up)
  layout.stick_knob = {120.0f, 480.0f, 40.0f, true};
  layout.a = {1100.0f, 520.0f, 50.0f, false};
  layout.b = {1200.0f, 440.0f, 50.0f, true};
  layout.start = {640.0f, 60.0f, 30.0f, false};
  const std::vector<ControlCircle> circles = control_circles(layout);
  REQUIRE(circles.size() == 5);
  CHECK(circles[0].look == ControlCircle::Look::Base);
  CHECK(circles[0].radius == doctest::Approx(layout.stick_base.radius));
  CHECK(circles[1].look == ControlCircle::Look::Pressed);
  CHECK(circles[1].x == doctest::Approx(layout.stick_knob.x));
  CHECK(circles[2].look == ControlCircle::Look::Resting);
  CHECK(circles[3].look == ControlCircle::Look::Pressed);
  CHECK(circles[4].y == doctest::Approx(layout.start.y));
}

namespace {

// The sandbox game shown by nobody, keeping its player's settings in `settings`, as a player's run.
std::unique_ptr<Engine> sandbox_keeping_settings(const std::filesystem::path& settings, AudioSystem& audio) {
  EngineOptions options;
  options.game_dir = fixture("games/sandbox");
  options.fixed_step = true;
  options.audio = &audio;
  // (As a player's run does: what was kept read once, and where to keep it handed over.)
  const PlayerDisplay kept = player_display(options.game_dir, settings);
  options.display = kept.display;
  options.display_kept_in = kept.kept_in;
  auto created = Engine::create(options);
  if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  return std::move(std::get<std::unique_ptr<Engine>>(created));
}

}  // namespace

TEST_CASE("what the player sets is kept for the game's next run, and the player's volume multiplies the game's") {
  const std::filesystem::path settings = redgem::test::temp_root() / "redgem_engine_settings_test.json";
  std::filesystem::remove(settings);
  testing::RecordingAudio recording;
  {
    auto engine = sandbox_keeping_settings(settings, recording);
    CHECK(ruby(*engine, "Settings.quality") == "high");  // (no card to pick one for)
    ruby(*engine, "Settings.quality = :low; Settings.render_scale = 0.75; Settings.volume = 0.5");
    CHECK(recording.master_volume() == doctest::Approx(1.0f));  // the game's, as it was
    CHECK(recording.heard_master_volume() == doctest::Approx(0.5f));
    ruby(*engine, "Audio.volume = 0.4; Settings.vsync = false");  // each keeps its own
    CHECK(recording.master_volume() == doctest::Approx(0.4f));
    CHECK(recording.heard_master_volume() == doctest::Approx(0.2f));
    CHECK(ruby(*engine, "Settings.volume") == "0.5");
    CHECK(ruby(*engine, "Settings.save") == "true");
    CHECK(ruby(*engine, "Settings.resolutions") == "[]");  // shown by nobody: no window to size
  }
  testing::RecordingAudio next_run;
  auto again = sandbox_keeping_settings(settings, next_run);
  CHECK(ruby(*again, "Settings.quality") == "low");
  CHECK(ruby(*again, "Settings.render_scale") == "0.75");
  CHECK(ruby(*again, "Settings.vsync") == "false");
  CHECK(next_run.master_volume() == doctest::Approx(1.0f));
  CHECK(next_run.heard_master_volume() == doctest::Approx(0.5f));
  std::filesystem::remove(settings);
}

namespace {

// A copy of the sandbox game, of a studio of the tests', removed with what it kept when the test ends.
struct NamedSandbox {
  std::filesystem::path dir = redgem::test::temp_root() / "redgem_engine_data_folder_game";
  NamedSandbox() {
    std::filesystem::remove_all(dir);
    std::filesystem::copy(fixture("games/sandbox"), dir, std::filesystem::copy_options::recursive);
    // (Its scripts save: they are given the time for a slow disk.)
    const nlohmann::json settings = {{"studio", "RedGem Tests"},
                                     {"title", "Data Folder Sandbox"},
                                     {config::kScriptBudgetKey, test::kSlowDiskScriptBudgetMs}};
    std::ofstream(dir / kGameSettingsFile) << settings.dump();
    std::filesystem::remove_all(developer_data_folder(dir));
  }
  ~NamedSandbox() {
    std::filesystem::remove_all(developer_data_folder(dir));
    std::filesystem::remove_all(dir);
  }
  NamedSandbox(const NamedSandbox&) = delete;
  NamedSandbox& operator=(const NamedSandbox&) = delete;
};

// The game shown by nobody, keeping its save and bindings in `data` (the developer's folder when empty).
std::unique_ptr<Engine> keeping_data_in(const std::filesystem::path& game, const std::filesystem::path& data) {
  EngineOptions options;
  options.game_dir = game;
  options.fixed_step = true;
  options.data_folder = data;
  auto created = Engine::create(options);
  if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  return std::move(std::get<std::unique_ptr<Engine>>(created));
}

}  // namespace

TEST_CASE(
    "a player's run keeps its save in the folder it is given; any other run in the developer's, never the players'") {
  const NamedSandbox game;
  const std::filesystem::path players = redgem::test::temp_root() / "redgem_engine_players_folder";
  std::filesystem::remove_all(players);
  ruby(*keeping_data_in(game.dir, players), "Save[:best] = 3");
  CHECK(std::filesystem::exists(game_data_files(players).save));
  {
    // (The editor's Play and `redgem play` give no folder.)
    auto engine = keeping_data_in(game.dir, {});
    CHECK(ruby(*engine, "Save.get(:best, 0)") == "0");  // what the player kept is not seen
    ruby(*engine, "Save[:best] = 5");
  }
  CHECK(std::filesystem::exists(game_data_files(developer_data_folder(game.dir)).save));
  CHECK(ruby(*keeping_data_in(game.dir, players), "Save[:best]") == "3");
  CHECK_FALSE(std::filesystem::exists(players_data_folder(game.dir)));
  std::filesystem::remove_all(players);
}

TEST_CASE("an engine not given where to keep its player's settings keeps nothing, and reads nothing kept") {
  // (The editor's Play, a server's rooms, a developer's run and every test: only a player's run
  // keeps what is chosen, and it says where.)
  CHECK_FALSE(keeps_display(EngineOptions{}.display_kept_in));
  const std::filesystem::path settings = user_settings_file();
  const bool there = std::filesystem::exists(settings);
  const auto written = there ? std::filesystem::last_write_time(settings) : std::filesystem::file_time_type{};
  auto engine = sandbox();
  CHECK(ruby(*engine, "Settings.quality") == "high");  // no card's, whatever the player kept
  ruby(*engine, "Settings.quality = :low");
  CHECK(ruby(*engine, "Settings.save") == "false");
  CHECK(ruby(*engine, "Settings.quality") == "low");  // (for this run)
  CHECK(std::filesystem::exists(settings) == there);
  if (there) CHECK(std::filesystem::last_write_time(settings) == written);
}
