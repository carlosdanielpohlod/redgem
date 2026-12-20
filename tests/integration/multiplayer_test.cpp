#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <functional>
#include <initializer_list>
#include <string>
#include <tuple>
#include <utility>

#include <mruby.h>
#include <mruby/string.h>

#include "app/engine.hpp"
#include "core/config.hpp"
#include "core/log.hpp"
#include "net/network_session.hpp"
#include "integration/swordsman.hpp"
#include "net/rooms/relay_server.hpp"
#include "socket_rounds.hpp"
#include "test_support.hpp"
#include "temp_dirs.hpp"

using namespace redgem;
using redgem::test::fixture;

namespace {

constexpr int kMaxRounds = 3000;    // of one frame on every machine (see Lan::round)
constexpr int kSettleRounds = 90;   // frames for a watched object to close in
constexpr float kBallStart = 3.0f;  // where the ball's template sits, along x
constexpr float kNear = 0.05f;      // meters: "the same place" across machines
constexpr std::size_t kManyTexts = 64;
constexpr float kFarAlong = 40.0f;  // where a hero is moved to, along x
// A change of level: how long the host waits for the slowest machine (Network.level_timeout), and
// what a machine late within it or past it stays out of the game's frames.
constexpr const char* kLevelTimeout = "1.0";
constexpr int kTimeoutFrames = 60;  // (a second of fixed steps)
constexpr int kWithinTimeoutFrames = kTimeoutFrames / 2;
constexpr int kPastTimeoutFrames = kTimeoutFrames * 3;
constexpr float kWhereTheGuestLeftIt = 2.9f;  // meters along x, give or take
constexpr int kQuarterSecondRounds = 15;      // frames
constexpr int kOneSecondRounds = 60;          // frames of a fixed step at the default tick
constexpr int kFasterSendHz = 30;             // poses a second: more than the default 20
constexpr int kPosesLostOnTheWay = 3;         // the ones still on their way at the end, and the first
constexpr float kNudge = 0.01f;               // meters the host moves the platform each frame
constexpr float kMostOfTheWayToFive = 4.5f;   // from 3, where the ball starts
constexpr float kShownBehind = 0.25f;         // seconds a watched swordsman is shown behind his owner
constexpr float kFewFrames = 4.0f * config::kDefaultFixedDeltaSeconds;  // what a pose takes on its way, and more
constexpr float kSomeMix = 0.05f;
constexpr float kTeleportDistance = 5.0f;  // meters the host believes a pose moves an object at most
constexpr int kPastAWholePose = 180;       // frames: three seconds, past the two between whole poses  // meters of the
                                           // sword's move that only a mixed clip makes

// A camera, a platform the host moves, a ball to spawn copies of, and a swordsman (swordsman.hpp).
SceneDesc small_scene() {
  SceneDesc desc;
  NodeDesc camera;
  camera.name = "Camera";
  camera.camera = CameraDesc{};
  NodeDesc platform;
  platform.name = "Platform";
  NodeDesc ball;
  ball.name = "Ball";
  ball.local.position = {kBallStart, 0.0f, 0.0f};
  desc.nodes = {camera, platform, ball};
  test::add_swordsman(desc);
  return desc;
}

std::string ruby(Engine& engine, const std::string& code) {
  const RubyResult result = engine.scripts().eval(code, "test.rb");
  REQUIRE_MESSAGE(result.ok, result.error);
  mrb_state* mrb = engine.scripts().vm().state();
  return RSTRING_PTR(mrb_obj_as_string(mrb, result.value));
}

// Machines running the same game, each with its own engine and save file.
struct Lan {
  SceneDesc scene = small_scene();
  std::filesystem::path dir = redgem::test::temp_root() / "redgem-multiplayer-test";
  std::vector<std::unique_ptr<Engine>> machines;
  // With this, machines play the fixture game's own level from its files (which a restart loads
  // again) instead of the small scene above.
  bool level_from_files = false;
  // A relay the machines may meet on, kept going with them.
  std::unique_ptr<net::RelayServer> relay;
  // The real time as the machines' networks read it (set before they start). Unless a test says
  // otherwise, a round's frame of it: the seconds the network counts (a join that gets no answer,
  // a place held for a machine that dropped) are the rounds', however fast the computer plays them.
  Stopwatch::Reading network_time = [this] {
    return rounds_played * static_cast<double>(config::kDefaultFixedDeltaSeconds);
  };
  long rounds_played = 0;

  Lan() { std::filesystem::remove_all(dir); }
  ~Lan() {
    machines.clear();
    std::filesystem::remove_all(dir);
  }

  Engine& add_machine() {
    EngineOptions options;
    options.game_dir = fixture("games/sandbox");
    options.fixed_step = true;
    if (!level_from_files) options.scene = &scene;
    options.network_time = network_time;
    options.save_file = dir / ("save" + std::to_string(machines.size()) + ".json");
    auto created = Engine::create(options);
    if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
    machines.push_back(std::move(std::get<std::unique_ptr<Engine>>(created)));
    Engine& machine = *machines.back();
    // Every machine keeps a log of what its network told it.
    ruby(machine, R"(
      Network.allow_spawn('Ball', 'Crate')
      Network.discovery_port = 47832  # the tests' own: a game open on this machine does not answer on it
      $log = []
      Network.on_connect { $log << :connected }
      Network.on_fail { $log << :failed }
      Network.on_disconnect { $log << :disconnected }
      Network.on_join { |peer| $log << [:joined, peer] }
      Network.on_leave { |peer| $log << [:left, peer] }
    )");
    return machine;
  }

  // A frame of every machine (and a poll of the relay), then a wait for what they sent to arrive.
  void round() { rounds_without(nullptr, 1); }

  void rounds(int count) {
    for (int i = 0; i < count; ++i) round();
  }

  // Rounds in which `stalled` (when there is one) plays no frame: its network is not read, as if it
  // were busy loading.
  void rounds_without(const Engine* stalled, int count) {
    for (int i = 0; i < count; ++i) {
      ++rounds_played;
      if (relay) relay->poll(config::kDefaultFixedDeltaSeconds);
      for (auto& machine : machines) {
        if (machine.get() != stalled) machine->frame(config::kDefaultFixedDeltaSeconds);
      }
      wait_for_sockets(stalled);
    }
  }

  // Until one of the sockets of the machines that play (and the relay's) is ready.
  void wait_for_sockets(const Engine* stalled) const {
    std::vector<net::Watched> watched = relay ? relay->watched() : std::vector<net::Watched>{};
    for (const auto& machine : machines) {
      if (machine.get() == stalled) continue;  // (what waits for it would end every wait at once)
      const std::vector<net::Watched> theirs = machine->network().watched();
      watched.insert(watched.end(), theirs.begin(), theirs.end());
    }
    test::wait_for_sockets({watched});
  }

  bool until(const std::function<bool()>& done) {
    for (int i = 0; i < kMaxRounds; ++i) {
      round();
      if (done()) return true;
    }
    return false;
  }

  // A host and a guest in the same game.
  std::pair<Engine*, Engine*> host_and_guest() {
    Engine& host = add_machine();
    Engine& guest = add_machine();
    REQUIRE(ruby(host, "Network.host(port: 0)") == "true");
    join(guest, host);
    return {&host, &guest};
  }

  void join(Engine& guest, Engine& host) {
    REQUIRE(ruby(guest, "Network.join('127.0.0.1', port: " + ruby(host, "Network.port") + ")") == "true");
    REQUIRE(until([&guest] { return guest.network().state() == net::NetworkSession::State::Online; }));
    round();  // the host hears of it
  }
};

float x_of(Engine& engine, const std::string& ruby_object) {
  return std::stof(ruby(engine, ruby_object + ".transform.position.x"));
}

// Where a machine's swordsman is in his own clip, and where his sword is.
float clip_time(Engine& engine) { return std::stof(ruby(engine, "$hero.animation.time")); }
float sword_x(Engine& engine) { return std::stof(ruby(engine, "$hero.children.first.transform.local_position.x")); }
std::string clip_of(Engine& engine) { return ruby(engine, "$hero.animation.clip.inspect"); }

// Every one of `machines` gives its swordsman a NetworkSync with these settings.
void sync_swordsman(std::initializer_list<Engine*> machines, const std::string& settings = "") {
  for (Engine* machine : machines) {
    ruby(*machine, "$hero = Scene.find('Swordsman'); $hero.add_component(NetworkSync" + settings + ")");
  }
}

}  // namespace

TEST_CASE("one machine hosts, another joins, and both scripts are told") {
  Lan lan;
  Engine* host = nullptr;
  Engine* guest = nullptr;
  std::tie(host, guest) = lan.host_and_guest();
  CHECK(ruby(*host, "[Network.online?, Network.host?, Network.id, Network.peers].inspect") == "[true, true, 1, [2]]");
  CHECK(ruby(*guest, "[Network.online?, Network.host?, Network.id, Network.peers].inspect") == "[true, false, 2, [1]]");
  CHECK(ruby(*host, "$log.inspect") == "[:connected, [:joined, 2]]");
  CHECK(ruby(*guest, "$log.inspect") == "[:connected]");
  CHECK(ruby(*guest, "Network.port") == ruby(*host, "Network.port"));
}

