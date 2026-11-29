// A real agent program (tests/tools/fake_acp_agent.cpp) talked to over its standard streams: a
// whole turn with streamed text, a tool call, a question answered and a file written in the game.
#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <thread>

#include "editor/agent/agent_connection.hpp"
#include "temp_dirs.hpp"

using namespace redgem::agent;
namespace fs = std::filesystem;

namespace {

// A poll waits this long for the agent at most before the next; there are that many polls at most
// (a bound for an agent that never answers, never a measure).
constexpr float kPollLook = 0.005f;
constexpr int kMostPolls = 4000;

fs::path game_folder() {
  const fs::path folder = redgem::test::temp_root() / "redgem_agent_connection_test";
  fs::remove_all(folder);
  fs::create_directories(folder);
  return folder;
}

ClientSetup setup_in(const fs::path& folder) { return {folder, {{"redgem", "redgem", {"mcp"}, {}}}, "test", {}}; }

ProgramCall fake_agent(std::vector<EnvironmentVariable> environment = {}) {
  return {REDGEM_FAKE_AGENT_FILE, {}, std::move(environment)};
}

// Polls the connection, as the editor's frames do, until `done` (false when it never was).
bool poll_until(AgentConnection& connection, const std::function<bool()>& done) {
  for (int poll = 0; poll < kMostPolls; ++poll) {
    connection.poll();
    if (done()) return true;
    connection.wait(kPollLook);
  }
  return false;
}

std::string file_text(const fs::path& file) {
  std::ifstream in(file);
  std::stringstream text;
  text << in.rdbuf();
  return text.str();
}

const Entry* last_of(const Transcript& transcript, EntryKind kind) {
  const auto& entries = transcript.entries();
  for (auto entry = entries.rbegin(); entry != entries.rend(); ++entry) {
    if (entry->kind == kind) return &*entry;
  }
  return nullptr;
}

bool asked(const AgentClient& client) { return !client.transcript().waiting_permissions().empty(); }

}  // namespace

TEST_CASE("a whole turn with an agent program: answer, plan, question, and a file written") {
  const fs::path folder = game_folder();
  AgentConnection connection(fake_agent(), setup_in(folder));
  AgentClient& client = connection.client();
  REQUIRE(poll_until(connection, [&] { return client.state() == AgentState::Ready; }));
  CHECK(client.info().name == "Fake agent");
  REQUIRE(client.prompt("remember the coin"));
  REQUIRE(poll_until(connection, [&] { return asked(client); }));
  const Entry* answer = last_of(client.transcript(), EntryKind::Agent);
  REQUIRE(answer != nullptr);
  CHECK(answer->text == "Hello from the **fake** agent.");
  CHECK(last_of(client.transcript(), EntryKind::Thought) != nullptr);
  CHECK(last_of(client.transcript(), EntryKind::Plan) != nullptr);
  CHECK(client.choose(client.transcript().waiting_permissions().front(), "allow"));
  REQUIRE(poll_until(connection, [&] { return client.state() == AgentState::Ready; }));
  CHECK(file_text(folder / "notes.txt") == "remember the coin (tools: redgem)\n");
  const Entry* tool = last_of(client.transcript(), EntryKind::Tool);
  REQUIRE(tool != nullptr);
  CHECK(tool->tool.status == ToolStatus::Completed);
  REQUIRE(tool->tool.content.size() == 1);
  CHECK(tool->tool.content[0].change.has_value());
  CHECK(last_of(client.transcript(), EntryKind::Agent)->text.find("Wrote notes.txt.") != std::string::npos);
  fs::remove_all(folder);
}

TEST_CASE("a wait for the agent ends once a poll has something to take in, and only then") {
  constexpr float kLongWait = 20.0f;  // (a bound for an agent that never answers)
  const fs::path folder = game_folder();
  AgentConnection connection(fake_agent(), setup_in(folder));
  REQUIRE(connection.wait(kLongWait));  // its answer to initialize
  REQUIRE(poll_until(connection, [&] { return connection.client().state() == AgentState::Ready; }));
  CHECK_FALSE(connection.wait(0.0f));  // all of it taken: nothing waits
  fs::remove_all(folder);
}

TEST_CASE("a rejected question leaves the file unwritten, and Stop cancels a waiting one") {
  const fs::path folder = game_folder();
  AgentConnection connection(fake_agent(), setup_in(folder));
  AgentClient& client = connection.client();
  REQUIRE(poll_until(connection, [&] { return client.state() == AgentState::Ready; }));
  client.prompt("first");
  REQUIRE(poll_until(connection, [&] { return asked(client); }));
  client.choose(client.transcript().waiting_permissions().front(), "reject");
  REQUIRE(poll_until(connection, [&] { return client.state() == AgentState::Ready; }));
  CHECK_FALSE(fs::exists(folder / "notes.txt"));
  CHECK(last_of(client.transcript(), EntryKind::Tool)->tool.status == ToolStatus::Failed);
  client.prompt("second");
  REQUIRE(poll_until(connection, [&] { return asked(client); }));
  client.cancel();
  REQUIRE(poll_until(connection, [&] { return client.state() == AgentState::Ready; }));
  CHECK(last_of(client.transcript(), EntryKind::Notice) != nullptr);
  CHECK_FALSE(fs::exists(folder / "notes.txt"));
  fs::remove_all(folder);
}

