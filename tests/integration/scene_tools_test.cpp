// `redgem scene`: a game's scene read and changed from the command line, saved as the editor
// saves it, and still a scene the game and the editor open.

#include <doctest/doctest.h>

#include <filesystem>
#include <memory>
#include <sstream>
#include <string>
#include <variant>
#include <vector>

#include "app/engine.hpp"
#include "core/exit_codes.hpp"
#include "editor/document/scene_document.hpp"
#include "project/closest_words.hpp"
#include "project/mcp_tools.hpp"
#include "project/scene_command.hpp"
#include "project/scene_lookup.hpp"
#include "project/scene_text.hpp"
#include "project/tool_commands.hpp"
#include "scene/gltf/gltf_loader.hpp"
#include "test_support.hpp"
#include "temp_dirs.hpp"

using namespace redgem;
using namespace redgem::tools;
namespace fs = std::filesystem;

namespace {

const fs::path kPlatformer = REDGEM_PLATFORMER_DIR;
constexpr std::size_t kPlatformerObjects = 28;
constexpr int kPlayerId = 5;  // games/platformer/scene.glb, as Blender exported it
constexpr int kVisorId = 6;   // the Player's child
constexpr std::size_t kFewLines = 3;
constexpr int kFrames = 30;

// A copy of the platformer of the test's own, gone with it.
class GameCopy {
 public:
  explicit GameCopy(const std::string& name) : dir_(redgem::test::temp_root() / ("redgem_scene_tools_" + name)) {
    fs::remove_all(dir_);
    fs::copy(kPlatformer, dir_, fs::copy_options::recursive);
  }
  ~GameCopy() { fs::remove_all(dir_); }
  GameCopy(const GameCopy&) = delete;
  GameCopy& operator=(const GameCopy&) = delete;

  std::string dir() const { return dir_.string(); }
  fs::path scene() const { return dir_ / "scene.glb"; }

 private:
  fs::path dir_;
};

ToolResult scene_tool(std::vector<std::string> words) {
  words.insert(words.begin(), kSceneCommand);
  const auto result = run_tool_command(words);
  REQUIRE(result.has_value());
  return *result;
}

SceneDesc load(const fs::path& file) {
  LoadResult loaded = load_gltf_scene(file.string());
  REQUIRE_MESSAGE(loaded.ok, loaded.error);
  return std::move(loaded.scene);
}

const NodeDesc& node_named(const SceneDesc& scene, const std::string& name) {
  const int index = scene.find_node(name);
  REQUIRE(index != kNoIndex);
  return scene.nodes[index];
}

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

}  // namespace

TEST_CASE("a scene lists one short line per object, children under their parent") {
  const ToolResult listed = scene_tool({"list", kPlatformer.string()});
  CHECK(listed.exit_code == kExitSuccess);
  CHECK(has(listed.out, "scene main: 28 objects"));
  // Only what differs from an object's defaults: no rotation, no scale of 1, no mesh named as it is.
  CHECK(has(listed.out, "\n#5 Player pos=0,1.1,0 scripts=Player body=character jump_speed=9 speed=6 tag=player\n"));
  CHECK(has(listed.out, "\n  #6 Visor pos=0,0.45,-0.35 scale=0.5,0.2,0.12\n"));
  CHECK(has(listed.out, "#24 Camera pos=0,6,9 rot=-28.6,0,0 camera scripts=CameraFollow"));
  CHECK(has(listed.out, "#25 Sun pos=5,12,5 rot=-44.8,24.4,0 light=sun"));
}

TEST_CASE("scene set edits spotlight cones in degrees and refuses an invalid pair") {
  const GameCopy game("spot_cone");
  auto opened = SceneDocument::open(game.scene());
  REQUIRE(std::holds_alternative<SceneDocument>(opened));
  auto& doc = std::get<SceneDocument>(opened);
  constexpr float kIntensity = 100.0f;
  doc.add_light(LightType::Spot, "Spotlight", redgem::Color{}, kIntensity);
  std::string error;
  REQUIRE_MESSAGE(doc.save(error), error);

  const auto changed = scene_tool({"set", game.dir(), "Spotlight", "spot_cone=15,30"});
  REQUIRE_MESSAGE(changed.exit_code == kExitSuccess, changed.err);
  const auto rejected = scene_tool({"set", game.dir(), "Spotlight", "spot_cone=35,30"});
  CHECK(rejected.exit_code == kExitFailure);
  CHECK(has(rejected.err, "spot_cone needs inner,outer"));
  CHECK(scene_tool({"set", game.dir(), "Sun", "spot_cone=15,30"}).exit_code == kExitFailure);
  for (const char* bad :
       {"spot_cone=30", "spot_cone=bad,30", "spot_cone=5,10,30", "spot_cone+=5,10", "inner_cone=15", "outer_cone=40"}) {
    CAPTURE(bad);
    CHECK(scene_tool({"set", game.dir(), "Spotlight", bad}).exit_code == kExitFailure);
  }
  const auto rollback = scene_tool({"set", game.dir(), "Spotlight", "prop.marker=true", "spot_cone=bad"});
  CHECK(rollback.exit_code == kExitFailure);
  CHECK(node_named(load(game.scene()), "Spotlight").props.count("marker") == 0);

  const auto described = scene_tool({"get", game.dir(), "Spotlight"});
  CHECK(described.exit_code == kExitSuccess);
  CHECK(has(described.out, "inner_cone=15deg outer_cone=30deg"));

  const mcp::Options files{game.dir(), false, {}};
  const mcp::Json edit{{"action", "set"}, {"object", "Spotlight"}, {"assignments", {"spot_cone=20,40"}}};
  const auto reply = mcp::invoke(files, "scene_edit", edit);
  REQUIRE_FALSE(reply.at("isError").get<bool>());
  CHECK(has(scene_tool({"get", game.dir(), "Spotlight"}).out, "inner_cone=20deg outer_cone=40deg"));
}