TEST_CASE("scripts send each other named messages carrying Ruby values") {
  Lan lan;
  Engine* host = nullptr;
  Engine* guest = nullptr;
  std::tie(host, guest) = lan.host_and_guest();
  ruby(*host, "$got = []; Network.on(:hit) { |data, from| $got << [data, from] }");
  ruby(*guest, "$got = []; Network.on(:hit) { |data, from| $got << [data, from] }");
  // (The host's scripts use these keys, which is what makes them symbols when they arrive.)
  ruby(*host, "$keys_in_use = %i[damage at tags crit note power]");
  CHECK(ruby(*guest,
             "Network.emit(:hit, { damage: 3, at: Vector3.new(1, 2, 3), tags: [:fire, 'big'], crit: true, "
             "note: nil, power: 0.5 })") == "true");
  REQUIRE(lan.until([&] { return ruby(*host, "$got.size") == "1"; }));
  CHECK(ruby(*host,
             "data, from = $got.first; [from, data[:damage], data[:at].class, data[:at].y, data[:tags], "
             "data[:crit], data[:note], data[:power]].inspect") ==
        "[2, 3, Vector3, 2.0, [\"fire\", \"big\"], true, nil, 0.5]");

  // To one machine, by id or as :host; plain values travel too.
  CHECK(ruby(*host, "Network.emit(:hit, 'for you', to: 2)") == "true");
  CHECK(ruby(*guest, "Network.emit(:hit, 7, to: :host)") == "true");
  REQUIRE(lan.until([&] { return ruby(*host, "$got.size") == "2" && ruby(*guest, "$got.size") == "1"; }));
  CHECK(ruby(*guest, "$got.inspect") == "[[\"for you\", 1]]");
  CHECK(ruby(*host, "$got.last.inspect") == "[7, 2]");

  // What cannot travel is refused where it is sent, and nobody to send to is a plain false.
  CHECK_FALSE(host->scripts().eval("Network.emit(:hit, Scene.find('Ball'))", "bad.rb").ok);
  CHECK_FALSE(host->scripts().eval("Network.emit(:hit, Float::NAN)", "bad.rb").ok);
  CHECK(ruby(*host, "Network.emit(:hit, 1, to: 9)") == "false");
}

// A player hosting is held to what a dedicated server holds its players to.
TEST_CASE("a machine that floods a game a player hosts is let go") {
  Lan lan;
  lan.network_time = [] { return 0.0; };  // (as below: only the burst counts)
  Engine* host = nullptr;
  Engine* guest = nullptr;
  std::tie(host, guest) = lan.host_and_guest();
  ruby(*guest, "64.times { Network.emit(:big, 'x' * 65_536) }");  // more bytes at once than any game sends
  REQUIRE(lan.until([guest = guest] { return guest->network().state() == net::NetworkSession::State::Offline; }));
  CHECK(ruby(*guest, "$log.inspect") == "[:connected, :disconnected]");
  REQUIRE(lan.until([host = host] { return ruby(*host, "Network.peers.inspect") == "[]"; }));
}

TEST_CASE("a machine that floods a game a player hosts with tiny messages is let go") {
  Lan lan;
  // Time stands still for the networks: what a slow machine takes to pass the messages on earns
  // the guest nothing back, so the burst alone is what it may send.
  lan.network_time = [] { return 0.0; };
  Engine* host = nullptr;
  Engine* guest = nullptr;
  std::tie(host, guest) = lan.host_and_guest();
  lan.rounds(kSettleRounds);  // (the guest says it has the game's level)
  // Few bytes, far more messages at once than poses of dozens of objects make.
  ruby(*host, "$got = 0; Network.on(:t) { $got += 1 }");
  ruby(*guest, "20_000.times { Network.emit(:t) }");
  REQUIRE(lan.until([guest = guest] { return guest->network().state() == net::NetworkSession::State::Offline; }));
  CHECK(ruby(*host, "Network.peers.inspect") == "[]");
  // Every message within the burst was heard (its hello took one, and its word that it has the
  // game's level another); the one past it, which let the guest go, was not.
  constexpr int kJoinMessages = 2;
  CHECK(ruby(*host, "$got") == std::to_string(static_cast<int>(net::kServedBurstMessages) - kJoinMessages));
}

// A host loading a level stands still while its guests go on: what they sent meanwhile arrives at
// once, and is no flood.
TEST_CASE("a guest that goes on at a game's pace while the host stands still is not let go") {
  constexpr int kStallFrames = 360;      // six seconds of the guest's frames while the host stands still
  constexpr int kAfterFrames = 120;      // and two more with both playing
  constexpr int kMessagesPerFrame = 60;  // 3600 a second: poses of dozens of objects
  Lan lan;
  double clock = 0.0;
  lan.network_time = [&clock] { return clock; };
  Engine* host = nullptr;
  Engine* guest = nullptr;
  std::tie(host, guest) = lan.host_and_guest();
  ruby(*host, "$got = 0; Network.on(:t) { $got += 1 }");
  const std::string talk = std::to_string(kMessagesPerFrame) + ".times { Network.emit(:t) }";
  const auto guest_frame = [&] {
    clock += config::kDefaultFixedDeltaSeconds;
    ruby(*guest, talk);
    guest->frame(config::kDefaultFixedDeltaSeconds);
  };
  for (int i = 0; i < kStallFrames; ++i) guest_frame();
  // Both play on until the host heard all that was sent while it stood still (how fast that comes
  // is the machine's), and some more. Each frame waits, a frame's time at most, for the host to have
  // something to read: while the connection holds what it carries back for its own timers (one that
  // lost some sends it again a fifth of a real second later), the frames go no faster than the
  // game's pace, so the held messages never pile up into what looks like a flood. Nothing is timed.
  const auto both_frame = [&] {
    guest_frame();
    test::wait_for_sessions({&host->network()}, {}, config::kDefaultFixedDeltaSeconds);
    host->frame(config::kDefaultFixedDeltaSeconds);
  };
  const auto heard_the_stall = [&] { return std::stoi(ruby(*host, "$got")) >= kStallFrames * kMessagesPerFrame; };
  for (int i = 0; i < kMaxRounds && !heard_the_stall(); ++i) both_frame();
  for (int i = 0; i < kAfterFrames; ++i) both_frame();
  CHECK(heard_the_stall());
  CHECK(guest->network().state() == net::NetworkSession::State::Online);
}

TEST_CASE("a hash key no script here ever used arrives as a text, and makes no new symbol") {
  Lan lan;
  Engine* host = nullptr;
  Engine* guest = nullptr;
  std::tie(host, guest) = lan.host_and_guest();
  ruby(*host, "$got = nil; Network.on(:hit) { |data, _from| $got = data; $damage = data[:damage] }");
  CHECK(ruby(*guest, "Network.emit(:hit, { damage: 3, 'key_only_the_sender_made_up' => 4 })") == "true");
  REQUIRE(lan.until([&] { return ruby(*host, "$got.nil?") == "false"; }));
  CHECK(ruby(*host, "$damage") == "3");
  CHECK(ruby(*host, "$got.keys.map { |key| key.class.to_s }.sort.inspect") == "[\"String\", \"Symbol\"]");
  CHECK(ruby(*host, "$got.keys.find { |key| key.is_a?(String) }") == "key_only_the_sender_made_up");
}

TEST_CASE("a message's name is shown in the log with nothing in it that fakes a line") {
  Lan lan;
  Engine* host = nullptr;
  Engine* guest = nullptr;
  std::tie(host, guest) = lan.host_and_guest();
  ruby(*host, "Network.on(\"odd\\n[error] fake\") { raise 'broken handler' }");
  std::vector<std::string> lines;
  const log::Sink before = log::set_sink([&lines](log::Level, const std::string& line) { lines.push_back(line); });
  net::NetworkEvent event;
  event.peer = 2;
  event.name = "odd\n[error] fake";
  host->scripts().dispatch(event);
  log::set_sink(before);
  REQUIRE(lines.size() == 1);
  CHECK(lines.front().find("odd?[error] fake") != std::string::npos);
  CHECK(lines.front().find("odd\n") == std::string::npos);
}

namespace {

// An allocator that has nothing left to give (and still takes back what it is handed).
void* no_memory_left(mrb_state* mrb, void* block, std::size_t size, void* userdata) {
  if (size == 0) return mrb_default_allocf(mrb, block, size, userdata);
  return nullptr;
}

}  // namespace

TEST_CASE("no memory for what a message carries loses the message, not the game") {
  Lan lan;
  Engine& machine = lan.add_machine();
  mrb_state* mrb = machine.scripts().vm().state();
  net::NetworkEvent event;
  event.peer = 2;
  event.name = std::string(net::kMaxNameBytes, 'n');  // (too long to fit inside a Ruby string's own header)
  event.data = std::vector<std::string>(kManyTexts, std::string(net::kMaxNameBytes, 't'));
  const int errors_before = machine.scripts().error_count();
  const mrb_allocf real = mrb->allocf;
  mrb->allocf = no_memory_left;
  machine.scripts().dispatch(event);  // (outside the protected call, this ended the program)
  mrb->allocf = real;
  CHECK(machine.scripts().error_count() == errors_before + 1);
  CHECK(ruby(machine, "1 + 1") == "2");
}

