// Animation events: the moments of a character's own clips that scripts listen for, met once on
// each pass however the clips are played.

#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "scene/animation/animation_player.hpp"

using namespace redgem;

namespace {

constexpr ObjectId kHero = 0;
constexpr ObjectId kBone = 1;
constexpr float kClipSeconds = 1.0f;
constexpr float kFrame = 1.0f / 60.0f;
constexpr int kFramesPerClip = 60;
constexpr float kQuarter = 0.25f;
constexpr float kHalfway = 0.5f;
constexpr float kThreeQuarters = 0.75f;
constexpr float kLight = 0.4f;   // a mix too light to fire events
constexpr float kHeavy = 0.6f;   // and one heavy enough
constexpr float kBarely = 0.1f;  // a blend parameter that shows the second clip barely

AnimationDesc clip(const std::string& name, bool moving = true) {
  AnimationChannel channel;
  channel.node = kBone;
  channel.times = {0.0f, kClipSeconds};
  channel.values = {0, 0, 0, moving ? 1.0f : 0.0f, 0, 0};
  return {name, kClipSeconds, {channel}, {}};
}

// A hero with one bone, and clips that move it.
struct Stage {
  SceneDesc desc;
  Scene scene;
  AnimationPlayer player;

  Stage() {
    desc.nodes.resize(2);
    desc.nodes[kHero].name = "Hero";
    desc.nodes[kHero].children = {kBone};
    desc.nodes[kBone].name = "Bone";
    desc.nodes[kBone].parent = kHero;
    desc.animations = {clip("Walk"), clip("Run"), clip("Wave", false), clip("Attack")};
    desc.animations[0].markers = {{"footstep", kQuarter}, {"footstep", kThreeQuarters}, {"breath", kHalfway}};
    scene = Scene::from_desc(desc);
    player.reset(desc.animations, scene);
  }

  void play(const std::string& name, float speed = 1.0f) {
    REQUIRE(player.play_on(scene, kHero, name, {true, speed, 0.0f, true}));
  }
  std::uint32_t on(const std::string& name, float at) {
    const std::uint32_t listener = player.listen_at(scene, kHero, name, at);
    REQUIRE(listener != kNoAnimationListener);
    return listener;
  }
  // The clip and moment of each event since the last call.
  std::vector<std::string> heard(float dt) {
    player.advance(dt, scene);
    std::vector<std::string> out;
    for (const AnimationEvent& event : player.take_events()) out.push_back(event.clip + "@" + std::to_string(event.at));
    return out;
  }
  std::size_t count_over(int frames) {
    std::size_t count = 0;
    for (int i = 0; i < frames; ++i) count += heard(kFrame).size();
    return count;
  }
};

std::string at(const std::string& clip, float moment) { return clip + "@" + std::to_string(moment); }

using Heard = std::vector<std::string>;

}  // namespace

TEST_CASE("an event fires when its clip passes its moment, once on every lap") {
  Stage stage;
  stage.play("Walk");
  const std::uint32_t listener = stage.on("Walk", kHalfway);
  CHECK(stage.heard(0.4f).empty());
  stage.player.advance(0.2f, stage.scene);
  const std::vector<AnimationEvent> events = stage.player.take_events();
  REQUIRE(events.size() == 1);
  CHECK(events[0].listener == listener);
  CHECK(events[0].object == stage.scene.handle(kHero));
  CHECK(events[0].clip == "Walk");
  CHECK(events[0].name.empty());
  CHECK(events[0].at == doctest::Approx(kHalfway));
  CHECK(stage.count_over(kFramesPerClip * 3) == 3u);
}

TEST_CASE("a loop that wraps round fires the moments past its end and after its start") {
  Stage stage;
  stage.play("Walk");
  stage.on("Walk", 0.95f);
  stage.on("Walk", 0.0f);
  CHECK(stage.heard(0.9f) == Heard{at("Walk", 0.0f)});  // its start, as it starts
  CHECK(stage.heard(0.2f) == Heard{at("Walk", 0.95f), at("Walk", 0.0f)});
  CHECK(stage.heard(0.2f).empty());
}

TEST_CASE("a large step fires every moment it skipped, in order") {
  Stage stage;
  stage.play("Walk");
  stage.on("Walk", kThreeQuarters);
  stage.on("Walk", kQuarter);
  CHECK(stage.heard(2.0f) ==
        Heard{at("Walk", kQuarter), at("Walk", kThreeQuarters), at("Walk", kQuarter), at("Walk", kThreeQuarters)});
}