TEST_CASE("a list can stop short, and says what it left out") {
  const ToolResult top = scene_tool({"list", kPlatformer.string(), "--depth", "0"});
  CHECK_FALSE(has(top.out, "Visor"));
  CHECK(has(top.out, "+5 more not shown"));
  const ToolResult few = scene_tool({"list", kPlatformer.string(), "--limit", "3"});
  CHECK(has(few.out, "#2 Step2"));
  CHECK_FALSE(has(few.out, "#3 GoalPad"));
  CHECK(has(few.out, "+" + std::to_string(kPlatformerObjects - kFewLines) + " more"));
  CHECK(scene_tool({"list", kPlatformer.string(), "--depth", "many"}).exit_code == kExitFailure);
}

TEST_CASE("numbers are rounded and lose their trailing zeros") {
  CHECK(number_text(1.5, kListDecimals) == "1.5");
  CHECK(number_text(2.0, kListDecimals) == "2");
  CHECK(number_text(-0.001, kListDecimals) == "0");
  CHECK(number_text(0.12345, kDetailDecimals) == "0.1235");
  CHECK(vector_text({1.0f, -2.25f, 3.0f}, kListDecimals) == "1,-2.25,3");
}

TEST_CASE("an object is found by id, by path or by a name only it has") {
  const SceneDesc scene = load(kPlatformer / "scene.glb");
  CHECK(find_object(scene, "#5").index == kPlayerId);
  CHECK(find_object(scene, "Player/Visor").index == kVisorId);
  CHECK(find_object(scene, "Visor").index == kVisorId);
  CHECK(find_object(scene, "#999").index == kNoIndex);
  CHECK(has(find_object(scene, "#999").error, "scene list"));
  // A mistyped name is answered with the names it is near.
  CHECK(has(find_object(scene, "Plyer").error, "did you mean: Player"));
  CHECK(find_object(scene, "#12").index == 12);
  CHECK(find_object(scene, "#x").index == kNoIndex);
  CHECK(find_object(scene, "12").index == kNoIndex);
}

TEST_CASE("a name several objects share is refused with each of them") {
  GameCopy game("ambiguous");
  REQUIRE(scene_tool({"add", game.dir(), "Wall"}).exit_code == kExitSuccess);
  REQUIRE(scene_tool({"add", game.dir(), "Wall", "--parent", "Player"}).exit_code == kExitSuccess);
  // (The tools never give two objects one name; a scene made elsewhere may.)
  auto opened = SceneDocument::open(game.scene());
  REQUIRE(std::holds_alternative<SceneDocument>(opened));
  SceneDocument& document = std::get<SceneDocument>(opened);
  document.set_name(document.desc().find_node("Wall.001"), "Wall");
  std::string error;
  REQUIRE_MESSAGE(document.save(error), error);
  const ToolResult refused = scene_tool({"get", game.dir(), "Wall"});
  CHECK(refused.exit_code == kExitFailure);
  CHECK(has(refused.err, "2 objects are called Wall"));
  CHECK(has(refused.err, "Player/Wall"));
  CHECK(scene_tool({"get", game.dir(), "Player/Wall"}).exit_code == kExitSuccess);
}