TEST_CASE("a handler that fails is reported and the game goes on") {
  Lan lan;
  Engine* host = nullptr;
  Engine* guest = nullptr;
  std::tie(host, guest) = lan.host_and_guest();
  ruby(*host, "$seen = 0; Network.on(:boom) { raise 'broken handler' }; Network.on(:fine) { $seen += 1 }");
  const int errors_before = host->scripts().error_count();
  ruby(*guest, "Network.emit(:boom); Network.emit(:fine)");
  REQUIRE(lan.until([&] { return ruby(*host, "$seen") == "1"; }));
  CHECK(host->scripts().error_count() == errors_before + 1);
  CHECK(ruby(*host, "Network.online?") == "true");
}

TEST_CASE("an object with a NetworkSync is moved by its owner and follows on the other machines") {
  Lan lan;
  Engine* host = nullptr;
  Engine* guest = nullptr;
  std::tie(host, guest) = lan.host_and_guest();
  // The level's own platform: the host's to move, by default.
  for (Engine* machine : {host, guest}) {
    ruby(*machine, "$platform = Scene.find('Platform'); $sync = $platform.add_component(NetworkSync)");
  }
  lan.round();
  CHECK(ruby(*host, "[$sync.mine?, $sync.owner, $sync.key].inspect") == "[true, 1, \"Platform\"]");
  CHECK(ruby(*guest, "$sync.mine?") == "false");

  ruby(*host,
       "$platform.transform.position = Vector3.new(2, 1, 0); $platform.transform.rotation = Vector3.new(0, 90, 0)");
  lan.rounds(kSettleRounds);
  CHECK(x_of(*guest, "$platform") == doctest::Approx(2.0f).epsilon(kNear));
  CHECK(std::stof(ruby(*guest, "$platform.transform.rotation.y")) == doctest::Approx(90.0f).epsilon(kNear));
  // Far behind, it jumps instead of sliding across the level.
  ruby(*host, "$platform.transform.position = Vector3.new(80, 1, 0)");
  REQUIRE(lan.until([&] { return x_of(*guest, "$platform") > 79.0f; }));
  // The watcher cannot move it: it is pulled back to where its owner has it.
  ruby(*guest, "$platform.transform.position = Vector3.new(78, 1, 0)");
  lan.rounds(kSettleRounds);
  CHECK(x_of(*guest, "$platform") == doctest::Approx(80.0f).epsilon(kNear));
  CHECK(x_of(*host, "$platform") == doctest::Approx(80.0f));
}

namespace {

// How many poses of the platform the guest hears in a second of the host moving it, each machine's
// NetworkSync given `settings`.
int poses_heard_in_a_second(const std::string& settings) {
  Lan lan;
  Engine* host = nullptr;
  Engine* guest = nullptr;
  std::tie(host, guest) = lan.host_and_guest();
  for (Engine* machine : {host, guest}) {
    ruby(*machine, "$platform = Scene.find('Platform'); $sync = $platform.add_component(NetworkSync" + settings + ")");
  }
  ruby(*guest,
       "$heard = 0; class << $sync; alias_method :__counted_receive, :__receive; "
       "def __receive(*pose); $heard += 1; __counted_receive(*pose); end; end");
  lan.round();
  for (int round = 0; round < kOneSecondRounds; ++round) {
    ruby(*host, "$platform.transform.position = Vector3.new(" + std::to_string(round * kNudge) + ", 1, 0)");
    lan.round();
  }
  return std::stoi(ruby(*guest, "$heard"));
}

}  // namespace

TEST_CASE("an owner sends Network.send_hz poses a second, or what its NetworkSync's send_hz says") {
  const int by_default = poses_heard_in_a_second("");
  CHECK(by_default <= config::kDefaultSendHz);
  CHECK(by_default >= config::kDefaultSendHz - kPosesLostOnTheWay);
  const int faster = poses_heard_in_a_second(", send_hz: " + std::to_string(kFasterSendHz));
  CHECK(faster <= kFasterSendHz);
  CHECK(faster >= kFasterSendHz - kPosesLostOnTheWay);
}

TEST_CASE("a watched object is shown the delay it asks for behind its owner, or closes in at once without one") {
  Lan lan;
  Engine* host = nullptr;
  Engine* guest = nullptr;
  std::tie(host, guest) = lan.host_and_guest();
  ruby(*host, "$platform = Scene.find('Platform'); $platform.add_component(NetworkSync)");
  ruby(*host, "$ball = Scene.find('Ball'); $ball.add_component(NetworkSync, key: 'ball')");
  ruby(*guest, "$platform = Scene.find('Platform'); $platform.add_component(NetworkSync, delay: 0.5)");
  ruby(*guest, "$ball = Scene.find('Ball'); $ball.add_component(NetworkSync, key: 'ball', interpolate: false)");
  lan.rounds(kSettleRounds);

  ruby(*host, "$platform.transform.position = Vector3.new(2, 0, 0); $ball.transform.position = Vector3.new(5, 0, 0)");
  lan.rounds(kQuarterSecondRounds);
  CHECK(x_of(*guest, "$platform") == doctest::Approx(0.0f).epsilon(kNear));  // half a second behind
  CHECK(x_of(*guest, "$ball") > kMostOfTheWayToFive);                        // on its way already
  lan.rounds(kSettleRounds);
  CHECK(x_of(*guest, "$platform") == doctest::Approx(2.0f).epsilon(kNear));
  CHECK(x_of(*guest, "$ball") == doctest::Approx(5.0f).epsilon(kNear));
}

TEST_CASE("an object handed back to a machine that watched it before is shown from what it hears now") {
  Lan lan;
  Engine* host = nullptr;
  Engine* guest = nullptr;
  std::tie(host, guest) = lan.host_and_guest();
  for (Engine* machine : {host, guest}) {
    ruby(*machine, "$platform = Scene.find('Platform'); $sync = $platform.add_component(NetworkSync)");
  }
  lan.rounds(kSettleRounds);  // the guest watched the host's platform, at 0
  for (Engine* machine : {host, guest}) ruby(*machine, "$sync.assign(owner: 2)");
  ruby(*guest, "$platform.transform.position = Vector3.new(3, 0, 0)");
  lan.rounds(kSettleRounds);
  // The host takes it back, and moves it on from where the guest left it.
  for (Engine* machine : {host, guest}) ruby(*machine, "$sync.assign(owner: 1)");
  ruby(*host, "$platform.transform.position = Vector3.new(4, 0, 0)");
  float lowest = kFarAlong;
  for (int round = 0; round < kSettleRounds; ++round) {
    lan.round();
    lowest = std::min(lowest, x_of(*guest, "$platform"));
  }
  CHECK(lowest >= kWhereTheGuestLeftIt);  // never back where the host had it before
  CHECK(x_of(*guest, "$platform") == doctest::Approx(4.0f).epsilon(kNear));
}

TEST_CASE("a second NetworkSync under a key another object goes by is refused, and the first keeps it") {
  Lan lan;
  Engine& machine = lan.add_machine();
  const std::string holder = "Network.instance_variable_get(:@synced)['shared'].equal?($first)";
  // (Hosting: the objects are this machine's to send, frame after frame.)
  REQUIRE(ruby(machine, "Network.host(port: 0)") == "true");
  ruby(machine, "$first = Scene.find('Platform').add_component(NetworkSync, key: 'shared')");
  lan.round();
  const int errors_before = machine.scripts().error_count();
  ruby(machine, "$second = Scene.find('Ball').add_component(NetworkSync, key: 'shared')");
  lan.rounds(kSettleRounds);
  // Its start raised, and that is the only error: it is disabled, and never updated.
  CHECK(machine.scripts().error_count() == errors_before + 1);
  CHECK(ruby(machine, holder) == "true");
  // Handing an object over to a key that is taken raises, and changes nothing.
  ruby(machine, "$ball = Scene.find('Ball').add_component(NetworkSync, key: 'ball')");
  lan.round();
  CHECK(ruby(machine, "begin; $ball.assign(owner: 2, key: 'shared'); rescue ArgumentError => e; e.message; end")
            .find("is \"Platform\"'s already") != std::string::npos);
  CHECK(ruby(machine, "[$ball.key, $ball.owner].inspect") == "[\"ball\", 1]");
  CHECK(ruby(machine, holder) == "true");
  // Once the first object is gone, its key is free.
  ruby(machine, "Scene.find('Platform').destroy");
  lan.round();
  CHECK(ruby(machine, "$ball.assign(owner: 1, key: 'shared'); $ball.key") == "shared");
}

