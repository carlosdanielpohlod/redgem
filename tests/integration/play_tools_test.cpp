// `redgem run` and `redgem check`: a game played with no window and looked over without playing
// it, both answering in a few lines that point at the game's own files.
// (`redgem shot` and `check --run-tests` open windows and start programs: tests/CMakeLists.txt runs them.)

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/exit_codes.hpp"
#include "core/files.hpp"
#include "core/message_lines.hpp"
#include "physics/body_limit.hpp"
#include "project/editor_setup.hpp"
#include "project/game_checks.hpp"
#include "project/game_tests.hpp"
#include "project/script_messages.hpp"
#include "project/tool_commands.hpp"
#include "test_support.hpp"
#include "temp_dirs.hpp"

using namespace redgem;
using namespace redgem::tools;
namespace fs = std::filesystem;

namespace {

const fs::path kPlatformer = REDGEM_PLATFORMER_DIR;
const fs::path kSandbox = fs::path(REDGEM_FIXTURES_DIR) / "games/sandbox";

ToolResult tool(const std::vector<std::string>& words) {
  const auto result = run_tool_command(words);
  REQUIRE(result.has_value());
  return *result;
}

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

// A copy of the platformer of the test's own, gone with it.
class GameCopy {
 public:
  explicit GameCopy(const std::string& name) : dir_(redgem::test::temp_root() / ("redgem_play_tools_" + name)) {
    fs::remove_all(dir_);
    fs::copy(kPlatformer, dir_, fs::copy_options::recursive);
  }
  ~GameCopy() { fs::remove_all(dir_); }
  GameCopy(const GameCopy&) = delete;
  GameCopy& operator=(const GameCopy&) = delete;

  std::string dir() const { return dir_.string(); }
  // Sets one key of game.json's "physics" section, keeping what else the file says.
  void set_physics(const char* key, const nlohmann::json& value) const {
    std::string error;
    const auto text = read_text_file(dir_ / "game.json", error);
    REQUIRE_MESSAGE(text, error);
    nlohmann::json settings = nlohmann::json::parse(*text);
    settings["physics"][key] = value;
    write("game.json", settings.dump());
  }
  // Takes out the old tree's dialogue and quest: their texts go with the locales a test replaces.
  void remove_tree() const {
    fs::remove(dir_ / "dialogues/tree.json");
    fs::remove(dir_ / "quests/tree.json");
  }
  void write(const std::string& file, const std::string& text) const {
    std::string error;
    fs::create_directories((dir_ / file).parent_path());
    REQUIRE_MESSAGE(write_text_file(dir_ / file, text, error), error);
  }

 private:
  fs::path dir_;
};

}  // namespace

TEST_CASE("a game that plays well says so in one line") {
  const ToolResult ran = tool({"run", kPlatformer.string(), "--seconds", "1"});
  CHECK(ran.exit_code == kExitSuccess);
  CHECK(ran.out == "ran main for 60 frames (1 s): 0 errors, 0 warnings\n");
}

TEST_CASE("a profiled run says where its frames' time went, and which script methods took it") {
  const ToolResult ran = tool({"run", kPlatformer.string(), "--frames", "30", "--profile"});
  CHECK(ran.exit_code == kExitSuccess);
  CHECK(has(ran.out, "profile of the last 30 frames: "));
  CHECK(has(ran.out, "\n  frame "));
  CHECK(has(ran.out, "\n  update "));
  CHECK(has(ran.out, "\nscripts: "));
  CHECK(has(ran.out, "ran main for 30 frames"));  // (the summary still ends it)
  CHECK_FALSE(has(tool({"run", kPlatformer.string(), "--frames", "1"}).out, "profile of"));
  // (One frame has no time between two of them: no rate is made up.)
  CHECK(has(tool({"run", kPlatformer.string(), "--frames", "1", "--profile"}).out, "too few to say"));
}

TEST_CASE("a run's frames are the game's steps: a second at 128 Hz is 128 of them") {
  const GameCopy game("run_fast_tick");
  game.write("game.json", R"({"title":"Fast tick","tick_hz":128})");
  const char* times = "[Time.fixed_delta * 128, Time.elapsed].map { |t| t.round(3) }";
  const ToolResult ran = tool({"run", game.dir(), "--seconds", "1", "--print", times, "--every", "128"});
  CHECK(ran.exit_code == kExitSuccess);
  CHECK(has(ran.out, "ran main for 128 frames (1 s)"));
  CHECK(has(ran.out, "[1.0, 1.0]"));
}