TEST_CASE("set changes an object and saves the scene as the editor does") {
  GameCopy game("set");
  const ToolResult set = scene_tool({"set", game.dir(), "Coin1", "position=1,2,3", "rotation=0,90,0", "scale=2",
                                     "prop.value=5", "prop.label=\"big coin\"", "prop.trigger=", "script+=Spinner"});
  REQUIRE_MESSAGE(set.exit_code == kExitSuccess, set.err);
  CHECK(has(set.out, "#7 Coin1 pos=1,2,3 rot=0,90,0 scale=2 scripts=Coin,Spinner"));
  CHECK(has(set.err, "scripts/spinner.rb does not exist yet"));
  const SceneDesc scene = load(game.scene());
  const NodeDesc coin = node_named(scene, "Coin1");
  CHECK(approx_equal(coin.local.position, Vec3{1.0f, 2.0f, 3.0f}, test::kTolerance));
  CHECK(approx_equal(coin.local.scale, Vec3::one() * 2.0f, test::kTolerance));
  CHECK(get_number(coin.props, "value") == doctest::Approx(5.0));
  CHECK(get_string(coin.props, "label") == "big coin");
  CHECK_FALSE(coin.props.count("trigger"));
  CHECK(get_string(coin.props, "script") == "coin.rb, spinner.rb");
  // The editor opens what was saved.
  CHECK(std::holds_alternative<SceneDocument>(SceneDocument::open(game.scene())));
}

TEST_CASE("a text that reads as a number is listed in quotes, so that set takes it back as a text") {
  GameCopy game("quoted");
  REQUIRE(scene_tool({"set", game.dir(), "Coin1", "prop.code=\"12\"", "prop.count=12"}).exit_code == kExitSuccess);
  const SceneDesc scene = load(game.scene());
  const NodeDesc coin = node_named(scene, "Coin1");
  CHECK(get_string(coin.props, "code") == "12");
  CHECK(get_number(coin.props, "count") == doctest::Approx(12.0));
  CHECK(has(scene_tool({"get", game.dir(), "Coin1"}).out, "code=\"12\"\n  count=12\n"));
}

TEST_CASE("a hierarchy as deep as a file makes it is listed without running out of stack") {
  constexpr int kDepth = 100000;
  SceneDesc scene;
  for (int index = 0; index < kDepth; ++index) {
    NodeDesc node;
    node.name = "N" + std::to_string(index);
    node.parent = index - 1;
    if (index + 1 < kDepth) node.children = {index + 1};
    scene.nodes.push_back(node);
  }
  CHECK(has(scene_list(scene, "deep", ListLimits{kEveryLevel, 2}), "#0 N0\n  #1 N1\n+99998 more"));
  CHECK(object_id(scene, kDepth - 1) == "#" + std::to_string(kDepth - 1));
}

TEST_CASE("an object moves under one listed after it") {
  GameCopy game("reparent");
  // Ground is #0 and Step1 #1: Ground moves under an object after it.
  const ToolResult moved = scene_tool({"set", game.dir(), "Ground", "parent=Step1"});
  REQUIRE_MESSAGE(moved.exit_code == kExitSuccess, moved.err);
  const SceneDesc scene = load(game.scene());
  CHECK(scene.nodes[node_named(scene, "Ground").parent].name == "Step1");
  CHECK(has(scene_tool({"get", game.dir(), "Ground"}).out, "path: Step1/Ground"));
}

TEST_CASE("a line of a list is what set takes back") {
  GameCopy game("round_trip");
  const std::string before = scene_tool({"get", game.dir(), "#4"}).out;
  for (const char* object : {"MovingPlatform", "Player", "Camera", "Sun", "Coin1"}) {
    std::string line = scene_tool({"list", game.dir()}).out;
    const std::size_t at = line.find(std::string(" ") + object + " ");
    REQUIRE(at != std::string::npos);
    line = line.substr(at + 1, line.find('\n', at) - at - 1);
    // The words after the name, fed back to set, change nothing.
    std::vector<std::string> words{"set", game.dir(), object};
    std::stringstream stream(line.substr(line.find(' ') + 1));
    for (std::string word; stream >> word;) words.push_back(word);
    const ToolResult set = scene_tool(words);
    CHECK_MESSAGE(set.exit_code == kExitSuccess, object << ": " << set.err);
    CHECK(has(set.out, line));
  }
  CHECK(scene_tool({"get", game.dir(), "#4"}).out == before);
  // A key that is a typo of set's is refused; one that is not is a property.
  CHECK(has(scene_tool({"set", game.dir(), "Coin1", "positon=1,2,3"}).err, "did you mean position?"));
  CHECK(scene_tool({"set", game.dir(), "Coin1", "value=5"}).exit_code == kExitSuccess);
  CHECK(has(scene_tool({"set", game.dir(), "Coin1", "mesh=Rock"}).err, "is not changed from the command line"));
  CHECK(has(scene_tool({"set", game.dir(), "Coin1", "camera"}).err, "is not changed from the command line"));
}

TEST_CASE("a name an object could not be found by is refused, and names are made unique") {
  GameCopy game("names");
  CHECK(has(scene_tool({"add", game.dir(), "#3"}).err, "would read as an id"));
  CHECK(has(scene_tool({"add", game.dir(), "Level/Wall"}).err, "or a path"));
  CHECK(has(scene_tool({"set", game.dir(), "Coin1", "name=#9"}).err, "would read as an id"));
  CHECK(has(scene_tool({"add", game.dir(), "Coin1"}).out, " Coin1.001"));
  CHECK(has(scene_tool({"set", game.dir(), "Coin2", "name=Coin1"}).out, " Coin1.002"));
  CHECK(has(scene_tool({"set", game.dir(), "Coin3", "name=Coin3"}).out, " Coin3 "));
}