TEST_CASE("Network.spawn creates an object on every machine, for late joiners too, until its owner leaves") {
  Lan lan;
  Engine* host = nullptr;
  Engine* guest = nullptr;
  std::tie(host, guest) = lan.host_and_guest();
  ruby(*guest, "$mine = Network.spawn('Ball', position: Vector3.new(5, 0, 0))");
  REQUIRE(lan.until([&] { return ruby(*host, "Scene.objects.count { |o| o.name == 'Ball' }") == "2"; }));
  ruby(*host,
       "$theirs = Scene.objects.select { |o| o.name == 'Ball' }.last; $sync = $theirs.get_component(NetworkSync)");
  lan.round();
  CHECK(ruby(*host, "[$sync.owner, $sync.mine?]") == "[2, false]");
  CHECK(ruby(*guest, "$mine.get_component(NetworkSync).mine?") == "true");
  CHECK(x_of(*host, "$theirs") == doctest::Approx(5.0f));

  ruby(*guest, "$mine.transform.position = Vector3.new(7, 0, 0)");
  lan.rounds(kSettleRounds);
  CHECK(x_of(*host, "$theirs") == doctest::Approx(7.0f).epsilon(kNear));

  // A third machine arrives later and finds the ball where it is now.
  Engine& late = lan.add_machine();
  lan.join(late, *host);
  REQUIRE(lan.until([&] { return ruby(late, "Scene.objects.count { |o| o.name == 'Ball' }") == "2"; }));
  ruby(late, "$theirs = Scene.objects.select { |o| o.name == 'Ball' }.last");
  CHECK(x_of(late, "$theirs") == doctest::Approx(7.0f).epsilon(kNear));
  CHECK(ruby(late, "Network.peers.sort.inspect") == "[1, 2]");
  CHECK(ruby(*guest, "$log.last.inspect") == "[:joined, 3]");

  // Its owner leaves: the ball goes with them, everywhere else.
  ruby(*guest, "Network.leave");
  REQUIRE(
      lan.until([&] { return ruby(*host, "$theirs.alive?") == "false" && ruby(late, "$theirs.alive?") == "false"; }));
  CHECK(ruby(*host, "$log.last.inspect") == "[:left, 2]");
  CHECK(ruby(late, "$log.last.inspect") == "[:left, 2]");
  // On the machine that left it is still there, and still its own.
  CHECK(ruby(*guest, "[$mine.alive?, $mine.get_component(NetworkSync).mine?, Network.online?, $log.last].inspect") ==
        "[true, true, false, :disconnected]");
}

TEST_CASE("when the host leaves the game is over for everyone, and what the others owned leaves them") {
  Lan lan;
  Engine* host = nullptr;
  Engine* guest = nullptr;
  std::tie(host, guest) = lan.host_and_guest();
  ruby(*host, "$ball = Network.spawn('Ball')");
  REQUIRE(lan.until([&] { return ruby(*guest, "Scene.objects.count { |o| o.name == 'Ball' }") == "2"; }));
  ruby(*guest, "$theirs = Scene.objects.select { |o| o.name == 'Ball' }.last");
  ruby(*host, "Network.leave");
  REQUIRE(lan.until([&] { return ruby(*guest, "Network.online?") == "false"; }));
  lan.round();
  CHECK(ruby(*guest, "[$log.last, $theirs.alive?].inspect") == "[:disconnected, false]");
  CHECK(ruby(*guest, "Network.emit(:anyone)") == "false");
}

TEST_CASE("a game hosted directly lets as many machines from one address wait to join as it says") {
  Lan lan;
  Engine& machine = lan.add_machine();
  // (What scripts are told is the engine's own numbers.)
  CHECK(ruby(machine, "[Network::WAITING_PER_ADDRESS, Network::MOST_WAITING_PER_ADDRESS].inspect") ==
        "[" + std::to_string(net::kDefaultWaitingPerAddress) + ", " + std::to_string(net::kMaxWaitingLinks) + "]");
  CHECK(ruby(machine, "Network.host(port: 0, waiting_per_address: 32)") == "true");
  ruby(machine, "$ended = 0; Network.on_disconnect { $ended += 1 }");
  for (const char* wrong : {"0", "33"}) {
    CAPTURE(wrong);
    const std::string host = std::string("Network.host(port: 0, waiting_per_address: ") + wrong + ")";
    const RubyResult refused = machine.scripts().eval(host, "host.rb");
    CHECK_FALSE(refused.ok);
    CHECK(refused.error.find("waiting_per_address") != std::string::npos);
  }
  // A number it does not take is refused before anything else: the game hosted goes on.
  CHECK(ruby(machine, "[Network.host?, $ended].inspect") == "[true, 0]");
}

TEST_CASE("joining where nobody hosts fails after a moment, and a taken port cannot be hosted on") {
  Lan lan;
  Engine& host = lan.add_machine();
  Engine& other = lan.add_machine();
  REQUIRE(ruby(host, "Network.host(port: 0)") == "true");
  const std::string port = ruby(host, "Network.port");
  CHECK(ruby(other, "Network.host(port: " + port + ")") == "false");
  ruby(host, "Network.leave");
  ruby(other, "Network.join('127.0.0.1', port: " + port + ")");
  REQUIRE(lan.until([&] { return ruby(other, "Network.connecting?") == "false"; }));
  CHECK(ruby(other, "[Network.online?, $log.last].inspect") == "[false, :failed]");
  CHECK_FALSE(other.scripts().eval("Network.host(port: 70000)", "bad.rb").ok);
}

TEST_CASE("handlers end with the level; the connection does not") {
  Lan lan;
  Engine* host = nullptr;
  Engine* guest = nullptr;
  std::tie(host, guest) = lan.host_and_guest();
  ruby(*host, "$got = 0; Network.on(:ping) { $got += 1 }; Game.load_scene('level2')");
  REQUIRE(lan.until([&] { return ruby(*host, "Network.changing_level?") == "false"; }));
  ruby(*guest, "Network.emit(:ping)");
  lan.rounds(kSettleRounds);
  CHECK(ruby(*host, "[$got, Network.online?, Network.peers].inspect") == "[0, true, [2]]");
}

TEST_CASE("a machine only spawns for others what this game spawns, and only for the one asking") {
  Lan lan;
  Engine* host = nullptr;
  Engine* guest = nullptr;
  std::tie(host, guest) = lan.host_and_guest();
  const auto balls_on_host = [&] { return ruby(*host, "Scene.objects.count { |o| o.name == 'Ball' }"); };
  // The engine's own message names are not for games to send ...
  CHECK_FALSE(guest->scripts().eval("Network.emit('$spawn', [])", "bad.rb").ok);
  // ... and a guest that sends them anyway gets nowhere: an object for someone else, a template
  // the game never spawns, a list only the host may send, something that is not a record at all.
  ruby(*guest, "Network.__deliver(Network::SPAWN, ['Ball#2.1', 'Ball', 1, nil, nil, 'owner'], :all)");
  ruby(*guest, "Network.__deliver(Network::SPAWN, ['Platform#2.2', 'Platform', 2, nil, nil, 'owner'], :all)");
  ruby(*guest, "Network.__deliver(Network::SPAWNED, [['Ball#2.3', 'Ball', 2, nil, nil, 'owner']], :all)");
  ruby(*guest, "Network.__deliver(Network::SPAWN, 'nonsense', :all)");
  ruby(*guest, "Network.__deliver(Network::SPAWN, ['Ball#2.4', 'Ball', 2, 'here', nil, 'owner'], :all)");
  ruby(*guest, "Network.__deliver(Network::SYNC, 'nonsense', :all)");
  // ... or a template the game does spawn, in a level that has none.
  ruby(*guest, "Network.__deliver(Network::SPAWN, ['Crate#2.6', 'Crate', 2, nil, nil, 'owner'], :all)");
  ruby(*guest, "Network.emit(:done)");
  ruby(*host, "$done = false; Network.on(:done) { $done = true }");
  REQUIRE(lan.until([&] { return ruby(*host, "$done") == "true"; }));
  CHECK(balls_on_host() == "1");
  CHECK(ruby(*host, "Scene.objects.count { |o| o.name == 'Platform' }") == "1");
  CHECK(ruby(*host, "Scene.find('Crate').nil?") == "true");
  CHECK(host->scripts().error_count() == 0);
  // What it may ask for: its own ball.
  ruby(*guest, "Network.__deliver(Network::SPAWN, ['Ball#2.5', 'Ball', 2, [1, 0, 0], nil, 'owner'], :all)");
  REQUIRE(lan.until([&] { return balls_on_host() == "2"; }));
}

namespace {

// Has `sender` say something to everyone and waits until `receiver` has heard all it said before.
void heard_out(Lan& lan, Engine& sender, Engine& receiver) {
  ruby(receiver, "$done = false; Network.on(:done) { $done = true }");
  ruby(sender, "Network.emit(:done)");
  REQUIRE(lan.until([&receiver] { return ruby(receiver, "$done") == "true"; }));
}

}  // namespace

TEST_CASE("a spawned object's key is its maker's to give: nobody takes the key something else goes by") {
  Lan lan;
  Engine* host = nullptr;
  Engine* guest = nullptr;
  std::tie(host, guest) = lan.host_and_guest();
  const auto balls_on_host = [&] { return ruby(*host, "Scene.objects.count { |o| o.name == 'Ball' }"); };
  // The guest's hero, kept in the same place everywhere under a key of the game's choosing.
  for (Engine* machine : {host, guest}) {
    ruby(*machine, "$hero = Scene.find('Platform'); $hero.add_component(NetworkSync, owner: 2, key: 'hero-1')");
  }
  lan.round();
  // A guest asks for objects of its own under that key, under keys the host will give later,
  // under keys written as no machine writes them, and somewhere no object can be.
  for (const char* key :
       {"hero-1", "Ball#1.1", "Ball#1.2", "Ball#3.1", "Crate#2.1", "Ball#2.01", "Ball#2.-1", "Ball"}) {
    ruby(*guest, std::string("Network.__deliver(Network::SPAWN, ['") + key + "', 'Ball', 2, nil, nil, 'owner'], :all)");
  }
  ruby(*guest, "Network.__deliver(Network::SPAWN, ['Ball#2.1', 'Ball', 2, [1.0e12, 0, 0], nil, 'owner'], :all)");
  heard_out(lan, *guest, *host);
  lan.round();
  CHECK(balls_on_host() == "1");
  // The hero still is what goes by its key: where the guest moves it, the host sees it go.
  ruby(*guest, "$hero.transform.position = Vector3.new(" + std::to_string(kFarAlong) + ", 0, 0)");
  lan.rounds(kSettleRounds);
  CHECK(x_of(*host, "$hero") == doctest::Approx(kFarAlong).epsilon(kNear));
  // Its own key works, once: saying it again makes no second object.
  ruby(*guest, "2.times { Network.__deliver(Network::SPAWN, ['Ball#2.1', 'Ball', 2, nil, nil, 'owner'], :all) }");
  heard_out(lan, *guest, *host);
  CHECK(balls_on_host() == "2");
  // And the host's next ball gets the key the guest was after.
  ruby(*host, "$ball = Network.spawn('Ball')");
  CHECK(ruby(*host, "$ball.get_component(NetworkSync).key") == "Ball#1.1");
  CHECK(balls_on_host() == "3");
  CHECK(host->scripts().error_count() == 0);
}

