// The files an agent reaches through the editor (the game's folder alone), the agents the panel
// offers and how each is started, and where a program is found.
#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <string>

#include "core/config.hpp"
#include "editor/agent/agent_profiles.hpp"
#include "editor/agent/child_process.hpp"
#include "editor/agent/program_search.hpp"
#include "editor/agent/workspace_files.hpp"
#include "test_support.hpp"
#include "temp_dirs.hpp"

#ifndef _WIN32
#include <sys/stat.h>
#endif

using namespace redgem::agent;
namespace fs = std::filesystem;

namespace {

#ifndef _WIN32
constexpr mode_t kOwnerReadWrite = 0600;
#endif
constexpr const char* kUserText = "IMPORTANT USER DATA";  // a file of the user's, outside the game
constexpr const char* kAgentText = "AGENT TEXT\n";        // what the agent asked to write
constexpr const char* kEditorPath = "/usr/bin";           // the PATH of the editor in these tests

fs::path fresh_folder(const std::string& name) {
  const fs::path folder = redgem::test::temp_root() / name;
  fs::remove_all(folder);
  fs::create_directories(folder);
  return folder;
}

// A machine where only these programs are installed, in `folder`.
ProgramFinder installed_in(const fs::path& folder, std::set<std::string> programs) {
  return [folder, programs](const std::string& program) {
    return programs.count(program) > 0 ? folder / program : fs::path();
  };
}

// A machine where only these programs are installed.
ProgramFinder installed(std::set<std::string> programs) {
  return [programs](const std::string& program) {
    return programs.count(program) > 0 ? fs::path("/usr/bin") / program : fs::path();
  };
}

}  // namespace

TEST_CASE("a workspace reaches the files inside its folder, by whole or relative path") {
  const fs::path folder = fresh_folder("redgem_workspace_inside");
  const Workspace workspace(folder);
  std::string error;
  const auto whole = workspace.resolve((workspace.folder() / "scripts" / "a.rb").u8string(), error);
  REQUIRE(whole);
  CHECK(*whole == workspace.folder() / "scripts" / "a.rb");
  CHECK(workspace.resolve("scripts/../game.json", error) == std::optional<fs::path>(workspace.folder() / "game.json"));
  fs::remove_all(folder);
}

TEST_CASE("a workspace refuses what leaves its folder") {
  const fs::path folder = fresh_folder("redgem_workspace_outside");
  const Workspace workspace(folder);
  redgem::test::LogCapture quiet;
  std::string error;
  CHECK_FALSE(workspace.resolve("../elsewhere.txt", error));
  CHECK(error.find("outside") != std::string::npos);
  CHECK_FALSE(workspace.resolve((workspace.folder() / ".." / "x").u8string(), error));
  CHECK_FALSE(workspace.resolve(workspace.folder().u8string(), error));
  CHECK_FALSE(workspace.resolve((redgem::test::temp_root() / "other").u8string(), error));
  fs::remove_all(folder);
}

TEST_CASE("a workspace refuses a symbolic link, even one to inside it") {
  const fs::path folder = fresh_folder("redgem_workspace_link");
  const fs::path outside = fresh_folder("redgem_workspace_link_target");
  std::error_code link_error;
  fs::create_directory_symlink(outside, folder / "linked", link_error);
  if (!link_error) {  // (Windows without developer mode makes no links)
    const Workspace workspace(folder);
    redgem::test::LogCapture quiet;
    std::string error;
    CHECK_FALSE(workspace.write("linked/escape.txt", "x", error));
    CHECK(error.find("link") != std::string::npos);
    CHECK_FALSE(fs::exists(outside / "escape.txt"));
  }
  fs::remove_all(folder);
  fs::remove_all(outside);
}

