#include <doctest/doctest.h>
#include <mruby.h>

#include <chrono>
#include <filesystem>
#include <future>
#include <stdexcept>
#include <thread>
#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "core/files.hpp"
#include "editor/editor_session.hpp"
#include "editor/scene_recovery.hpp"
#include "project/cli.hpp"
#include "project/editor_bridge.hpp"
#include "project/editor_bridge_wire.hpp"
#include "project/editor_live_tools.hpp"
#include "project/mcp_tools.hpp"
#include "project/scene_lookup.hpp"
#include "temp_dirs.hpp"

using namespace redgem;
using namespace redgem::tools;
using mcp::Json;
namespace fs = std::filesystem;
namespace {
// The editor's frame while a call waits: the bridge ticks each time the call is not over yet.
constexpr std::chrono::milliseconds kTickEvery{1};
class Game {
 public:
  Game() {
    fs::remove_all(root);
    fs::create_directories(root);
    fs::copy(fs::path(REDGEM_PLATFORMER_DIR), path, fs::copy_options::recursive);
    auto opened = EditorSession::open(path);
    if (const auto* error = std::get_if<std::string>(&opened)) FAIL(*error);
    session = std::move(std::get<std::unique_ptr<EditorSession>>(opened));
  }
  ~Game() {
    session.reset();  // close the recovery lease before removing its directory on Windows
    fs::remove_all(root);
  }
  Game(const Game&) = delete;
  Game& operator=(const Game&) = delete;
  fs::path root = redgem::test::temp_root() / "redgem-editor-bridge-test";
  fs::path path = root / "game";
  std::unique_ptr<EditorSession> session;
};

int coin(const Game& game) { return find_object(game.session->scene_desc(), "Coin1").index; }
Json set(const std::vector<std::string>& words) {
  return {{"action", "set"}, {"object", "Coin1"}, {"assignments", words}};
}
bool ok(const Json& result) { return !result.at("isError").get<bool>(); }
std::string text_of(const Json& result) { return result["content"][0]["text"]; }

Json exchange(Game& game, EditorBridge& server, const std::string& name, const Json& args,
              const fs::path& connection = {}, const fs::path& client_game = {}) {
  const auto file = connection.empty() ? server.connection_file() : connection;
  const auto root = client_game.empty() ? game.path : client_game;
  const mcp::Options options{root, false, {}, file};
  auto future = std::async(std::launch::async, [&] { return mcp::invoke(options, name, args); });
  const auto main = std::this_thread::get_id();
  while (future.wait_for(kTickEvery) != std::future_status::ready) {
    server.tick([&](const std::string& tool, const Json& values) {
      CHECK(std::this_thread::get_id() == main);
      return invoke_editor(*game.session, tool, values);
    });
  }
  return future.get();
}

// What a bridge's connection file says.
Json descriptor_of(const EditorBridge& server) {
  std::string error;
  const auto text = read_text_file(server.connection_file(), error);
  REQUIRE(text);
  return Json::parse(*text);
}

// `descriptor` in a file of the test's own, for a client to read.
fs::path written(const Game& game, const std::string& name, const Json& descriptor) {
  const auto file = game.root / name;
  std::string error;
  REQUIRE(write_text_file(file, descriptor.dump(), error));
  return file;
}
}  // namespace

TEST_CASE("live editor node edits are one undo step, update the preview and leave the file alone") {
  Game game;
  auto& session = *game.session;
  const auto index = coin(game);
  const auto original = session.document().node(index).local;
  const auto time = fs::last_write_time(game.path / "scene.glb");
  CHECK(ok(invoke_editor(session, "scene_edit", set({"position=1,2,3", "prop.bridge=true"}))));
  CHECK(session.document().dirty());
  CHECK(session.document().node(index).local.position.x == 1);
  CHECK(session.scene().at(static_cast<ObjectId>(index)).local.position.y == 2);
  CHECK(fs::last_write_time(game.path / "scene.glb") == time);
  CHECK(ok(invoke_editor(session, "editor", {{"action", "undo"}})));
  CHECK_FALSE(session.document().dirty());
  CHECK(session.document().node(index).props.count("bridge") == 0);
  CHECK(session.document().node(index).local.position.x == original.position.x);
  CHECK_FALSE(session.document().can_undo());
  CHECK(ok(invoke_editor(session, "editor", {{"action", "redo"}})));
  CHECK(session.document().node(index).props.count("bridge") == 1);
}

TEST_CASE("a live spotlight edit changes its preview and can be undone") {
  Game game;
  auto& session = *game.session;
  auto& doc = session.document();
  constexpr float kIntensity = 100.0f;
  const auto index = doc.add_light(LightType::Spot, "Spotlight", redgem::Color{}, kIntensity);
  session.refresh_preview();
  const Json edit = {{"action", "set"}, {"object", "Spotlight"}, {"assignments", {"spot_cone=15,30"}}};
  REQUIRE(ok(invoke_editor(session, "scene_edit", edit)));
  const auto& light = session.scene().at(index).light;
  REQUIRE(light.has_value());
  CHECK(radians_to_degrees(light->inner_cone) == doctest::Approx(15));
  CHECK(radians_to_degrees(light->outer_cone) == doctest::Approx(30));
  REQUIRE(ok(invoke_editor(session, "scene_edit", edit)));
  REQUIRE(ok(invoke_editor(session, "editor", {{"action", "undo"}})));
  CHECK(doc.node(index).light->outer_cone == doctest::Approx(kDefaultSpotOuterCone));
}

