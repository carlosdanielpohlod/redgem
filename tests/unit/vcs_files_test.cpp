// What git says about a game's folder, read from its output, and the .gitignore and
// .gitattributes the editor writes for a game.
#include <doctest/doctest.h>

#include <algorithm>
#include <string>
#include <vector>

#include "editor/vcs/git_status.hpp"
#include "editor/vcs/repo_files.hpp"

namespace vcs = redgem::vcs;

namespace {

// Records as `git status --porcelain=v2 -z` ends each: with a NUL.
std::string records(const std::vector<std::string>& lines) {
  std::string text;
  for (const std::string& line : lines) text += line + '\0';
  return text;
}

bool has(const std::vector<std::string>& lines, const std::string& line) {
  return std::find(lines.begin(), lines.end(), line) != lines.end();
}

constexpr const char* kHash = "0123456789abcdef0123456789abcdef01234567";

}  // namespace

TEST_CASE("the status names the branch, its upstream and how far apart they are") {
  const vcs::RepoStatus status = vcs::parse_status(
      records({"# branch.oid abc", "# branch.head main", "# branch.upstream origin/main", "# branch.ab +2 -3"}));
  CHECK(status.branch == "main");
  CHECK(status.upstream == "origin/main");
  CHECK(status.ahead == 2);
  CHECK(status.behind == 3);
  CHECK(status.clean());
}

TEST_CASE("a detached head has no branch") {
  CHECK(vcs::parse_status(records({"# branch.head (detached)"})).branch.empty());
}

TEST_CASE("the status lists changed, added, deleted and untracked files, spaces and all") {
  const vcs::RepoStatus status = vcs::parse_status(records({
      "1 .M N... 100644 100644 100644 aaa bbb scripts/player.rb",
      "1 A. N... 000000 100644 100644 000 bbb scenes/new level.glb",
      "1 .D N... 100644 100644 000000 aaa aaa sounds/old.wav",
      "? notes/todo list.txt",
      "! build/",
  }));
  REQUIRE(status.files.size() == 4);
  CHECK(status.files[0].path == "scripts/player.rb");
  CHECK(status.files[0].change == vcs::FileChange::Modified);
  CHECK(status.files[1].path == "scenes/new level.glb");
  CHECK(status.files[1].change == vcs::FileChange::Added);
  CHECK(status.files[2].change == vcs::FileChange::Deleted);
  CHECK(status.files[3].path == "notes/todo list.txt");
  CHECK(status.files[3].change == vcs::FileChange::Untracked);
  CHECK_FALSE(status.has_conflicts());
}

TEST_CASE("a renamed file keeps its old name, which git gives as the next record") {
  const vcs::RepoStatus status = vcs::parse_status(
      records({"2 R. N... 100644 100644 100644 aaa aaa R100 scripts/hero.rb", "scripts/player.rb", "? extra.rb"}));
  REQUIRE(status.files.size() == 2);
  CHECK(status.files[0].change == vcs::FileChange::Renamed);
  CHECK(status.files[0].path == "scripts/hero.rb");
  CHECK(status.files[0].old_path == "scripts/player.rb");
  CHECK(status.files[1].path == "extra.rb");
}

TEST_CASE("a file both sides changed is a conflict") {
  const vcs::RepoStatus status =
      vcs::parse_status(records({"u UU N... 100644 100644 100644 100644 aaa bbb ccc scenes/scene.glb"}));
  REQUIRE(status.files.size() == 1);
  CHECK(status.files[0].path == "scenes/scene.glb");
  CHECK(status.has_conflicts());
}

TEST_CASE("records the status does not know, and empty output, give nothing") {
  CHECK(vcs::parse_status("").clean());
  CHECK(vcs::parse_status(records({"z what a newer git says", "1 short"})).clean());
}

TEST_CASE("the history reads hash, author, time and message, newest first") {
  const std::string output = std::string(kHash) + "\x1f" + "Ana\x1f" + "1700000000\x1f" + "Add the boss" + '\0' +
                             "fedcba\x1f" + "Bo\x1f" + "1600000000\x1f";
  const std::vector<vcs::Version> versions = vcs::parse_history(output);
  REQUIRE(versions.size() == 2);
  CHECK(versions[0].id == kHash);
  CHECK(versions[0].author == "Ana");
  CHECK(versions[0].time == 1700000000);
  CHECK(versions[0].message == "Add the boss");
  CHECK(versions[1].message.empty());  // a version saved without a message
}

TEST_CASE("history records with too few fields are skipped") {
  CHECK(vcs::parse_history("").empty());
  CHECK(vcs::parse_history(std::string("abc\x1fonly two") + '\0').empty());
}

TEST_CASE("the .gitignore leaves out build output and recovery files but keeps lockfiles") {
  const std::vector<std::string> lines = vcs::ignore_lines();
  CHECK(has(lines, ".*.recovery"));
  CHECK(has(lines, ".*.recovery.lock"));
  CHECK(has(lines, "*-build/"));
  CHECK_FALSE(has(lines, "*.lock"));
}

TEST_CASE("the .gitattributes sends models, pictures and sounds through LFS, never merged") {
  const std::vector<std::string> lines = vcs::attribute_lines();
  CHECK(has(lines, "*.glb filter=lfs diff=lfs merge=binary -text"));
  CHECK(has(lines, "*.png filter=lfs diff=lfs merge=binary -text"));
  CHECK(has(lines, "*.ogg filter=lfs diff=lfs merge=binary -text"));
  CHECK(vcs::is_lfs_file("scenes/Scene.GLB"));
  CHECK(vcs::is_lfs_file("sounds/jump.wav"));
  CHECK_FALSE(vcs::is_lfs_file("scripts/player.rb"));
  CHECK_FALSE(vcs::is_lfs_file("README"));
}

TEST_CASE("a new file gets every line under a heading") {
  const std::string text = vcs::with_missing_lines("", {"a", "b"});
  CHECK(text == "# Added by the RedGem editor\na\nb\n");
}

TEST_CASE("an existing file keeps its lines and gets only those it lacks, once") {
  const std::string mine = "node_modules/\r\na";  // the user's own, with Windows line ends
  const std::string once = vcs::with_missing_lines(mine, {"a", "b"});
  CHECK(once == "node_modules/\r\na\n\n# Added by the RedGem editor\nb\n");
  CHECK(vcs::with_missing_lines(once, {"a", "b"}) == once);
}

TEST_CASE("each change has its word and letter") {
  CHECK(std::string(vcs::change_word(vcs::FileChange::Modified)) == "changed");
  CHECK(std::string(vcs::change_word(vcs::FileChange::Untracked)) == "new");
  CHECK(std::string(vcs::change_word(vcs::FileChange::Conflicted)) == "conflict");
  CHECK(std::string(vcs::change_letter(vcs::FileChange::Added)) == "A");
  CHECK(std::string(vcs::change_letter(vcs::FileChange::Deleted)) == "D");
  CHECK(std::string(vcs::change_letter(vcs::FileChange::Renamed)) == "R");
}