TEST_CASE("a check refuses a tick_hz the engine cannot take") {
  const GameCopy game("check_bad_tick");
  game.write("game.json", R"({"title":"Too fast","tick_hz":500})");
  const ToolResult checked = tool({"check", game.dir()});
  CHECK(checked.exit_code == kExitFailure);
  CHECK(has(checked.out, "tick_hz must be a whole number from 30 to 128"));
}

TEST_CASE("a run says each script error once, where it happened, and fails") {
  const ToolResult ran = tool({"run", kSandbox.string(), "--frames", "30"});
  CHECK(ran.exit_code == kExitFailure);
  CHECK(has(ran.out, "error: scripts/broken.rb:5: Broken#update on 'Broken' (behaviour disabled): boom"));
  CHECK(has(ran.out, "error: loading scripts/does_not_exist.rb"));
  CHECK_FALSE(has(ran.out, kSandbox.string()));  // the game's folder is left out of every path
  CHECK(has(ran.out, "ran main for 30 frames (0.5 s): 2 errors"));
}

TEST_CASE("a game's folder typed with a slash after it is left out of the paths all the same") {
  const ToolResult ran = tool({"run", kSandbox.string() + "/", "--frames", "30"});
  CHECK(has(ran.out, "error: scripts/broken.rb:5: Broken#update"));
  CHECK(compact_message("loading ./scripts/x.rb: cannot read ./scripts/x.rb", ".") ==
        "loading scripts/x.rb: cannot read scripts/x.rb");
  CHECK(compact_message("cannot read ../other/x.rb", ".") == "cannot read ../other/x.rb");
}

TEST_CASE("a run plays the scene it is asked for, and refuses one the game lacks") {
  const ToolResult other = tool({"run", kSandbox.string(), "--scene", "level2", "--frames", "5"});
  CHECK(has(other.out, "ran level2 for 5 frames"));
  const ToolResult missing = tool({"run", kSandbox.string(), "--scene", "level9"});
  CHECK(missing.exit_code == kExitFailure);
  CHECK(has(missing.err, "its scenes are: main, level2"));
}

TEST_CASE("what a run cannot take is refused with its usage") {
  CHECK(tool({"run"}).exit_code == kExitUsage);
  CHECK(tool({"run", kPlatformer.string(), "--seconds", "0"}).exit_code == kExitUsage);
  CHECK(tool({"run", kPlatformer.string(), "--frames"}).exit_code == kExitUsage);
  CHECK(has(tool({"run", "--help"}).out, "usage: redgem run"));
  CHECK(tool({"shot", kPlatformer.string(), "out.jpg"}).exit_code == kExitUsage);
  CHECK(tool({"shot", kPlatformer.string(), "out.png", "--size", "big"}).exit_code == kExitUsage);
  // A moment past what a tool plays (an hour of the game) is refused, not played for ever.
  CHECK(tool({"shot", kPlatformer.string(), "out.png", "--at", "1e300"}).exit_code == kExitUsage);
  CHECK(tool({"shot", kPlatformer.string(), "out.png", "--frames", "999999999"}).exit_code == kExitUsage);
  CHECK(tool({"shot", kPlatformer.string(), "out.png", "--at", "-1"}).exit_code == kExitUsage);
  CHECK(tool({"shot", kPlatformer.string(), "out.png", "--quality", "best"}).exit_code == kExitUsage);
  CHECK(tool({"run", kPlatformer.string(), "--seconds", "1e300"}).exit_code == kExitUsage);
}

TEST_CASE("a message is one line, led by the place in the game it points at") {
  const fs::path game = "/games/demo";
  const std::string message =
      "Coin#update on 'Coin1' (behaviour disabled): boom (RuntimeError)\n"
      "      from /games/demo/scripts/coin.rb:12:in update\n"
      "      from engine/behaviour_timers.rb:110:in __update";
  CHECK(compact_message(message, game) ==
        "scripts/coin.rb:12: Coin#update on 'Coin1' (behaviour disabled): boom (RuntimeError)");
  CHECK(compact_message("loading /games/demo/scripts/x.rb: cannot read it", game) ==
        "loading scripts/x.rb: cannot read it");
  CHECK(compact_message("from the engine alone\n  from engine/x.rb:1:in y", game) == "from the engine alone");
}