TEST_CASE("a failed live edit rolls back earlier fields and preserves existing redo") {
  Game game;
  auto& doc = game.session->document();
  const auto index = coin(game);
  doc.set_prop(index, "earlier", true);
  game.session->undo();
  REQUIRE(doc.can_redo());
  const auto original = doc.node(index).local.position;
  const auto reply = invoke_editor(*game.session, "scene_edit", set({"position=7,8,9", "position=bad"}));
  CHECK_FALSE(ok(reply));
  CHECK(doc.node(index).local.position.x == original.x);
  CHECK_FALSE(doc.dirty());
  CHECK_FALSE(doc.can_undo());
  CHECK(doc.can_redo());
  CHECK(doc.redo());
  CHECK(doc.node(index).props.count("earlier") == 1);
}

TEST_CASE("node edit exceptions and no-ops preserve versions and undo history") {
  Game game;
  auto& doc = game.session->document();
  const auto index = coin(game);
  std::string error;
  CHECK_THROWS_AS(doc.edit_nodes(
                      [&]() -> std::string {
                        doc.set_prop(index, "temporary", true);
                        throw std::runtime_error("stopped");
                      },
                      error),
                  std::runtime_error);
  CHECK(doc.node(index).props.count("temporary") == 0);
  CHECK_FALSE(doc.can_undo());
  CHECK_FALSE(doc.dirty());
  CHECK(doc.edit_nodes(
      [&] {
        doc.set_prop(index, "temporary", true);
        doc.remove_prop(index, "temporary");
        return std::string();
      },
      error));
  CHECK_FALSE(doc.can_undo());
  CHECK_FALSE(doc.dirty());
  doc.set_prop(index, "after", true);
  CHECK(doc.can_undo());
}

TEST_CASE("live editor inspection sees unsaved state and explicit save persists it") {
  Game game;
  CHECK(ok(invoke_editor(*game.session, "scene_edit", set({"position=1,2,3"}))));
  const auto detail = invoke_editor(*game.session, "scene_get", {{"object", "Coin1"}});
  CHECK(detail.dump().find("1,2,3") != std::string::npos);
  CHECK(ok(invoke_editor(*game.session, "editor", {{"action", "select"}, {"object", "Coin1"}})));
  CHECK(game.session->selection() == static_cast<ObjectId>(coin(game)));
  CHECK(ok(invoke_editor(*game.session, "editor", {{"action", "save"}})));
  CHECK_FALSE(game.session->document().dirty());
  auto reopened = EditorSession::open(game.path);
  REQUIRE(std::holds_alternative<std::unique_ptr<EditorSession>>(reopened));
  CHECK(std::get<std::unique_ptr<EditorSession>>(reopened)->document().node(coin(game)).local.position.x == 1);
}

TEST_CASE("live editing rejects gestures, another scene and playing") {
  Game game;
  CHECK_FALSE(ok(invoke_editor(*game.session, "scene_edit", set({"position=1,2,3"}), true)));
  auto other = set({"position=1,2,3"});
  other["scene"] = "another";
  CHECK_FALSE(ok(invoke_editor(*game.session, "scene_edit", other)));
  CHECK_FALSE(ok(invoke_editor(*game.session, "scene_edit", {{"action", "add"}, {"object", "../New"}})));
  ScriptedInputSource input;
  std::string error;
  REQUIRE(game.session->play({input}, error));
  CHECK_FALSE(ok(invoke_editor(*game.session, "scene_edit", set({"position=1,2,3"}))));
  CHECK_FALSE(game.session->document().dirty());
  game.session->stop();
}

TEST_CASE("editor bridge authenticates real loopback calls and runs edits on the polling thread") {
  Game game;
  EditorBridge server(game.path, game.root / "private");
  const auto file = server.connection_file();
  REQUIRE(fs::exists(file));
#ifndef _WIN32
  const auto permissions = fs::status(file).permissions();
  CHECK((permissions & fs::perms::others_all) == fs::perms::none);
  CHECK((permissions & fs::perms::group_all) == fs::perms::none);
#endif
  CHECK(ok(exchange(game, server, "scene_edit", set({"position=1,2,3", "prop.live=true"}))));
  CHECK(game.session->document().dirty());
  CHECK(ok(exchange(game, server, "editor", {{"action", "undo"}})));
  CHECK_FALSE(game.session->document().dirty());
  CHECK(ok(exchange(game, server, "events", {{"limit", 1}})));
}

TEST_CASE("wrong credentials cannot mutate the editor and credentials never enter errors") {
  Game game;
  EditorBridge server(game.path, game.root / "private");
  std::string error;
  auto text = read_text_file(server.connection_file(), error);
  REQUIRE(text);
  Json descriptor = Json::parse(*text);
  const auto token = descriptor["token"].get<std::string>();
  descriptor["token"] = std::string(64, 'x');
  const auto fake = game.root / "wrong.json";
  REQUIRE(write_text_file(fake, descriptor.dump(), error));
  const auto result = exchange(game, server, "scene_edit", set({"position=1,2,3"}), fake);
  CHECK_FALSE(ok(result));
  CHECK_FALSE(game.session->document().dirty());
  CHECK(result.dump().find(token) == std::string::npos);
  CHECK_FALSE(ok(call_editor(game.root, server.connection_file(), "editor", {{"action", "status"}})));
}

TEST_CASE("editor connection credentials are removed when the bridge closes") {
  Game game;
  fs::path file;
  {
    EditorBridge server(game.path, game.root / "private");
    file = server.connection_file();
    CHECK(fs::exists(file));
  }
  CHECK_FALSE(fs::exists(file));
}

