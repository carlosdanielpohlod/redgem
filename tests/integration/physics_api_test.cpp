// The physics scripting API, played through Ruby in a headless game with a fixed step: collision
// layers from game.json and the `layer` property, queries, forces and switching body types.

#include <doctest/doctest.h>

#include <string>

#include "physics_game.hpp"
#include "test_support.hpp"

using namespace redgem;
using namespace redgem::test::physics_game;

TEST_CASE("a bullet on its layer flies through a pickup and stops at the wall behind it") {
  const TempGame game(kShooterGame);
  const SceneDesc scene =
      scene_with({node("Bullet", {0, 1, 0}, {0.2f, 0.2f, 0.2f}, moving("dynamic", "bullet")),
                  node("Pickup", {4, 1, 0}, {1, 1, 1}, solid("pickup")), node("Wall", {10, 1, 0}, {1, 4, 4}, solid())});
  auto engine = engine_for(game, scene);
  ruby(*engine, R"(
    $bullet = Scene.find('Bullet').rigidbody
    $bullet.gravity_scale = 0
    $bullet.velocity = Vector3.new(20, 0, 0)
  )");
  frames(*engine, kOneSecond);
  const float x = number(*engine, "Scene.find('Bullet').transform.position.x");
  CHECK(x > 4.5f);
  CHECK(x < 9.5f);
  CHECK(ruby(*engine, "$bullet.layer.inspect") == ":bullet");
}

TEST_CASE("Ruby reads and changes layers by name, and is told the names there are") {
  const TempGame game(kShooterGame);
  const SceneDesc scene = scene_with({node("Crate", {0, 1, 0}, {1, 1, 1}, moving("dynamic"))});
  auto engine = engine_for(game, scene);
  CHECK(ruby(*engine, "Physics.layers.inspect") == "[:default, :player, :enemy, :bullet, :pickup]");
  CHECK(ruby(*engine, "Scene.find('Crate').rigidbody.layer.inspect") == ":default");
  ruby(*engine, "Scene.find('Crate').rigidbody.layer = :enemy");
  CHECK(ruby(*engine, "Scene.find('Crate').rigidbody.layer.inspect") == ":enemy");
  const std::string refused = error_of(*engine, "Scene.find('Crate').rigidbody.layer = :ghost");
  CHECK(refused.find("no physics layer 'ghost'") != std::string::npos);
  CHECK(refused.find("default, player, enemy, bullet, pickup") != std::string::npos);
}

TEST_CASE("an object on a layer the game does not have goes on the default one, with a warning") {
  const TempGame game(kShooterGame);
  const SceneDesc scene = scene_with({node("Crate", {0, 1, 0}, {1, 1, 1}, moving("dynamic", "ghost"))});
  const test::LogCapture log;
  auto engine = engine_for(game, scene);
  CHECK(log.contains("object 'Crate': no physics layer 'ghost'"));
  CHECK(ruby(*engine, "Scene.find('Crate').rigidbody.layer.inspect") == ":default");
}

TEST_CASE("an overlap finds the objects inside it, on the layers asked for, but not those ignored") {
  const TempGame game(kShooterGame);
  const SceneDesc scene = scene_with({node("EnemyA", {2, 1, 0}, {1, 1, 1}, moving("kinematic", "enemy")),
                                      node("EnemyB", {-2, 1, 1}, {1, 1, 1}, moving("kinematic", "enemy")),
                                      node("Pickup", {0, 1, 2}, {1, 1, 1}, solid("pickup")),
                                      node("FarEnemy", {20, 1, 0}, {1, 1, 1}, moving("kinematic", "enemy"))});
  auto engine = engine_for(game, scene);
  ruby(*engine, "def names(hits) = hits.map { |hit| hit[:object].name }");
  CHECK(ruby(*engine, "names(Physics.overlap_sphere(Vector3.new(0, 1, 0), 3.0, layers: :enemy)).sort.inspect") ==
        R"(["EnemyA", "EnemyB"])");
  CHECK(ruby(*engine, "names(Physics.overlap_box([0, 1, 0], [6, 1, 6], layers: [:enemy, :pickup])).sort.inspect") ==
        R"(["EnemyA", "EnemyB", "Pickup"])");
  CHECK(ruby(*engine, "names(Physics.overlap_capsule([0, 1, 0], 3.0, 6.0, ignore: [Scene.find('Ground')])).size") ==
        "3");
  const std::string first = "Physics.overlap_sphere([0, 1, 0], 3.0, layers: :enemy).first";
  CHECK(number(*engine, first + "[:distance]") == doctest::Approx(1.5f).epsilon(0.05));
  CHECK(number(*engine, first + "[:normal].x") == doctest::Approx(-1.0f).epsilon(0.01));
}