TEST_CASE("two moments in one frame fire in the order the clip plays them") {
  Stage stage;
  stage.play("Walk");
  stage.on("Walk", 0.45f);
  stage.on("Walk", 0.4f);
  CHECK(stage.heard(0.3f).empty());
  CHECK(stage.heard(0.2f) == Heard{at("Walk", 0.4f), at("Walk", 0.45f)});
}

TEST_CASE("played backwards, moments fire from the end towards the start") {
  Stage stage;
  stage.play("Walk", -1.0f);
  stage.on("Walk", kQuarter);
  stage.on("Walk", kThreeQuarters);
  CHECK(stage.heard(kHalfway) == Heard{at("Walk", kThreeQuarters)});
  CHECK(stage.heard(kHalfway) == Heard{at("Walk", kQuarter)});
}

TEST_CASE("markers authored with a clip fire by their name") {
  Stage stage;
  stage.play("Walk");
  REQUIRE(stage.player.listen_marker(stage.scene, kHero, "footstep") != kNoAnimationListener);
  stage.player.advance(kClipSeconds - kFrame, stage.scene);
  const std::vector<AnimationEvent> events = stage.player.take_events();
  REQUIRE(events.size() == 2);
  CHECK(events[0].name == "footstep");
  CHECK(events[0].at == doctest::Approx(kQuarter));
  CHECK(events[1].at == doctest::Approx(kThreeQuarters));
}

TEST_CASE("a listener taken off hears nothing more") {
  Stage stage;
  stage.play("Walk");
  stage.player.unlisten(stage.on("Walk", kHalfway));
  CHECK(stage.count_over(kFramesPerClip * 2) == 0u);
  CHECK(stage.player.listen_at(stage.scene, kHero, "Dance", kHalfway) == kNoAnimationListener);
}

TEST_CASE("a character that follows the scene's clips hears those that pose it") {
  Stage stage;
  stage.on("Walk", kHalfway);
  CHECK(stage.count_over(kFramesPerClip * 2) == 2u);  // once a lap
  // A clip the scene stopped poses nothing, and fires nothing.
  REQUIRE(stage.player.stop("Walk"));
  CHECK(stage.count_over(kFramesPerClip * 2) == 0u);
}

TEST_CASE("an object no scene clip poses hears none of them") {
  Stage stage;
  stage.desc.nodes.resize(3);
  stage.desc.nodes[2].name = "Lamp";
  stage.scene = Scene::from_desc(stage.desc);
  stage.player.reset(stage.desc.animations, stage.scene);
  REQUIRE(stage.player.listen_at(stage.scene, 2, "Walk", kHalfway) != kNoAnimationListener);
  CHECK(stage.count_over(kFramesPerClip * 2) == 0u);
}

TEST_CASE("in a blend, each clip shown enough fires, the lightest do not; a mix fires when heavy enough") {
  Stage stage;
  AnimationGraphDefinition graph;
  graph.initial = "Move";
  graph.parameters = {{"speed", kBarely}};
  graph.states = {{"Move", "speed", {{0.0f, "Walk"}, {1.0f, "Run"}}}};
  std::string error;
  REQUIRE(stage.player.use_graph(stage.scene, kHero, graph, error));
  stage.on("Walk", 0.1f);
  stage.on("Run", 0.1f);
  stage.on("Wave", 0.1f);
  REQUIRE(stage.player.mix_on(stage.scene, kHero, "Wave", kLight, true, 1.0f));
  CHECK(stage.heard(0.2f) == Heard{at("Walk", 0.1f)});  // Run, a tenth of the blend, is silent
  REQUIRE(stage.player.set_parameter(stage.scene, kHero, "speed", kHeavy));
  REQUIRE(stage.player.mix_on(stage.scene, kHero, "Wave", kHeavy, true, 1.0f));
  CHECK(stage.heard(kClipSeconds) == Heard{at("Run", 0.1f), at("Walk", 0.1f), at("Wave", 0.1f)});
}

TEST_CASE("a marker two blended clips pass in one frame is heard once") {
  Stage stage;
  stage.desc.animations[1].markers = {{"footstep", kQuarter}, {"footstep", kThreeQuarters}};
  stage.scene = Scene::from_desc(stage.desc);
  stage.player.reset(stage.desc.animations, stage.scene);
  AnimationGraphDefinition graph;
  graph.initial = "Move";
  graph.parameters = {{"speed", kHalfway}};
  graph.states = {{"Move", "speed", {{0.0f, "Walk"}, {1.0f, "Run"}}}};
  std::string error;
  REQUIRE(stage.player.use_graph(stage.scene, kHero, graph, error));
  REQUIRE(stage.player.listen_marker(stage.scene, kHero, "footstep") != kNoAnimationListener);
  CHECK(stage.count_over(kFramesPerClip) == 2u);  // two steps a lap, not four
}