TEST_CASE("live MCP catalog exposes status only under read-only and narrows edit actions") {
  mcp::Options options;
  options.editor_connection = "connection.json";
  options.read_only = true;
  const auto read = mcp::catalog(options);
  CHECK(read.size() == 17);
  for (const auto& tool : read) {
    if (tool["name"] == "editor")
      CHECK(tool["inputSchema"]["properties"]["action"]["enum"] == Json::array({"status", "capture"}));
    if (tool["name"] == "project")
      CHECK(tool["inputSchema"]["properties"]["action"]["enum"] ==
            Json::array({"settings", "texts", "story", "scenes"}));
    if (tool["name"] == "import_settings" || tool["name"] == "environment")
      CHECK(tool["inputSchema"]["properties"]["action"]["enum"] == Json::array({"settings"}));
  }
  options.read_only = false;
  for (const auto& tool : mcp::catalog(options)) {
    if (tool["name"] == "scene_edit")
      CHECK(tool["inputSchema"]["properties"]["action"]["enum"] ==
            Json::array({"set", "add", "duplicate", "group", "remove"}));
  }
}

TEST_CASE("the editor bridge is opt-in and cannot be enabled for a player or build") {
  CHECK_FALSE(parse_cli({"games/demo"}).options.editor_bridge);
  const auto opened = parse_cli({"games/demo", "--editor-bridge"});
  REQUIRE(opened.ok);
  CHECK(opened.options.editor_bridge);
  CHECK_FALSE(parse_cli({"games/demo", "--editor-bridge", "--play"}).ok);
  CHECK_FALSE(parse_cli({"build", "games/demo", "out", "--editor-bridge"}).ok);
}

TEST_CASE("the editor bridge listens only at addresses of this machine or its own networks") {
  for (const char* address : {"127.0.0.1", "172.17.0.1", "10.0.2.2", "192.168.1.20"})
    CHECK(bridge_address_allowed(address));
  for (const char* address : {"", "0.0.0.0", "8.8.8.8", "localhost", "::1", "172.32.0.1"})
    CHECK_FALSE(bridge_address_allowed(address));
  Game game;
  CHECK_THROWS(EditorBridge(game.path, game.root / "private", {}, "8.8.8.8"));
  CHECK_THROWS(EditorBridge(game.path, game.root / "private", {}, "0.0.0.0"));
}

TEST_CASE("--editor-bridge-address enables the bridge at a private address, for the editor only") {
  const auto opened = parse_cli({"games/demo", "--editor-bridge-address", "172.17.0.1"});
  REQUIRE(opened.ok);
  CHECK(opened.options.editor_bridge);
  CHECK(opened.options.editor_bridge_address == "172.17.0.1");
  CHECK(parse_cli({"games/demo", "--editor-bridge"}).options.editor_bridge_address.empty());
  CHECK_FALSE(parse_cli({"games/demo", "--editor-bridge-address", "0.0.0.0"}).ok);
  CHECK_FALSE(parse_cli({"games/demo", "--editor-bridge-address"}).ok);
  CHECK_FALSE(parse_cli({"games/demo", "--editor-bridge-address", "127.0.0.1", "--play"}).ok);
}

TEST_CASE("the connection file names where the editor listens, loopback unless asked") {
  Game game;
  EditorBridge server(game.path, game.root / "private");
  CHECK(descriptor_of(server)["host"] == "127.0.0.1");
}

#ifdef __linux__  // (every 127.x address is this machine's there, with no setup)
TEST_CASE("a bridge at another address is reached there through its connection file") {
  Game game;
  EditorBridge server(game.path, game.root / "private", {}, "127.0.0.2");
  CHECK(descriptor_of(server)["host"] == "127.0.0.2");
  CHECK(ok(exchange(game, server, "editor", {{"action", "status"}})));
}
#endif

TEST_CASE("a descriptor without a host is an older editor's, which listens on loopback") {
  Game game;
  EditorBridge server(game.path, game.root / "private");
  Json descriptor = descriptor_of(server);
  descriptor.erase("host");
  const auto older = written(game, "older.json", descriptor);
  CHECK(ok(exchange(game, server, "editor", {{"action", "status"}}, older)));
}

TEST_CASE("a descriptor naming a host of the internet is refused without leaking its credential") {
  Game game;
  EditorBridge server(game.path, game.root / "private");
  Json descriptor = descriptor_of(server);
  descriptor["host"] = "8.8.8.8";
  const auto refused =
      call_editor(game.path, written(game, "public.json", descriptor), "editor", {{"action", "status"}});
  CHECK_FALSE(ok(refused));
  CHECK(refused.dump().find(descriptor["token"].get<std::string>()) == std::string::npos);
}

TEST_CASE("the editor checks the actual game even when a descriptor claims another root") {
  Game game;
  EditorBridge server(game.path, game.root / "private");
  std::string error;
  const auto original = read_text_file(server.connection_file(), error);
  REQUIRE(original);
  Json descriptor = Json::parse(*original);
  descriptor["game"] = game.root.generic_u8string();
  const auto fake = game.root / "other-game.json";
  REQUIRE(write_text_file(fake, descriptor.dump(), error));
  const auto result = exchange(game, server, "scene_edit", set({"position=1,2,3"}), fake, game.root);
  CHECK_FALSE(ok(result));
  CHECK_FALSE(game.session->document().dirty());
}

TEST_CASE("invalid descriptors and oversized editor requests fail without leaking credentials") {
  Game game;
  EditorBridge server(game.path, game.root / "private");
  std::string error;
  const auto original = read_text_file(server.connection_file(), error);
  REQUIRE(original);
  const std::string token = Json::parse(*original)["token"];
  const auto bad = game.root / "invalid.json";
  REQUIRE(write_text_file(bad, "{\"token\":\"" + token + "\"", error));
  const auto result = call_editor(game.path, bad, "editor", {{"action", "status"}});
  CHECK_FALSE(ok(result));
  CHECK(result.dump().find(token) == std::string::npos);
  const auto oversized = call_editor(game.path, server.connection_file(), "scene_edit",
                                     {{"value", std::string(bridge::kMaxRequest + 1, 'x')}});
  CHECK_FALSE(ok(oversized));
  CHECK_FALSE(game.session->document().dirty());
}