TEST_CASE("scripts are taken off by name, and only those that are on") {
  GameCopy game("scripts");
  CHECK(scene_tool({"set", game.dir(), "Coin1", "script-=Coin"}).exit_code == kExitSuccess);
  CHECK_FALSE(node_named(load(game.scene()), "Coin1").props.count("script"));
  const ToolResult refused = scene_tool({"set", game.dir(), "Coin2", "script-=Door"});
  CHECK(refused.exit_code == kExitFailure);
  CHECK(has(refused.err, "door.rb is not attached; the object has: coin.rb"));
  REQUIRE(scene_tool({"set", game.dir(), "Coin3", "script+=Spinner,Door"}).exit_code == kExitSuccess);
  CHECK(scene_tool({"set", game.dir(), "Coin3", "script-=Coin,Door"}).exit_code == kExitSuccess);
  CHECK(get_string(node_named(load(game.scene()), "Coin3").props, "script") == "spinner.rb");
}

TEST_CASE("what set cannot do is refused, with what it can, and nothing is saved") {
  GameCopy game("refused");
  const auto before = fs::last_write_time(game.scene());
  CHECK(has(scene_tool({"set", game.dir(), "Coin1", "positon=1,2,3"}).err, "did you mean position?"));
  CHECK(has(scene_tool({"set", game.dir(), "Coin1", "position=1,2"}).err, "position needs x,y,z"));
  CHECK(has(scene_tool({"set", game.dir(), "Coin1", "speed"}).err, "is not key=value"));
  CHECK(has(scene_tool({"set", game.dir(), "Coin1", "position+=1,2,3"}).err, "takes = only"));
  CHECK(has(scene_tool({"set", game.dir(), "Player", "parent=Visor"}).err, "cannot move an object under itself"));
  CHECK(has(scene_tool({"set", game.dir(), "Coin1"}).err, "nothing to set"));
  CHECK(fs::last_write_time(game.scene()) == before);
}

TEST_CASE("a property the engine reads is refused a value it cannot read, and the game's own take anything") {
  GameCopy game("prop_words");
  const auto before = fs::last_write_time(game.scene());
  CHECK(has(scene_tool({"set", game.dir(), "Crate1", "prop.body=dynamc"}).err,
            "body is one of static, dynamic, kinematic, character, vehicle, not dynamc"));
  CHECK(has(scene_tool({"set", game.dir(), "Crate1", "mass=-2"}).err, "mass takes a number from 0.001"));
  CHECK(has(scene_tool({"set", game.dir(), "Crate1", "prop.tint=orange"}).err, "tint takes a color"));
  CHECK(fs::last_write_time(game.scene()) == before);
  CHECK(scene_tool({"set", game.dir(), "Crate1", "prop.mass=4", "prop.speed=fast"}).exit_code == kExitSuccess);
  const SceneDesc saved = load(game.scene());
  const NodeDesc crate = node_named(saved, "Crate1");
  CHECK(get_number(crate.props, "mass") == doctest::Approx(4.0));
  CHECK(get_string(crate.props, "speed") == "fast");
}

TEST_CASE("a placement no float holds, or past the tools' reach, is refused before anything is saved") {
  GameCopy game("out_of_reach");
  const auto before = fs::last_write_time(game.scene());
  // (A float cannot hold 1e40: the file would have held null, no glTF, and the object moved to 0.)
  for (const char* word : {"position=1e40,-1e40,1", "rotation=1e40,0,0", "position=2000000,0,0"}) {
    CAPTURE(word);
    const ToolResult refused = scene_tool({"set", game.dir(), "Player", word});
    CHECK(refused.exit_code != kExitSuccess);
    CHECK(has(refused.err, "takes numbers from -1000000 to 1000000"));
  }
  CHECK(fs::last_write_time(game.scene()) == before);
  CHECK(scene_tool({"set", game.dir(), "Player", "position=1000000,-1000000,1"}).exit_code == kExitSuccess);
}

TEST_CASE("a scale of zero, nearer zero than the smallest the Inspector takes, or past reach is refused") {
  GameCopy game("flat_scale");
  const auto before = fs::last_write_time(game.scene());
  for (const char* word :
       {"scale=0", "scale=1,0,1", "scale=0.0001", "scale=1,-0.0001,1", "scale=1e39", "scale=1,-1e40,1"}) {
    CAPTURE(word);
    const ToolResult refused = scene_tool({"set", game.dir(), "Player", word});
    CHECK(refused.exit_code != kExitSuccess);
    CHECK(has(refused.err, "scale takes numbers from 0.001 to 1000000 away from zero on every side"));
  }
  CHECK(fs::last_write_time(game.scene()) == before);
  CHECK(scene_tool({"set", game.dir(), "Player", "scale=0.001"}).exit_code == kExitSuccess);
}