TEST_CASE("Physics.raycast keeps its one ignored object, and takes layers and lists to ignore") {
  const TempGame game(kShooterGame);
  const SceneDesc scene = scene_with({node("Pickup", {0, 4, 0}, {1, 1, 1}, solid("pickup")),
                                      node("Enemy", {0, 2, 0}, {1, 1, 1}, moving("kinematic", "enemy"))});
  auto engine = engine_for(game, scene);
  ruby(*engine, "$from = Vector3.new(0, 10, 0)");
  CHECK(ruby(*engine, "Physics.raycast($from, Vector3.down)[:object].name") == "Pickup");
  CHECK(ruby(*engine, "Physics.raycast($from, Vector3.down, 20.0, Scene.find('Pickup'))[:object].name") == "Enemy");
  CHECK(ruby(*engine, "Physics.raycast($from, Vector3.down, layers: [:default])[:object].name") == "Ground");
  CHECK(ruby(*engine,
             "Physics.raycast($from, Vector3.down, ignore: [Scene.find('Pickup'), Scene.find('Enemy')])"
             "[:object].name") == "Ground");
}

TEST_CASE("a script that scales a solid object gives it colliders of its new size, its children's too") {
  const TempGame game(kShooterGame);
  NodeDesc pebble = node("Pebble", {3, 0, 0}, {1, 1, 1}, solid());  // 3 m aside, under the rock
  NodeDesc rock = node("Rock", {0, 4, 0}, {1, 1, 1}, solid("pickup"));
  constexpr int kRockNode = 2;  // after the camera and the ground
  pebble.parent = kRockNode;
  rock.children = {kRockNode + 1};
  const SceneDesc scene = scene_with({rock, pebble});
  auto engine = engine_for(game, scene);
  ruby(*engine, "$from = Vector3.new(0, 10, 0)");
  CHECK(number(*engine, "Physics.raycast($from, Vector3.down)[:distance]") == doctest::Approx(5.5f));
  ruby(*engine, "Scene.find('Rock').transform.scale = Vector3.new(4, 4, 4)");  // its top now 6 m up
  CHECK(number(*engine, "Physics.raycast($from, Vector3.down)[:distance]") == doctest::Approx(4.0f));
  // On the layer it had: a ray on the pickup layer alone meets it.
  CHECK(ruby(*engine, "Physics.raycast($from, Vector3.down, layers: [:pickup])[:object].name") == "Rock");
  // The pebble, 12 m aside and 4 m across now, is met where it is.
  CHECK(ruby(*engine, "Physics.raycast(Vector3.new(12, 10, 0), Vector3.down)[:object].name") == "Pebble");
}