TEST_CASE("live commands do not overwrite an external change pending in the editor") {
  Game game;
  CHECK(ok(invoke_editor(*game.session, "scene_edit", set({"position=1,2,3"}))));
  const auto file = game.path / "scene.glb";
  const auto changed = fs::last_write_time(file) + std::chrono::seconds(1);
  fs::last_write_time(file, changed);
  CHECK_FALSE(game.session->reload_if_changed_on_disk());
  REQUIRE(game.session->external_change_pending());
  CHECK_FALSE(ok(invoke_editor(*game.session, "editor", {{"action", "save"}})));
  CHECK_FALSE(ok(invoke_editor(*game.session, "scene_edit", set({"position=7,8,9"}))));
  CHECK(fs::last_write_time(file) == changed);
  CHECK(game.session->document().dirty());
}

TEST_CASE("an external change pending is named as the reason, not a busy editor, even while its dialog is open") {
  Game game;
  REQUIRE(ok(invoke_editor(*game.session, "scene_edit", set({"position=1,2,3"}))));
  const auto file = game.path / "scene.glb";
  fs::last_write_time(file, fs::last_write_time(file) + std::chrono::seconds(1));
  CHECK_FALSE(game.session->reload_if_changed_on_disk());
  REQUIRE(game.session->external_change_pending());
  constexpr bool kDialogOpen = true;  // (the editor's question makes it busy too)
  const auto window = [](const std::string&, const Json&) { return Json(); };
  for (const Json& args : {Json{{"action", "save"}}, Json{{"action", "undo"}}, Json{{"action", "play"}}}) {
    CAPTURE(args.dump());
    const Json refused = invoke_editor(*game.session, "editor", args, kDialogOpen, window);
    CHECK_FALSE(ok(refused));
    CHECK(text_of(refused).find("the scene changed on disk") != std::string::npos);
  }
  const Json edit = invoke_editor(*game.session, "scene_edit", set({"position=7,8,9"}), kDialogOpen);
  CHECK(text_of(edit).find("resolve it in the editor") != std::string::npos);
}

TEST_CASE("a recovery offered at start is in the status and named as the reason edits wait") {
  Game game;
  REQUIRE(ok(invoke_editor(*game.session, "scene_edit", set({"position=1,2,3"}))));
  game.session->autosave(SceneRecovery::kIntervalSeconds);
  game.session.reset();  // (the editor closed without saving)
  auto opened = EditorSession::open(game.path);
  REQUIRE(std::holds_alternative<std::unique_ptr<EditorSession>>(opened));
  game.session = std::move(std::get<std::unique_ptr<EditorSession>>(opened));
  REQUIRE(game.session->recovery_pending());
  const Json status = Json::parse(text_of(invoke_editor(*game.session, "editor", {{"action", "status"}})));
  CHECK(status.at("recovery_pending").get<bool>());
  constexpr bool kDialogOpen = true;  // (the editor's question makes it busy)
  const Json edit = invoke_editor(*game.session, "scene_edit", set({"position=7,8,9"}), kDialogOpen);
  CHECK_FALSE(ok(edit));
  CHECK(text_of(edit).find("recover unsaved edits") != std::string::npos);
  const auto window = [](const std::string&, const Json&) { return Json(); };
  const Json play = invoke_editor(*game.session, "editor", {{"action", "play"}}, kDialogOpen, window);
  CHECK(text_of(play).find("recover unsaved edits") != std::string::npos);
}

TEST_CASE("live MCP rejects mutation actions in read-only mode before connecting") {
  Game game;
  mcp::Options options{game.path, true, {}, "missing-connection.json"};
  CHECK_THROWS_AS(mcp::invoke(options, "editor", {{"action", "save"}}), std::invalid_argument);
  CHECK_THROWS_AS(mcp::invoke(options, "scene_edit", set({"position=1,2,3"})), std::invalid_argument);
  CHECK_FALSE(game.session->document().dirty());
}

TEST_CASE("editor commands reject unrelated object arguments before touching undo history") {
  Game game;
  REQUIRE(ok(invoke_editor(*game.session, "scene_edit", set({"position=1,2,3"}))));
  CHECK_FALSE(ok(invoke_editor(*game.session, "editor", {{"action", "undo"}, {"object", "Coin1"}})));
  CHECK_FALSE(ok(invoke_editor(*game.session, "editor", {{"action", "select"}})));
  CHECK(game.session->document().dirty());
  CHECK(game.session->document().can_undo());
}

TEST_CASE("live creation and removal are atomic single undo steps with stable identities") {
  Game game;
  auto& session = *game.session;
  const auto original = session.document().node_count();
  REQUIRE(ok(invoke_editor(
      session, "scene_edit",
      {{"action", "add"}, {"object", "BridgeObject"}, {"parent", "Ground"}, {"assignments", {"position=1,2,3"}}})));
  const auto found = find_object(session.scene_desc(), "BridgeObject");
  REQUIRE(found.index != kNoIndex);
  const std::string identity = session.document().node(found.index).stable_id;
  CHECK(session.document().node_count() == original + 1);
  session.undo();
  CHECK(session.document().node_count() == original);
  CHECK_FALSE(session.document().dirty());
  session.redo();
  CHECK(session.document().node(find_object(session.scene_desc(), "BridgeObject").index).stable_id == identity);
  CHECK_FALSE(ok(invoke_editor(session, "scene_edit", {{"action", "remove"}, {"object", "BridgeObject"}})));
  REQUIRE(
      ok(invoke_editor(session, "scene_edit", {{"action", "remove"}, {"object", "BridgeObject"}, {"confirm", true}})));
  CHECK(session.document().node_count() == original);
  session.undo();
  CHECK(session.document().node(find_object(session.scene_desc(), "BridgeObject").index).stable_id == identity);
}