TEST_CASE("a negative scale mirrors the object: the command line takes it") {
  GameCopy game("flat_scale");
  const ToolResult set = scene_tool({"set", game.dir(), "Player", "scale=-1,1,2"});
  CHECK(set.exit_code == kExitSuccess);
  const SceneDesc scene = load(game.scene());
  const NodeDesc player = node_named(scene, "Player");
  CHECK(approx_equal(player.local.scale, Vec3{-1, 1, 2}, test::kTolerance));
}

TEST_CASE("add makes an empty object or a copy of another, where it is asked for") {
  GameCopy game("add");
  const ToolResult copy = scene_tool({"add", game.dir(), "Coin6", "--from", "Coin5", "position=3,3,-31"});
  REQUIRE_MESSAGE(copy.exit_code == kExitSuccess, copy.err);
  CHECK(has(copy.out, " Coin6 pos=3,3,-31 mesh=Coin5 scripts=Coin tag=coin trigger=true"));
  const ToolResult child = scene_tool({"add", game.dir(), "Marker", "--parent", "Player"});
  // The returned identity still names that object after hierarchy order changes on save.
  const std::string marker_id = child.out.substr(0, child.out.find(' '));
  CHECK(has(scene_tool({"get", game.dir(), marker_id}).out, " Marker\n"));
  const SceneDesc scene = load(game.scene());
  CHECK(scene.nodes.size() == kPlatformerObjects + 2);
  CHECK(scene.nodes[node_named(scene, "Marker").parent].name == "Player");
  CHECK(has(scene_tool({"add", game.dir(), "Copy", "--from", "Nothing"}).err, "no object called Nothing"));
}

TEST_CASE("remove takes an object out with its children") {
  GameCopy game("remove");
  const ToolResult removed = scene_tool({"remove", game.dir(), "Tree1"});
  CHECK(has(removed.out, "removed #12 Tree1 (2 objects with its children)"));
  const SceneDesc scene = load(game.scene());
  CHECK(scene.nodes.size() == kPlatformerObjects - 2);
  CHECK(scene.find_node("Canopy1") == kNoIndex);
}

TEST_CASE("compact rewrites a scene without its repeats and unused data, and says how much it left out") {
  GameCopy game("compact");
  const ToolResult compacted = scene_tool({"compact", game.dir()});
  REQUIRE(compacted.exit_code == kExitSuccess);
  CHECK(has(compacted.out, "scene main: wrote "));
  CHECK(has(compacted.out, " bytes of data, left out "));
  const SceneDesc scene = load(game.scene());
  CHECK(scene.nodes.size() == kPlatformerObjects);
  const ToolResult again = scene_tool({"compact", game.dir()});
  CHECK(has(again.out, "left out 0 bytes"));  // nothing is left to leave out
  CHECK(scene_tool({"compact", game.dir(), "Coin1"}).exit_code == kExitUsage);
  const ToolResult with_option = scene_tool({"compact", game.dir(), "--from", "Coin1"});
  CHECK(with_option.exit_code == kExitUsage);
  CHECK(has(with_option.err, "scene compact does not accept --from"));
  CHECK(scene_tool({"compact", game.dir(), "--scene", "nowhere"}).exit_code != kExitSuccess);
}

TEST_CASE("a scene that was changed from the command line still plays") {
  GameCopy game("plays");
  REQUIRE(scene_tool({"set", game.dir(), "Coin1", "position=0,1,-5", "prop.speed=3"}).exit_code == kExitSuccess);
  REQUIRE(scene_tool({"add", game.dir(), "Coin6", "--from", "Coin5"}).exit_code == kExitSuccess);
  test::LogCapture log;
  EngineOptions options;
  options.game_dir = game.dir();
  options.fixed_step = true;
  options.save_file = fs::path(game.dir()) / "save.json";
  auto created = Engine::create(options);
  REQUIRE(std::holds_alternative<std::unique_ptr<Engine>>(created));
  Engine& engine = *std::get<std::unique_ptr<Engine>>(created);
  for (int frame = 0; frame < kFrames; ++frame) engine.frame(config::kDefaultFixedDeltaSeconds);
  CHECK(engine.scripts().error_count() == 0);
  CHECK(engine.scene().find("Coin6") != kNoObject);
}

TEST_CASE("a scene the game does not have is answered with those it has") {
  const ToolResult missing = scene_tool({"list", kPlatformer.string(), "--scene", "level9"});
  CHECK(missing.exit_code == kExitFailure);
  CHECK(has(missing.err, "the game has no scene level9; its scenes are: main"));
  CHECK(has(scene_tool({"list", "no/such/game"}).err, "is not a game"));
}