TEST_CASE("an agent that wants a login fails with its words") {
  const fs::path folder = game_folder();
  AgentConnection connection(fake_agent({{"FAKE_AGENT_LOGIN", "1"}}), setup_in(folder));
  AgentClient& client = connection.client();
  REQUIRE(poll_until(connection, [&] { return client.state() == AgentState::Failed; }));
  CHECK(client.needs_login());
  CHECK(client.error() == "fake: log in first");
  fs::remove_all(folder);
}

TEST_CASE("an agent that crashes fails the conversation with what it wrote to its errors") {
  const fs::path folder = game_folder();
  AgentConnection connection(fake_agent(), setup_in(folder));
  AgentClient& client = connection.client();
  REQUIRE(poll_until(connection, [&] { return client.state() == AgentState::Ready; }));
  client.prompt("crash");
  REQUIRE(poll_until(connection, [&] { return client.state() == AgentState::Failed; }));
  CHECK(client.error().find("crashed on purpose") != std::string::npos);
  fs::remove_all(folder);
}

TEST_CASE("a program that is not there fails at once, saying so") {
  const fs::path folder = game_folder();
  AgentConnection connection({"redgem-no-such-agent", {}, {}}, setup_in(folder));
  CHECK(connection.client().state() == AgentState::Failed);
  CHECK(connection.client().error().find("redgem-no-such-agent") != std::string::npos);
  fs::remove_all(folder);
}

#ifndef _WIN32
namespace {

// A program whose child leaves its process group and holds its streams open until the file `go`
// is there (half a minute at most), then says in the file `done` whether it was let go ("released")
// or not ("held"). It says it is on its way in the file `ready`.
constexpr const char* kStray = R"(import os, sys, time
ready, go, done = sys.argv[1:4]
if os.fork() == 0:
    os.setpgid(0, 0)
    open(ready, "w").close()
    for _ in range(3000):
        if os.path.exists(go):
            break
        time.sleep(0.01)
    with open(done + ".part", "w") as out:
        out.write("released" if os.path.exists(go) else "held")
    os.rename(done + ".part", done)
    os._exit(0)
time.sleep(30)
)";
constexpr int kMostLooks = 3000;  // at a file another program makes: a bound, never a measure
constexpr std::chrono::milliseconds kLookPause{10};

// Whether `file` comes to be there (made by another program).
bool appears(const fs::path& file) {
  for (int look = 0; look < kMostLooks; ++look) {
    if (fs::exists(file)) return true;
    std::this_thread::sleep_for(kLookPause);
  }
  return false;
}

}  // namespace

TEST_CASE("ending a session does not wait for what the agent started and let go of") {
  if (find_program("python3").empty()) return;  // (what makes the stray process here)
  const fs::path folder = game_folder();
  const fs::path ready = folder / "stray-ready";
  const fs::path go = folder / "stray-go";
  const fs::path done = folder / "stray-done";
  {
    AgentConnection connection({"python3", {"-c", kStray, ready.string(), go.string(), done.string()}, {}},
                               setup_in(folder));
    REQUIRE(appears(ready));  // (the child went its way)
  }
  // The session ended while the stray child still held its streams: had it waited for the child,
  // the child would have ended held, before it was let go here.
  std::ofstream(go).close();
  REQUIRE(appears(done));
  CHECK(file_text(done) == "released");
  fs::remove_all(folder);
}
#endif

TEST_CASE("a conversation with an agent program is loaded again by a new program") {
  const fs::path folder = game_folder();
  std::string session;
  {
    AgentConnection connection(fake_agent(), setup_in(folder));
    AgentClient& client = connection.client();
    REQUIRE(poll_until(connection, [&] { return client.state() == AgentState::Ready; }));
    client.prompt("remember the coin");
    REQUIRE(poll_until(connection, [&] { return asked(client); }));
    client.choose(client.transcript().waiting_permissions().front(), "reject");
    REQUIRE(poll_until(connection, [&] { return client.state() == AgentState::Ready; }));
    session = client.session_id();
  }
  ClientSetup again = setup_in(folder);
  again.load_session = session;
  AgentConnection connection(fake_agent(), again);
  AgentClient& client = connection.client();
  REQUIRE(poll_until(connection, [&] { return client.state() == AgentState::Ready; }));
  const Entry* user = last_of(client.transcript(), EntryKind::User);
  REQUIRE(user != nullptr);
  CHECK(user->text == "remember the coin");
  CHECK(last_of(client.transcript(), EntryKind::Agent)->text == "Hello from the **fake** agent.");
  CHECK(client.session_id() == session);
  fs::remove_all(folder);
}

TEST_CASE("an agent program that cannot load conversations starts a new one") {
  const fs::path folder = game_folder();
  ClientSetup setup = setup_in(folder);
  setup.load_session = "fake-session";
  AgentConnection connection(fake_agent({{"FAKE_AGENT_NO_LOAD", "1"}}), setup);
  AgentClient& client = connection.client();
  REQUIRE(poll_until(connection, [&] { return client.state() == AgentState::Ready; }));
  CHECK(last_of(client.transcript(), EntryKind::Notice) != nullptr);
  CHECK(last_of(client.transcript(), EntryKind::User) == nullptr);
  fs::remove_all(folder);
}
