// Version control on a game's folder with the system's real git, in folders of the test's own, and
// a "GitHub" that is a bare repository on disk: no test reaches the network. LFS is stood in for
// (its commands succeed and do nothing), so the tests run where git-lfs is not installed. Skipped
// where git is not installed either.
#include <doctest/doctest.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "core/translations.hpp"
#include "editor/vcs/git_runner.hpp"
#include "editor/vcs/github.hpp"
#include "editor/vcs/publish.hpp"
#include "editor/vcs/repo_actions.hpp"
#include "editor/vcs/repo_files.hpp"
#include "editor/vcs/vcs_job.hpp"
#include "project/mcp_tools.hpp"
#include "temp_dirs.hpp"

namespace fs = std::filesystem;
namespace vcs = redgem::vcs;
namespace mcp = redgem::tools::mcp;

namespace {

constexpr const char* kToken = "gho_test_token_never_written";
constexpr std::uintmax_t kOverLimit = vcs::kGitHubFileLimitBytes + 1;

void set_variable(const char* name, const std::string& value) {
#ifdef _WIN32
  _putenv_s(name, value.c_str());
#else
  setenv(name, value.c_str(), 1);
#endif
}

// git reads none of the user's own settings in these tests (their identity, hooks, signing).
void without_user_settings() {
  static const fs::path empty = redgem::test::temp_root() / "empty.gitconfig";
  std::ofstream(empty).flush();
  set_variable("GIT_CONFIG_GLOBAL", empty.string());
  set_variable("GIT_CONFIG_NOSYSTEM", "1");
}

bool git_installed() { return !vcs::find_git_tools().git.empty(); }

// The system's git, with `git lfs` standing in for git-lfs.
class LfsFreeGit : public vcs::GitRunner {
 public:
  explicit LfsFreeGit(const fs::path& folder) : git_(vcs::system_git(folder)) {}
  vcs::GitResult run(const std::vector<std::string>& arguments, const std::string& input) override {
    if (!arguments.empty() && arguments.front() == "lfs") return {0, "", ""};
    return git_->run(arguments, input);
  }