TEST_CASE("the scene command explains itself") {
  CHECK(scene_tool({}).exit_code == kExitUsage);
  CHECK(has(scene_tool({"--help"}).out, "redgem scene list"));
  CHECK(scene_tool({"--help"}).exit_code == kExitSuccess);
  CHECK(has(scene_tool({"list", "--help"}).out, "redgem scene list"));
  // A word too many is refused, never left unread: only one object is removed at a time.
  CHECK(scene_tool({"remove", kPlatformer.string(), "Coin1", "Coin2"}).exit_code == kExitUsage);
  CHECK(scene_tool({"get", kPlatformer.string(), "Coin1", "position=1,2,3"}).exit_code == kExitUsage);
  CHECK(scene_tool({"get", kPlatformer.string()}).exit_code == kExitUsage);
  CHECK(scene_tool({"list", kPlatformer.string(), "--bogus"}).exit_code == kExitUsage);
  CHECK_FALSE(run_tool_command({"games/demo", "--play"}).has_value());  // the editor's line
}

TEST_CASE("names near a mistyped one") {
  const std::vector<std::string> known{"position", "rotation", "scale", "parent"};
  CHECK(closest_words("positon", known, 1) == std::vector<std::string>{"position"});
  CHECK(closest_words("scal", known, 3) == std::vector<std::string>{"scale"});
  CHECK(closest_words("zzzzzz", known, 3).empty());
  CHECK(edit_distance("Kitten", "sitting") == 3);
  CHECK(joined({"a", "b"}) == "a, b");
}

TEST_CASE("scene diff compares an earlier save by identity and does not change either file") {
  GameCopy game("diff");
  const fs::path baseline = fs::path(game.dir()) / "before.glb";
  fs::copy_file(game.scene(), baseline);
  REQUIRE(scene_tool({"set", game.dir(), "Coin1", "position=1,2,3"}).exit_code == kExitSuccess);
  const auto current_time = fs::last_write_time(game.scene());
  const auto baseline_time = fs::last_write_time(baseline);
  const ToolResult diff = scene_tool({"diff", game.dir(), "--against", baseline.string()});
  CHECK_MESSAGE(diff.exit_code == kExitSuccess, diff.err);
  CHECK(has(diff.out, "+0 -0 ~1 objects"));
  CHECK(has(diff.out, "~ #7 Coin1"));
  CHECK(has(diff.out, "position:"));
  CHECK(fs::last_write_time(game.scene()) == current_time);
  CHECK(fs::last_write_time(baseline) == baseline_time);
  const ToolResult limited = scene_tool({"diff", game.dir(), "--against", baseline.string(), "--limit", "1"});
  CHECK(has(limited.out, "detail lines not shown"));
}

TEST_CASE("scene diff refuses missing baselines, unrelated options and unsafe numeric limits") {
  const auto game = kPlatformer.string();
  CHECK(scene_tool({"diff", game}).exit_code == kExitUsage);
  CHECK(scene_tool({"diff", game, "--against", "/no/such/scene.glb"}).exit_code == kExitFailure);
  CHECK(scene_tool({"diff", game, "--against", (kPlatformer / "scene.glb").string(), "--limit", "1e300"}).exit_code ==
        kExitUsage);
  CHECK(scene_tool({"diff", game, "--against", (kPlatformer / "scene.glb").string(), "--depth", "1"}).exit_code ==
        kExitUsage);
  CHECK(scene_tool({"list", game, "--against", "other.glb"}).exit_code == kExitUsage);
  CHECK(scene_tool({"list", game, "--limit", "1e300"}).exit_code != kExitSuccess);
}

TEST_CASE("set changes a light and a camera as the Inspector does, and refuses what they cannot be") {
  GameCopy game("components");
  const auto changed = scene_tool(
      {"set", game.dir(), "GoalLight", "light=spot", "light_color=1,0.5,0", "light_intensity=80", "light_range=12"});
  REQUIRE_MESSAGE(changed.exit_code == kExitSuccess, changed.err);
  const auto light_scene = load(game.scene());
  const auto& light = *node_named(light_scene, "GoalLight").light;
  CHECK(light.type == LightType::Spot);
  CHECK(light.color.g == doctest::Approx(0.5));
  CHECK(light.intensity == doctest::Approx(80));
  CHECK(light.range == doctest::Approx(12));
  REQUIRE(scene_tool({"set", game.dir(), "Camera", "camera_fov=70", "camera_near=0.2", "camera_far=500"}).exit_code ==
          kExitSuccess);
  const auto camera_scene = load(game.scene());
  const auto& camera = *node_named(camera_scene, "Camera").camera;
  CHECK(radians_to_degrees(camera.fov_y_radians) == doctest::Approx(70));
  CHECK(camera.far_plane == doctest::Approx(500));
  CHECK(has(scene_tool({"set", game.dir(), "Camera", "camera_near=600"}).err, "less than camera_far"));
  for (const char* bad : {"light_intensity=-1", "light_color=2,0,0", "light_color=red", "light_color=1,0,0,",
                          "light=lamp", "camera_fov=1"}) {
    CAPTURE(bad);
    CHECK(scene_tool({"set", game.dir(), "GoalLight", bad}).exit_code == kExitFailure);
  }
  CHECK(has(scene_tool({"set", game.dir(), "Coin1", "light_range=3"}).err, "has none"));
  CHECK(has(scene_tool({"set", game.dir(), "Coin1", "camera_fov=60"}).err, "has none"));
  CHECK(scene_tool({"set", game.dir(), "Coin1", "light="}).exit_code == kExitSuccess);  // a line's word, taken back
}