TEST_CASE("the same message twice is said once, with how many times") {
  MessageCollector messages("/games/demo");
  log::error("boom");
  log::error("boom");
  log::warning("careful");
  log::info("not kept");
  CHECK(messages.lines() == "error: boom (x2)\nwarning: careful\n");
  CHECK(messages.errors() == 2);
  CHECK(messages.warnings() == 1);
}

TEST_CASE("a game in order passes its check") {
  const ToolResult checked = tool({"check", kPlatformer.string()});
  CHECK(checked.exit_code == kExitSuccess);
  CHECK(checked.out == "check: 0 errors, 0 warnings (13 scripts, 1 scenes)\n");
}

TEST_CASE("a check finds what keeps a game from playing, and says what to do") {
  GameCopy game("broken");
  game.write("scripts/coin.rb", "class Coin < Behaviour\n  def update(dt)\n    if true\n  end\n");
  game.write("scripts/goal.rb", "class Goals < Behaviour\nend\n");
  REQUIRE(tool({"scene", "set", game.dir(), "Camera", "script+=CameraFolow", "prop.sky_image=nowhere"}).exit_code ==
          kExitSuccess);
  const ToolResult checked = tool({"check", game.dir()});
  CHECK(checked.exit_code == kExitFailure);
  CHECK_MESSAGE(has(checked.out, "error scripts/coin.rb:5: syntax error"), checked.out);
  CHECK(has(checked.out, "error scripts/goal.rb does not define class Goal (attached in scene main #20 Goal)"));
  CHECK(has(checked.out, "scripts/camera_folow.rb is not there; did you mean camera_follow.rb?"));
  CHECK(has(checked.out, "sky_image nowhere is not in images/"));
  CHECK(has(checked.out, "check: 4 errors"));
}

TEST_CASE("the editor's check finds what the command does, a problem a line") {
  GameCopy game("editor_check");
  game.write("scripts/coin.rb", "class Coin < Behaviour\n  def update(dt)\n    if true\n  end\n");
  const GameCheck found = check_for_editor(game.dir());
  REQUIRE(found.errors.size() == 1);
  CHECK_MESSAGE(found.errors[0].rfind("scripts/coin.rb:5: syntax error", 0) == 0, found.errors[0]);
  CHECK(found.warnings.empty());
  CHECK(has(found.summary, "check: 1 errors, 0 warnings"));
  CHECK(has(tool({"check", game.dir()}).out, found.summary));
}

TEST_CASE("a sky picture is found the way the engine finds it") {
  GameCopy game("sky");
  game.write("images/meadow.jpeg", "not really a picture: the check looks for the file");
  for (const char* name : {"meadow", "meadow.jpeg"}) {
    REQUIRE(tool({"scene", "set", game.dir(), "Sun", std::string("prop.sky_image=") + name}).exit_code == kExitSuccess);
    CHECK_MESSAGE(tool({"check", game.dir()}).exit_code == kExitSuccess, name);
  }
}

TEST_CASE("a check lists a screenful of problems unless asked for all") {
  GameCopy game("many");
  for (int file = 0; file < 40; ++file) game.write("scripts/broken" + std::to_string(file) + ".rb", "def x(");
  CHECK(has(tool({"check", game.dir()}).out, "+10 more (--all shows every one)"));
  CHECK_FALSE(has(tool({"check", game.dir(), "--all"}).out, "more (--all"));
}