namespace {

// The copies of the ball's template a machine has.
std::string balls_spawned_on(Engine& machine) {
  return ruby(machine, "Scene.objects.count { |o| o.name == 'Ball' } - 1");
}

}  // namespace

TEST_CASE("a machine has only so many spawned objects, by its own count as by everyone else's") {
  Lan lan;
  Engine* host = nullptr;
  Engine* guest = nullptr;
  std::tie(host, guest) = lan.host_and_guest();
  const std::string most = ruby(*guest, "Network::MAX_SPAWNS_PER_PEER");
  ruby(*guest, "$made = Array.new(Network::MAX_SPAWNS_PER_PEER + 1) { Network.spawn('Ball') }");
  // One too many: nothing was made for it, here or on the host.
  CHECK(ruby(*guest, "[$made.compact.size, $made.last.nil?].inspect") == "[" + most + ", true]");
  heard_out(lan, *guest, *host);
  CHECK(balls_spawned_on(*guest) == most);
  CHECK(balls_spawned_on(*host) == most);
  // A guest that does not count is counted by the others.
  ruby(*guest, "Network.__deliver(Network::SPAWN, ['Ball#2.999', 'Ball', 2, nil, nil, 'owner'], :all)");
  heard_out(lan, *guest, *host);
  CHECK(balls_spawned_on(*host) == most);
  CHECK(host->scripts().error_count() + guest->scripts().error_count() == 0);
}

TEST_CASE("a game has only so many spawned objects, whoever they are for") {
  Lan lan;
  Engine& host = lan.add_machine();
  REQUIRE(ruby(host, "Network.host(port: 0)") == "true");
  ruby(host, R"(
    owners = 1..(Network::MAX_SPAWNS / Network::MAX_SPAWNS_PER_PEER)
    $made = owners.flat_map { |owner| Array.new(Network::MAX_SPAWNS_PER_PEER) { Network.spawn('Ball', owner: owner) } }
    $one_more = Network.spawn('Ball', owner: owners.last + 1)
  )");
  CHECK(ruby(host, "[$made.compact.size == Network::MAX_SPAWNS, $one_more.nil?].inspect") == "[true, true]");
  CHECK(balls_spawned_on(host) == ruby(host, "Network::MAX_SPAWNS"));
  CHECK(host.scripts().error_count() == 0);
}

TEST_CASE("a spawned object its owner destroys is gone on every machine, and its place is free again") {
  Lan lan;
  Engine* host = nullptr;
  Engine* guest = nullptr;
  std::tie(host, guest) = lan.host_and_guest();
  Engine& third = lan.add_machine();
  lan.join(third, *host);
  ruby(*guest, "$mine = Network.spawn('Ball')");
  const auto balls_everywhere = [&](const std::string& count) {
    return balls_spawned_on(*host) == count && balls_spawned_on(third) == count;
  };
  REQUIRE(lan.until([&] { return balls_everywhere("1"); }));

  ruby(*guest, "$mine.destroy");
  CHECK(lan.until([&] { return balls_everywhere("0"); }));
  CHECK(balls_spawned_on(*guest) == "0");

  // A machine that only watches the object cannot take it from the others by destroying its copy.
  ruby(*guest, "$mine = Network.spawn('Ball')");
  REQUIRE(lan.until([&] { return balls_everywhere("1"); }));
  ruby(*host, "Scene.objects.select { |o| o.name == 'Ball' }.last.destroy");
  lan.rounds(kSettleRounds);
  CHECK(balls_spawned_on(third) == "1");
  CHECK(ruby(*guest, "$mine.alive?") == "true");
}

TEST_CASE("a spawned object destroyed before its NetworkSync started is forgotten all the same") {
  Lan lan;
  Engine& solo = lan.add_machine();
  // Spawned and destroyed inside one update: its NetworkSync would only have started on the next frame.
  ruby(solo, R"(
    class SpawnAndDrop < Behaviour
      def update(_dt) = @done ||= Network.spawn('Ball').destroy.nil?
    end
    Scene.find('Platform').add_component(SpawnAndDrop)
  )");
  lan.rounds(2);
  CHECK(ruby(solo, "Network.instance_variable_get(:@spawned).size") == "0");  // its place is free again
}

TEST_CASE("an object that goes by a spawned object's key does not take it along when it is destroyed") {
  Lan lan;
  Engine& host = lan.add_machine();
  REQUIRE(ruby(host, "Network.host(port: 0)") == "true");
  ruby(host, "$ball = Network.spawn('Ball'); $key = $ball.get_component(NetworkSync).key");
  ruby(host, "Scene.find('Platform').add_component(NetworkSync, key: $key)");
  lan.round();
  ruby(host, "Scene.find('Platform').destroy");
  lan.round();
  // The ball is still one of the game's spawned objects: whoever joins now is shown it.
  Engine& guest = lan.add_machine();
  lan.join(guest, host);
  REQUIRE(lan.until([&guest] { return balls_spawned_on(guest) == "1"; }));
}

TEST_CASE("a host spawns only for machines in the game, and what it says in the wrong shape is ignored") {
  Lan lan;
  Engine* host = nullptr;
  Engine* guest = nullptr;
  std::tie(host, guest) = lan.host_and_guest();
  const auto balls_on_guest = [&] { return ruby(*guest, "Scene.objects.count { |o| o.name == 'Ball' }"); };
  ruby(*guest, "$platform = Scene.find('Platform'); $platform.add_component(NetworkSync)");
  lan.round();
  // An object for a machine that is not there, and lists and places that are not what they should be.
  ruby(*host, "Network.__deliver(Network::SPAWN, ['Ball#1.1', 'Ball', 9, nil, nil, 'owner'], :all)");
  ruby(*host, "Network.__deliver(Network::SPAWNED, 'nonsense', :all)");
  ruby(*host, "Network.__deliver(Network::SPAWNED, [7, nil, ['Ball#1.2', 'Ball', 9, nil, nil, 'owner']], :all)");
  ruby(*host, "Network.__deliver(Network::DESPAWN, [7, nil, ['Ball']], :all)");
  for (const char* placement : {"['Platform', 'here', nil]", "['Platform', [1, 2], [0, 0, 0]]", "['Platform']", "[]",
                                "[nil, nil, nil]", "['Platform', [1.0e12, 0, 0], [0, 0, 0]]"}) {
    ruby(*host, std::string("Network.__deliver(Network::SYNC, ") + placement + ", :all)");
  }
  heard_out(lan, *host, *guest);
  CHECK(balls_on_guest() == "1");
  CHECK(guest->scripts().error_count() == 0);  // (each of these once raised inside the handler)
  CHECK(x_of(*guest, "$platform") == doctest::Approx(0.0f));
  // For a machine that is in the game it works, under the host's own key for it.
  ruby(*host, "Network.__deliver(Network::SPAWN, ['Ball#1.3', 'Ball', 2, nil, nil, 'owner'], :all)");
  REQUIRE(lan.until([&] { return balls_on_guest() == "2"; }));
}

TEST_CASE("offline, everything is this machine's; what it spawned then joins the game with it") {
  Lan lan;
  Engine& host = lan.add_machine();
  Engine& guest = lan.add_machine();
  // The level's own platform belongs to the host: with no game on, that is whoever is playing.
  ruby(guest, "$sync = Scene.find('Platform').add_component(NetworkSync); $ball = Network.spawn('Ball')");
  lan.round();
  CHECK(ruby(guest, "[$sync.mine?, $ball.get_component(NetworkSync).mine?, Network.id].inspect") == "[true, true, 0]");

  REQUIRE(ruby(host, "Network.host(port: 0)") == "true");
  lan.join(guest, host);
  CHECK(ruby(guest, "[$sync.mine?, $ball.get_component(NetworkSync).owner].inspect") == "[false, 2]");
  REQUIRE(lan.until([&] { return ruby(host, "Scene.objects.count { |o| o.name == 'Ball' }") == "2"; }));
  ruby(host, "$theirs = Scene.objects.select { |o| o.name == 'Ball' }.last");
  lan.round();
  CHECK(ruby(host, "$theirs.get_component(NetworkSync).owner") == "2");

  // Out of the game again it is the guest's alone, and can go into the next game.
  ruby(guest, "Network.leave");
  CHECK(ruby(guest, "[$ball.alive?, $ball.get_component(NetworkSync).owner, $sync.mine?].inspect") ==
        "[true, 0, true]");
  REQUIRE(lan.until([&] { return ruby(host, "$theirs.alive?") == "false"; }));
}