namespace {
mcp::Json edit_files(const GameCopy& game, const mcp::Json& args) {
  return mcp::invoke(mcp::Options{game.dir(), false, {}}, "scene_edit", args);
}
std::string reply_text(const mcp::Json& reply) { return reply["content"][0]["text"].get<std::string>(); }
}  // namespace

TEST_CASE("scene_edit on the files adds kinds, duplicates, groups and removes several objects, then saves") {
  GameCopy game("edits");
  const auto box =
      edit_files(game, {{"action", "add"}, {"object", "Box"}, {"kind", "cube"}, {"assignments", {"position=1,2,3"}}});
  REQUIRE_MESSAGE(!box["isError"].get<bool>(), reply_text(box));
  CHECK(has(reply_text(box), "Box pos=1,2,3"));
  CHECK(node_named(load(game.scene()), "Box").mesh != kNoIndex);
  const mcp::Json coins = {"Coin1", "Coin2"};
  const auto copies = edit_files(game, {{"action", "duplicate"}, {"objects", coins}});
  CHECK(has(reply_text(copies), "Coin1.001"));
  CHECK(has(reply_text(copies), "Coin2.001"));
  const auto grouped = edit_files(game, {{"action", "group"}, {"object", "Coins"}, {"objects", coins}});
  REQUIRE_MESSAGE(!grouped["isError"].get<bool>(), reply_text(grouped));
  const SceneDesc saved = load(game.scene());
  CHECK(saved.nodes[node_named(saved, "Coin1").parent].name == "Coins");
  CHECK(node_named(saved, "Coin1").local.position.z == doctest::Approx(-4));  // where it was in the world
  const auto removed =
      edit_files(game, {{"action", "remove"}, {"objects", {"Coin1.001", "Coin2.001"}}, {"confirm", true}});
  CHECK(has(reply_text(removed), "Coin1.001"));
  CHECK(load(game.scene()).find_node("Coin2.001") == kNoIndex);
  CHECK(has(reply_text(edit_files(game, {{"action", "add"}, {"object", "Sky"}, {"kind", "sun"}})), "light=sun"));
  CHECK(has(reply_text(edit_files(game, {{"action", "add"}, {"object", "Coin1"}})), "Coin1.001"));  // a name taken
}

TEST_CASE("a wrong scene_edit on the files throws what to change and leaves the file alone") {
  GameCopy game("wrong_edits");
  const auto before = fs::last_write_time(game.scene());
  CHECK_THROWS_AS(edit_files(game, {{"action", "set"}, {"objects", {"Coin1", "Nope"}}, {"assignments", {"scale=2"}}}),
                  std::invalid_argument);
  CHECK_THROWS_AS(edit_files(game, {{"action", "add"}, {"object", "X"}, {"kind", "cube"}, {"from", "Coin1"}}),
                  std::invalid_argument);
  CHECK_THROWS_AS(
      edit_files(game, {{"action", "group"}, {"object", "G"}, {"objects", {"Player"}}, {"parent", "Visor"}}),
      std::invalid_argument);
  CHECK_THROWS_AS(edit_files(game, {{"action", "duplicate"}, {"objects", {"Coin1"}}, {"parent", "Player"}}),
                  std::invalid_argument);
  CHECK_THROWS_AS(
      edit_files(game, {{"action", "add"}, {"object", "Env"}, {"kind", "environment"}, {"assignments", {"bad"}}}),
      std::invalid_argument);
  CHECK(fs::last_write_time(game.scene()) == before);
}