TEST_CASE("a check reads every dialogue: what it names, where it leads, and its texts") {
  GameCopy game("dialogues");
  game.remove_tree();
  game.write("locales/en.json", R"({"baker.hello": "Hello!", "baker.bye": "Bye"})");
  game.write("locales/pt.json", R"({"baker.hello": "Olá!"})");
  game.write("dialogues/baker.json", R"({"start": "hello", "nodes": {
    "hello": {"text": "baker.hello", "choices": [{"text": "baker.bye", "end": true},
                                                  {"text": "baker.buy", "next": "sell"}]}}})");
  game.write("dialogues/village/guard.json", R"({"start": "a", "nodes": {"a": {"text": "baker.hello"}}})");
  game.write("quests/other.json", R"({"title": "baker.hello", "start": "a", "stages": {"a": {"text": "baker.hello",
    "end": true}}})");
  game.write("dialogues/quest.json", R"({"start": "a", "nodes": {"a": {"text": "baker.hello", "end": true,
    "effects": [{"quest": "bread", "to": "done"}]}}})");
  const ToolResult checked = tool({"check", game.dir(), "--all"});
  CHECK(checked.exit_code == kExitFailure);
  CHECK(has(checked.out, "error dialogues/baker.json: node hello choice 2: there is no node \"sell\""));
  CHECK(has(checked.out, "error dialogues/baker.json: node hello choice 2: no text for baker.buy in locales/"));
  CHECK(
      has(checked.out, "warning dialogues/baker.json: node hello choice 1: no text for baker.bye in locales/pt.json"));
  CHECK(has(checked.out, "error dialogues/village/guard.json: node a: it leads nowhere"));
  CHECK(has(checked.out, "error dialogues/quest.json: node a: there is no quest bread (quests/bread.json)"));
  CHECK(has(checked.out, "check: 4 errors"));
}

TEST_CASE("a check reads every quest: its stages, what it names, and its texts") {
  GameCopy game("quests");
  game.remove_tree();
  game.write("locales/en.json", R"({"t": "Text"})");
  game.write("items/flour.json", "{}");
  game.write("dialogues/baker.json", R"({"start": "a", "nodes": {"a": {"text": "t", "end": true,
    "effects": [{"quest": "bread", "to": "baked"}]}, "b": {"text": "t", "end": true,
    "effects": [{"quest": "bread", "to": "done"}]}}})");
  game.write("quests/bread.json", R"({"title": "t", "start": "find", "stages": {
    "find": {"text": "t", "objectives": [{"collect": "flour", "count": 2, "text": "t"},
                                         {"collect": "salt", "text": "t"},
                                         {"talk_to": "Baker", "dialogue": "baker", "node": "z", "text": "t"},
                                         {"talk_to": "Miller", "dialogue": "miller", "text": "t"},
                                         {"defeat": "Wolf", "count": 0, "text": "missing.key"}], "next": "bake"},
    "done": {"text": "t", "end": true}}})");
  const ToolResult checked = tool({"check", game.dir(), "--all"});
  CHECK(checked.exit_code == kExitFailure);
  CHECK(has(checked.out, "error quests/bread.json: stage find: there is no stage \"bake\""));
  CHECK(has(checked.out, "error quests/bread.json: stage find objective 5: \"count\" is a whole number"));
  CHECK(has(checked.out, "error quests/bread.json: stage find objective 5: no text for missing.key"));
  CHECK(has(checked.out, "error quests/bread.json: stage find objective 2: there is no item salt (items/salt.json)"));
  CHECK(has(checked.out, "error quests/bread.json: stage find objective 3: dialogue baker has no node \"z\""));
  CHECK(has(checked.out, "error quests/bread.json: stage find objective 4: there is no dialogue miller"));
  CHECK(has(checked.out, "check: 6 errors"));
}

TEST_CASE("a check finds a dialogue that moves a quest to a stage it does not have") {
  GameCopy game("quest_stages");
  game.remove_tree();
  game.write("locales/en.json", R"({"t": "Text"})");
  game.write("quests/bread.json", R"({"title": "t", "start": "done", "stages": {"done": {"text": "t", "end": true}}})");
  game.write("dialogues/baker.json", R"({"start": [{"if": [{"quest": "bread", "is": "baked"}], "next": "a"},
    {"next": "a"}], "nodes": {"a": {"text": "t", "end": true, "effects": [{"quest": "bread", "to": "burnt"}]}}})");
  const ToolResult checked = tool({"check", game.dir(), "--all"});
  CHECK(has(checked.out, "error dialogues/baker.json: start branch 1: quest bread has no stage \"baked\""));
  CHECK(has(checked.out, "error dialogues/baker.json: node a: quest bread has no stage \"burnt\""));
  CHECK(has(checked.out, "check: 2 errors"));
}

