// Feet that find the ground in a running game: real capsules on ramps and steps.

#include <doctest/doctest.h>

#include <cmath>
#include <memory>
#include <string>

#include "physics_game.hpp"

using namespace redgem;
using namespace redgem::test::physics_game;

namespace {

constexpr float kRampDegrees = 20.0f;
constexpr float kRiser = 0.2f;  // meters
constexpr const char* kPlant = "Scene.find('Body').animation.plant_feet";
constexpr const char* kLift = "Scene.find('Body').animation.lift_feet";
// Meters of each ankle (0.1 over its sole) over the ground a ray finds under it.
constexpr const char* kAnkles =
    "%w[LeftFoot RightFoot].map { |name| at = Scene.find(name).transform.position; "
    "hit = Physics.raycast(at + Vector3.up, Vector3.down, 5.0, ignore: [Scene.find('Body')]); at.y - hit[:point].y }";

void hang(SceneDesc& scene, int parent, NodeDesc child) {
  child.parent = parent;
  scene.nodes[parent].children.push_back(static_cast<int>(scene.nodes.size()));
  scene.nodes.push_back(std::move(child));
}

void add_leg(SceneDesc& scene, int hips, const std::string& side, float x) {
  hang(scene, hips, node(side + "Thigh", {x, -0.05f, 0}, Vec3::one(), {}));
  hang(scene, static_cast<int>(scene.nodes.size()) - 1, node(side + "Shin", {0, -0.4f, -0.03f}, Vec3::one(), {}));
  hang(scene, static_cast<int>(scene.nodes.size()) - 1, node(side + "Foot", {0, -0.35f, 0.03f}, Vec3::one(), {}));
}

// A body 1.8 m tall, its origin in its middle, over `ground`, with a model under it that has legs.
SceneDesc legs_scene(const NodeDesc& ground, const std::string& type, Vec3 at) {
  SceneDesc scene = scene_with({ground, node("Body", at, {0.6f, 1.8f, 0.6f}, moving(type))});
  const int body = static_cast<int>(scene.nodes.size()) - 1;
  // (The body is a scaled cube: its model is not.)
  hang(scene, body, node("Model", {0, 0, 0}, {1 / 0.6f, 1 / 1.8f, 1 / 0.6f}, {}));
  hang(scene, body + 1, node("Hips", {0, 0, 0}, Vec3::one(), {}));
  const int hips = body + 2;
  add_leg(scene, hips, "Left", -0.12f);
  add_leg(scene, hips, "Right", 0.12f);
  for (NodeDesc& each : scene.nodes) each.stable_id = each.name;
  return scene;
}

NodeDesc ramp() {
  NodeDesc ramp = node("Ramp", {0, 0, 0}, {6, 0.4f, 6}, solid());
  ramp.local.rotation = quat_from_euler_degrees({0, 0, kRampDegrees});
  return ramp;
}

NodeDesc step() { return node("Step", {1.0f, kRiser / 2, 0}, {2, kRiser, 4}, solid()); }

struct LegsGame {
  TempGame game{"{}"};
  SceneDesc scene;
  std::unique_ptr<Engine> engine;

  explicit LegsGame(const NodeDesc& ground, const std::string& type = "character", Vec3 at = {0, 1.6f, 0})
      : scene(legs_scene(ground, type, at)), engine(engine_for(game, scene)) {
    frames(*engine, kTwoSeconds);
  }
  std::string run(const std::string& code) { return ruby(*engine, code); }
  // How far the worst foot is from standing where it should.
  float worst() { return std::stof(run("(" + std::string(kAnkles) + ").map { |over| (over - 0.1).abs }.max")); }
};

}  // namespace

TEST_CASE("feet stand on a ramp and on a step once they are planted, and not before") {
  NodeDesc ground = step();
  SUBCASE("a ramp") { ground = ramp(); }
  SUBCASE("a step under one foot") {}
  LegsGame game(ground);
  CHECK(game.worst() > 0.03f);
  game.run(kPlant);
  frames(*game.engine, kOneSecond);
  CHECK(game.worst() < 0.015f);
  game.run(kLift);
  frames(*game.engine, kOneSecond);
  CHECK(game.worst() > 0.03f);
  CHECK(game.run("Scene.find('Body').animation.feet_planted?") == "false");
}

TEST_CASE("planted feet on flat ground stay where their clips have them") {
  LegsGame game(node("FarStep", {20, 0, 0}, Vec3::one(), solid()));
  const std::string bones = "$now = %w[Hips LeftFoot RightFoot].map { |name| Scene.find(name).transform.position }; ";
  game.run(bones + "$before = $now");
  game.run(kPlant);
  frames(*game.engine, kOneSecond);
  CHECK(game.run(bones + "$now.zip($before).all? { |now, before| (now - before).length < 0.002 }") == "true");
}

