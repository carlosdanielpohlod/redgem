// MCP's crash_reports and game_record tools: a built game's crash reports listed, read and
// refused when named wrong, and a recording refused before anything runs when asked wrong. (A real
// recording needs a display and ffmpeg: the stdio test of `redgem mcp` makes one where it can.)

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <thread>

#if !defined(_WIN32)
#include <signal.h>
#include <sys/types.h>
#endif

#include "app/crash_report.hpp"
#include "app/game_data_location.hpp"
#include "core/files.hpp"
#include "fake_clock.hpp"
#include "project/mcp_record_tool.hpp"
#include "project/mcp_tools.hpp"
#include "scene/scene_ids.hpp"
#include "temp_dirs.hpp"

using namespace redgem;
using namespace redgem::tools;
using mcp::Json;
namespace fs = std::filesystem;

namespace {

constexpr const char* kOlder = "crash-20261024-130509.log";
constexpr const char* kNewer = "crash-20261025-090000.log";
constexpr const char* kReportText = "Game: Arena\nBuild: 0123abcd arena\nCause: SIGSEGV\n";

// A game in a folder of its own, its players' folder elsewhere, with two crash reports.
struct Game {
  fs::path root = test::temp_root() / ("redgem-crash-record-" + make_scene_id());
  fs::path dir = root / "arena";
  fs::path players = root / "players";
  Game() {
    fs::create_directories(dir);
    set_players_data_folder(players);
    const fs::path crashes = game_data_files(players).crashes;
    fs::create_directories(crashes);
    std::string error;
    for (const char* name : {kOlder, kNewer}) REQUIRE(write_text_file(crashes / name, kReportText, error));
    REQUIRE(write_text_file(crashes / "notes.txt", "not a report", error));
  }
  ~Game() {
    set_players_data_folder({});
    std::error_code ignored;
    fs::remove_all(root, ignored);
  }
  Game(const Game&) = delete;
  Game& operator=(const Game&) = delete;

  Json call(const char* tool, const Json& args) const { return mcp::invoke({dir, false, {}}, tool, args); }
  Json crashes(const Json& args) const { return call("crash_reports", args); }
};

#if !defined(_WIN32)
// (Only the tests of a process that hangs, which need POSIX signals, use these.)
constexpr std::chrono::milliseconds kHungLimit{300};  // on a test's clock: it passes when the test says
// How often, and how many times at most, a test looks for what another process does: a bound,
// never a measure.
constexpr std::chrono::milliseconds kLookPause{10};
constexpr int kMostLooks = 3000;

// Whether a process ended, given the system a moment to take it off its list.
bool gone(pid_t process) {
  for (int look = 0; look < kMostLooks; ++look) {
    if (kill(process, 0) != 0) return true;
    std::this_thread::sleep_for(kLookPause);
  }
  return false;
}

// Joins a thread as it goes, however the test ended.
struct JoinAtEnd {
  explicit JoinAtEnd(std::thread& thread) : thread(thread) {}
  ~JoinAtEnd() {
    if (thread.joinable()) thread.join();
  }
  JoinAtEnd(const JoinAtEnd&) = delete;
  JoinAtEnd& operator=(const JoinAtEnd&) = delete;
  std::thread& thread;
};

// Waits until `file` holds a whole line (written by another process), kMostLooks looks at most.
void wait_written(const fs::path& file) {
  std::string error;
  for (int look = 0; look < kMostLooks; ++look) {
    const auto text = read_text_file(file, error);
    if (text && !text->empty() && text->back() == '\n') return;
    std::this_thread::sleep_for(kLookPause);
  }
}
#endif

std::string text_of(const Json& result) { return result["content"][0]["text"]; }
bool has(const Json& result, const std::string& part) { return text_of(result).find(part) != std::string::npos; }

}  // namespace

TEST_CASE("crash_reports lists a built game's reports newest first, and reads one by its name") {
  const Game game;
  const Json listed = game.crashes({{"action", "list"}});
  CHECK(has(listed, "2 report(s)"));
  CHECK(text_of(listed).find(kNewer) < text_of(listed).find(kOlder));
  CHECK_FALSE(has(listed, "notes.txt"));
  CHECK(has(game.crashes({{"action", "list"}, {"limit", 1}}), "1 older"));
  CHECK(text_of(game.crashes({{"action", "read"}, {"name", kOlder}})) == kReportText);
}

TEST_CASE("crash_reports refuses names that are no report of the folder, and misplaced arguments") {
  const Game game;
  for (const char* name : {"crash-../../secret.log", "notes.txt", "crash-20200101-000000.log"})
    CHECK_THROWS_AS(game.crashes({{"action", "read"}, {"name", name}}), std::invalid_argument);
  CHECK_THROWS_AS(game.crashes({{"action", "read"}}), std::invalid_argument);
  CHECK_THROWS_AS(game.crashes({{"action", "read"}, {"name", kOlder}, {"limit", 2}}), std::invalid_argument);
  CHECK_THROWS_AS(game.crashes({{"action", "list"}, {"symbols", "arena-build"}}), std::invalid_argument);
  CHECK_THROWS_AS(game.crashes({{"action", "symbolize"}, {"name", kOlder}, {"symbols", "../elsewhere"}}),
                  std::invalid_argument);
}

