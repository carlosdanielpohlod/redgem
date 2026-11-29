// Prediction across two machines: a guest reaches the host through a network that holds what it
// carries 50 ms each way (100 ms there and back). The host moves the guest's character from the
// guest's input commands (NetworkSync authority: :host); the guest moves it at once anyway
// (PredictedCharacter), and puts it where the host says when the host's pose comes. Walking
// straight, the two agree and nothing is corrected; against a wall only the host has, the guest
// is corrected back to where the host stopped.

#include <doctest/doctest.h>

#include <cmath>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "integration/middleman.hpp"
#include "integration/physics_game.hpp"
#include "socket_rounds.hpp"

using namespace redgem;
using namespace redgem::test::physics_game;
using redgem::test::Middleman;

namespace {

constexpr int kOneWayRounds = 3;  // frames of 1/60 s: 50 ms each way
constexpr int kMaxRounds = 3000;
constexpr int kSettleRounds = 60;    // a second
constexpr int kWalkRounds = 90;      // a second and a half of walking
constexpr float kWallX = 3.0f;       // the wall only the host has, across the walk along x
constexpr float kSamePlace = 0.02f;  // meters
constexpr float kSpeed = 4.0f;       // meters a second

constexpr const char* kGame = R"({"title": "Prediction"})";

SceneDesc arena() {
  return scene_with({node("Hero", {0, 1, 0}, {0.8f, 2, 0.8f}, moving("character")),
                     node("Wall", {kWallX, 2, 0}, {1, 4, 8}, solid())});
}

// The same on both machines: the guest's hero, moved by the host and predicted by the guest.
constexpr const char* kHeroScript = R"(
  $command = { x: 0.0, z: 0.0 }
  $hero = Scene.find('Hero')
  $hero.add_component(NetworkSync, owner: 2, key: 'hero-2', authority: :host)
  $predicted = $hero.add_component(PredictedCharacter)
  $predicted.read_input { $command }
  $predicted.move { |command, _dt| { move: Vector3.new(command[:x], 0, command[:z]) * 4.0 } }
)";

struct Arena {
  SceneDesc scene;
  TempGame game;
  std::vector<std::unique_ptr<Engine>> machines;
  std::unique_ptr<Middleman> network;
  long rounds_played = 0;

  Arena() : scene(arena()), game(kGame) {
    Engine& host = add_machine();
    Engine& guest = add_machine();
    ruby(host, "Network.discovery_port = 47834");
    REQUIRE(ruby(host, "Network.host(port: 0, visible: false)") == "true");
    network = std::make_unique<Middleman>(static_cast<std::uint16_t>(std::stoi(ruby(host, "Network.port"))));
    REQUIRE(network->valid());
    network->delay(kOneWayRounds);
    REQUIRE(ruby(guest, "Network.join('127.0.0.1', port: " + std::to_string(network->port()) + ")") == "true");
    REQUIRE(until([&guest] { return guest.network().state() == net::NetworkSession::State::Online; }));
    for (auto& machine : machines) ruby(*machine, kHeroScript);
    rounds(kSettleRounds);
  }

  Engine& host() { return *machines[0]; }
  Engine& guest() { return *machines[1]; }

  Engine& add_machine() {
    EngineOptions options;
    options.game_dir = game.dir;
    options.fixed_step = true;
    options.scene = &scene;
    options.network_time = [this] { return rounds_played * static_cast<double>(config::kDefaultFixedDeltaSeconds); };
    options.save_file = game.dir / ("save" + std::to_string(machines.size()) + ".json");
    auto created = Engine::create(options);
    if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
    machines.push_back(std::move(std::get<std::unique_ptr<Engine>>(created)));
    return *machines.back();
  }

  void round() {
    ++rounds_played;
    network->pump();
    for (auto& machine : machines) machine->frame(config::kDefaultFixedDeltaSeconds);
    std::vector<net::Watched> watched = network->watched();
    for (auto& machine : machines) {
      const std::vector<net::Watched> theirs = machine->network().watched();
      watched.insert(watched.end(), theirs.begin(), theirs.end());
    }
    net::Socket::wait(watched, test::kSocketPatience);
  }