TEST_CASE("a copy and a checkpoint of a character with planted feet have its pose") {
  LegsGame game(ramp());
  const std::string hips = "Scene.find('Hips').capture_state.inspect";
  const std::string before = game.run(hips);
  game.run(kPlant);
  frames(*game.engine, kOneSecond);
  CHECK(game.run(hips) == before);
  game.run("$twin = Scene.spawn('Body', name: 'Twin', position: Vector3.new(0, 20, 0))");
  CHECK(
      game.run("h = $twin.animation.bone('Hips'); (h.transform.position - $twin.transform.position).length < 0.0001") ==
      "true");
}

TEST_CASE("a jump leaves the feet to the clips, and landing plants them again") {
  LegsGame game(step());
  game.run(kPlant);
  frames(*game.engine, kOneSecond);
  game.run("Scene.find('Body').character.jump(8)");
  frames(*game.engine, kOneSecond / 2);
  CHECK(game.run("a, b = %w[LeftFoot RightFoot].map { |n| Scene.find(n).transform.position.y }; (a - b).abs < 0.001") ==
        "true");
  frames(*game.engine, kTwoSeconds);
  CHECK(game.worst() < 0.015f);
}

TEST_CASE("a hand-made reach of a planted foot wins") {
  LegsGame game(step());
  game.run(kPlant);
  game.run("$to = Scene.find('LeftFoot').transform.position + Vector3.new(0, 0.3, -0.2)");
  game.run("Scene.find('Body').animation.reach($to, bone: 'LeftFoot')");
  frames(*game.engine, kOneSecond);
  CHECK(game.run("(Scene.find('LeftFoot').transform.position - $to).length < 0.01") == "true");
}

TEST_CASE("feet stay on the ramp a script moves a kinematic body up") {
  // (Its soles are on the ramp, whose top is 0.2 / cos 20 high at its middle.)
  const float slope = std::tan(degrees_to_radians(kRampDegrees));
  const float top = 0.2f / std::cos(degrees_to_radians(kRampDegrees));
  LegsGame game(ramp(), "kinematic", {0, 0.9f + top, 0});
  game.run(kPlant);
  frames(*game.engine, kOneSecond);
  REQUIRE(game.worst() < 0.015f);
  game.run("$up = Vector3.new(4, 4 * " + std::to_string(slope) + ", 0); Climber = Class.new(Behaviour) do\n" +
           "  def update(dt)\n    transform.position += $up * dt\n  end\nend\n" +
           "Scene.find('Body').add_component(Climber)");
  frames(*game.engine, 30);
  CHECK(game.worst() < 0.015f);
}

TEST_CASE("a foot inside another body stands on the ground under that") {
  LegsGame game(step(), "kinematic", {0, 0.9f, 0});
  game.run("Scene.spawn('Ground', name: 'Post', position: Vector3.new(0, 0.8, 0))");
  game.run(kPlant);
  frames(*game.engine, kOneSecond);
  CHECK(std::stof(game.run("Scene.find('RightFoot').transform.position.y")) ==
        doctest::Approx(kRiser + 0.1).epsilon(0.05));
}

TEST_CASE("feet planted from two objects of one character are planted once") {
  LegsGame game(ramp());
  game.run(kPlant);
  game.run("Scene.find('Model').animation.plant_feet");
  frames(*game.engine, kOneSecond);
  CHECK(game.worst() < 0.015f);
}

TEST_CASE("feet stay on a board that turns under them") {
  LegsGame game(node("Board", {0, 1, 0}, {8, 0.2f, 4}, moving("kinematic")), "character", {2, 2.2f, 0});
  game.run(kPlant);
  frames(*game.engine, kOneSecond);
  game.run(
      "Turner = Class.new(Behaviour) do\n  def fixed_update(dt)\n"
      "    transform.rotation = Vector3.new(0, 0, @angle = (@angle || 0) + 30 * dt)\n  end\nend\n"
      "Scene.find('Board').add_component(Turner)");
  frames(*game.engine, kOneSecond / 2);
  CHECK(game.worst() < 0.025f);
}

// What a script does to the board in each update: it is drawn a step before its body gets there.
void move_board(LegsGame& game, const std::string& code) {
  game.run("Mover = Class.new(Behaviour) do\n  def update(dt)\n    " + code +
           "\n  end\nend\nScene.find('Board').add_component(Mover)");
}