TEST_CASE("failed live creation leaves neither an object nor an undo step") {
  Game game;
  const auto count = game.session->document().node_count();
  CHECK_FALSE(ok(invoke_editor(*game.session, "scene_edit",
                               {{"action", "add"}, {"object", "Bad"}, {"assignments", {"position=bad"}}})));
  CHECK(game.session->document().node_count() == count);
  CHECK_FALSE(game.session->document().can_undo());
  CHECK_FALSE(game.session->document().dirty());
}

TEST_CASE("single stepping only advances paused games and leaves the editor document unchanged") {
  Game game;
  auto& session = *game.session;
  CHECK_FALSE(session.step());
  ScriptedInputSource input;
  std::string error;
  REQUIRE(session.play({input}, error));
  CHECK_FALSE(session.step());
  session.pause(true);
  const auto installed = session.runtime()->scripts().eval(
      "$mcp_steps = 0; class StepProbe < Behaviour; def update(_dt); $mcp_steps += 1; end; end; "
      "Scene.find('Player').add_component(StepProbe)",
      "step_test.rb");
  REQUIRE_MESSAGE(installed.ok, installed.error);
  REQUIRE(session.step());
  const auto counted = session.runtime()->scripts().eval("$mcp_steps", "step_test.rb");
  REQUIRE(counted.ok);
  CHECK(mrb_fixnum(counted.value) == 1);
  CHECK(session.play_state() == PlayState::Paused);
  CHECK_FALSE(session.document().dirty());
  session.stop();
  CHECK_FALSE(session.step());
}

TEST_CASE("editor bridge deadlines use the supplied clock without changing the production budget") {
  Game game;
  bridge::Clock::time_point now{};
  EditorBridge server(game.path, game.root / "bridge", [&] { return now; });
  SUBCASE("a client stops waiting even when the editor never pumps") {
    std::size_t readings = 0;
    const auto result = call_editor(game.path, server.connection_file(), "editor", {{"action", "status"}}, [&] {
      ++readings;
      now += std::chrono::seconds(1);
      return now;
    });
    CHECK(result["isError"] == true);
    CHECK(result["content"][0]["text"].get<std::string>().find("timed out") != std::string::npos);
    CHECK(readings > 0);
  }
  SUBCASE("an idle server peer expires before it supplies a complete request") {
    const auto address = bridge::read_address(game.path, server.connection_file());
    std::string error;
    auto socket = net::Socket::connect_to(net::kThisMachine, address.port, error);
    REQUIRE(socket.valid());
    constexpr int kConnectPolls = 100;
    for (int attempt = 0; attempt < kConnectPolls && socket.connect_status() == net::IoStatus::WouldBlock; ++attempt)
      net::Socket::wait({{&socket, true}}, bridge::kPollSeconds);
    REQUIRE(socket.connect_status() == net::IoStatus::Ok);
    const mcp::Invoke unused = [](const std::string&, const Json&) { return Json::object(); };
    server.tick(unused);
    now += bridge::kTimeout + std::chrono::seconds(1);
    server.tick(unused);
    bridge::Bytes received;
    net::Socket::wait({{&socket, false}}, bridge::kPollSeconds);
    CHECK(socket.read(received, bridge::kMaxReply) == net::IoStatus::Closed);
    CHECK(received.empty());
  }
}

namespace {
// Calls through `options` while the editor polls `server`, as exchange does with a fixed file.
Json exchange_with(Game& game, EditorBridge& server, const mcp::Options& options, const std::string& name,
                   const Json& args) {
  auto future = std::async(std::launch::async, [&] { return mcp::invoke(options, name, args); });
  while (future.wait_for(kTickEvery) != std::future_status::ready) {
    server.tick(
        [&](const std::string& tool, const Json& values) { return invoke_editor(*game.session, tool, values); });
  }
  return future.get();
}

std::string text(const Json& result) { return result["content"][0]["text"]; }
}  // namespace

TEST_CASE("editor discovery finds this game's running editor and skips other games and stale files") {
  Game game;
  const auto root = game.root / "private";
  EditorBridge server(game.path, root);
  CHECK(editor_connections(game.path, root) == std::vector<fs::path>{server.connection_file()});
  CHECK(editor_connections(REDGEM_PLATFORMER_DIR, root).empty());
  std::string error;
  Json stale = Json::parse(*read_text_file(server.connection_file(), error));
  stale["port"] = 1;  // nothing listens there: an editor that crashed
  fs::create_directories(root / "stale");
  REQUIRE(write_text_file(root / "stale" / "connection.json", stale.dump(), error));
  CHECK(editor_connections(game.path, root).size() == 2);
  const auto missed = try_editor(game.path, root / "stale" / "connection.json", "editor", {{"action", "status"}});
  CHECK_FALSE(missed.reply);
  CHECK(missed.miss == EditorMiss::Refused);
  const auto refused = call_editor(game.path, root / "stale" / "connection.json", "editor", {{"action", "status"}});
  CHECK(text(refused).find("--editor-bridge") != std::string::npos);
}

TEST_CASE("--editor auto edits the running editor live and falls back to files without one") {
  Game game;
  const auto root = game.root / "private";
  const mcp::Options options{game.path, false, {}, mcp::kDiscoverEditor, root};
  {
    EditorBridge server(game.path, root);
    CHECK(ok(exchange_with(game, server, options, "scene_edit", set({"position=1,2,3"}))));
    CHECK(game.session->document().dirty());  // live: unsaved in the editor
  }
  const auto status = mcp::invoke(options, "editor", {{"action", "status"}});
  CHECK_FALSE(ok(status));
  CHECK(text(status).find("--editor-bridge") != std::string::npos);
  CHECK(ok(mcp::invoke(options, "scene_edit", set({"position=4,5,6"}))));
  const std::string saved = text(mcp::invoke(options, "scene_get", {{"object", "Coin1"}}));
  CHECK(saved.rfind("(no editor is running: answered from the saved files)\n", 0) == 0);
  CHECK(saved.find("position: 4,5,6") != std::string::npos);
}