TEST_CASE("a check warns of a dialogue's voice that has no sound") {
  GameCopy game("dialogue_voices");
  game.remove_tree();
  game.write("locales/en.json", R"({"baker.hello": "Hello!", "baker.bye": "Bye"})");
  game.write("sounds/baker/hello.ogg", "(a clip)");
  game.write("dialogues/baker.json", R"({"start": "hello", "nodes": {
    "hello": {"text": "baker.hello", "voice": "baker/hello", "next": "bye"},
    "bye": {"text": "baker.bye", "voice": "baker/bye", "end": true}}})");
  const ToolResult checked = tool({"check", game.dir()});
  CHECK(checked.exit_code == kExitSuccess);  // (the line plays silently)
  CHECK(has(checked.out, "warning dialogues/baker.json: node bye: its voice baker/bye is not in sounds/"));
  CHECK_FALSE(has(checked.out, "voice baker/hello"));
}

TEST_CASE("a game without a quests folder may name any quest") {
  GameCopy game("dialogue_quests");
  game.remove_tree();
  fs::remove_all(fs::path(game.dir()) / "quests");
  game.write("locales/en.json", R"({"sign.text": "Keep out"})");
  game.write("dialogues/sign.json", R"({"start": "a", "nodes": {"a": {"text": "sign.text", "end": true,
    "effects": [{"quest": "bread", "to": "started"}]}}})");
  CHECK(tool({"check", game.dir()}).exit_code == kExitSuccess);
}

TEST_CASE("a check of what is no game says so") {
  CHECK(has(tool({"check", "no/such/game"}).err, "is not a game"));
  CHECK(tool({"check"}).exit_code == kExitUsage);
}

TEST_CASE("whether a script defines its class is asked of the engine, not guessed from its text") {
  GameCopy game("classes");
  // A class made without the word `class`, and one named from the top: both are the class.
  game.write("scripts/coin.rb", "Coin = Class.new(Behaviour) do\n  def update(dt); end\nend\n");
  game.write("scripts/goal.rb", "class ::Goal < Behaviour\nend\n");
  // ...and one only written in a text and a comment block, which defines nothing.
  game.write("scripts/mover.rb", "NOTE = <<~TEXT\n  class Mover < Behaviour\nTEXT\n=begin\nclass Mover\n=end\n");
  const ToolResult checked = tool({"check", game.dir()});
  CHECK(has(checked.out, "error scripts/mover.rb does not define class Mover"));
  CHECK_FALSE(has(checked.out, "coin.rb does not define"));
  CHECK_FALSE(has(checked.out, "goal.rb does not define"));
  CHECK(has(checked.out, "check: 1 errors"));
}

TEST_CASE("a tests timeout out of range is a usage error, not a run") {
  for (const char* seconds : {"0", "601", "soon"}) {
    const ToolResult checked = tool({"check", kPlatformer.string(), "--run-tests", "--tests-timeout", seconds});
    CHECK(checked.exit_code == kExitUsage);
    CHECK(has(checked.err, "--tests-timeout needs a whole number of seconds, 1 to 600"));
  }
}

TEST_CASE("what redgem-test says of a game's tests is read a file a line") {
  const TestsRun run = read_tests_run(
      "PASS tests/a_test.rb\nFAIL tests/b_test.rb: tests/b_test.rb:8: expected 1, got 2\ntests: 1 passed, 1 failed\n");
  CHECK(run.passed == 1);
  CHECK(run.failures == std::vector<std::string>{"tests/b_test.rb: tests/b_test.rb:8: expected 1, got 2"});
  CHECK(run_game_tests(kPlatformer, "no/redgem-test", redgem::test::temp_root()).problem.find("no redgem-test") !=
        std::string::npos);
}

#ifndef _WIN32
TEST_CASE("a redgem-test that ends without a word about the tests fails the check") {
  // (A program that says nothing and fails, standing for one that crashed.)
  const fs::path tester = redgem::test::temp_root() / "redgem_silent_tester.sh";
  std::string error;
  REQUIRE(write_text_file(tester, "#!/bin/sh\nexit 3\n", error));
  fs::permissions(tester, fs::perms::owner_all);
  const TestsRun run = run_game_tests(kPlatformer, tester, redgem::test::temp_root());
  fs::remove(tester);
  CHECK(run.passed == 0);
  CHECK(run.problem.find("redgem-test ended without saying how the tests went") != std::string::npos);
}