TEST_CASE("a scaled dynamic body keeps its mass, gravity scale and motion") {
  const TempGame game(kShooterGame);
  PropertyMap crate = moving("dynamic");
  crate["mass"] = 2.0;
  const SceneDesc scene = scene_with({node("Crate", {0, 3, 0}, {1, 1, 1}, crate)});
  auto engine = engine_for(game, scene);
  ruby(*engine, R"(
    $crate = Scene.find('Crate')
    $crate.rigidbody.mass = 7
    $crate.rigidbody.gravity_scale = 0
    $crate.rigidbody.velocity = Vector3.new(3, 0, 0)
    $crate.rigidbody.angular_velocity = Vector3.new(0, 90, 0)
    $crate.transform.scale = Vector3.new(2, 2, 2)
  )");
  CHECK(number(*engine, "$crate.rigidbody.mass") == doctest::Approx(7.0f));
  CHECK(number(*engine, "$crate.rigidbody.gravity_scale") == doctest::Approx(0.0f));
  CHECK(number(*engine, "$crate.rigidbody.velocity.x") == doctest::Approx(3.0f).epsilon(0.01));
  CHECK(number(*engine, "$crate.rigidbody.angular_velocity.y") == doctest::Approx(90.0f).epsilon(0.01));
}

TEST_CASE("raycast_all and casts answer nearest first") {
  const TempGame game(kShooterGame);
  const SceneDesc scene = scene_with({node("Pickup", {0, 4, 0}, {1, 1, 1}, solid("pickup")),
                                      node("Enemy", {0, 2, 0}, {1, 1, 1}, moving("kinematic", "enemy"))});
  auto engine = engine_for(game, scene);
  CHECK(ruby(*engine, "Physics.raycast_all([0, 10, 0], Vector3.down, 20.0).map { |h| h[:object].name }.inspect") ==
        R"(["Pickup", "Enemy", "Ground"])");
  CHECK(number(*engine, "Physics.sphere_cast([0, 10, 0], [0, 0, 0], 0.5)[:distance]") ==
        doctest::Approx(5.0f).epsilon(0.05));
  CHECK(ruby(*engine, "Physics.box_cast([0, 10, 0], [0, 0, 0], [1, 1, 1], layers: :enemy)[:object].name") == "Enemy");
  CHECK(ruby(*engine, "Physics.capsule_cast([0, 10, 0], [0, 6, 0], 0.5, 2.0).inspect") == "nil");
  CHECK(error_of(*engine, "Physics.capsule_cast([0, 10, 0], [0, 0, 0], 1.0, 1.0)").find("a capsule's height") !=
        std::string::npos);
  CHECK(error_of(*engine, "Physics.sphere_cast([0, 10, 0], [0, 0, 0], 0)").find("a sphere's radius") !=
        std::string::npos);
}

TEST_CASE("a force added every fixed_update accelerates a body") {
  const TempGame game(kShooterGame);
  PropertyMap crate = moving("dynamic");
  crate["mass"] = 2.0;
  const SceneDesc scene = scene_with({node("Crate", {0, 3, 0}, {1, 1, 1}, crate)});
  auto engine = engine_for(game, scene);
  ruby(*engine, R"(
    class Rocket < Behaviour
      def start = rigidbody.gravity_scale = 0
      def fixed_update(_dt) = rigidbody.add_force(Vector3.new(10, 0, 0))
    end
    Scene.find('Crate').add_component(Rocket)
  )");
  frames(*engine, kOneSecond + 1);  // the behaviour starts on the first frame
  CHECK(number(*engine, "Scene.find('Crate').rigidbody.velocity.x") == doctest::Approx(5.0f).epsilon(0.05));
  CHECK(number(*engine, "Scene.find('Crate').rigidbody.mass") == doctest::Approx(2.0f));
  ruby(*engine, "Scene.find('Crate').rigidbody.angular_velocity = Vector3.new(0, 90, 0)");
  CHECK(number(*engine, "Scene.find('Crate').rigidbody.angular_velocity.y") == doctest::Approx(90.0f).epsilon(0.01));
}