TEST_CASE("a workspace never writes through a link planted where it writes before replacing a file") {
  const fs::path folder = fresh_folder("redgem_workspace_planted");
  const fs::path outside = fresh_folder("redgem_workspace_planted_target");
  fs::create_directories(folder / "scripts");
  std::ofstream(outside / "victim.txt") << kUserText;
  std::error_code link_error;
  const fs::path planted = folder / "scripts" / (std::string("player.rb") + redgem::config::kAgentWritingSuffix);
  fs::create_symlink(outside / "victim.txt", planted, link_error);
  if (!link_error) {  // (Windows without developer mode makes no links)
    const Workspace workspace(folder);
    std::string error;
    REQUIRE_MESSAGE(workspace.write("scripts/player.rb", kAgentText, error), error);
    std::ifstream victim(outside / "victim.txt");
    CHECK(std::string(std::istreambuf_iterator<char>(victim), {}) == kUserText);
    CHECK_FALSE(fs::is_symlink(folder / "scripts" / "player.rb"));
    CHECK(workspace.read("scripts/player.rb", {}, error) == std::optional<std::string>(kAgentText));
  }
  fs::remove_all(folder);
  fs::remove_all(outside);
}

TEST_CASE("a workspace writes new files with their folders, and reads lines of them") {
  const fs::path folder = fresh_folder("redgem_workspace_write");
  const Workspace workspace(folder);
  std::string error;
  REQUIRE(workspace.write("scripts/new/spinner.rb", "a\nb\nc\n", error));
  CHECK(workspace.read("scripts/new/spinner.rb", {}, error) == std::optional<std::string>("a\nb\nc\n"));
  CHECK(workspace.read("scripts/new/spinner.rb", {2, std::nullopt}, error) == std::optional<std::string>("b\nc\n"));
  CHECK(workspace.read("scripts/new/spinner.rb", {std::nullopt, 1}, error) == std::optional<std::string>("a\n"));
  CHECK_FALSE(workspace.read("missing.rb", {}, error));
  CHECK_FALSE(workspace.write("big.txt", std::string(kMaxTextFileBytes + 1, 'x'), error));
  fs::remove_all(folder);
}

TEST_CASE("the presets are Claude Code and Codex, through their npm adapters") {
  const auto presets = preset_agents();
  REQUIRE(presets.size() == 2);
  CHECK(presets[0].command == kClaudeCommand);
  CHECK(presets[0].package == kClaudePackage);
  CHECK(presets[1].command == kCodexCommand);
  CHECK_FALSE(login_hint(presets[0]).empty());
  CHECK(login_hint(AgentProfile{"Mine", "mine", {}, {}, ""}).empty());
}

TEST_CASE("an agent starts by its command, else through npx, else says what to install") {
  const AgentProfile claude = preset_agents()[0];
  std::string error;
  const auto direct = launch_call(claude, installed({kClaudeCommand, "npx"}), kEditorPath, error);
  REQUIRE(direct);
  CHECK(direct->program == kClaudeCommand);
  CHECK(direct->environment.empty());
  const auto through_npx = launch_call(claude, installed({"npx"}), kEditorPath, error);
  REQUIRE(through_npx);
  CHECK(through_npx->program == "npx");
  CHECK(through_npx->arguments == std::vector<std::string>{"--yes", kClaudePackage});
  CHECK_FALSE(launch_call(claude, installed({}), kEditorPath, error));
  CHECK(error.find("https://nodejs.org") != std::string::npos);
  CHECK(error.find("sudo apt install nodejs npm") != std::string::npos);
  CHECK(error.find("npm i -g") == std::string::npos);
  CHECK_FALSE(launch_call(AgentProfile{"Mine", "my-agent", {}, {}, ""}, installed({"npx"}), kEditorPath, error));
  CHECK(error.find("my-agent") != std::string::npos);
}