TEST_CASE("tests that never end are stopped at their limit, keeping what they already said") {
  // (A program that says one file passed, then never ends, as a hanging test does: it and the
  // sleep it started are stopped, so the run returns at its limit and leaves nothing behind.)
  const fs::path tester = redgem::test::temp_root() / "redgem_hanging_tester.sh";
  std::string error;
  REQUIRE(write_text_file(tester, "#!/bin/sh\necho 'PASS tests/a_test.rb'\nsleep 30\n", error));
  fs::permissions(tester, fs::perms::owner_all);
  const auto started = std::chrono::steady_clock::now();
  const TestsRun run = run_game_tests(kPlatformer, tester, redgem::test::temp_root(), std::chrono::milliseconds(300));
  const auto waited = std::chrono::steady_clock::now() - started;
  fs::remove(tester);
  CHECK(waited < std::chrono::seconds(10));
  CHECK(run.passed == 1);
  CHECK(run.failures.empty());
  CHECK(run.problem.find("did not end within 300 ms and were stopped") != std::string::npos);
}
#endif

TEST_CASE("a seeded run repeats random values from scene script loading onward") {
  const GameCopy game("seeded");
  game.write("scripts/main_scene.rb", "$loaded = rand(1_000_000)\nclass MainScene < SceneScript; end\n");
  const std::vector<std::string> args{
      "run", game.dir(), "--frames", "3", "--seed", "42", "--print", "[$loaded, rand(1_000_000)]", "--every", "1"};
  const ToolResult first = tool(args);
  const ToolResult second = tool(args);
  CHECK(first.exit_code == kExitSuccess);
  CHECK(first.out == second.out);
  auto other = args;
  other[5] = "43";
  CHECK(tool(other).out != first.out);
}

TEST_CASE("a run replays held keys and releases them at the given frame") {
  const GameCopy game("input_replay");
  game.write("input.json", R"([{"frame":0,"keys":["w"]},{"frame":2,"keys":[]}])");
  game.write("scripts/main_scene.rb", R"(
    class ReplayCounter < Behaviour
      def start = @count = 0
      def update(_dt)
        @count += 1 if Input.down?(:w)
        $replayed = @count
      end
    end
    Scene.find('Player').add_component(ReplayCounter)
    class MainScene < SceneScript; end
  )");
  const ToolResult ran = tool({"run", game.dir(), "--frames", "4", "--input", game.dir() + "/input.json", "--print",
                               "$replayed", "--every", "1"});
  CHECK_MESSAGE(ran.exit_code == kExitSuccess, ran.out, ran.err);
  CHECK(has(ran.out, "frame 1: 1\nframe 2: 2\nframe 3: 2\nframe 4: 2\n"));
}