// The most meters an ankle is off where it belongs over the board's top, along the way that faces.
constexpr const char* kOffBoard =
    "board = Scene.find('Board').transform; %w[LeftFoot RightFoot].map { |name| "
    "((Scene.find(name).transform.position - board.position).dot(board.up) - 0.2).abs }.max";

NodeDesc board() { return node("Board", {0, 1, 0}, {8, 0.2f, 4}, moving("kinematic")); }

TEST_CASE("feet stand on a turning board where it is drawn") {
  LegsGame game(board(), "character", {2, 2.2f, 0});
  game.run(kPlant);
  frames(*game.engine, kOneSecond);
  move_board(game, "transform.rotation = Vector3.new(0, 0, @angle = (@angle || 0) + 60 * dt)");
  frames(*game.engine, kOneSecond / 4);
  CHECK(std::stof(game.run(kOffBoard)) < 0.02f);
}

TEST_CASE("feet stand on a sloped board that goes sideways where it is drawn") {
  NodeDesc sloped = board();
  sloped.local.rotation = quat_from_axis_angle({0, 0, 1}, degrees_to_radians(20));
  LegsGame game(sloped, "character", {0, 1.5f, 0});
  game.run(kPlant);
  frames(*game.engine, kOneSecond);
  CHECK(std::stof(game.run(kOffBoard)) < 0.02f);
  move_board(game, "transform.position += Vector3.new(6 * dt, 0, 0)");
  frames(*game.engine, kOneSecond / 4);
  CHECK(std::stof(game.run(kOffBoard)) < 0.02f);
}

TEST_CASE("ground sent far away takes no hips along") {
  LegsGame game(board(), "character", {2, 2.2f, 0});
  game.run(kPlant);
  frames(*game.engine, kOneSecond);
  move_board(game, "transform.position = Vector3.new(0, -20, 0)");
  frames(*game.engine, 1);
  CHECK(game.run("(Scene.find('Hips').transform.position - Scene.find('Body').transform.position).length < 0.1") ==
        "true");
}

TEST_CASE("a body put somewhere else, a little higher, has its feet and hips there at once") {
  LegsGame game(node("FarStep", {20, 0.15f, 0}, {4, 0.3f, 4}, solid()), "kinematic", {0, 0.9f, 0});
  game.run(kPlant);
  frames(*game.engine, kOneSecond);
  game.run("Scene.find('Body').transform.position = Vector3.new(20, 1.2, 0)");
  frames(*game.engine, 2);
  CHECK(game.run("(Scene.find('Hips').transform.position - Scene.find('Body').transform.position).length < 0.02") ==
        "true");
}

TEST_CASE("a foot over a face too steep to stand on is not put on what is under that") {
  // A ledge under the left foot, and under the right one a steep slab over a lower floor.
  LegsGame game(node("Ledge", {-1.95f, 0.15f, 0}, {4, 0.3f, 4}, solid()), "kinematic", {0, 1.2f, 0});
  game.run("Scene.spawn('Ledge', name: 'Slab', position: Vector3.new(0.12, 0.05, 0), rotation: Vector3.new(0, 0, 75))");
  game.run(kPlant);
  frames(*game.engine, kOneSecond);
  CHECK(std::stof(game.run("Scene.find('RightFoot').transform.position.y")) == doctest::Approx(0.4).epsilon(0.05));
}

TEST_CASE("any object over the legs lifts the feet, whichever planted them") {
  LegsGame game(ramp());
  game.run(kPlant);
  game.run("Scene.find('Model').animation.plant_feet");
  frames(*game.engine, kOneSecond);
  CHECK(game.run("Scene.find('Body').animation.feet_planted?") == "true");
  game.run(kLift);
  frames(*game.engine, kOneSecond);
  CHECK(game.run("Scene.find('Model').animation.feet_planted?") == "false");
  CHECK(game.worst() > 0.03f);
}

TEST_CASE("planting feet refuses what it cannot plant") {
  LegsGame game(step());
  const auto refused = [&](const std::string& with) { return error_of(*game.engine, std::string(kPlant) + with); };
  CHECK(refused("(bones: ['Hips'])").find("two bones") != std::string::npos);
  CHECK(refused("(bones: [])").find("a foot to plant") != std::string::npos);
  CHECK(refused("(step: 0)").find("step") != std::string::npos);
  CHECK(refused("(tilt: 120)").find("tilt") != std::string::npos);
  CHECK(refused("(layers: :nowhere)").find("nowhere") != std::string::npos);
}