TEST_CASE("live game_query asks the editor's running game, not the edited document") {
  Game game;
  auto& session = *game.session;
  const Json inspect{{"action", "inspect"}, {"object", "Player"}};
  CHECK(text(invoke_editor(session, "game_query", inspect)).find("not playing") != std::string::npos);
  ScriptedInputSource input;
  std::string error;
  REQUIRE(session.play({input}, error));
  session.runtime()->scene().set_world_position(
      static_cast<ObjectId>(find_object(session.scene_desc(), "Crate1").index), Vec3{9, 9, 9});
  const auto crate = invoke_editor(session, "game_query", {{"action", "inspect"}, {"object", "Crate1"}});
  REQUIRE(ok(crate));
  CHECK(text(crate).find("#18 Crate1 pos=9,9,9 body=dynamic") == 0);
  const auto ray = invoke_editor(session, "game_query", {{"action", "raycast"}, {"from", "0,5,-4"}, {"to", "0,-5,-4"}});
  CHECK(text(ray).find("Ground") != std::string::npos);
  const auto world = invoke_editor(session, "game_query", {{"action", "physics"}});
  CHECK(text(world).find("dynamic") != std::string::npos);
  const auto grid = invoke_editor(session, "game_query", {{"action", "navigation"}});
  CHECK(text(grid).find("walkable cells") != std::string::npos);
  CHECK_FALSE(ok(invoke_editor(session, "game_query", {{"action", "inspect"}, {"object", "Player"}, {"frames", 3}})));
  session.stop();
}

TEST_CASE("frame takes an object, and needs the editor window like the other view actions") {
  Game game;
  CHECK_FALSE(ok(invoke_editor(*game.session, "editor", {{"action", "frame"}, {"object", "Nope"}})));
  const auto windowless = invoke_editor(*game.session, "editor", {{"action", "frame"}, {"object", "Coin1"}});
  CHECK(text(windowless).find("requires an editor window") != std::string::npos);
  CHECK_FALSE(ok(invoke_editor(*game.session, "editor", {{"action", "undo"}, {"object", "Coin1"}})));
}

TEST_CASE("every connection offers scene_edit's from, which the live editor copies with") {
  for (const std::string connection : {"", mcp::kDiscoverEditor, "connection.json"}) {
    mcp::Options options;
    options.editor_connection = connection;
    for (const auto& tool : mcp::catalog(options)) {
      if (tool["name"] == "scene_edit") CHECK(tool["inputSchema"]["properties"].contains("from"));
    }
  }
  Game game;
  auto& session = *game.session;
  const auto copy =
      invoke_editor(session, "scene_edit",
                    {{"action", "add"}, {"object", "Copy"}, {"from", "Coin1"}, {"assignments", {"position=4,1,0"}}});
  REQUIRE_MESSAGE(ok(copy), text_of(copy));
  const int index = find_object(session.scene_desc(), "Copy").index;
  REQUIRE(index != kNoIndex);
  CHECK(session.document().node(index).mesh == session.document().node(coin(game)).mesh);
  CHECK(session.document().node(index).local.position.x == 4);
  CHECK(session.selection() == static_cast<ObjectId>(index));
  session.undo();
  CHECK(find_object(session.scene_desc(), "Copy").index == kNoIndex);
  CHECK_FALSE(session.document().can_undo());
}

TEST_CASE("live duplicate, group and multi-object edits are one undo step each") {
  Game game;
  auto& session = *game.session;
  auto& doc = session.document();
  const auto count = doc.node_count();
  const Json coins = {"Coin1", "Coin2"};
  const auto copies = invoke_editor(session, "scene_edit",
                                    {{"action", "duplicate"}, {"objects", coins}, {"assignments", {"prop.copy=true"}}});
  REQUIRE_MESSAGE(ok(copies), text_of(copies));
  CHECK(text_of(copies).find("Coin1.001") != std::string::npos);
  CHECK(session.selected().ids().size() == 2);
  session.undo();
  CHECK(doc.node_count() == count);
  CHECK(doc.can_redo());
  CHECK_FALSE(ok(invoke_editor(session, "scene_edit",
                               {{"action", "duplicate"}, {"objects", coins}, {"assignments", {"position=bad"}}})));
  CHECK(doc.node_count() == count);
  CHECK_FALSE(doc.can_undo());
  CHECK_FALSE(doc.can_redo());
  const auto grouped =
      invoke_editor(session, "scene_edit", {{"action", "group"}, {"object", "Coins"}, {"objects", coins}});
  REQUIRE_MESSAGE(ok(grouped), text_of(grouped));
  const int group = find_object(session.scene_desc(), "Coins").index;
  CHECK(doc.node(find_object(session.scene_desc(), "Coin1").index).parent == group);
  CHECK(doc.node(find_object(session.scene_desc(), "Coin2").index).parent == group);
  CHECK(ok(invoke_editor(session, "scene_edit",
                         {{"action", "set"}, {"objects", coins}, {"assignments", {"prop.visible=false"}}})));
  CHECK(doc.node(find_object(session.scene_desc(), "Coin2").index).props.count("visible") == 1);
  session.undo();
  session.undo();
  CHECK(find_object(session.scene_desc(), "Coins").index == kNoIndex);
  CHECK(doc.node(find_object(session.scene_desc(), "Coin1").index).parent == kNoIndex);
  CHECK(ok(invoke_editor(session, "scene_edit", {{"action", "remove"}, {"objects", coins}, {"confirm", true}})));
  CHECK(doc.node_count() == count - 2);
}

