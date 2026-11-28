// MCP's crash_reports and game_record tools: a built game's crash reports listed, read and
// refused when named wrong, and a recording refused before anything runs when asked wrong. (A real
// recording needs a display and ffmpeg: the stdio test of `redgem mcp` makes one where it can.)

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <stdexcept>
#include <string>

#include "app/crash_report.hpp"
#include "app/game_data_location.hpp"
#include "core/files.hpp"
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
constexpr std::chrono::milliseconds kHungLimit{300};
// Far less than the 60 s the program would take: it was stopped, not waited for.
constexpr std::chrono::seconds kMostStopTime{10};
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
  // (A program that writes part of its video, then never quits: as a game frozen in a frame.)
  const std::string never_quits = "printf part > '" + video.string() + "'; exec sleep 60";
  const auto started = std::chrono::steady_clock::now();
  const Json result = mcp::run_recording({"sh", "-c", never_quits}, video, kHungLimit);
  CHECK(std::chrono::steady_clock::now() - started < kMostStopTime);
  CHECK(result["isError"] == true);
  CHECK(has(result, "the game hung"));
  CHECK(has(result, "kept in"));
  std::string error;
  CHECK(read_text_file(video, error) == std::string("part"));
}
#endif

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