TEST_CASE("a clip a character fades from fires while it still shows enough") {
  Stage stage;
  stage.play("Walk");
  stage.on("Walk", kHalfway);
  stage.on("Run", kHalfway);
  CHECK(stage.heard(0.4f).empty());
  REQUIRE(stage.player.play_on(stage.scene, kHero, "Run", {true, 1.0f, kClipSeconds, true}));
  // A fifth into a second's fade, Walk still shows four fifths of it: it passes its middle.
  CHECK(stage.heard(0.2f) == Heard{at("Walk", kHalfway)});
}

TEST_CASE("a state transition fires the new state's moments from its start, and no more of the old one's") {
  Stage stage;
  AnimationGraphDefinition graph;
  graph.initial = "Move";
  graph.parameters = {{"attack", false}};
  graph.states = {{"Move", "", {{0.0f, "Walk"}}}, {"Strike", "", {{0.0f, "Attack"}}, false}};
  graph.transitions = {{"Move", "Strike", "attack", AnimationComparison::Equal, true, kQuarter}};
  std::string error;
  REQUIRE(stage.player.use_graph(stage.scene, kHero, graph, error));
  stage.on("Walk", kHalfway);
  stage.on("Attack", 0.0f);
  stage.on("Attack", 0.1f);
  CHECK(stage.heard(0.3f).empty());
  REQUIRE(stage.player.set_parameter(stage.scene, kHero, "attack", true));
  CHECK(stage.heard(0.3f) == Heard{at("Attack", 0.0f), at("Attack", 0.1f)});
  // Played once, it fires its last moment as it ends, and nothing while it holds there.
  stage.on("Attack", 1.0f);
  CHECK(stage.heard(kClipSeconds) == Heard{at("Attack", 1.0f)});
  CHECK(stage.heard(kClipSeconds).empty());
}

TEST_CASE("a spawned copy hears the scene's clips where its own offset poses it") {
  Stage stage;
  const std::vector<ObjectId> copy = stage.scene.clone(kHero);
  REQUIRE(copy.size() == 2);
  stage.scene.at(copy[0]).animation_offset = kHalfway;
  REQUIRE(stage.player.listen_at(stage.scene, copy[0], "Walk", kThreeQuarters) != kNoAnimationListener);
  CHECK(stage.heard(0.3f) == Heard{at("Walk", kThreeQuarters)});  // its parts are at 0.8 of the clip
  CHECK(stage.heard(0.6f).empty());
  CHECK(stage.heard(0.4f) == Heard{at("Walk", kThreeQuarters)});  // a lap on
}

TEST_CASE("a clip shown on both sides of a cross-fade is heard once") {
  Stage stage;
  AnimationGraphDefinition graph;
  graph.initial = "Move";
  graph.parameters = {{"stroll", false}};
  graph.states = {{"Move", "", {{0.0f, "Walk"}}}, {"Stroll", "", {{0.0f, "Walk"}}}};
  graph.transitions = {{"Move", "Stroll", "stroll", AnimationComparison::Equal, true, kClipSeconds}};
  std::string error;
  REQUIRE(stage.player.use_graph(stage.scene, kHero, graph, error));
  stage.on("Walk", 0.0f);
  CHECK(stage.heard(0.9f) == Heard{at("Walk", 0.0f)});
  REQUIRE(stage.player.set_parameter(stage.scene, kHero, "stroll", true));
  // The new state starts the walk again as the old one laps it: one moment, heard once.
  CHECK(stage.heard(0.2f) == Heard{at("Walk", 0.0f)});
}

TEST_CASE("a clip mixed over a character keeps its own moments of a shared name") {
  Stage stage;
  stage.desc.animations[3].markers = {{"footstep", 0.8f}};
  stage.scene = Scene::from_desc(stage.desc);
  stage.player.reset(stage.desc.animations, stage.scene);
  stage.play("Walk");
  REQUIRE(stage.player.mix_on(stage.scene, kHero, "Attack", kHeavy, true, 1.0f));
  REQUIRE(stage.player.listen_marker(stage.scene, kHero, "footstep") != kNoAnimationListener);
  CHECK(stage.heard(0.9f).size() == 3u);  // Walk's two and Attack's one
}