TEST_CASE("live add makes the GameObject menu's kinds, and a failed one leaves nothing") {
  Game game;
  auto& session = *game.session;
  const auto count = session.document().node_count();
  const auto lamp = invoke_editor(session, "scene_edit",
                                  {{"action", "add"},
                                   {"object", "Lamp"},
                                   {"kind", "spot_light"},
                                   {"assignments", {"light_color=#ff0000", "light_intensity=50"}}});
  REQUIRE_MESSAGE(ok(lamp), text_of(lamp));
  const auto& light = session.document().node(find_object(session.scene_desc(), "Lamp").index).light;
  REQUIRE(light.has_value());
  CHECK(light->type == LightType::Spot);
  CHECK(light->intensity == doctest::Approx(50));
  CHECK(light->color.r == doctest::Approx(1));
  CHECK(session.scene().at(find_object(session.scene_desc(), "Lamp").index).light.has_value());
  CHECK(ok(invoke_editor(session, "scene_edit", {{"action", "add"}, {"object", "Box"}, {"kind", "cube"}})));
  CHECK(session.document().node(find_object(session.scene_desc(), "Box").index).mesh != kNoIndex);
  const auto bad =
      invoke_editor(session, "scene_edit",
                    {{"action", "add"}, {"object", "Eye"}, {"kind", "camera"}, {"assignments", {"camera_fov=500"}}});
  CHECK_FALSE(ok(bad));
  CHECK(text_of(bad).find("camera_fov") != std::string::npos);
  CHECK(find_object(session.scene_desc(), "Eye").index == kNoIndex);
  session.undo();
  session.undo();
  CHECK(session.document().node_count() == count);
}

TEST_CASE("live select takes several objects") {
  Game game;
  auto& session = *game.session;
  CHECK(ok(invoke_editor(session, "editor", {{"action", "select"}, {"objects", {"Coin1", "Coin2", "Player"}}})));
  CHECK(session.selected().ids().size() == 3);
  CHECK_FALSE(ok(invoke_editor(session, "editor", {{"action", "select"}})));
  CHECK_FALSE(ok(invoke_editor(session, "editor", {{"action", "undo"}, {"objects", {"Coin1"}}})));
}

TEST_CASE("live game_query refuses an ambiguous name instead of answering about the first match") {
  Game game;
  auto& session = *game.session;
  session.document().set_name(find_object(session.scene_desc(), "Coin1").index, "Coin2");
  ScriptedInputSource input;
  std::string error;
  REQUIRE(session.play({input}, error));
  const auto reply = invoke_editor(session, "game_query", {{"action", "inspect"}, {"object", "Coin2"}});
  CHECK_FALSE(ok(reply));
  CHECK(text(reply).find("#7") != std::string::npos);
  CHECK(text(reply).find("#8") != std::string::npos);
  CHECK(ok(invoke_editor(session, "game_query", {{"action", "inspect"}, {"object", "#8"}})));
  session.stop();
}

TEST_CASE("frame with an object is refused while playing, as select is; frame alone is not") {
  Game game;
  auto& session = *game.session;
  int framed = 0;
  const mcp::Invoke window = [&](const std::string&, const Json&) {
    ++framed;
    return mcp::tool_result("framed");
  };
  ScriptedInputSource input;
  std::string error;
  REQUIRE(session.play({input}, error));
  CHECK_FALSE(ok(invoke_editor(session, "editor", {{"action", "frame"}, {"object", "Coin1"}}, false, window)));
  CHECK(session.selected().ids().empty());
  CHECK(ok(invoke_editor(session, "editor", {{"action", "frame"}}, false, window)));
  CHECK(framed == 1);
  session.stop();
}

namespace {
// A program on a port that an editor's connection file names: it accepts, then does what
// `behave` says with each connection, keeping a copy of every byte it received.
class FakeListener {
 public:
  using Behaviour = std::function<void(net::Socket&, bridge::Bytes&)>;
  explicit FakeListener(Behaviour behave) : behave_(std::move(behave)) {
    std::string error;
    listener_ = net::Socket::listen_local(0, error);
    REQUIRE(listener_.valid());
    thread_ = std::thread([this] { serve(); });
  }
  ~FakeListener() { stop(); }
  FakeListener(const FakeListener&) = delete;
  FakeListener& operator=(const FakeListener&) = delete;
  std::uint16_t port() const { return listener_.local_port(); }
  std::string received() {
    const std::lock_guard<std::mutex> lock(mutex_);
    return std::string(received_.begin(), received_.end());
  }
  // Stops serving; how many connections came in all, the ones still waiting to be taken too (a
  // connection the caller already gave up on is still there to take).
  int stop_and_count() {
    stop();
    net::Socket guest;
    while (listener_.accept(guest) == net::IoStatus::Ok) ++connections_;
    return connections_;
  }

 private:
  void stop() {
    stop_ = true;
    if (thread_.joinable()) thread_.join();
  }

  void serve() {
    while (!stop_) {
      net::Socket guest;
      net::Socket::wait({{&listener_, false}}, bridge::kPollSeconds);
      if (listener_.accept(guest) != net::IoStatus::Ok) continue;
      ++connections_;
      bridge::Bytes bytes;
      behave_(guest, bytes);
      const std::lock_guard<std::mutex> lock(mutex_);
      received_.insert(received_.end(), bytes.begin(), bytes.end());
    }
  }
  net::Socket listener_;
  Behaviour behave_;
  std::thread thread_;
  std::atomic<bool> stop_{false};
  int connections_ = 0;  // (the serving thread's, until it ended)
  std::mutex mutex_;
  bridge::Bytes received_;
};

constexpr int kFakePolls = 400;

// Reads one line from `socket` into `bytes`; false when none came in time.
bool read_line(net::Socket& socket, bridge::Bytes& bytes) {
  for (int poll = 0; poll < kFakePolls && !bridge::complete(bytes); ++poll) {
    net::Socket::wait({{&socket, false}}, bridge::kPollSeconds);
    if (socket.read(bytes, bridge::kMaxRequest) == net::IoStatus::Closed) break;
  }
  return bridge::complete(bytes);
}

// A connection file like the editor's, naming `port` instead.
fs::path descriptor_for(const fs::path& editor_file, std::uint16_t port, const fs::path& folder) {
  std::string error;
  Json descriptor = Json::parse(*read_text_file(editor_file, error));
  descriptor["port"] = port;
  fs::create_directories(folder);
  const auto file = folder / "connection.json";
  REQUIRE(write_text_file(file, descriptor.dump(), error));
  return file;
}

std::string token_of(const fs::path& file) {
  std::string error;
  return Json::parse(*read_text_file(file, error))["token"];
}
}  // namespace