TEST_CASE("scene_edit object_assignments places a row of copies in one duplicate") {
  GameCopy game("row_of_copies");
  const auto reply = edit_files(game, mcp::Json::parse(R"({
    "action": "duplicate",
    "assignments": ["prop.tag=row"],
    "object_assignments": [
      {"object": "Coin1", "assignments": ["position=10,0,0", "name=RowCoin1"]},
      {"object": "Coin2", "assignments": ["position=12,0,0"]}
    ]
  })"));
  REQUIRE_MESSAGE(!reply["isError"].get<bool>(), reply_text(reply));
  CHECK(has(reply_text(reply), "RowCoin1 pos=10,0,0"));
  CHECK(has(reply_text(reply), "Coin2.001 pos=12,0,0"));
  const SceneDesc saved = load(game.scene());
  CHECK(approx_equal(node_named(saved, "RowCoin1").local.position, Vec3{10.0f, 0.0f, 0.0f}, test::kTolerance));
  CHECK(approx_equal(node_named(saved, "Coin2.001").local.position, Vec3{12.0f, 0.0f, 0.0f}, test::kTolerance));
  CHECK(get_string(node_named(saved, "RowCoin1").props, "tag") == "row");  // the shared words, on each copy
  CHECK(get_string(node_named(saved, "Coin2.001").props, "tag") == "row");
  CHECK(node_named(saved, "Coin1").local.position.x != doctest::Approx(10));  // the originals stay put
}

TEST_CASE("scene_edit object_assignments sets different words on each object, after the shared ones") {
  GameCopy game("per_object_set");
  const auto reply = edit_files(game, mcp::Json::parse(R"({
    "action": "set",
    "objects": ["Coin1", "Coin2"],
    "assignments": ["scale=2", "prop.tag=shared"],
    "object_assignments": [
      {"object": "Coin1", "assignments": ["position=1,0,0"]},
      {"object": "Coin2", "assignments": ["position=3,0,0", "prop.tag=own"]}
    ]
  })"));
  REQUIRE_MESSAGE(!reply["isError"].get<bool>(), reply_text(reply));
  SceneDesc saved = load(game.scene());
  CHECK(approx_equal(node_named(saved, "Coin1").local.position, Vec3{1.0f, 0.0f, 0.0f}, test::kTolerance));
  CHECK(approx_equal(node_named(saved, "Coin2").local.position, Vec3{3.0f, 0.0f, 0.0f}, test::kTolerance));
  CHECK(approx_equal(node_named(saved, "Coin2").local.scale, Vec3::one() * 2.0f, test::kTolerance));
  CHECK(get_string(node_named(saved, "Coin1").props, "tag") == "shared");
  CHECK(get_string(node_named(saved, "Coin2").props, "tag") == "own");  // its own words win
  // The entries name their objects: no object, objects or assignments needed beside them.
  const auto alone = edit_files(game, mcp::Json::parse(R"({
    "action": "set",
    "object_assignments": [{"object": "Coin1", "assignments": ["position=5,0,0"]}]
  })"));
  REQUIRE_MESSAGE(!alone["isError"].get<bool>(), reply_text(alone));
  saved = load(game.scene());
  CHECK(approx_equal(node_named(saved, "Coin1").local.position, Vec3{5.0f, 0.0f, 0.0f}, test::kTolerance));
}

TEST_CASE("a wrong object_assignments throws what to change and leaves the file alone") {
  GameCopy game("wrong_per_object");
  const auto before = fs::last_write_time(game.scene());
  const auto twice = mcp::Json::parse(R"({"action": "set", "object_assignments": [
    {"object": "Coin1", "assignments": ["scale=2"]}, {"object": "#7", "assignments": ["scale=3"]}]})");
  CHECK_THROWS_AS(edit_files(game, twice), std::invalid_argument);  // one entry per object, by id too
  const auto removing = mcp::Json::parse(R"({"action": "remove", "object": "Coin1", "confirm": true,
    "object_assignments": [{"object": "Coin1", "assignments": ["scale=2"]}]})");
  CHECK_THROWS_AS(edit_files(game, removing), std::invalid_argument);
  const auto shared_alone = mcp::Json::parse(R"({"action": "set", "assignments": ["scale=2"],
    "object_assignments": [{"object": "Coin1", "assignments": ["position=1,0,0"]}]})");
  CHECK_THROWS_AS(edit_files(game, shared_alone), std::invalid_argument);  // shared words need their objects
  const auto one_left_out = mcp::Json::parse(R"({"action": "set", "objects": ["Coin1", "Coin2"],
    "object_assignments": [{"object": "Coin1", "assignments": ["position=1,0,0"]}]})");
  CHECK_THROWS_AS(edit_files(game, one_left_out), std::invalid_argument);  // Coin2 would get no words
  const auto child = mcp::Json::parse(R"({"action": "duplicate", "objects": ["Player"],
    "object_assignments": [{"object": "Visor", "assignments": ["position=1,0,0"]}]})");
  CHECK_THROWS_AS(edit_files(game, child), std::invalid_argument);  // copied with the Player, no copy of its own
  const auto bad_word = mcp::Json::parse(R"({"action": "duplicate",
    "object_assignments": [{"object": "Coin1", "assignments": ["position=bad"]}]})");
  CHECK_THROWS_AS(edit_files(game, bad_word), std::invalid_argument);
  CHECK(load(game.scene()).find_node("Coin1.001") == kNoIndex);  // the copy was rolled back with its words
  CHECK(fs::last_write_time(game.scene()) == before);
}