TEST_CASE("a run replays the mouse, gamepads and touch through the input the game reads") {
  const GameCopy game("pointer_pad_touch_replay");
  game.write("input.json", R"([
    {"frame": 0, "mouse": {"x": 100, "y": 50, "buttons": ["left"]},
                 "pads": [{"pad": 1, "buttons": ["a"], "axes": {"left_x": -1}}]},
    {"frame": 1, "mouse": {"click": ["right"], "wheel": 2}},
    {"frame": 3, "touch": {"x": 30, "y": 40}},
    {"frame": 4, "touch": {"x": 35, "y": 45}},
    {"frame": 5, "keys": []},
    {"frame": 6, "tap": {"x": 10, "y": 20}}
  ])");
  // What the game saw each frame: the pointer; the left button (down, pressed, released, its
  // action), the right button's edges, the wheel; gamepad 1, its A (down, pressed, released, its
  // action), its left stick.
  game.write("scripts/main_scene.rb", R"(
    class InputWitness < Behaviour
      def update(_dt)
        $seen = [pointer, buttons, pad]
      end
      def pointer = [Input.mouse_x.round, Input.mouse_y.round]
      def buttons
        [Input.mouse_down?(:left), Input.mouse_pressed?(:left), Input.mouse_released?(:left), Input.action?(:fire),
         Input.mouse_pressed?(:right), Input.mouse_released?(:right), Input.mouse_wheel.round]
      end
      def pad
        [Input.gamepad?(pad: 1), Input.gamepad_down?(:a, pad: 1), Input.gamepad_pressed?(:a, pad: 1),
         Input.gamepad_released?(:a, pad: 1), Input.action?(:jump, pad: 1), Input.gamepad_axis(:left_x, pad: 1).round]
      end
    end
    Input.define_action(:fire, mouse: [:left])
    Input.define_action(:jump, buttons: [:a])
    Scene.find('Player').add_component(InputWitness)
    class MainScene < SceneScript; end
  )");
  const ToolResult ran = tool(
      {"run", game.dir(), "--frames", "8", "--input", game.dir() + "/input.json", "--print", "$seen", "--every", "1"});
  CHECK_MESSAGE(ran.exit_code == kExitSuccess, ran.out, ran.err);
  const std::string idle_pad = "[true, false, false, false, false, 0]]\n";  // plugged in, nothing pressed
  // Left held and pad 1's A pressed.
  CHECK(has(ran.out,
            "frame 1: [[100, 50], [true, true, false, true, false, false, 0], [true, true, true, false, true, -1]]"));
  // Left and A let go; a right click and the wheel.
  CHECK(has(ran.out,
            "frame 2: [[100, 50], [false, false, true, false, true, false, 2], [true, false, false, true, false, 0]]"));
  // The click let go of, the wheel still.
  CHECK(has(ran.out, "frame 3: [[100, 50], [false, false, false, false, false, true, 0], " + idle_pad));
  // A finger down, moved, lifted.
  CHECK(has(ran.out, "frame 4: [[30, 40], [true, true, false, true, false, false, 0], " + idle_pad));
  CHECK(has(ran.out, "frame 5: [[35, 45], [true, false, false, true, false, false, 0], " + idle_pad));
  CHECK(has(ran.out, "frame 6: [[35, 45], [false, false, true, false, false, false, 0], " + idle_pad));
  // A tap: pressed one frame, released the next.
  CHECK(has(ran.out, "frame 7: [[10, 20], [true, true, false, true, false, false, 0], " + idle_pad));
  CHECK(has(ran.out, "frame 8: [[10, 20], [false, false, true, false, false, false, 0], " + idle_pad));
}

TEST_CASE("run assertions and stop conditions are evaluated after each frame") {
  const GameCopy game("run_conditions");
  const ToolResult stopped = tool({"run", game.dir(), "--frames", "20", "--until", "($n ||= 0; $n += 1) == 3",
                                   "--assert", "Scene.find('Player') != nil", "--print", "$n"});
  CHECK_MESSAGE(stopped.exit_code == kExitSuccess, stopped.out, stopped.err);
  CHECK(has(stopped.out, "ran main for 3 frames"));
  CHECK(has(stopped.out, "frame 3: 3"));
  const ToolResult failed = tool({"run", game.dir(), "--frames", "5", "--assert", "false"});
  CHECK(failed.exit_code == kExitFailure);
  CHECK(has(failed.err, "frame 1: --assert was false"));
  CHECK(has(failed.out, "ran main for 1 frames"));
  const ToolResult expired = tool({"run", game.dir(), "--frames", "2", "--until", "false"});
  CHECK(expired.exit_code == kExitFailure);
  CHECK(has(expired.err, "--until was not reached"));
}

TEST_CASE("run expression errors and runaway expressions end the run with a diagnostic") {
  const GameCopy game("run_expression_error");
  game.write("game.json", R"({"title":"Expression errors","script_budget_ms":20})");
  for (const auto* option : {"--assert", "--until", "--print"}) {
    const ToolResult failed = tool({"run", game.dir(), "--frames", "1", option, "raise 'bad expression'"});
    CHECK(failed.exit_code == kExitFailure);
    CHECK(has(failed.err, "bad expression"));
  }
  const ToolResult runaway = tool({"run", game.dir(), "--frames", "1", "--assert", "loop {}"});
  CHECK(runaway.exit_code == kExitFailure);
  CHECK(has(runaway.err, "ScriptTimeout"));
}