TEST_CASE("a body switched to kinematic is moved by scripts, and falls once dynamic again") {
  const TempGame game(kShooterGame);
  const SceneDesc scene = scene_with({node("Crate", {0, 3, 0}, {1, 1, 1}, moving("dynamic"))});
  auto engine = engine_for(game, scene);
  ruby(*engine, "$crate = Scene.find('Crate'); $crate.rigidbody.kinematic = true");
  CHECK(ruby(*engine, "$crate.rigidbody.kinematic?") == "true");
  frames(*engine, kOneSecond);
  CHECK(number(*engine, "$crate.transform.position.y") == doctest::Approx(3.0f).epsilon(0.01));
  ruby(*engine, "$crate.transform.position = Vector3.new(2, 5, 0)");
  frames(*engine, 1);
  CHECK(number(*engine, "$crate.transform.position.y") == doctest::Approx(5.0f).epsilon(0.01));
  ruby(*engine, "$crate.rigidbody.dynamic = true");
  CHECK(ruby(*engine, "$crate.rigidbody.dynamic?") == "true");
  frames(*engine, kTwoSeconds);
  CHECK(number(*engine, "$crate.transform.position.y") == doctest::Approx(0.5f).epsilon(0.05));
}

TEST_CASE("a sleeping body hangs in the air until a script wakes it") {
  const TempGame game(kShooterGame);
  const SceneDesc scene = scene_with({node("Crate", {0, 3, 0}, {1, 1, 1}, moving("dynamic"))});
  auto engine = engine_for(game, scene);
  ruby(*engine, "$body = Scene.find('Crate').rigidbody; $body.sleep");
  frames(*engine, kOneSecond);
  CHECK(ruby(*engine, "$body.sleeping?") == "true");
  CHECK(number(*engine, "Scene.find('Crate').transform.position.y") == doctest::Approx(3.0f).epsilon(0.01));
  ruby(*engine, "$body.wake");
  frames(*engine, kTwoSeconds);
  CHECK(number(*engine, "Scene.find('Crate').transform.position.y") == doctest::Approx(0.5f).epsilon(0.05));
}

TEST_CASE("Ruby crouches a character under a slab, is refused standing there, and stands once out") {
  const TempGame game(kShooterGame);
  const SceneDesc scene = scene_with({node("Hero", {0, 1, 0}, {0.8f, 2, 0.8f}, moving("character")),
                                      node("Slab", {3.5f, 1.4f, 0}, {3, 0.2f, 4}, solid())});
  auto engine = engine_for(game, scene);
  frames(*engine, kOneSecond);
  ruby(*engine, "$hero = Scene.find('Hero').character");
  CHECK(ruby(*engine, "$hero.resize(height: 1.0, radius: 0.4)") == "true");
  CHECK(ruby(*engine, "$hero.resize(height: 1.0, radius: 0.4)") == "false");  // already that size
  ruby(*engine, "$hero.move(Vector3.new(3.5, 0, 0))");
  frames(*engine, kOneSecond);
  CHECK(number(*engine, "Scene.find('Hero').transform.position.x") > 2.0f);
  CHECK(ruby(*engine, "$hero.resize(height: 2.0, radius: 0.4)") == "false");
  frames(*engine, kOneSecond);
  CHECK(number(*engine, "Scene.find('Hero').transform.position.x") > 5.4f);
  CHECK(ruby(*engine, "$hero.resize(height: 2.0, radius: 0.4)") == "true");
  CHECK(number(*engine, "Scene.find('Hero').transform.position.y") == doctest::Approx(1.0f).epsilon(0.05));
}

TEST_CASE("Ruby is told what a character's capsule cannot be") {
  const TempGame game(kShooterGame);
  const SceneDesc scene = scene_with({node("Hero", {0, 1, 0}, {0.8f, 2, 0.8f}, moving("character"))});
  auto engine = engine_for(game, scene);
  const std::string thin = error_of(*engine, "Scene.find('Hero').character.resize(height: 1.0, radius: 0)");
  CHECK(thin.find("radius must be more than 0") != std::string::npos);
  const std::string squat = error_of(*engine, "Scene.find('Hero').character.resize(height: 0.5, radius: 0.4)");
  CHECK(squat.find("height must be at least 0.8") != std::string::npos);
}
