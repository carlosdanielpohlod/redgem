// Bones turned by a look or a reach in a running game: what copies, checkpoints and the physics
// see of them is the pose behind the turn.

#include <doctest/doctest.h>

#include <memory>
#include <string>
#include <vector>

#include "physics_game.hpp"

using namespace redgem;
using namespace redgem::test::physics_game;

namespace {

constexpr int kEased = 30;  // frames: more than a look's or a reach's easing
constexpr const char* kReach =
    "Scene.find('Body').animation.reach(Vector3.new(0.3, 2.2, -0.4), bone: 'Hand', rotation: Vector3.new(0, 90, 0))";
constexpr const char* kLetGo = "Scene.find('Body').animation.let_go(bone: 'Hand')";
// The hand's forward in the world, as its pose has it: straight ahead.
constexpr const char* kHandAhead = "(Scene.find('Hand').transform.forward - Vector3.forward).length < 0.01";

// A character with one arm that hangs, a cup in its hand, and a crate that rests on the ground.
SceneDesc arm_scene() {
  const Vec3 size = Vec3::one();
  SceneDesc scene =
      scene_with({node("Crate", {10, 0.5f, 0}, size, moving("dynamic")), node("Body", {0, 1, 0}, size, {}),
                  node("Shoulder", {0, 1.5f, 0}, size, {}), node("Elbow", {0, -0.3f, 0.05f}, size, {}),
                  node("Hand", {0, -0.3f, -0.05f}, size, {}), node("Cup", {0, -0.1f, 0}, size, {})});
  const int cup = static_cast<int>(scene.nodes.size()) - 1;
  const int body = cup - 4;
  for (int bone = body + 1; bone <= cup; ++bone) {
    scene.nodes[bone].parent = bone - 1;
    scene.nodes[bone - 1].children.push_back(bone);
  }
  for (NodeDesc& each : scene.nodes) each.stable_id = each.name;  // (as a saved scene has: checkpoints need it)
  return scene;
}

struct ArmGame {
  TempGame game{"{}"};
  SceneDesc scene = arm_scene();
  std::unique_ptr<Engine> engine = engine_for(game, scene);

  std::string run(const std::string& code) { return ruby(*engine, code); }
  void play(int count) { frames(*engine, count); }
};

}  // namespace

TEST_CASE("a copy of a character that reaches starts in its pose, and the first one goes on reaching") {
  ArmGame game;
  const std::string hangs =
      "(hand.transform.position - body.transform.position - Vector3.new(0, 0.9, 0)).length < 0.01";
  game.run(kReach);
  game.play(kEased);
  game.run("$twin = Scene.spawn('Body', name: 'Twin', position: Vector3.new(5, 1, 0))");
  CHECK(game.run("body = $twin; hand = body.animation.bone('Hand'); " + hangs) == "true");
  game.play(1);
  CHECK(game.run("body = $twin; hand = body.animation.bone('Hand'); " + hangs) == "true");
  CHECK(
      game.run("(Scene.find('Body').animation.bone('Hand').transform.position - Vector3.new(0.3, 2.2, -0.4)).length < "
               "0.01") == "true");
}

TEST_CASE("a copy of a hand that reaches, or of what it holds, is made where that is seen") {
  ArmGame game;
  game.run(kReach);
  game.play(kEased);
  for (const std::string held : {"Hand", "Cup"}) {
    game.run("$held = Scene.find('" + held + "'); $copy = Scene.spawn('" + held + "', name: 'Copy')");
    CHECK(game.run("($copy.transform.position - $held.transform.position).length < 0.001") == "true");
    CHECK(game.run("($copy.transform.forward - $held.transform.forward).length < 0.001") == "true");
  }
  CHECK(game.run(kHandAhead) == "false");  // (the hand is turned, so the copies are)
}

TEST_CASE("copying, saving and asking where a limb is drawn leave its bones as they are") {
  ArmGame game;
  game.run(kReach);
  game.play(kEased);
  const std::string bones =
      "%w[Shoulder Elbow Hand].map { |name| t = Scene.find(name).transform; [t.position, t.forward].inspect }.join";
  const std::string before = game.run(bones);
  game.run(
      "Scene.spawn('Body', name: 'Twin'); Scene.find('Hand').capture_state; "
      "Scene.find('Hand').transform.render_position");
  CHECK(game.run(bones) == before);
}

TEST_CASE("a checkpoint keeps the pose of a hand that reaches, and puts it back as its pose") {
  ArmGame game;
  game.run("$before = Scene.find('Hand').capture_state");
  game.run(kReach);
  game.play(kEased);
  game.run("$during = Scene.find('Hand').capture_state");
  SUBCASE("restored while it reaches") { game.run("Scene.find('Hand').restore_state($before)"); }
  SUBCASE("taken while it reaches") {
    game.run(kLetGo);
    game.play(kEased);
    game.run("Scene.find('Hand').restore_state($during)");
  }
  game.run(kLetGo);
  game.play(kEased);
  CHECK(game.run(kHandAhead) == "true");
}

TEST_CASE("a body the physics turns looks at its target and does not drift off it") {
  ArmGame game;
  game.run("$crate = Scene.find('Crate')");
  game.run("$crate.animation.look_at(Vector3.new(14, 0.5, -4), bone: $crate)");
  for (int i = 0; i < 4; ++i) {
    game.play(kEased);
    CHECK(game.run("$crate.transform.forward.dot(Vector3.new(1, 0, -1).normalized) > 0.999") == "true");
  }
}