TEST_CASE("crash_reports says when a game has no reports") {
  const Game game;
  fs::remove_all(game_data_files(game.players).crashes);
  CHECK(has(game.crashes({{"action", "list"}}), "no crash reports"));
}

TEST_CASE("game_record refuses a bad name or size, and an existing video without confirm, before it runs") {
  const Game game;
  CHECK_THROWS_AS(game.call("game_record", {{"name", "../out"}}), std::invalid_argument);
  for (const char* size : {"big", "7680x4320", "0x0"})
    CHECK_THROWS_AS(game.call("game_record", {{"size", size}}), std::invalid_argument);
  const fs::path video = game.root / "arena-recordings" / "trailer.mp4";
  fs::create_directories(video.parent_path());
  std::string error;
  REQUIRE(write_text_file(video, "an earlier video", error));
  try {
    game.call("game_record", {{"name", "trailer"}});
    FAIL("an existing video needs confirm");
  } catch (const std::invalid_argument& refused) {
    CHECK(std::string(refused.what()).find("confirm=true") != std::string::npos);
  }
  CHECK(read_text_file(video, error) == std::string("an earlier video"));
}

#if !defined(_WIN32)
TEST_CASE("a recording that never ends is stopped past its limit, says the game hung, and keeps what it wrote") {
  const Game game;
  const fs::path video = game.root / "arena-recordings" / "hung.mp4";
  const fs::path partial = mcp::partial_file(video);
  CHECK(partial.filename() == "hung.partial.mp4");
  fs::create_directories(video.parent_path());
  std::string error;
  REQUIRE(write_text_file(video, "an earlier video", error));
  // (A program that writes part of its video, starts one more that never ends either, as a
  // recording starts its encoder, then never quits: as a game frozen in a frame.)
  const fs::path started_one = game.root / "encoder.pid";
  const std::string never_quits =
      "printf part > '" + partial.string() + "'; sleep 60 & echo $! > '" + started_one.string() + "'; exec sleep 60";
  // Its limit passes only once it wrote its part and started the other one: however busy the
  // computer, the recording is stopped where the test says.
  // (Passed all the same when it never got that far: the checks below then fail, and nothing hangs.)
  test::StillClock clock;
  std::thread limit([&] {
    wait_written(started_one);
    clock.advance(std::chrono::duration<double>(kHungLimit).count());
  });
  const JoinAtEnd joined(limit);
  const Json result = mcp::run_recording({"sh", "-c", never_quits}, video, kHungLimit, clock);
  CHECK(result["isError"] == true);
  CHECK(has(result, "the game hung"));
  CHECK(has(result, "kept in"));
  CHECK(read_text_file(partial, error) == std::string("part"));
  CHECK(read_text_file(video, error) == std::string("an earlier video"));  // (kept: nothing replaced it)
  const auto pid_text = read_text_file(started_one, error);
  REQUIRE(pid_text);
  CHECK(gone(static_cast<pid_t>(std::stol(*pid_text))));  // (what it started was stopped with it)
}
#endif

TEST_CASE("game_record refuses a scene the game lacks, and takes another scene it has") {
  const Game game;
  std::string error;
  fs::create_directories(game.dir / "scenes");
  REQUIRE(write_text_file(game.dir / "scene.glb", "main", error));
  REQUIRE(write_text_file(game.dir / "scenes" / "level2.glb", "level2", error));
  try {
    game.call("game_record", {{"scene", "level9"}});
    FAIL("a scene the game lacks is refused");
  } catch (const std::invalid_argument& refused) {
    CHECK(std::string(refused.what()).find("the game has no scene level9; its scenes are: main, level2") !=
          std::string::npos);
  }
  // A scene the game has is taken: the call gets as far as the video already there, which it
  // refuses without confirm, as a recording of the first scene does.
  const fs::path video = game.root / "arena-recordings" / "trailer.mp4";
  fs::create_directories(video.parent_path());
  REQUIRE(write_text_file(video, "an earlier video", error));
  try {
    game.call("game_record", {{"scene", "level2"}, {"name", "trailer"}});
    FAIL("an existing video needs confirm");
  } catch (const std::invalid_argument& refused) {
    CHECK(std::string(refused.what()).find("confirm=true") != std::string::npos);
  }
}

TEST_CASE("read-only keeps crash_reports and leaves game_record out") {
  mcp::Options options;
  options.read_only = true;
  bool crashes = false;
  for (const auto& tool : mcp::catalog(options)) {
    CHECK(tool["name"] != "game_record");
    crashes = crashes || tool["name"] == "crash_reports";
  }
  CHECK(crashes);
}