TEST_CASE("a listener that does not prove itself gets only a nonce, and the try is a quick miss") {
  Game game;
  EditorBridge server(game.path, game.root / "private");
  FakeListener silent([](net::Socket& guest, bridge::Bytes& bytes) { read_line(guest, bytes); });
  const auto file = descriptor_for(server.connection_file(), silent.port(), game.root / "elsewhere" / "silent");
  const auto attempt = try_editor(game.path, file, "scene_edit", set({"position=1,2,3"}));
  CHECK_FALSE(attempt.reply);
  CHECK(attempt.miss == EditorMiss::Unproven);
  const std::string sent = silent.received();
  CHECK(sent.find("hello") != std::string::npos);
  CHECK(sent.find(token_of(file)) == std::string::npos);
  CHECK(sent.find("scene_edit") == std::string::npos);
}

TEST_CASE("a connection lost after the editor proved itself fails the call instead of trying elsewhere") {
  Game game;
  EditorBridge server(game.path, game.root / "private");
  const std::string token = token_of(server.connection_file());
  FakeListener dropping([&](net::Socket& guest, bridge::Bytes& bytes) {
    if (!read_line(guest, bytes)) return;
    bridge::Bytes hello = bytes;
    const Json asked = bridge::parse(bridge::take_line(hello));
    auto proof = bridge::encode({{"proof", bridge::server_proof(token, asked["hello"].get<std::string>())}});
    while (!proof.empty() && guest.write(proof) != net::IoStatus::Closed) {
    }
    bridge::Bytes request;
    read_line(guest, request);
    bytes.insert(bytes.end(), request.begin(), request.end());
    guest.close();  // the request was delivered, then the connection reset
  });
  const auto file = descriptor_for(server.connection_file(), dropping.port(), game.root / "elsewhere" / "dropping");
  const auto attempt = try_editor(game.path, file, "scene_edit", set({"position=1,2,3"}));
  REQUIRE(attempt.reply);
  CHECK(attempt.miss == EditorMiss::None);
  CHECK((*attempt.reply)["isError"] == true);
  CHECK(dropping.received().find("scene_edit") != std::string::npos);
}

TEST_CASE("discovery forgets refused connection files and backs off from unproven listeners") {
  Game game;
  const auto root = game.root / "private";
  fs::path editor_file;
  {
    EditorBridge server(game.path, game.root / "template");
    editor_file = fs::path(server.connection_file());
    fs::copy_file(editor_file, game.root / "template.json");
  }
  editor_file = game.root / "template.json";
  FakeListener silent([](net::Socket& guest, bridge::Bytes& bytes) { read_line(guest, bytes); });
  const auto unproven = descriptor_for(editor_file, silent.port(), root / "silent");
  const auto refused = descriptor_for(editor_file, 1, root / "refused");
  const mcp::Options options{game.path, false, {}, mcp::kDiscoverEditor, root};
  const auto first = mcp::invoke(options, "scene_list", {{"limit", 1}});
  CHECK(text(first).rfind("(no editor is running: answered from the saved files)", 0) == 0);
  CHECK_FALSE(fs::exists(refused.parent_path()));
  CHECK(fs::exists(unproven));
  // Backed off from: the next call does not try the silent listener again (and so never waits
  // for its handshake).
  CHECK(ok(mcp::invoke(options, "scene_list", {{"limit", 1}})));
  CHECK(silent.stop_and_count() == 1);
}

TEST_CASE("open_scene asks for discard over unsaved edits, and both scene actions take a scene") {
  Game game;
  auto& session = *game.session;
  std::vector<std::string> asked;
  const mcp::Invoke window = [&](const std::string& action, const Json&) {
    asked.push_back(action);
    return mcp::tool_result("done");
  };
  const Json open{{"action", "open_scene"}, {"scene", "main"}};
  CHECK_FALSE(
      ok(invoke_editor(session, "editor", {{"action", "open_scene"}, {"scene", "../../elsewhere"}}, false, window)));
  CHECK_FALSE(ok(invoke_editor(session, "editor", {{"action", "open_scene"}}, false, window)));
  CHECK_FALSE(ok(invoke_editor(session, "editor", {{"action", "status"}, {"scene", "cave"}}, false, window)));
  CHECK_FALSE(ok(
      invoke_editor(session, "editor", {{"action", "save_as"}, {"scene", "cave"}, {"discard", true}}, false, window)));
  REQUIRE(ok(invoke_editor(session, "scene_edit", set({"position=1,2,3"}))));
  const Json refused = invoke_editor(session, "editor", open, false, window);
  CHECK(text_of(refused).find("discard=true") != std::string::npos);
  CHECK(asked.empty());
  Json discarding = open;
  discarding["discard"] = true;
  CHECK(ok(invoke_editor(session, "editor", discarding, false, window)));
  CHECK(ok(invoke_editor(session, "editor", {{"action", "save_as"}, {"scene", "cave"}}, false, window)));
  CHECK(asked == std::vector<std::string>{"open_scene", "save_as"});
}