TEST_CASE("the agents are kept in a file, the presets standing in for a missing one") {
  const fs::path folder = fresh_folder("redgem_agents_file");
  const fs::path file = folder / "agents.json";
  CHECK(read_agents(file).size() == preset_agents().size());
  std::vector<AgentProfile> agents = preset_agents();
  agents.push_back({"Mine", "my-agent", {"--acp"}, {{"KEY", "value"}}, ""});
  std::string error;
  REQUIRE(write_agents(file, agents, error));
  const auto read = read_agents(file);
  REQUIRE(read.size() == 3);
  CHECK(read[2].name == "Mine");
  CHECK(read[2].arguments == std::vector<std::string>{"--acp"});
  CHECK(read[2].environment[0].value == "value");
  std::ofstream(file) << "{\"agents\": [{\"name\": 3}]}";
  CHECK(read_agents(file).size() == preset_agents().size());
  fs::remove_all(folder);
}

TEST_CASE("a program is found on the search path, with the system's extensions") {
  const std::set<fs::path> files = {fs::path("/b") / "agent.cmd", fs::path("/c") / "agent"};
  const ProgramTest exists = [&](const fs::path& file) { return files.count(file) > 0; };
  CHECK(find_program_in("agent", "/a:/b:/c", ':', {"", ".cmd"}, exists) == fs::path("/b") / "agent.cmd");
  CHECK(find_program_in("agent", "/a:/c", ':', {""}, exists) == fs::path("/c") / "agent");
  CHECK(find_program_in("agent", "/a", ':', {""}, exists).empty());
  CHECK(find_program_in("/c/agent", "", ':', {""}, exists) == fs::path("/c/agent"));
  CHECK(find_program_in("", "/c", ':', {""}, exists).empty());
}

TEST_CASE("a workspace refuses device names, alternate streams and what is no regular file") {
  const fs::path folder = fresh_folder("redgem_workspace_devices");
  const Workspace workspace(folder);
  std::string error;
  CHECK_FALSE(workspace.resolve("scripts/CON", error));
  CHECK_FALSE(workspace.resolve("nul.txt", error));
  CHECK_FALSE(workspace.resolve("game.json:stream", error));
  CHECK(workspace.resolve("console.rb", error));
  fs::create_directories(folder / "a_folder");
  CHECK_FALSE(workspace.write("a_folder", "x", error));
  CHECK(fs::is_directory(folder / "a_folder"));
  REQUIRE(workspace.write("kept.txt", "one", error));
  REQUIRE(workspace.write("kept.txt", "two", error));
  CHECK(workspace.read("kept.txt", {}, error) == std::optional<std::string>("two"));
  CHECK(std::distance(fs::directory_iterator(folder), fs::directory_iterator()) == 2);  // (no temporary left)
  fs::remove_all(folder);
}

TEST_CASE("on Windows the system's extensions come before a name without one") {
  const std::set<fs::path> files = {fs::path("/n") / "agent", fs::path("/n") / "agent.cmd"};
  const ProgramTest exists = [&](const fs::path& file) { return files.count(file) > 0; };
  CHECK(find_program_in("agent", "/n", ';', {".exe", ".cmd", ""}, exists) == fs::path("/n") / "agent.cmd");
}

#ifndef _WIN32
TEST_CASE("a workspace does not write into a pipe, which would wait for a reader forever") {
  const fs::path folder = fresh_folder("redgem_workspace_fifo");
  REQUIRE(mkfifo((folder / "pipe").c_str(), kOwnerReadWrite) == 0);
  const Workspace workspace(folder);
  std::string error;
  CHECK_FALSE(workspace.write("pipe", "x", error));
  CHECK_FALSE(workspace.read("pipe", {}, error));
  fs::remove_all(folder);
}
#endif
TEST_CASE("the settings' fields: arguments a line each, variables as NAME=value") {
  CHECK(lines_text({"--acp", "--verbose"}) == "--acp\n--verbose\n");
  CHECK(text_lines("--acp\r\n\n--verbose") == std::vector<std::string>{"--acp", "--verbose"});
  CHECK(environment_text({{"A", "1"}, {"B", "x=y"}}) == "A=1\nB=x=y\n");
  const auto environment = environment_of_text("A=1\n=nameless\nnot a variable\nB=x=y\n");
  REQUIRE(environment.size() == 2);
  CHECK(environment[1].name == "B");
  CHECK(environment[1].value == "x=y");
}

