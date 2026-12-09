#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "app/bundled_game.hpp"
#include "app/scene_files.hpp"
#include "core/config.hpp"
#include "core/game_archive.hpp"
#include "core/translations.hpp"
#include "project/notices.hpp"
#include "project/android/android_package.hpp"
#include "project/archive_key.hpp"
#include "project/game_build.hpp"
#include "project/game_shipping.hpp"
#include "project/game_templates.hpp"
#include "test_support.hpp"
#include "temp_dirs.hpp"

using namespace redgem;

namespace {

// A folder of the test's own, removed when the test ends, with a game and a folder that is none.
struct Scratch {
  std::filesystem::path dir = redgem::test::temp_root() / "redgem-game-build-test";
  std::filesystem::path game = dir / "game";
  std::filesystem::path empty = dir / "empty";
  Scratch() {
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(game);
    std::filesystem::create_directories(empty);
    std::ofstream(game / config::kSceneFileName) << "scene";
  }
  ~Scratch() { std::filesystem::remove_all(dir); }
};

// Everything a file holds.
std::string whole_file(const std::filesystem::path& file) {
  std::ifstream in(file, std::ios::binary);
  return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

}  // namespace

TEST_CASE("a folder is a game when it holds the scene a game starts with") {
  const Scratch scratch;
  CHECK(is_game_folder(scratch.game));
  CHECK_FALSE(is_game_folder(scratch.empty));
  CHECK_FALSE(is_game_folder(scratch.dir / "nowhere"));
}

// A build may read the game while the editor saves it: what the editor is still writing, under a
// name it takes off when done, is not part of the game.
TEST_CASE("a build ships no file the editor is still writing") {
  const Scratch scratch;
  std::ofstream(scratch.game / (std::string(config::kSceneFileName) + config::kSceneWritingSuffix)) << "half";
  std::ofstream(scratch.game / (std::string("player.rb") + config::kAgentWritingSuffix)) << "half";
  CHECK(shipped_files(scratch.game) == std::vector<std::filesystem::path>{config::kSceneFileName});
}

TEST_CASE("a build ships no test of the game, but a tests folder deeper in is the game's own") {
  const Scratch scratch;
  std::filesystem::create_directories(scratch.game / config::kGameTestsDirName);
  std::ofstream(scratch.game / config::kGameTestsDirName / "walk_test.rb") << "# a test";
  const std::filesystem::path levels_tests = std::filesystem::path("levels") / config::kGameTestsDirName;
  std::filesystem::create_directories(scratch.game / levels_tests);
  std::ofstream(scratch.game / levels_tests / "trial.json") << "{}";
  std::vector<std::filesystem::path> shipped{config::kSceneFileName, levels_tests / "trial.json"};
  std::sort(shipped.begin(), shipped.end());
  CHECK(shipped_files(scratch.game) == shipped);
}

TEST_CASE("only a game is built, and what is not one is named") {
  const Scratch scratch;
  std::string error;
  CHECK(is_game_to_build(scratch.game, error));
  CHECK(error.empty());
  CHECK_FALSE(is_game_to_build(scratch.empty, error));
  CHECK(error == scratch.empty.string() + " is not a game (no scene.glb)");
}

TEST_CASE("a build goes anywhere but into the game it copies") {
  const Scratch scratch;
  std::string error;
  CHECK(builds_outside_game(scratch.game, scratch.dir / "out", error));
  CHECK(error.empty());
  CHECK_FALSE(builds_outside_game(scratch.game, scratch.game / "out", error));
  CHECK(error == "cannot build into " + (scratch.game / "out").string() + ": it is inside the game folder");
  CHECK_FALSE(builds_outside_game(scratch.game, scratch.game, error));
}

// The game folder of a build for a computer is emptied on each build: the game must not be in it.
// An APK replaces no folder there, so it may go beside the game.
TEST_CASE("a build for a computer never goes where its game folder would be the game being built") {
  const Scratch scratch;  // its game is <dir>/game, which a build into <dir> would replace
  std::string error;
  CHECK(builds_outside_game(scratch.game, scratch.dir, error));
  std::ofstream(scratch.dir / "player") << "player";
  CHECK_FALSE(build_game(scratch.game, scratch.dir, scratch.dir / "player", BuildTarget::Linux, error));
  CHECK(error == tr("project.build.game_inside_its_build",
                    {{"game", scratch.game.string()}, {"folder", (scratch.dir / kBundledGameFolder).string()}}));
  CHECK(std::filesystem::exists(scratch.game / config::kSceneFileName));
}

// The studio and the title name the folder a game's players keep their saves in, for good once
// it ships: a build of a game that has not named them says so.
TEST_CASE("a build warns of a game with no studio, no title or the studio every new game starts with") {
  const Scratch scratch;
  const std::filesystem::path player = scratch.dir / "player";
  std::ofstream(player) << "player";
  std::string error;
  const auto warns = [&](const std::string& json) {
    std::ofstream(scratch.game / "game.json") << json;
    const test::LogCapture log;
    REQUIRE_MESSAGE(build_game(scratch.game, scratch.dir / "out", player, BuildTarget::Linux, error), error);
    return log.contains("give the game a studio and a title of its own");
  };
  CHECK(warns("{}"));
  CHECK(warns(R"({"title": "Coin Rush"})"));
  CHECK(warns(R"({"studio": "Pine Hill"})"));
  CHECK(warns(std::string(R"({"title": "Coin Rush", "studio": ")") + kNewGameStudio + R"("})"));
  CHECK_FALSE(warns(R"({"title": "Coin Rush", "studio": "Pine Hill"})"));
}

// A build writes the executable, the game folder and the licenses: over what an earlier build
// wrote, never over a file or folder of one of those names that someone else put there.
TEST_CASE("a build replaces only what an earlier build made") {
  const Scratch scratch;
  const std::filesystem::path player = scratch.dir / "player";
  std::ofstream(player) << "player";
  std::string error;
  const std::filesystem::path out = scratch.dir / "out";
  REQUIRE_MESSAGE(build_game(scratch.game, out, player, BuildTarget::Linux, error), error);
  REQUIRE_MESSAGE(build_game(scratch.game, out, player, BuildTarget::Linux, error), error);  // its own: replaced
  REQUIRE_MESSAGE(build_game(scratch.game, out, player, BuildTarget::Windows, error), error);

  const std::string executable = executable_name(scratch.game);  // for Linux
  for (const std::string& name :
       {std::string(kBundledGameFolder), std::string(kArchiveFileName), executable, std::string(kNoticesFolder)}) {
    CAPTURE(name);
    const std::filesystem::path other_out = scratch.dir / ("other_out_" + std::to_string(name.size()));
    std::filesystem::remove_all(other_out);
    std::filesystem::create_directories(other_out);
    std::ofstream(other_out / name) << "someone's own";
    CHECK_FALSE(build_game(scratch.game, other_out, player, BuildTarget::Linux, error));
    CHECK(error == tr("project.build.not_a_build", {{"path", (other_out / name).string()}}));
    CHECK(std::filesystem::is_regular_file(other_out / name));
  }
}

#ifndef _WIN32  // (a folder that cannot be emptied, made by taking away the right to change it)
TEST_CASE("a loose build whose earlier game folder cannot be taken away fails, and says why") {
  const Scratch scratch;
  const std::filesystem::path player = scratch.dir / "player";
  std::ofstream(player) << "player";
  const std::filesystem::path out = scratch.dir / "out";
  std::string error;
  REQUIRE_MESSAGE(build_game(scratch.game, out, player, BuildTarget::Linux, error, GameLayout::Loose), error);
  const std::filesystem::path stuck = out / kBundledGameFolder / "stuck";
  std::filesystem::create_directories(stuck);
  std::ofstream(stuck / "stale.txt") << "from before";
  std::filesystem::permissions(stuck, std::filesystem::perms::owner_read | std::filesystem::perms::owner_exec);
  CHECK_FALSE(build_game(scratch.game, out, player, BuildTarget::Linux, error, GameLayout::Loose));
  CHECK(error.find("cannot empty") != std::string::npos);
  // The new copy took the folder's place all the same: nothing of the earlier one is played.
  CHECK(std::filesystem::is_regular_file(out / kBundledGameFolder / config::kSceneFileName));
  CHECK_FALSE(std::filesystem::exists(out / kBundledGameFolder / "stuck"));
  std::error_code fs_error;
  for (const char* folder : {"game.replaced", "game"}) {
    std::filesystem::permissions(out / folder / "stuck", std::filesystem::perms::owner_all, fs_error);
  }
}
#endif

#ifndef _WIN32  // (a file that cannot be read, made by taking away the right to read it)
TEST_CASE("a rebuild that fails leaves the earlier build's game as it was") {
  const Scratch scratch;
  const std::filesystem::path player = scratch.dir / "player";
  std::ofstream(player) << "player";
  const std::filesystem::path out = scratch.dir / "out";
  std::string error;
  REQUIRE_MESSAGE(build_game(scratch.game, out, player, BuildTarget::Linux, error), error);
  const std::filesystem::path unreadable = scratch.game / "unreadable.txt";
  std::ofstream(unreadable) << "new";
  std::filesystem::permissions(unreadable, std::filesystem::perms::none);
  // Packed: the earlier archive stays, whole, and nothing half written is left beside it.
  CHECK_FALSE(build_game(scratch.game, out, player, BuildTarget::Linux, error));
  CHECK(error.find("cannot pack the game") != std::string::npos);
  const auto archive = GameArchive::open(out / kArchiveFileName, error);
  REQUIRE_MESSAGE(archive.has_value(), error);
  CHECK(archive->find(config::kSceneFileName) != nullptr);
  CHECK_FALSE(std::filesystem::exists(out / (std::string(kArchiveFileName) + kArchivePartialSuffix)));
  // Loose, over a loose build: the earlier folder stays, and no copy is left beside it.
  std::filesystem::permissions(unreadable, std::filesystem::perms::owner_all);
  REQUIRE_MESSAGE(build_game(scratch.game, out, player, BuildTarget::Linux, error, GameLayout::Loose), error);
  CHECK_FALSE(std::filesystem::exists(out / kArchiveFileName));
  std::ofstream(scratch.game / "later.txt") << "later";
  std::filesystem::permissions(unreadable, std::filesystem::perms::none);
  CHECK_FALSE(build_game(scratch.game, out, player, BuildTarget::Linux, error, GameLayout::Loose));
  CHECK(std::filesystem::is_regular_file(out / kBundledGameFolder / "unreadable.txt"));
  CHECK_FALSE(std::filesystem::exists(out / kBundledGameFolder / "later.txt"));
  CHECK_FALSE(std::filesystem::exists(out / kStagedGameFolder));
  CHECK_FALSE(std::filesystem::exists(out / kReplacedGameFolder));
  std::filesystem::permissions(unreadable, std::filesystem::perms::owner_all);
}
#endif

TEST_CASE("a build never goes where its game is kept under one of the names it works with") {
  const Scratch scratch;
  const std::filesystem::path player = scratch.dir / "player";
  std::ofstream(player) << "player";
  std::string error;
  for (const char* name : {kStagedGameFolder, kReplacedGameFolder}) {
    CAPTURE(name);
    const std::filesystem::path out = scratch.dir / "out" / name;  // (a folder of its own each time)
    const std::filesystem::path game = out / name;
    std::filesystem::create_directories(game);
    std::ofstream(game / config::kSceneFileName) << "scene";
    CHECK_FALSE(build_game(game, out, player, BuildTarget::Linux, error, GameLayout::Loose));
    CHECK(error.find((out / name).string()) != std::string::npos);
    CHECK(std::filesystem::is_regular_file(game / config::kSceneFileName));
  }
}

TEST_CASE("a player no script of the engine makes is said to come from building the engine on its system") {
  for (const BuildTarget target : {BuildTarget::Linux, BuildTarget::MacOS}) {
    if (target == host_build_target()) continue;  // (the one built here is its own build's target)
    const std::string name = build_target_name(target);
    const std::string message = missing_runtime_message(target, "/opt/redgem/bin/runtimes/" + name);
    CAPTURE(message);
    CHECK(message.find("building the engine on " + name) != std::string::npos);
    CHECK(message.find("build_runtime.sh") == std::string::npos);
  }
}

TEST_CASE("a missing player for Android is looked for under any kind of processor") {
  CHECK(any_android_runtime_in("runtimes/android") ==
        std::filesystem::path("runtimes/android") / "<abi>" / android_library_file());
}

TEST_CASE("a build packs the game's files obfuscated, unless game.json says pack_files: false") {
  const Scratch scratch;
  const std::filesystem::path player = scratch.dir / "player";
  std::ofstream(player) << "player";
  std::ofstream(scratch.game / "secret_rock.txt") << "a licensed rock";
  const std::filesystem::path out = scratch.dir / "out";
  std::string error;
  REQUIRE_MESSAGE(build_game(scratch.game, out, player, BuildTarget::Linux, error), error);
  {  // (Closed before the next build: Windows cannot empty a folder with a file open in it.)
    std::ifstream packed(out / kArchiveFileName, std::ios::binary);
    const std::string bytes((std::istreambuf_iterator<char>(packed)), std::istreambuf_iterator<char>());
    CHECK(bytes.find("secret_rock") == std::string::npos);
    CHECK(bytes.find("a licensed rock") == std::string::npos);
    const auto archive = GameArchive::open(out / kArchiveFileName, error);
    REQUIRE_MESSAGE(archive.has_value(), error);
    CHECK(archive->find("secret_rock.txt") != nullptr);
  }
  std::ofstream(scratch.game / "game.json") << R"({"pack_files": false})";
  REQUIRE_MESSAGE(build_game(scratch.game, out, player, BuildTarget::Linux, error), error);
  CHECK_FALSE(std::filesystem::exists(out / kArchiveFileName));
  CHECK(std::filesystem::is_regular_file(out / kBundledGameFolder / "secret_rock.txt"));
}

TEST_CASE("game.json's pack_files: false makes every build loose, Android's too") {
  const Scratch scratch;
  CHECK(layout_for(scratch.game, GameLayout::Packed) == GameLayout::Packed);
  CHECK(layout_for(scratch.game, GameLayout::Loose) == GameLayout::Loose);
  std::ofstream(scratch.game / "game.json") << R"({"pack_files": false})";
  CHECK(layout_for(scratch.game, GameLayout::Packed) == GameLayout::Loose);
}

TEST_CASE("a game keeps one archive key, in a hidden file its builds never ship") {
  const Scratch scratch;
  std::string error;
  const auto first = game_archive_key(scratch.game, error);
  REQUIRE_MESSAGE(first.has_value(), error);
  CHECK(*first != kPlainArchiveKey);
  CHECK(std::filesystem::is_regular_file(scratch.game / kArchiveKeyFile));
  CHECK(game_archive_key(scratch.game, error) == first);
  CHECK(shipped_files(scratch.game) == std::vector<std::filesystem::path>{config::kSceneFileName});
  std::ofstream(scratch.game / kArchiveKeyFile) << "not a key\n";
  CHECK_FALSE(game_archive_key(scratch.game, error).has_value());
  CHECK(error.find(kArchiveKeyFile) != std::string::npos);
}

TEST_CASE("two builds of a game with one file changed leave its other files' bytes as they were") {
  const Scratch scratch;
  const std::filesystem::path player = scratch.dir / "player";
  std::ofstream(player) << "player";
  std::ofstream(scratch.game / "a_first.txt") << "short";
  std::ofstream(scratch.game / "rock.txt") << "a licensed rock that does not change";
  const std::filesystem::path out = scratch.dir / "out";
  std::string error;
  REQUIRE_MESSAGE(build_game(scratch.game, out, player, BuildTarget::Linux, error), error);
  const std::string before = whole_file(out / kArchiveFileName);
  std::ofstream(scratch.game / "a_first.txt") << "much longer than it was before";
  REQUIRE_MESSAGE(build_game(scratch.game, out, player, BuildTarget::Linux, error), error);
  const std::string after = whole_file(out / kArchiveFileName);
  const auto old_archive = GameArchive::from_bytes(std::vector<std::uint8_t>(before.begin(), before.end()), error);
  const auto new_archive = GameArchive::from_bytes(std::vector<std::uint8_t>(after.begin(), after.end()), error);
  REQUIRE_MESSAGE(new_archive.has_value(), error);
  REQUIRE(old_archive.has_value());
  const ArchiveEntry& old_rock = *old_archive->find("rock.txt");
  const ArchiveEntry& new_rock = *new_archive->find("rock.txt");
  CHECK(new_rock.offset != old_rock.offset);
  CHECK(after.substr(new_rock.offset, new_rock.stored_size) == before.substr(old_rock.offset, old_rock.stored_size));
}

#ifndef _WIN32  // (a folder that cannot be written, made by taking away the right to write in it)
TEST_CASE("a game whose folder cannot keep a key still builds, with a key of its own") {
  const Scratch scratch;
  std::filesystem::permissions(scratch.game, std::filesystem::perms::owner_read | std::filesystem::perms::owner_exec);
  std::string error;
  const auto key = game_archive_key(scratch.game, error);
  std::filesystem::permissions(scratch.game, std::filesystem::perms::owner_all);
  REQUIRE_MESSAGE(key.has_value(), error);
  CHECK(*key != kPlainArchiveKey);
  CHECK_FALSE(std::filesystem::exists(scratch.game / kArchiveKeyFile));
}
#endif