TEST_CASE("hosting or joining again leaves the game this machine was in, and the others hear of it") {
  Lan lan;
  Engine* host = nullptr;
  Engine* guest = nullptr;
  std::tie(host, guest) = lan.host_and_guest();
  REQUIRE(ruby(*host, "Network.host(port: 0)") == "true");
  CHECK(ruby(*host, "[$log.count(:disconnected), Network.peers].inspect") == "[1, []]");
  REQUIRE(lan.until([&] { return ruby(*guest, "Network.online?") == "false"; }));
  CHECK(ruby(*guest, "$log.last.inspect") == ":disconnected");
}

namespace {

std::string crates(Engine& machine) { return ruby(machine, "Scene.objects.count { |o| o.name == 'Crate' }"); }

// Whether a machine plays the level `name`, its change with the others over.
bool plays(Engine& machine, const std::string& name) {
  return ruby(machine, "[Game.scene_name, Network.changing_level?].inspect") == "[\"" + name + "\", false]";
}

// Every one of `machines` notes what it hears of a change of level, and spawns a crate of its own
// as each level that has one starts (the player's object, as a game respawns it).
void watch_level_changes(std::initializer_list<Engine*> machines) {
  for (Engine* machine : machines) {
    ruby(*machine, std::string("Network.level_timeout = ") + kLevelTimeout + R"(
      $changes = []
      Network.on_level_loading { |name| $changes << [:loading, name, Game.scene_name] }
      Network.on_level_ready do |name|
        $changes << [:ready, name, Game.scene_name]
        Network.spawn('Crate', position: Vector3.new(4 + Network.id, 9, 0)) if Scene.find('Crate')
      end
    )");
  }
}

}  // namespace

TEST_CASE("the host changes the level, and every machine plays the new one once all have it") {
  Lan lan;
  lan.level_from_files = true;
  Engine* host = nullptr;
  Engine* guest = nullptr;
  std::tie(host, guest) = lan.host_and_guest();
  REQUIRE(crates(*host) == "1");  // the level's own
  ruby(*host, "Network.spawn('Crate', position: Vector3.new(4, 9, 0)); $score = { 1 => 7 }");
  ruby(*guest, "Network.spawn('Crate', position: Vector3.new(9, 9, 0)); $score = { 1 => 7 }");
  REQUIRE(lan.until([&] { return crates(*host) == "3" && crates(*guest) == "3"; }));
  watch_level_changes({host, guest});

  // The host starts the level over; a crate the guest spawns as it does belongs to the old level.
  CHECK(ruby(*host, "Game.load_scene('main')") == "true");
  ruby(*guest, "Network.spawn('Crate', position: Vector3.new(12, 9, 0))");
  REQUIRE(lan.until([&] { return plays(*host, "main") && plays(*guest, "main"); }));
  lan.rounds(kSettleRounds);
  // Each has the level's crate and the one each machine spawned in the new level: nothing of the old.
  CHECK(crates(*host) == "3");
  CHECK(crates(*guest) == "3");
  for (Engine* machine : {host, guest}) {
    CHECK(ruby(*machine, "$changes.inspect") == "[[:loading, \"main\", \"main\"], [:ready, \"main\", \"main\"]]");
    CHECK(ruby(*machine, "[Network.online?, $score].inspect") == "[true, {1 => 7}]");  // what the game keeps, kept
  }
  CHECK(ruby(*host, "Network.peers.inspect") == "[2]");

  // To another level, together: the old level's objects are gone with it, here and there.
  CHECK(ruby(*host, "Game.load_scene_async('level2')") == "true");
  REQUIRE(lan.until([&] { return plays(*host, "level2") && plays(*guest, "level2"); }));
  CHECK(ruby(*guest, "[$level2_setup_in, $changes.size].inspect") == "[\"level2\", 4]");
}

TEST_CASE("the host waits for a machine slow to load the level, and lets go one past the timeout") {
  Lan lan;
  Engine* host = nullptr;
  Engine* quick = nullptr;
  std::tie(host, quick) = lan.host_and_guest();
  Engine& slow = lan.add_machine();
  lan.join(slow, *host);
  watch_level_changes({host, quick, &slow});

  // Late within the timeout: nobody plays the level until the slow machine has it too.
  ruby(*host, "Game.load_scene('level2')");
  lan.rounds_without(&slow, kWithinTimeoutFrames);  // (the others have the level by then)
  CHECK(ruby(*host, "Network.changing_level?") == "true");
  CHECK(ruby(*quick, "[Game.scene_name, Network.changing_level?].inspect") == "[\"level2\", true]");
  REQUIRE(lan.until([&] { return plays(*host, "level2") && plays(*quick, "level2") && plays(slow, "level2"); }));
  CHECK(ruby(*host, "Network.peers.sort.inspect") == "[2, 3]");

  // Late past it: the others play on without it, and it is let go.
  ruby(*host, "Game.load_scene('main')");
  lan.rounds_without(&slow, kPastTimeoutFrames);
  CHECK(plays(*host, "main"));
  CHECK(plays(*quick, "main"));
  // (The handlers of $log ended with the first level: what is left of the game says who is there.)
  CHECK(ruby(*host, "Network.peers.inspect") == "[2]");
  REQUIRE(lan.until([&] { return ruby(*quick, "Network.peers.inspect") == "[1]"; }));
  REQUIRE(lan.until([&] { return ruby(slow, "Network.online?") == "false"; }));
  CHECK(ruby(slow, "Network.changing_level?") == "false");
}

TEST_CASE("a machine that is not the host cannot change the level of a network game") {
  Lan lan;
  Engine* host = nullptr;
  Engine* guest = nullptr;
  std::tie(host, guest) = lan.host_and_guest();
  Engine& other = lan.add_machine();
  lan.join(other, *host);
  watch_level_changes({host, guest, &other});
  CHECK(ruby(*guest, "Game.load_scene('level2')") == "false");
  CHECK(ruby(*guest, "Game.load_scene_async('level2')") == "false");
  // Nor by saying what the host would: only the host's word changes the level, and starts it.
  ruby(*guest, "Network.__deliver(Network::LEVEL, [1, 'level2'], :all)");
  ruby(*guest, "Network.__deliver(Network::LEVEL_GO, 1, :all)");
  heard_out(lan, *guest, *host);
  heard_out(lan, *guest, other);
  lan.rounds(kSettleRounds);
  for (Engine* machine : {host, guest, &other}) {
    CHECK(ruby(*machine, "[Game.scene_name, Network.changing_level?, $changes].inspect") == "[\"main\", false, []]");
  }
  // Nor have the host send it all that is spawned again, by saying again that it has the level.
  ruby(*host, "Network.spawn('Ball')");
  REQUIRE(lan.until([&] { return balls_spawned_on(*guest) == "1"; }));
  ruby(*guest, "Scene.objects.select { |o| o.name == 'Ball' }.drop(1).each(&:destroy)");
  lan.round();
  ruby(*guest, "Network.__deliver(Network::LEVEL_READY, 0, :host)");
  heard_out(lan, *guest, *host);
  heard_out(lan, *host, *guest);
  CHECK(balls_spawned_on(*guest) == "0");
}

TEST_CASE("in a room on a relay, the opener's game lets go a machine past the level's timeout") {
  Lan lan;
  lan.relay = std::make_unique<net::RelayServer>();
  std::string error;
  const auto identity = net::TlsIdentity::generate(error);
  REQUIRE_MESSAGE(lan.relay->start(0, error, identity), error);
  Engine& opener = lan.add_machine();
  Engine& quick = lan.add_machine();
  Engine& slow = lan.add_machine();
  for (Engine* machine : {&opener, &quick, &slow}) {
    ruby(*machine, "Network.relay = '127.0.0.1:" + std::to_string(lan.relay->port()) + "'");
  }
  REQUIRE(ruby(opener, "Network.host(room: true)") == "true");
  REQUIRE(lan.until([&] { return ruby(opener, "Network.online?") == "true"; }));
  for (Engine* guest : {&quick, &slow}) {
    REQUIRE(ruby(*guest, "Network.join(room: '" + ruby(opener, "Network.room") + "')") == "true");
    REQUIRE(lan.until([guest] { return ruby(*guest, "Network.online?") == "true"; }));
  }
  lan.round();
  watch_level_changes({&opener, &quick, &slow});
  ruby(opener, "Game.load_scene('level2')");
  lan.rounds_without(&slow, kPastTimeoutFrames);
  CHECK(plays(opener, "level2"));
  CHECK(plays(quick, "level2"));
  CHECK(ruby(opener, "Network.peers.inspect") == "[2]");
  REQUIRE(lan.until([&] { return ruby(slow, "Network.online?") == "false"; }));
}