TEST_CASE("run plans reject invalid seeds and malformed input before playing") {
  const GameCopy game("run_plan_errors");
  for (const auto* seed : {"-1", "1.5", "1e30", "2147483648", "nan"}) {
    CHECK(tool({"run", game.dir(), "--seed", seed}).exit_code == kExitUsage);
  }
  for (const auto* json : {"bad", "{}", R"([{"frame":0,"keys":["missing"]}])", R"([{"frame":-1,"keys":[]}])",
                           R"([{"frame":2,"keys":[]}])", R"([{"frame":0,"keys":[]},{"frame":0,"keys":[]}])",
                           R"([{"frame":0,"mouse":{"click":["left"]}},{"frame":1,"mouse":{"click":["left"]}}])",
                           R"([{"frame":0,"tap":{"x":1,"y":1}},{"frame":1,"keys":[]}])",
                           R"([{"frame":0,"touch":{"x":1,"y":1}},{"frame":2,"tap":{"x":1,"y":1}}])",
                           R"([{"frame":0,"mouse":{"buttons":["right"]}},{"frame":2,"mouse":{"click":["right"]}}])",
                           R"([{"frame":0,"keys":[],"typo":true}])"}) {
    game.write("bad-input.json", json);
    CHECK(tool({"run", game.dir(), "--frames", "2", "--input", game.dir() + "/bad-input.json"}).exit_code ==
          kExitUsage);
  }
  CHECK(tool({"run", game.dir(), "--every", "1"}).exit_code == kExitUsage);
  CHECK(tool({"run", game.dir(), "--print", "1", "--every", "0"}).exit_code == kExitUsage);
}

TEST_CASE("run output is bounded and expressions can return ordinary Ruby values") {
  const GameCopy game("run_print_limits");
  const ToolResult ran = tool({"run", game.dir(), "--frames", "100", "--print", "'x' * 1000", "--every", "1"});
  CHECK(ran.exit_code == kExitSuccess);
  CHECK(ran.out.size() < 9000);
  CHECK(has(ran.out, "output limit reached"));
  CHECK(has(ran.out, "ran main for 100 frames"));
  const ToolResult nil = tool({"run", game.dir(), "--frames", "1", "--print", "nil"});
  CHECK(has(nil.out, "frame 1: nil"));
}

TEST_CASE("run input refuses deep JSON and non-regular files") {
  const GameCopy game("run_input_bounds");
  game.write("deep.json", std::string(1000, '[') + "0" + std::string(1000, ']'));
  CHECK(tool({"run", game.dir(), "--input", game.dir() + "/deep.json"}).exit_code == kExitUsage);
  CHECK(tool({"run", game.dir(), "--input", game.dir()}).exit_code == kExitUsage);
}

TEST_CASE("printed temporary values stay alive through their inspect and can reject an invalid inspect result") {
  const GameCopy game("run_inspect");
  const ToolResult collected = tool({"run", game.dir(), "--frames", "2", "--print",
                                     "Class.new { def inspect; GC.start; 'still alive'; end }.new", "--every", "1"});
  CHECK_MESSAGE(collected.exit_code == kExitSuccess, collected.err);
  CHECK(has(collected.out, "frame 1: still alive"));
  const ToolResult invalid =
      tool({"run", game.dir(), "--frames", "1", "--print", "Class.new { def inspect = 42 }.new"});
  CHECK(invalid.exit_code == kExitFailure);
  CHECK(has(invalid.err, "inspect must return a string"));
}

TEST_CASE("a check refuses a body limit out of bounds, and passes one within them") {
  GameCopy game("bodies");
  for (const std::uint32_t refused : {kFewestMaxBodies - 1, kMostMaxBodies + 1}) {
    game.set_physics(kMaxBodiesKey, refused);
    const ToolResult checked = tool({"check", game.dir()});
    CHECK(checked.exit_code == kExitFailure);
    CHECK(has(checked.out, std::string("error game.json physics: ") + kMaxBodiesKey + " must be a whole number"));
    CHECK(has(checked.out, "check: 1 errors"));
  }
  game.set_physics(kMaxBodiesKey, kMostMaxBodies);
  CHECK(tool({"check", game.dir()}).exit_code == kExitSuccess);
}