  void rounds(int count) {
    for (int i = 0; i < count; ++i) round();
  }

  template <typename Done>
  bool until(Done done) {
    for (int i = 0; i < kMaxRounds; ++i) {
      round();
      if (done()) return true;
    }
    return false;
  }

  // The guest's player walks this way for kWalkRounds, then stands, and the host's poses settle.
  void walk(float x, float z) {
    ruby(guest(), "$command = { x: " + std::to_string(x) + ", z: " + std::to_string(z) + " }");
    rounds(kWalkRounds);
    ruby(guest(), "$command = { x: 0.0, z: 0.0 }");
    rounds(kSettleRounds);
  }

  float hero(Engine& machine, const char* axis) {
    return number(machine, std::string("$hero.transform.position.") + axis);
  }
};

}  // namespace

TEST_CASE("the player's own character moves at once, and walking straight nothing is corrected") {
  Arena arena;
  const float start = arena.hero(arena.guest(), "z");
  ruby(arena.guest(), "$command = { x: 0.0, z: 1.0 }");
  arena.rounds(2);
  // (Two frames: the host has not even heard of the first command yet.)
  CHECK(arena.hero(arena.guest(), "z") > start);
  CHECK(arena.hero(arena.host(), "z") == doctest::Approx(start));
  arena.rounds(kWalkRounds);
  ruby(arena.guest(), "$command = { x: 0.0, z: 0.0 }");
  arena.rounds(kSettleRounds);
  CHECK(ruby(arena.guest(), "$predicted.corrections") == "0");
  CHECK(arena.hero(arena.host(), "z") > start + kSpeed);
  CHECK(std::fabs(arena.hero(arena.guest(), "z") - arena.hero(arena.host(), "z")) <= kSamePlace);
  CHECK(std::fabs(arena.hero(arena.guest(), "x") - arena.hero(arena.host(), "x")) <= kSamePlace);
}

TEST_CASE("a wall only the host has stops the character, and the player's machine is corrected to it") {
  Arena arena;
  ruby(arena.guest(), "Scene.find('Wall').destroy");
  arena.rounds(1);
  arena.walk(1.0f, 0.0f);
  CHECK(arena.hero(arena.host(), "x") < kWallX);
  CHECK(ruby(arena.guest(), "$predicted.corrections.positive?") == "true");
  CHECK(std::fabs(arena.hero(arena.guest(), "x") - arena.hero(arena.host(), "x")) <= kSamePlace);
  MESSAGE("PROBE: corrections " << ruby(arena.guest(), "$predicted.corrections") << ", snaps "
                                << ruby(arena.guest(), "$predicted.snaps") << ", host x "
                                << arena.hero(arena.host(), "x"));
}

TEST_CASE("the host moves the character without predicting it, and the owner's machine predicts it") {
  Arena arena;
  arena.walk(0.0f, -1.0f);
  CHECK(ruby(arena.host(), "$predicted.corrections") == "0");
  CHECK(ruby(arena.host(),
             "[$hero.get_component(NetworkSync).moves?, $hero.get_component(NetworkSync).predicted]"
             ".inspect") == "[true, nil]");
  CHECK(ruby(arena.guest(), "$hero.get_component(NetworkSync).predicted") == "true");
}

TEST_CASE("alone, the character moves from its player's input with no network in between") {
  const SceneDesc scene = arena();
  TempGame game(kGame);
  auto engine = engine_for(game, scene);
  ruby(*engine, kHeroScript);
  frames(*engine, kSettleRounds);
  const float start = number(*engine, "$hero.transform.position.z");
  ruby(*engine, "$command = { x: 0.0, z: 1.0 }");
  frames(*engine, kSettleRounds);
  CHECK(number(*engine, "$hero.transform.position.z") > start + kSpeed / 2);
  CHECK(ruby(*engine, "$predicted.corrections") == "0");
}