TEST_CASE("machines that cannot reach each other meet in a room on a relay, by its code") {
  Lan lan;
  lan.relay = std::make_unique<net::RelayServer>();
  std::string error;
  const auto identity = net::TlsIdentity::generate(error);  // (games always encrypt)
  REQUIRE_MESSAGE(lan.relay->start(0, error, identity), error);
  Engine& opener = lan.add_machine();
  Engine& guest = lan.add_machine();
  CHECK_FALSE(opener.scripts().eval("Network.host(room: true)", "no_relay.rb").ok);  // where is the relay?
  for (Engine* machine : {&opener, &guest}) {
    ruby(*machine, "Network.relay = '127.0.0.1:" + std::to_string(lan.relay->port()) + "'");
  }
  REQUIRE(ruby(opener, "Network.host(room: true)") == "true");
  REQUIRE(lan.until([&] { return ruby(opener, "Network.online?") == "true"; }));
  const std::string code = ruby(opener, "Network.room");
  CHECK(code.size() == net::kRoomCodeLetters);
  CHECK(ruby(opener, "[Network.host?, Network.id, $log].inspect") == "[true, 1, [:connected]]");

  // The code is typed by a person: small letters and stray spaces are forgiven.
  REQUIRE(ruby(guest, "Network.join(room: ' " + code + " '.downcase)") == "true");
  REQUIRE(lan.until([&] { return ruby(guest, "Network.online?") == "true"; }));
  lan.round();
  CHECK(ruby(guest, "[Network.host?, Network.id, Network.peers, Network.room].inspect") ==
        "[false, 2, [1], \"" + code + "\"]");
  CHECK(ruby(opener, "$log.last.inspect") == "[:joined, 2]");

  // Everything a game does over the network works the same in a room.
  ruby(opener, "$got = nil; Network.on(:hi) { |data, from| $got = [data, from] }");
  ruby(guest, "Network.emit(:hi, { n: 1 }); $ball = Network.spawn('Ball', position: Vector3.new(5, 0, 0))");
  REQUIRE(lan.until([&] { return ruby(opener, "Scene.objects.count { |o| o.name == 'Ball' }") == "2"; }));
  CHECK(ruby(opener, "$got.inspect") == "[{n: 1}, 2]");

  ruby(guest, "Network.join(room: 'ZZZZ')");  // no such room
  REQUIRE(lan.until([&] { return ruby(guest, "Network.connecting?") == "false"; }));
  CHECK(ruby(guest, "[Network.online?, $log.last].inspect") == "[false, :failed]");
}

TEST_CASE("a hosted game is found by the machines around it, by name, unless it hides") {
  Lan lan;
  Engine& host = lan.add_machine();
  Engine& seeker = lan.add_machine();
  REQUIRE(ruby(host, "Network.host(port: 0, name: 'Find me if you can')") == "true");
  const std::string port = ruby(host, "Network.port");
  const std::string find = "Network.games.find { |game| game[:port] == " + port + " }";
  CHECK(ruby(seeker, "Network.games.inspect") == "[]");
  REQUIRE(ruby(seeker, "Network.search") == "true");
  REQUIRE(lan.until([&] { return ruby(seeker, find + ".nil?") == "false"; }));
  CHECK(ruby(seeker, "game = " + find + "; [game[:name], game[:players], game[:address].empty?].inspect") ==
        "[\"Find me if you can\", 1, false]");
  // Joining what was found needs nothing typed.
  REQUIRE(ruby(seeker, "game = " + find + "; Network.join(game[:address], port: game[:port])") == "true");
  REQUIRE(lan.until([&] { return ruby(seeker, "Network.online?") == "true"; }));

  // A game that asked not to be seen is not.
  ruby(seeker, "Network.leave; Network.stop_search");
  REQUIRE(ruby(host, "Network.host(port: 0, visible: false)") == "true");
  const std::string hidden_port = ruby(host, "Network.port");
  ruby(seeker, "Network.search");
  lan.rounds(kSettleRounds * 2);
  CHECK(ruby(seeker, "Network.games.inspect") == "[]");  // neither the hidden game nor the one hosted before it
}

TEST_CASE("a character's own animation is seen on the other machines from its moment, as far behind as its pose") {
  Lan lan;
  Engine* host = nullptr;
  Engine* guest = nullptr;
  std::tie(host, guest) = lan.host_and_guest();
  sync_swordsman({host, guest}, ", delay: 0.25");
  lan.rounds(kSettleRounds);
  ruby(*host, "$hero.animation.play(:Attack, loop: false)");
  REQUIRE(lan.until([&] { return clip_of(*guest) == "\"Attack\""; }));
  const float behind = clip_time(*host) - clip_time(*guest);
  CHECK(behind >= kShownBehind - kFewFrames);
  CHECK(behind <= kShownBehind + kFewFrames);
  lan.rounds(kSettleRounds);  // past the end of the attack
  CHECK(ruby(*guest, "$hero.animation.playing?") == "false");
  CHECK(sword_x(*guest) == doctest::Approx(test::kSwordReach));
  CHECK(sword_x(*host) == doctest::Approx(test::kSwordReach));
}

TEST_CASE("a machine that joins late sees what a character is doing already, its mixed clip too") {
  Lan lan;
  Engine* host = nullptr;
  Engine* guest = nullptr;
  std::tie(host, guest) = lan.host_and_guest();
  sync_swordsman({host, guest});
  ruby(*host, "$hero.animation.play(:Guard); $hero.animation.mix(:Attack, weight: 0.5)");
  lan.rounds(kSettleRounds);
  Engine& late = lan.add_machine();
  lan.join(late, *host);
  sync_swordsman({&late});
  REQUIRE(lan.until([&] { return clip_of(late) == "\"Guard\""; }));
  // Guard alone leaves the sword at x = 0: what moves it along is the attack mixed over it.
  CHECK(lan.until([&] { return sword_x(late) > kSomeMix; }));
}

TEST_CASE("an object whose NetworkSync leaves animation out keeps its own clips") {
  Lan lan;
  Engine* host = nullptr;
  Engine* guest = nullptr;
  std::tie(host, guest) = lan.host_and_guest();
  sync_swordsman({host});
  sync_swordsman({guest}, ", animation: false");
  ruby(*host, "$hero.animation.play(:Attack)");
  lan.rounds(kSettleRounds);
  CHECK(clip_of(*host) == "\"Attack\"");
  CHECK(clip_of(*guest) == "nil");
}

TEST_CASE("a character whose owner never animated it keeps the clips a watcher's scripts give it") {
  Lan lan;
  Engine* host = nullptr;
  Engine* guest = nullptr;
  std::tie(host, guest) = lan.host_and_guest();
  sync_swordsman({host, guest});
  lan.rounds(kSettleRounds);
  ruby(*guest, "$hero.animation.play(:Guard)");  // say, a look of the guest's own
  lan.rounds(kPastAWholePose);                   // the host's whole poses come and go
  CHECK(clip_of(*guest) == "\"Guard\"");
  CHECK(clip_of(*host) == "nil");
}

TEST_CASE("an animation that arrives before its NetworkSync started is shown all the same") {
  Lan lan;
  Engine& machine = lan.add_machine();
  // (Not interpolated, and not started yet: what arrives is done at once.)
  ruby(machine, "$hero = Scene.find('Swordsman'); $sync = $hero.add_component(NetworkSync, interpolate: false)");
  ruby(machine, "$sync.__receive([0, 0, 0], [0, 0, 0], 1, [0.0, 0.0, ['Attack', 0.25, 1.0, true, true], nil])");
  CHECK(clip_of(machine) == "\"Attack\"");
}

TEST_CASE("four corner animation grids reach another machine through NetworkSync and keep their paused pose") {
  Lan lan;
  const auto original = lan.scene.animations;
  for (auto clip : original) {
    clip.name += "Side";
    lan.scene.animations.push_back(std::move(clip));
  }
  Engine* host = nullptr;
  Engine* guest = nullptr;
  std::tie(host, guest) = lan.host_and_guest();
  sync_swordsman({host, guest});
  ruby(*host,
       "$grid = Animation::Graph.new(initial: :move, parameters: {x: 0.5, y: 0.5}); "
       "$grid.blend_2d(:move, parameters: [:x, :y], clips: "
       "[[[0,0], :Attack], [[1,0], :Guard], [[0,1], :GuardSide], [[1,1], :AttackSide]]); "
       "$hero.animation.use($grid)");
  lan.rounds(kQuarterSecondRounds);
  ruby(*host, "$hero.animation.pause");
  const auto state_of = [](Engine& engine) {
    return engine.script_context().animations->animation_of(engine.scene(), engine.scene().find(test::kSwordsman));
  };
  REQUIRE(lan.until([&] {
    const auto graph = state_of(*guest).graph;
    return graph && graph->to.size() == 4 && !graph->playing;
  }));
  lan.round();  // received tracks are posed by the next animation update, before scripts run
  const auto local = state_of(*host).graph;
  const auto remote = state_of(*guest).graph;
  REQUIRE(local.has_value());
  REQUIRE(remote.has_value());
  CHECK(sword_x(*guest) == doctest::Approx(sword_x(*host)));
  for (std::size_t i = 0; i < local->to.size(); ++i) {
    CHECK(remote->to[i].clip.clip == local->to[i].clip.clip);
    CHECK(remote->to[i].weight == local->to[i].weight);
    CHECK(remote->to[i].clip.time == doctest::Approx(local->to[i].clip.time));
  }
}