TEST_CASE("an agent whose command names a file that is not there is told so, not sent to PATH") {
  std::string error;
  CHECK_FALSE(
      launch_call(AgentProfile{"Mine", "/opt/nowhere/agent", {}, {}, kClaudePackage}, installed({"npx"}), error));
  CHECK(error.find("/opt/nowhere/agent") != std::string::npos);
  CHECK(error.find("PATH") == std::string::npos);
}

TEST_CASE("a program found outside the editor's PATH runs by its whole path, its folder on the agent's PATH") {
  const AgentProfile claude = preset_agents()[0];
  const fs::path node_bin = fs::path("/home/u/.nvm/versions/node/v20.11.0/bin");
  std::string error;
  const auto call = launch_call(claude, installed_in(node_bin, {"npx"}), kEditorPath, error);
  REQUIRE(call);
  CHECK(call->program == (node_bin / "npx").string());
  REQUIRE(call->environment.size() == 1);
  CHECK(call->environment[0].name == "PATH");
  CHECK(call->environment[0].value == search_path_with(node_bin, kEditorPath));
  AgentProfile own_path = claude;
  own_path.environment = {{"PATH", "/mine"}};
  const auto kept = launch_call(own_path, installed_in(node_bin, {"npx"}), kEditorPath, error);
  REQUIRE(kept);
  REQUIRE(kept->environment.size() == 1);
  CHECK(kept->environment[0].value == "/mine");
}

TEST_CASE("nvm's Node.js versions are tried newest first") {
  CHECK(newest_first({"v9.0.0", "v18.19.1", "v20.9.0", "v20.11.0"}) ==
        std::vector<std::string>{"v20.11.0", "v20.9.0", "v18.19.1", "v9.0.0"});
}

TEST_CASE("the login shell's PATH is what it printed after the marker") {
  CHECK(text_after_marker("Welcome!\nMARK=/a:/b", "MARK=") == "/a:/b");
  CHECK(text_after_marker("MARK=/a\nbye", "MARK=") == "/a");
  CHECK(text_after_marker("no path here", "MARK=").empty());
}

TEST_CASE("a folder is on a search path only when the path lists it") {
  const std::string path = search_path_with("/a", std::string("/b") + kSearchPathSeparator + "/c");
  CHECK(path == std::string("/a") + kSearchPathSeparator + "/b" + kSearchPathSeparator + "/c");
  CHECK(on_search_path("/b", path));
  CHECK_FALSE(on_search_path("/d", path));
}

#ifndef _WIN32
TEST_CASE("past PATH, the login shell's folders come first, then the Node.js managers' and the system's") {
  const FolderLister subfolders = [](const fs::path& folder) {
    return folder == fs::path("/home/u/.nvm/versions/node") ? std::vector<std::string>{"v18.0.0", "v20.1.0"}
                                                            : std::vector<std::string>{};
  };
  CHECK(extra_search_path("/login/bin:/x", "/home/u", subfolders) ==
        "/login/bin:/x:/home/u/.nvm/versions/node/v20.1.0/bin:/home/u/.nvm/versions/node/v18.0.0/bin:"
        "/home/u/.asdf/shims:/home/u/.volta/bin:/home/u/.local/share/fnm/aliases/default/bin:"
        "/home/u/.npm-global/bin:/opt/homebrew/bin:/usr/local/bin");
  CHECK(extra_search_path("", "", subfolders) == "/opt/homebrew/bin:/usr/local/bin");
  const std::set<fs::path> files = {fs::path("/home/u/.volta/bin/npx")};
  const ProgramTest exists = [&](const fs::path& file) { return files.count(file) > 0; };
  CHECK(find_program_in("npx", extra_search_path("", "/home/u", subfolders), ':', {""}, exists) ==
        fs::path("/home/u/.volta/bin/npx"));
}
#endif