 private:
  std::unique_ptr<vcs::GitRunner> git_;
};

void write(const fs::path& file, const std::string& text) {
  fs::create_directories(file.parent_path());
  std::ofstream(file, std::ios::binary) << text;
}

std::string read(const fs::path& file) {
  std::ifstream in(file, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

vcs::GitResult git_in(const fs::path& folder, const std::vector<std::string>& arguments) {
  return vcs::system_git(folder)->run(arguments);
}

// A game's folder with a script and a scene, set up as a repository.
struct Game {
  explicit Game(const std::string& name) : dir(redgem::test::unique_temp_dir(name)), git(dir.path()) {
    write(dir / "scripts" / "player.rb", "class Player; end\n");
    write(dir / "scenes" / "scene.glb", std::string("glTF\0one", 8));
  }
  redgem::test::TempDir dir;
  LfsFreeGit git;
};

// A remote standing in for GitHub: a bare repository.
redgem::test::TempDir bare_remote() {
  redgem::test::TempDir remote = redgem::test::unique_temp_dir("remote");
  REQUIRE(git_in(remote.path(), {"init", "--bare", "--quiet"}).ok());
  REQUIRE(git_in(remote.path(), {"symbolic-ref", "HEAD", "refs/heads/main"}).ok());  // as GitHub's is
  return remote;
}

// The git a credential helper that keeps nothing would leave: the tests never touch the user's store.
void keep_no_credentials(const fs::path& folder) {
  REQUIRE(git_in(folder, {"config", "credential.helper", "!f() { cat >/dev/null; }; f"}).ok());
}

// GitHub as a test needs it: every request is noted, and the repository it "makes" is `remote`.
class FakeGitHub : public vcs::WebClient {
 public:
  explicit FakeGitHub(fs::path remote) : remote_(std::move(remote)) {}
  vcs::WebAnswer post(const std::string& url, const std::string& body, const std::string& token) override {
    posted.push_back(url + " " + body);
    tokens.push_back(token);
    return {201, R"({"clone_url":")" + remote_.generic_string() + R"(","html_url":"https://github.com/ana/game"})"};
  }
  vcs::WebAnswer get(const std::string& url, const std::string& token) override {
    tokens.push_back(token);
    return {200, url.find("/user") != std::string::npos ? R"({"login":"ana","id":42})" : "{}"};
  }
  std::vector<std::string> posted;
  std::vector<std::string> tokens;

 private:
  fs::path remote_;
};

// No credential helper program is anywhere (the tests set their own helper that keeps nothing).
fs::path no_program(const std::string&) { return {}; }
bool no_file(const fs::path&) { return false; }

vcs::PublishHooks hooks_with_token() {
  return {[] { return std::string(kToken); }, [](const char*) {}, no_program, no_file};
}

}  // namespace

TEST_CASE("setting up makes a repository with a first version, and a second time changes nothing") {
  if (!git_installed()) return;
  without_user_settings();
  Game game("vcs-set-up");
  REQUIRE(vcs::set_up(game.git, game.dir).ok());
  CHECK(vcs::is_repository(game.dir));
  CHECK(read(game.dir / ".gitignore").find(".*.recovery.lock") != std::string::npos);
  CHECK(read(game.dir / ".gitattributes").find("*.glb filter=lfs") != std::string::npos);
  const std::string attributes = read(game.dir / ".gitattributes");
  REQUIRE(vcs::read_history(game.git, vcs::kHistoryLength).size() == 1);
  CHECK(vcs::read_status(game.git).clean());

  REQUIRE(vcs::set_up(game.git, game.dir).ok());
  CHECK(vcs::read_history(game.git, vcs::kHistoryLength).size() == 1);
  CHECK(read(game.dir / ".gitattributes") == attributes);
}

TEST_CASE("setting up keeps a .gitignore the user wrote") {
  if (!git_installed()) return;
  without_user_settings();
  Game game("vcs-own-ignore");
  write(game.dir / ".gitignore", "notes/\n");
  REQUIRE(vcs::set_up(game.git, game.dir).ok());
  const std::string ignore = read(game.dir / ".gitignore");
  CHECK(ignore.rfind("notes/\n", 0) == 0);
  CHECK(ignore.find("*-build/") != std::string::npos);
}

TEST_CASE("the recovery copies and build output stay out of the versions, lockfiles and the archive key stay in") {
  if (!git_installed()) return;
  without_user_settings();
  Game game("vcs-ignored");
  write(game.dir / "scenes" / ".scene.glb.recovery", "copy");
  write(game.dir / "scenes" / ".scene.glb.recovery.lock", "lock");
  write(game.dir / "Gemfile.lock", "GEM\n");
  write(game.dir / ".archive_key", "key");  // packed builds reuse it: every machine needs the same one
  REQUIRE(vcs::set_up(game.git, game.dir).ok());
  const std::string files = git_in(game.dir, {"ls-files"}).output;
  CHECK(files.find("recovery") == std::string::npos);
  CHECK(files.find("Gemfile.lock") != std::string::npos);
  CHECK(files.find(".archive_key") != std::string::npos);
}

TEST_CASE("saving a version needs a message and a change, and restoring a file brings it back") {
  if (!git_installed()) return;
  without_user_settings();
  Game game("vcs-save");
  REQUIRE(vcs::set_up(game.git, game.dir).ok());
  CHECK_FALSE(vcs::save_version(game.git, game.dir, "Nothing").ok());  // nothing changed
  write(game.dir / "scripts" / "player.rb", "class Player; def jump; end; end\n");
  CHECK_FALSE(vcs::save_version(game.git, game.dir, "  ").ok());
  REQUIRE(vcs::save_version(game.git, game.dir, "Let the player jump").ok());

  const std::vector<vcs::Version> history = vcs::read_history(game.git, vcs::kHistoryLength, "scripts/player.rb");
  REQUIRE(history.size() == 2);
  CHECK(history[0].message == "Let the player jump");
  REQUIRE(vcs::restore_file(game.git, history[1].id, "scripts/player.rb").ok());
  CHECK(read(game.dir / "scripts" / "player.rb") == "class Player; end\n");
}

TEST_CASE("a file larger than GitHub takes is refused unless it goes through LFS") {
  if (!git_installed()) return;
  without_user_settings();
  Game game("vcs-large");
  REQUIRE(vcs::set_up(game.git, game.dir).ok());
  std::ofstream(game.dir / "huge.dat").flush();
  fs::resize_file(game.dir / "huge.dat", kOverLimit);  // (sparse: no 100 MB written)
  std::ofstream(game.dir / "scenes" / "huge.glb").flush();
  fs::resize_file(game.dir / "scenes" / "huge.glb", kOverLimit);

  const std::vector<std::string> large = vcs::too_large_files(game.git, game.dir, vcs::read_status(game.git));
  CHECK(large == std::vector<std::string>{"huge.dat"});
  const vcs::ActionResult saved = vcs::save_version(game.git, game.dir, "Add a huge file");
  CHECK(saved.error.find("huge.dat") != std::string::npos);
  CHECK(vcs::read_history(game.git, vcs::kHistoryLength).size() == 1);
}

TEST_CASE("publishing makes the repository, sets the remote and pushes, and keeps no token in the game") {
  if (!git_installed()) return;
  without_user_settings();
  Game game("vcs-publish");
  redgem::test::TempDir remote = bare_remote();
  REQUIRE(git_in(game.dir, {"init", "--quiet"}).ok());
  keep_no_credentials(game.dir);
  FakeGitHub github(remote.path());

  const vcs::ActionResult published = vcs::publish(game.git, github, game.dir, {"my-game", true}, hooks_with_token());
  REQUIRE_MESSAGE(published.ok(), published.error);
  REQUIRE(github.posted.size() == 1);
  CHECK(github.posted[0].find(R"("private":true)") != std::string::npos);
  CHECK(github.tokens.front() == kToken);
  CHECK(vcs::has_remote(game.git));
  CHECK(git_in(remote.path(), {"log", "--all", "--oneline"}).output.find("First version") != std::string::npos);
  CHECK(read(game.dir / ".git" / "config").find(kToken) == std::string::npos);
  CHECK(git_in(game.dir, {"config", "user.email"}).output == "42+ana@users.noreply.github.com\n");
}

TEST_CASE("publishing refuses with no sign-in, and makes nothing on GitHub") {
  if (!git_installed()) return;
  without_user_settings();
  Game game("vcs-no-sign-in");
  FakeGitHub github("unused");
  const vcs::PublishHooks hooks{[] { return std::string(); }, [](const char*) {}, no_program, no_file};
  CHECK_FALSE(vcs::publish(game.git, github, game.dir, {"my-game", true}, hooks).ok());
  CHECK(github.posted.empty());
}

TEST_CASE("a binary both sides changed is a conflict that keeps mine or theirs whole") {
  if (!git_installed()) return;
  without_user_settings();
  Game mine("vcs-mine");
  redgem::test::TempDir remote = bare_remote();
  REQUIRE(vcs::set_up(mine.git, mine.dir).ok());
  REQUIRE(git_in(mine.dir, {"remote", "add", "origin", remote.path().generic_string()}).ok());
  REQUIRE(vcs::push(mine.git).ok());

  redgem::test::TempDir theirs_dir = redgem::test::unique_temp_dir("vcs-theirs");
  REQUIRE(git_in(theirs_dir.path(), {"clone", "--quiet", remote.path().generic_string(), "."}).ok());
  LfsFreeGit theirs(theirs_dir.path());
  write(theirs_dir / "scenes" / "scene.glb", std::string("glTF\0theirs", 11));
  REQUIRE(vcs::save_version(theirs, theirs_dir, "Their scene").ok());

  write(mine.dir / "scenes" / "scene.glb", std::string("glTF\0mine", 9));
  CHECK_FALSE(vcs::save_version(mine.git, mine.dir, "My scene").ok());  // saved, not pushed: theirs came first
  CHECK_FALSE(vcs::get_changes(mine.git).ok());
  const vcs::RepoStatus status = vcs::read_status(mine.git);
  REQUIRE(status.has_conflicts());
  CHECK(read(mine.dir / "scenes" / "scene.glb") == std::string("glTF\0mine", 9));  // never merged

  REQUIRE(vcs::keep_side(mine.git, "scenes/scene.glb", vcs::Side::Theirs).ok());
  CHECK(read(mine.dir / "scenes" / "scene.glb") == std::string("glTF\0theirs", 11));
  REQUIRE(vcs::save_version(mine.git, mine.dir, "Take their scene").ok());
  CHECK(vcs::read_status(mine.git).ahead == 0);
}

TEST_CASE("a version GitHub refused for being behind goes once the changes are in") {
  if (!git_installed()) return;
  without_user_settings();
  Game mine("vcs-behind-mine");
  redgem::test::TempDir remote = bare_remote();
  REQUIRE(vcs::set_up(mine.git, mine.dir).ok());
  REQUIRE(git_in(mine.dir, {"remote", "add", "origin", remote.path().generic_string()}).ok());
  REQUIRE(vcs::push(mine.git).ok());
  redgem::test::TempDir theirs_dir = redgem::test::unique_temp_dir("vcs-behind-theirs");
  REQUIRE(git_in(theirs_dir.path(), {"clone", "--quiet", remote.path().generic_string(), "."}).ok());
  LfsFreeGit theirs(theirs_dir.path());
  write(theirs_dir / "scripts" / "enemy.rb", "class Enemy; end\n");
  REQUIRE(vcs::save_version(theirs, theirs_dir, "Add an enemy").ok());

  write(mine.dir / "scripts" / "player.rb", "class Player; def run; end; end\n");
  const vcs::ActionResult refused = vcs::save_version(mine.git, mine.dir, "Let the player run");
  CHECK(refused.error == redgem::tr("editor.vcs.push_behind"));
  REQUIRE(vcs::get_changes(mine.git).ok());
  CHECK(fs::exists(mine.dir / "scripts" / "enemy.rb"));
  REQUIRE(vcs::save_version(mine.git, mine.dir, "Send it").ok());
  CHECK(vcs::read_status(mine.git).ahead == 0);
}

TEST_CASE("a conflict on a file one side deleted keeps it deleted, or brings it back") {
  if (!git_installed()) return;
  without_user_settings();
  for (const vcs::Side side : {vcs::Side::Mine, vcs::Side::Theirs}) {
    Game mine("vcs-deleted-mine");
    redgem::test::TempDir remote = bare_remote();
    REQUIRE(vcs::set_up(mine.git, mine.dir).ok());
    REQUIRE(git_in(mine.dir, {"remote", "add", "origin", remote.path().generic_string()}).ok());
    REQUIRE(vcs::push(mine.git).ok());
    redgem::test::TempDir theirs_dir = redgem::test::unique_temp_dir("vcs-deleted-theirs");
    REQUIRE(git_in(theirs_dir.path(), {"clone", "--quiet", remote.path().generic_string(), "."}).ok());
    LfsFreeGit theirs(theirs_dir.path());
    write(theirs_dir / "scenes" / "scene.glb", std::string("glTF\0theirs", 11));
    REQUIRE(vcs::save_version(theirs, theirs_dir, "Their scene").ok());

    fs::remove(mine.dir / "scenes" / "scene.glb");
    CHECK_FALSE(vcs::save_version(mine.git, mine.dir, "Drop the scene").ok());
    CHECK_FALSE(vcs::get_changes(mine.git).ok());
    REQUIRE(vcs::read_status(mine.git).has_conflicts());
    REQUIRE(vcs::keep_side(mine.git, "scenes/scene.glb", side).ok());
    CHECK(fs::exists(mine.dir / "scenes" / "scene.glb") == (side == vcs::Side::Theirs));
    REQUIRE(vcs::save_version(mine.git, mine.dir, "Settle the scene").ok());
  }
}

TEST_CASE("a first push that failed goes with the next save, even with nothing changed") {
  if (!git_installed()) return;
  without_user_settings();
  Game game("vcs-first-push");
  redgem::test::TempDir later = redgem::test::unique_temp_dir("vcs-later-remote");
  const fs::path remote = later / "remote.git";  // not there yet: the first push fails
  REQUIRE(vcs::set_up(game.git, game.dir).ok());
  REQUIRE(git_in(game.dir, {"remote", "add", "origin", remote.generic_string()}).ok());
  CHECK_FALSE(vcs::push(game.git).ok());
  CHECK(vcs::waits_to_push(game.git, vcs::read_status(game.git)));

  fs::create_directories(remote);
  REQUIRE(git_in(remote, {"init", "--bare", "--quiet"}).ok());
  REQUIRE(vcs::save_version(game.git, game.dir, "").ok());
  CHECK(git_in(remote, {"log", "--all", "--oneline"}).output.find("First version") != std::string::npos);
  CHECK_FALSE(vcs::waits_to_push(game.git, vcs::read_status(game.git)));
}

TEST_CASE("an action runs on the job's thread, and its outcome brings the repository's view") {
  if (!git_installed()) return;
  without_user_settings();
  Game game("vcs-job");
  vcs::VcsJob job(game.dir.path(), [](const fs::path& folder) { return std::make_unique<LfsFreeGit>(folder); });
  REQUIRE(job.start([&game](vcs::GitRunner& git, vcs::JobProgress& progress) {
    progress.say("editor.vcs.step_set_up");
    return vcs::set_up(git, game.dir);
  }));
  CHECK_FALSE(job.start([](vcs::GitRunner&, vcs::JobProgress&) { return vcs::ActionResult{}; }));
  job.wait();
  const std::optional<vcs::JobOutcome> outcome = job.take_outcome();
  REQUIRE(outcome.has_value());
  CHECK(outcome->result.ok());
  CHECK(outcome->view.repository);
  CHECK(outcome->view.history.size() == 1);
  CHECK_FALSE(job.busy());
}

namespace {

mcp::Json call_tool(const fs::path& game, const std::string& name, const mcp::Json& args, bool read_only = false) {
  const mcp::Options options{game, read_only, {}};
  return mcp::invoke(options, name, args);
}

std::string text_of(const mcp::Json& result) { return result["content"][0]["text"]; }
bool failed(const mcp::Json& result) { return result.value("isError", false); }

bool listed(const mcp::Json& tools, const std::string& name) {
  for (const auto& tool : tools) {
    if (tool["name"] == name) return true;
  }
  return false;
}

}  // namespace

TEST_CASE("vcs_status and vcs_history read the game's repository, and say so when it has none") {
  if (!git_installed()) return;
  without_user_settings();
  Game game("vcs-mcp-read");
  const mcp::Json none = call_tool(game.dir, "vcs_status", mcp::Json::object());
  CHECK(failed(none));
  CHECK(text_of(none).find("Changes panel") != std::string::npos);

  REQUIRE(vcs::set_up(game.git, game.dir).ok());
  write(game.dir / "scripts" / "enemy.rb", "class Enemy; end\n");
  const std::string status = text_of(call_tool(game.dir, "vcs_status", mcp::Json::object()));
  CHECK(status.find("branch main (not published)") != std::string::npos);
  CHECK(status.find("new scripts/enemy.rb") != std::string::npos);
  CHECK(text_of(call_tool(game.dir, "vcs_history", {{"limit", 5}})).find("First version") != std::string::npos);
}

TEST_CASE("vcs_commit saves a version, and refuses when nothing changed") {
  if (!git_installed()) return;
  without_user_settings();
  Game game("vcs-mcp-commit");
  REQUIRE(vcs::set_up(game.git, game.dir).ok());
  CHECK(failed(call_tool(game.dir, "vcs_commit", {{"message", "Nothing"}})));
  write(game.dir / "scripts" / "enemy.rb", "class Enemy; end\n");
  const mcp::Json saved = call_tool(game.dir, "vcs_commit", {{"message", "Add an enemy"}});
  REQUIRE_FALSE(failed(saved));
  CHECK(text_of(saved).find("Add an enemy") != std::string::npos);
  const std::string history = text_of(call_tool(game.dir, "vcs_history", {{"file", "scripts/enemy.rb"}}));
  CHECK(history.find("Add an enemy") != std::string::npos);
  CHECK(history.find("First version") == std::string::npos);
}

TEST_CASE("read-only MCP keeps vcs_status and vcs_history, not vcs_commit") {
  const mcp::Json tools = mcp::catalog({"game", true, {}});
  CHECK(listed(tools, "vcs_status"));
  CHECK(listed(tools, "vcs_history"));
  CHECK_FALSE(listed(tools, "vcs_commit"));
  CHECK(listed(mcp::catalog({"game", false, {}}), "vcs_commit"));
}