TEST_CASE("a guest's object moved further than the host allows is put back, on every machine") {
  Lan lan;
  Engine* host = nullptr;
  Engine* guest = nullptr;
  std::tie(host, guest) = lan.host_and_guest();
  ruby(*host, "Network.validate_movement(teleport_distance: " + std::to_string(kTeleportDistance) + ")");
  for (Engine* machine : {host, guest}) {
    ruby(*machine, "$platform = Scene.find('Platform'); $platform.add_component(NetworkSync, owner: 2)");
  }
  lan.rounds(kSettleRounds);
  ruby(*guest, "$platform.transform.position = Vector3.new(" + std::to_string(kFarAlong) + ", 0, 0)");
  lan.rounds(kSettleRounds);
  // The host never believed it, and its owner put it back where the host has it.
  CHECK(x_of(*host, "$platform") == doctest::Approx(0.0f).epsilon(kNear));
  CHECK(x_of(*guest, "$platform") == doctest::Approx(0.0f).epsilon(kNear));
  CHECK(ruby(*host, "Network.movement_violations(2)") == "1");
  // A fair move from there is believed as before.
  ruby(*guest, "$platform.transform.position = Vector3.new(1, 0, 0)");
  lan.rounds(kSettleRounds);
  CHECK(x_of(*host, "$platform") == doctest::Approx(1.0f).epsilon(kNear));
}

TEST_CASE("a guest let go for its moves hears why in on_disconnect") {
  Lan lan;
  Engine* host = nullptr;
  Engine* guest = nullptr;
  std::tie(host, guest) = lan.host_and_guest();
  ruby(*host, "Network.validate_movement(teleport_distance: " + std::to_string(kTeleportDistance) + ", kick_after: 1)");
  ruby(*guest, "$why = :not_told; Network.on_disconnect { |reason| $why = reason }");
  for (Engine* machine : {host, guest}) {
    ruby(*machine, "$platform = Scene.find('Platform'); $platform.add_component(NetworkSync, owner: 2)");
  }
  lan.rounds(kSettleRounds);
  ruby(*guest, "$platform.transform.position = Vector3.new(" + std::to_string(kFarAlong) + ", 0, 0)");
  REQUIRE(lan.until([guest] { return ruby(*guest, "$why.to_s.include?('movement validation')") == "true"; }));
  CHECK(ruby(*guest, "Network.online?") == "false");
  REQUIRE(lan.until([host] { return ruby(*host, "Network.peers.inspect") == "[]"; }));
}

TEST_CASE("a guest the game sends away hears why in on_disconnect") {
  Lan lan;
  Engine* host = nullptr;
  Engine* guest = nullptr;
  std::tie(host, guest) = lan.host_and_guest();
  ruby(*guest, "$why = :not_told; Network.on_disconnect { |reason| $why = reason }");
  ruby(*host, "Network.__dismiss(2)");
  REQUIRE(lan.until([guest] { return ruby(*guest, "$why.to_s.include?('sent it away')") == "true"; }));
  CHECK(ruby(*guest, "Network.online?") == "false");
  REQUIRE(lan.until([host] { return ruby(*host, "Network.peers.inspect") == "[]"; }));
}

TEST_CASE("in a room on a relay, a guest the game sends away hears why in on_disconnect") {
  Lan lan;
  lan.relay = std::make_unique<net::RelayServer>();
  std::string error;
  const auto identity = net::TlsIdentity::generate(error);
  REQUIRE_MESSAGE(lan.relay->start(0, error, identity), error);
  Engine& opener = lan.add_machine();
  Engine& guest = lan.add_machine();
  for (Engine* machine : {&opener, &guest}) {
    ruby(*machine, "Network.relay = '127.0.0.1:" + std::to_string(lan.relay->port()) + "'");
  }
  REQUIRE(ruby(opener, "Network.host(room: true)") == "true");
  REQUIRE(lan.until([&] { return ruby(opener, "Network.online?") == "true"; }));
  REQUIRE(ruby(guest, "Network.join(room: '" + ruby(opener, "Network.room") + "')") == "true");
  REQUIRE(lan.until([&] { return ruby(guest, "Network.online?") == "true"; }));
  lan.round();
  ruby(guest, "$why = :not_told; Network.on_disconnect { |reason| $why = reason }");
  ruby(opener, "Network.__dismiss(2)");
  REQUIRE(lan.until([&] { return ruby(guest, "$why.to_s.include?('sent it away')") == "true"; }));
  CHECK(ruby(guest, "Network.online?") == "false");
  REQUIRE(lan.until([&] { return ruby(opener, "Network.peers.inspect") == "[]"; }));
}

TEST_CASE("a guest's input commands reach the host in order, and the host's acks come back") {
  constexpr int kCommands = 3;
  Lan lan;
  Engine* host = nullptr;
  Engine* guest = nullptr;
  std::tie(host, guest) = lan.host_and_guest();
  for (int i = 0; i < kCommands; ++i) ruby(*guest, "Network.input({ step: " + std::to_string(i) + " })");
  CHECK(ruby(*guest, "Network.pending_inputs.map(&:first).inspect") == "[1, 2, 3]");
  ruby(*host, "$taken = []");
  REQUIRE(lan.until([&] {
    ruby(*host, "command = Network.take_input(2); $taken << command if command");
    return ruby(*host, "$taken.size") == std::to_string(kCommands);
  }));
  // (Three came together: none was skipped, as three is the catch-up.)
  CHECK(ruby(*host, "$taken.map { |seq, command| [seq, command[:step]] }.inspect") == "[[1, 0], [2, 1], [3, 2]]");
  REQUIRE(lan.until([&] { return ruby(*guest, "Network.input_acked") == std::to_string(kCommands); }));
  CHECK(ruby(*guest, "Network.pending_inputs") == "[]");
  CHECK(ruby(*host, "Network.input_stats[:caught_up]") == "0");
}

TEST_CASE("the host moves a player's object from its input commands, and its poses say what it applied") {
  constexpr int kCommands = 3;
  Lan lan;
  Engine* host = nullptr;
  Engine* guest = nullptr;
  std::tie(host, guest) = lan.host_and_guest();
  for (Engine* machine : {host, guest}) {
    ruby(
        *machine,
        "$platform = Scene.find('Platform'); $sync = $platform.add_component(NetworkSync, owner: 2, authority: :host)");
  }
  lan.rounds(kSettleRounds);
  CHECK(ruby(*host, "$sync.moves?") == "true");
  CHECK(ruby(*guest, "[$sync.mine?, $sync.moves?].inspect") == "[true, false]");
  for (int i = 0; i < kCommands; ++i) ruby(*guest, "Network.input({ move: 1.0 })");
  REQUIRE(lan.until([&] {
    ruby(*host,
         "seq, command = Network.take_input(2); p = $platform.transform.position; "
         "$platform.transform.position = Vector3.new(p.x + command[:move], p.y, p.z) if command");
    return ruby(*host, "$sync.acked_input") == std::to_string(kCommands);
  }));
  CHECK(x_of(*host, "$platform") == doctest::Approx(kCommands).epsilon(kNear));
  // The owner follows the host's poses, and hears with them which of its commands they come from.
  REQUIRE(lan.until([&] { return ruby(*guest, "$sync.acked_input") == std::to_string(kCommands); }));
  lan.rounds(kSettleRounds);
  CHECK(x_of(*guest, "$platform") == doctest::Approx(kCommands).epsilon(kNear));
  // What the owner does to its own copy goes nowhere: the host's pose puts it back.
  ruby(*guest, "$platform.transform.position = Vector3.new(" + std::to_string(kFarAlong) + ", 0, 0)");
  lan.rounds(kSettleRounds);
  CHECK(x_of(*host, "$platform") == doctest::Approx(kCommands).epsilon(kNear));
  CHECK(x_of(*guest, "$platform") == doctest::Approx(kCommands).epsilon(kNear));
}

TEST_CASE("a spawned object the host moves for a player has its physics on the host and its owner's machine") {
  Lan lan;
  Engine* host = nullptr;
  Engine* guest = nullptr;
  std::tie(host, guest) = lan.host_and_guest();
  // (Which machine makes it with its physics, as Scene.spawn is told.)
  for (Engine* machine : {host, guest}) {
    ruby(*machine,
         "class << Scene; alias_method :plain_spawn, :spawn; "
         "def spawn(template, **options); $physics = options[:physics]; plain_spawn(template, **options); end; end");
  }
  ruby(*host, "Network.spawn('Ball', owner: 2, authority: :host)");
  const std::string ball = "(Network.instance_variable_get(:@spawned)['Ball#1.1'] || {})[:object]";
  REQUIRE(lan.until([&] { return ruby(*guest, "!" + ball + ".nil?") == "true"; }));
  const std::string sync = ball + ".get_component(NetworkSync)";
  CHECK(ruby(*host, "[" + sync + ".authority, " + sync + ".moves?, $physics].inspect") == "[:host, true, true]");
  CHECK(ruby(*guest, "[" + sync + ".authority, " + sync + ".moves?, $physics].inspect") == "[:host, false, true]");
}

TEST_CASE("the host refuses an input command too long to be one, and counts it") {
  Lan lan;
  Engine* host = nullptr;
  Engine* guest = nullptr;
  std::tie(host, guest) = lan.host_and_guest();
  // (A machine that does not run this game's code: it skips the check Network.input makes.)
  ruby(*guest, "Network.__deliver(Network::INPUT, [1, 'x' * (Network::MAX_INPUT_BYTES * 2)], :host)");
  ruby(*guest, "Network.__deliver(Network::INPUT, [2, 'short'], :host)");
  REQUIRE(lan.until([&] { return ruby(*host, "Network.input_stats[:oversized]") == "1"; }));
  REQUIRE(lan.until([&] { return ruby(*host, "(Network.take_input(2) || []).inspect") == "[2, \"short\"]"; }));
  // The counts are this game's: they start again in the next.
  ruby(*host, "Network.leave");
  CHECK(ruby(*host, "Network.input_stats[:oversized]") == "0");
}
