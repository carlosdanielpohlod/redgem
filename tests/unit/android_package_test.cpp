#include <doctest/doctest.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include "temp_dirs.hpp"

#ifndef _WIN32
#include <unistd.h>
#endif

#include "project/android/android_package.hpp"
#include "project/android/android_stage_folder.hpp"
#include <raylib.h>

#include "app/game_settings.hpp"
#include "core/files.hpp"
#include "core/game_archive.hpp"
#include "core/image_header.hpp"
#include "core/platform.hpp"
#include "project/game_build.hpp"
#include "project/game_shipping.hpp"
#include "test_support.hpp"

using namespace redgem;
using redgem::test::fixture;

namespace {

constexpr ::Color kGreen{0, 228, 48, 255};  // (raylib's own colors are macros the engine's Color would clash with)

constexpr std::size_t kTooLongPackagePart = 150;  // with "com." before it, past what an id may be
constexpr std::size_t kIdDigits = 6;              // hex digits that tell alike names apart
constexpr int kIconSide = 32;                     // the test's icon: small, so it is quick to scale

// A folder of the test's own, removed when the test ends.
struct Scratch {
  std::filesystem::path dir = redgem::test::temp_root() / "redgem-android-package-test";
  Scratch() {
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
  }
  ~Scratch() { std::filesystem::remove_all(dir); }

  std::filesystem::path file(const std::filesystem::path& relative, const std::string& text = "x") const {
    std::filesystem::create_directories((dir / relative).parent_path());
    std::ofstream(dir / relative) << text;
    return dir / relative;
  }
};

std::string read(const std::filesystem::path& file) {
  std::ifstream in(file, std::ios::binary);  // (pictures too: no line endings changed on the way)
  std::stringstream text;
  text << in.rdbuf();
  return text.str();
}

}  // namespace

TEST_CASE("the packer and the engine inside the app call what the app carries by the same names") {
  CHECK(std::string(kAndroidManifestAsset) == "game.files");
  CHECK(std::string(kAndroidStampAsset) == "game.stamp");
  // The library's file is made from the name the manifest gives Android: they cannot drift apart.
  CHECK(android_library_file() == "libredgem.so");
  CHECK(android_manifest("com.redgem.game", "Game").find("android:value=\"redgem\"") != std::string::npos);
}

TEST_CASE("the app asks for the Android the engine is built for") {
  // One file says which: the engine's build for Android reads it too (tools/android/build_runtime.sh).
  std::string oldest;
  std::ifstream(fixture("../../tools/android/min_api.txt")) >> oldest;
  REQUIRE_FALSE(oldest.empty());
  const std::string manifest = android_manifest("com.redgem.game", "Game");
  CHECK(manifest.find("android:minSdkVersion=\"" + oldest + "\"") != std::string::npos);
}

TEST_CASE("an app's id is made of the game's letters and digits") {
  CHECK(android_package_name("games/platformer") == "com.redgem.platformer");
  CHECK(android_package_name("games/maze2/") == "com.redgem.maze2");
  CHECK(android_package_name("games/3dmaze") == "com.redgem.game3dmaze");  // a letter first
  // Names that would come out the same get a few digits of their own, so they stay different apps.
  const std::string spaced = android_package_name("/home/someone/My Game/");
  const std::string dashed = android_package_name("games/my-game");
  CHECK(spaced.rfind("com.redgem.mygame_", 0) == 0);
  CHECK(dashed.rfind("com.redgem.mygame_", 0) == 0);
  CHECK(spaced != dashed);
  CHECK(spaced != android_package_name("games/mygame"));
  CHECK(spaced == android_package_name("elsewhere/My Game"));  // the same game, wherever it is
  CHECK(android_package_name("games/---").rfind("com.redgem.game_", 0) == 0);
}

TEST_CASE("an app is named by its game's id, unless the game gives the app a package of its own") {
  GameSettings settings;
  // No id: the folder's name, as ever.
  CHECK(android_package_for(settings, "games/platformer") == "com.redgem.platformer");
  // An id that reads as an app's id is the app's id; the folder no longer matters.
  settings.id = "com.mystudio.coin_rush";
  CHECK(android_package_for(settings, "games/platformer") == "com.mystudio.coin_rush");
  CHECK(android_package_for(settings, "elsewhere/Renamed") == "com.mystudio.coin_rush");
  // Any other id is made into one, the same wherever the game is.
  settings.id = "coin-rush-3fa2c1b0";
  const std::string made = android_package_for(settings, "games/platformer");
  CHECK(made == android_package_from("coin-rush-3fa2c1b0"));
  CHECK(made.rfind("com.redgem.coinrush3fa2c1b0_", 0) == 0);
  CHECK(valid_android_package(made));
  CHECK(made == android_package_for(settings, "elsewhere/Renamed"));
  settings.id = "com.9lives";  // dots, but no app's id: a part starts with a digit
  CHECK(valid_android_package(android_package_for(settings, "games/platformer")));
  CHECK(android_package_for(settings, "games/platformer") != "com.9lives");
  settings.id = "coins";
  CHECK(android_package_for(settings, "games/platformer") == "com.redgem.coins");
  // What the game says of its app comes first.
  settings.android.package = "com.other.app";
  CHECK(android_package_for(settings, "games/platformer") == "com.other.app");
}

TEST_CASE("the app packed from a game with an id carries it, and a bad id stops the packing") {
  const Scratch scratch;
  const std::map<std::string, std::filesystem::path> runtimes = {
      {"x86_64", scratch.file("built/libredgem.so", "engine")}};
  const std::filesystem::path game = scratch.dir / "My Game";
  std::filesystem::copy(fixture("games/sandbox"), game, std::filesystem::copy_options::recursive);
  std::ofstream(game / "game.json") << R"({"id": "com.mystudio.sandbox"})";
  std::string error;
  REQUIRE_MESSAGE(stage_android_game(game, runtimes, "stamp", scratch.dir / "stage", error), error);
  CHECK(read(scratch.dir / "stage" / "AndroidManifest.xml").find("package=\"com.mystudio.sandbox\"") !=
        std::string::npos);
  std::ofstream(game / "game.json") << R"({"id": "My Sandbox"})";
  CHECK_FALSE(stage_android_game(game, runtimes, "stamp", scratch.dir / "invalid-stage", error));
  CHECK(error.find("game.json: id must look like") == 0);
}

TEST_CASE("the manifest describes a full-screen native activity running the engine") {
  const std::string manifest = android_manifest("com.redgem.mygame", "Tom & Jerry <3>");
  CHECK(manifest.find("package=\"com.redgem.mygame\"") != std::string::npos);
  CHECK(manifest.find("android:label=\"Tom &amp; Jerry &lt;3&gt;\"") != std::string::npos);
  CHECK(manifest.find("android.app.NativeActivity") != std::string::npos);
  CHECK(manifest.find("android:name=\"android.app.lib_name\" android:value=\"redgem\"") != std::string::npos);
  CHECK(manifest.find("glEsVersion=\"0x00030000\"") != std::string::npos);
  CHECK(manifest.find("android:allowBackup=\"false\"") != std::string::npos);  // saves stay on the device
  // The on-screen keyboard covers the game, which does not move or shrink under it.
  CHECK(manifest.find("android:windowSoftInputMode=\"stateHidden|adjustNothing\"") != std::string::npos);
}

#ifndef _WIN32  // (Windows keeps who may read a file elsewhere than in these bits.)
TEST_CASE("a file kept to its owner is one nobody else on the machine can read") {
  const Scratch scratch;
  const std::filesystem::path keystore = scratch.dir / "debug.keystore";
  std::ofstream(keystore) << "a key";
  std::filesystem::permissions(keystore, std::filesystem::perms::all);
  keep_to_owner(keystore);
  const auto owner_only = std::filesystem::perms::owner_read | std::filesystem::perms::owner_write;
  CHECK(std::filesystem::status(keystore).permissions() == owner_only);
}
#endif

TEST_CASE("the SDK's tools are found in its newest build-tools and platform, or what is missing is said") {
  const Scratch scratch;
  std::string error;
  CHECK_FALSE(find_android_tools({}, error).has_value());
  CHECK(error.find("ANDROID_HOME") != std::string::npos);

  for (const char* tool : {"aapt", "aapt2", "zipalign", "apksigner"}) {
    scratch.file(std::filesystem::path("build-tools/34.0.0") / tool);
    scratch.file(std::filesystem::path("build-tools/35.0.0") / tool);
  }
  CHECK_FALSE(find_android_tools(scratch.dir, error).has_value());  // no platform yet
  CHECK(error.find("android.jar") != std::string::npos);
  scratch.file("platforms/android-9/android.jar");  // older, though "9" sorts after "35" as text
  scratch.file("platforms/android-35/android.jar");
  const auto tools = find_android_tools(scratch.dir, error);
  REQUIRE(tools.has_value());
  CHECK(tools->aapt2 == scratch.dir / "build-tools/35.0.0/aapt2");
  CHECK(tools->platform == scratch.dir / "platforms/android-35/android.jar");
}

TEST_CASE("the engines built for Android are found by kind of processor") {
  const Scratch scratch;
  CHECK(android_runtimes(scratch.dir / "nowhere").empty());
  scratch.file("arm64-v8a/libredgem.so");
  scratch.file("x86_64/libredgem.so");
  scratch.file("notes/readme.txt");
  const auto runtimes = android_runtimes(scratch.dir);
  REQUIRE(runtimes.size() == 2);
  CHECK(runtimes.at("arm64-v8a") == scratch.dir / "arm64-v8a/libredgem.so");
}

#ifndef _WIN32  // (Android games are built on Linux: elsewhere the build stops before it looks.)
TEST_CASE("an Android build given its own players' folder looks for them there") {
  const Scratch scratch;
  const std::filesystem::path elsewhere = scratch.dir / "test-runtimes";
  std::string error;
  CHECK_FALSE(build_game_for(fixture("games/sandbox"), scratch.dir / "out", BuildTarget::Android, error,
                             {AndroidFormat::Apk, elsewhere}));
  CHECK(error.find(elsewhere.string()) != std::string::npos);
}
#endif

TEST_CASE("a game is packed into an APK as one archive asset, listed as the one file the app unpacks") {
  const Scratch scratch;
  const std::map<std::string, std::filesystem::path> runtimes = {
      {"x86_64", scratch.file("built/libredgem.so", "engine")}};
  const std::filesystem::path stage = scratch.dir / "stage";
  std::string error;
  REQUIRE_MESSAGE(stage_android_game(fixture("games/sandbox"), runtimes, "stamp-1", stage, error), error);
  CHECK(read(stage / "assets/game.files") == std::string(kArchiveFileName) + "\n");
  CHECK_FALSE(std::filesystem::exists(stage / "assets/game"));
  const auto archive = GameArchive::open(stage / "assets" / kArchiveFileName, error);
  REQUIRE_MESSAGE(archive.has_value(), error);
  CHECK(archive->entries().size() == shipped_files(fixture("games/sandbox")).size());
  CHECK(archive->find("scene.glb") != nullptr);
  CHECK(archive->find("scenes/level2.glb") != nullptr);
  CHECK(read(stage / "assets/game.stamp") == "stamp-1");

  // Packed, a name the APK's packer would leave out or its list could not hold is no matter.
  const std::filesystem::path game = scratch.dir / "My Game";
  std::filesystem::copy(fixture("games/sandbox"), game, std::filesystem::copy_options::recursive);
  std::filesystem::create_directories(game / "_shared");
  std::ofstream(game / "_shared" / "data.txt") << "x";
  const std::filesystem::path shared_stage = scratch.dir / "shared-stage";
  REQUIRE_MESSAGE(stage_android_game(game, runtimes, "stamp-2", shared_stage, error), error);
  const auto with_shared = GameArchive::open(shared_stage / "assets" / kArchiveFileName, error);
  REQUIRE_MESSAGE(with_shared.has_value(), error);
  CHECK(with_shared->find("_shared/data.txt") != nullptr);
}

TEST_CASE(
    "a game kept loose is laid out as an APK's contents: its files, their list, a stamp, the engine, the manifest") {
  const Scratch scratch;
  const std::map<std::string, std::filesystem::path> runtimes = {
      {"x86_64", scratch.file("built/libredgem.so", "engine")}};
  const std::filesystem::path stage = scratch.dir / "stage";
  std::string error;
  REQUIRE_MESSAGE(stage_android_game(fixture("games/sandbox"), runtimes, "stamp-1", stage, error, GameLayout::Loose),
                  error);

  CHECK(std::filesystem::exists(stage / "assets/game/scene.glb"));
  CHECK(read(stage / "lib/x86_64/libredgem.so") == "engine");
  CHECK(read(stage / "assets/game.stamp") == "stamp-1");
  CHECK(read(stage / "assets/licenses/LICENSE").find("MIT License") != std::string::npos);  // travels inside the app
  CHECK(read(stage / "AndroidManifest.xml").find("com.redgem.sandbox") != std::string::npos);
  // Every file of the game is listed, by its path inside the APK's assets.
  const std::string listing = read(stage / "assets/game.files");
  CHECK(listing.find("game/scene.glb\n") != std::string::npos);
  CHECK(listing.find("game/scenes/level2.glb\n") != std::string::npos);
  std::size_t listed = 0;
  for (const char c : listing) listed += c == '\n' ? 1 : 0;
  std::size_t copied = 0;
  for (const auto& entry : std::filesystem::recursive_directory_iterator(stage / "assets/game")) {
    copied += entry.is_regular_file() ? 1 : 0;
  }
  CHECK(listed == copied);

  // Hidden files and editors' backups are not part of a game.
  const std::filesystem::path game = scratch.dir / "My Game";
  std::filesystem::copy(fixture("games/sandbox"), game, std::filesystem::copy_options::recursive);
  std::ofstream(game / ".gitignore") << "x";
  std::filesystem::create_directories(game / ".git");
  std::ofstream(game / ".git" / "config") << "x";
  std::ofstream(game / "scripts" / "probe.rb~") << "x";
  std::ofstream(game / "release.keystore") << "the developer's signing key";  // never leaves their machine
  std::ofstream(game / "upload.jks") << "another";
  const auto second_stage = scratch.dir / "second-stage";
  REQUIRE_MESSAGE(stage_android_game(game, runtimes, "stamp-2", second_stage, error, GameLayout::Loose), error);
  const std::string tidy = read(second_stage / "assets/game.files");
  CHECK(tidy == listing);
  CHECK_FALSE(std::filesystem::exists(second_stage / "assets/game/.gitignore"));
  CHECK_FALSE(std::filesystem::exists(second_stage / "assets/game/.git"));
  CHECK_FALSE(std::filesystem::exists(second_stage / "assets/game/release.keystore"));
  CHECK_FALSE(std::filesystem::exists(second_stage / "assets/game/upload.jks"));
  // A folder the SDK would silently leave out is refused, by name.
  std::filesystem::create_directories(game / "_shared");
  std::ofstream(game / "_shared" / "data.txt") << "x";
  CHECK_FALSE(stage_android_game(game, runtimes, "s", scratch.dir / "skipped-stage", error, GameLayout::Loose));
  CHECK(error.find("_shared/data.txt") != std::string::npos);

  // What cannot be packed is refused with a reason.
  CHECK_FALSE(stage_android_game(scratch.dir, runtimes, "s", stage, error));
  CHECK(error.find("is not a game") != std::string::npos);
  CHECK_FALSE(stage_android_game(fixture("games/sandbox"), {}, "s", stage, error));
  CHECK(error.find("build_runtime.sh") != std::string::npos);
}

TEST_CASE("Android staging refuses to reuse a folder and leaves its contents intact") {
  const Scratch scratch;
  const auto file = scratch.file(".redgem-apk-stage/keep.txt", "belongs to the user");
  const auto stage = file.parent_path();
  const std::map<std::string, std::filesystem::path> runtimes = {
      {"x86_64", scratch.file("built/libredgem.so", "engine")}};
  std::string error;
  CHECK_FALSE(stage_android_game(fixture("games/sandbox"), runtimes, "stamp", stage, error));
  CHECK(error.find(kFolderOccupied) != std::string::npos);
  CHECK(read(file) == "belongs to the user");
  CHECK_FALSE(std::filesystem::exists(stage / "assets"));
}

TEST_CASE("reserving a temporary folder retries a collision and cleans only the new folder") {
  const Scratch scratch;
  const auto existing = scratch.file("stage-fixed/keep.txt", "keep");
  std::string error;
  std::filesystem::path reserved;
  {
    const ReservedFolder folder(scratch.dir, "stage-", error, "fixed");
    REQUIRE_MESSAGE(!folder.path().empty(), error);
    reserved = folder.path();
    CHECK(reserved != existing.parent_path());
    CHECK(std::filesystem::is_directory(reserved));
    CHECK(read(existing) == "keep");
  }
  CHECK_FALSE(std::filesystem::exists(reserved));
  CHECK(read(existing) == "keep");
}

TEST_CASE("an Android build reclaims marked stale stages and leaves live or unrelated folders alone") {
  const Scratch scratch;
#ifndef _WIN32
  std::filesystem::permissions(scratch.dir, std::filesystem::perms::owner_all);
#endif
  std::string error;
  const auto unrelated = scratch.file(std::string(android_stage::kPrefix) + "other/keep.txt", "keep");
  const auto stale = scratch.dir / (std::string(android_stage::kPrefix) + "stale");
  REQUIRE(std::filesystem::create_directory(stale));
  REQUIRE(write_text_file(stale / android_stage::kOwnerFile, android_stage::kOwnerSignature, error));
  const std::map<std::string, std::filesystem::path> runtimes = {
      {"x86_64", scratch.file("built/libredgem.so", "engine")}};
  const auto payload = stale / android_stage::kPackageFolder;
  REQUIRE(std::filesystem::create_directory(payload));
  REQUIRE(write_text_file(payload / "copy.bin", "discard", error));
  REQUIRE(write_text_file(stale / ".DS_Store", "metadata", error));

  const auto cache = std::filesystem::canonical(scratch.dir);
  const android_stage::Folder live(cache, error);
  REQUIRE_MESSAGE(!live.path().empty(), error);
  CHECK_FALSE(std::filesystem::exists(stale));
  CHECK(read(unrelated) == "keep");
  std::filesystem::path next;
  {
    const android_stage::Folder failed(cache, error);
    next = failed.path();
    REQUIRE_MESSAGE(!next.empty(), error);
    const auto broken = next / android_stage::kPackageFolder;
    REQUIRE(std::filesystem::create_directory(broken));
    REQUIRE(write_text_file(broken / "partial.bin", "partial build", error));
    CHECK_FALSE(stage_android_game(fixture("games/sandbox"), runtimes, "stamp", broken, error));
    CHECK(std::filesystem::is_directory(live.path()));
    CHECK(read(unrelated) == "keep");
  }
  CHECK_FALSE(std::filesystem::exists(next));
  CHECK(std::filesystem::is_directory(live.path()));
}

TEST_CASE("Android cache sweeps an incomplete reservation and skips paths it cannot prove safe") {
  const Scratch scratch;
  std::string error;
#ifndef _WIN32
  std::filesystem::permissions(scratch.dir, std::filesystem::perms::owner_all);
#endif
  const std::string prefix = android_stage::kPrefix;
  const auto orphan = scratch.dir / (prefix + "12345");
  REQUIRE(std::filesystem::create_directory(orphan));
  REQUIRE(write_text_file(orphan / android_stage::kPendingOwnerFile, "partial marker", error));
  const auto wrong = scratch.file(prefix + "wrong/" + android_stage::kOwnerFile,
                                  std::string(android_stage::kOwnerSignature) + "extra");
  const auto unavailable =
      scratch.file(prefix + "unavailable/" + android_stage::kOwnerFile, android_stage::kOwnerSignature);
  REQUIRE(std::filesystem::create_directory(unavailable.parent_path() / android_stage::kLeaseFile));
#ifndef _WIN32
  const auto symlink = scratch.dir / (prefix + "link");
  std::filesystem::create_directory_symlink(unavailable.parent_path(), symlink);
#endif

  const android_stage::Folder next(std::filesystem::canonical(scratch.dir), error);
  REQUIRE_MESSAGE(!next.path().empty(), error);
  CHECK_FALSE(std::filesystem::exists(orphan));
  CHECK(std::filesystem::exists(wrong));
  CHECK(std::filesystem::exists(unavailable));
#ifndef _WIN32
  CHECK(std::filesystem::is_symlink(symlink));
#endif
}

TEST_CASE("Android staging uses a configured user cache without a temporary-directory fallback") {
  using android_stage::cache_root_on;
  using platform::Desktop;
  const Scratch scratch;
  const auto home = scratch.dir / "home";
  const auto named = scratch.dir / "named";
  CHECK(cache_root_on(Desktop::Linux, {}, named) == named / "redgem" / "android-stage");
  CHECK(cache_root_on(Desktop::Linux, "relative", {}).empty());
  CHECK(cache_root_on(Desktop::Linux, home, named) == named / "redgem" / "android-stage");
  CHECK(cache_root_on(Desktop::Linux, home, "relative") == home / ".cache" / "redgem" / "android-stage");
  CHECK(cache_root_on(Desktop::Mac, home, named) == home / "Library" / "Caches" / "RedGem" / "android-stage");
  CHECK(cache_root_on(Desktop::Windows, home, named) == named / "RedGem" / "android-stage");
  CHECK(cache_root_on(Desktop::Windows, home, {}).empty());
}

#ifndef _WIN32
TEST_CASE("Android staging creates a private cache beneath a trusted directory") {
  namespace fs = std::filesystem;
  const Scratch scratch;
  fs::permissions(scratch.dir, fs::perms::owner_all);
  const auto cache = fs::canonical(scratch.dir) / ".cache" / "redgem" / "android-stage";
  std::string error;
  const android_stage::Folder owned(cache, error);
  REQUIRE_MESSAGE(!owned.path().empty(), error);
  CHECK(fs::status(cache).permissions() == fs::perms::owner_all);
  CHECK(read(owned.path() / android_stage::kOwnerFile) == android_stage::kOwnerSignature);
  CHECK_FALSE(fs::exists(owned.path() / android_stage::kPendingOwnerFile));
}

TEST_CASE("Android staging resolves linked parents and rejects unsafe cache directories") {
  namespace fs = std::filesystem;
  const Scratch scratch;
  fs::permissions(scratch.dir, fs::perms::owner_all);
  const auto home = fs::canonical(scratch.dir);
  const auto parent = home / "cache";
  REQUIRE(fs::create_directory(parent));
  const auto cache = parent / "android-stage";
  REQUIRE(fs::create_directory(cache));
  fs::permissions(cache, fs::perms::owner_all);
  std::string error;
  for (const auto shared : {fs::perms::group_write, fs::perms::others_write}) {
    fs::permissions(parent, fs::perms::owner_all | shared);
    const android_stage::Folder unsafe(cache, error);
    CHECK(unsafe.path().empty());
    CHECK(fs::is_empty(cache));
  }
  fs::permissions(parent, fs::perms::owner_all);
  fs::permissions(cache, fs::perms::owner_all | fs::perms::group_read);
  const android_stage::Folder readable(cache, error);
  CHECK(readable.path().empty());
  const auto link = home / "linked";
  fs::create_directory_symlink(parent, link);
  const android_stage::Folder linked(link / "new-stage", error);
  REQUIRE_MESSAGE(!linked.path().empty(), error);
  CHECK(linked.path().parent_path() == parent / "new-stage");
  const auto cache_link = parent / "cache-link";
  fs::create_directory_symlink(cache, cache_link);
  const android_stage::Folder redirected(cache_link, error);
  CHECK(redirected.path().empty());
  CHECK(fs::is_empty(cache));
}

TEST_CASE("Android staging refuses a cache directory owned by another user") {
  if (::geteuid() == 0) return;
  std::string error;
  const android_stage::Folder foreign("/usr", error);
  CHECK(foreign.path().empty());
  CHECK(error.find("cache must belong to the current user") != std::string::npos);
}
#endif

TEST_CASE("a game says its own app id, version and signing key in game.json") {
  const Scratch scratch;
  AndroidSettings settings;
  std::string error;
  // Nothing said: nothing to use.
  REQUIRE(read_android_settings(scratch.dir, settings, error));
  CHECK(settings.package.empty());
  CHECK(settings.version_code == 1);
  CHECK(settings.keystore.empty());

  scratch.file("game.json", R"({"title": "Mine", "android": {"package": "com.mystudio.my_game", "version_code": 7,
                                "version_name": "1.4", "keystore": "keys/release.keystore", "key_alias": "mine"}})");
  REQUIRE_MESSAGE(read_android_settings(scratch.dir, settings, error), error);
  CHECK(settings.package == "com.mystudio.my_game");
  CHECK(settings.version_code == 7);
  CHECK(settings.version_name == "1.4");
  CHECK(settings.keystore == "keys/release.keystore");
  CHECK(settings.key_alias == "mine");
  const std::string manifest = android_manifest(settings.package, "Mine", settings);
  CHECK(manifest.find("package=\"com.mystudio.my_game\"") != std::string::npos);
  CHECK(manifest.find("android:versionCode=\"7\" android:versionName=\"1.4\"") != std::string::npos);

  // What cannot be used is refused, saying what is wrong.
  for (const char* bad : {R"({"android": {"package": "MyGame"}})", R"({"android": {"package": "com..game"}})",
                          R"({"android": {"package": "com.9lives"}})", R"({"android": {"version_code": 0}})",
                          R"({"android": {"version_code": "three"}})", R"({"android": {"keystore": "k.keystore"}})",
                          R"({"android": "yes"})"}) {
    CAPTURE(bad);
    scratch.file("game.json", bad);
    CHECK_FALSE(read_android_settings(scratch.dir, settings, error));
    CHECK(error.find("game.json") != std::string::npos);
  }
}

TEST_CASE("a game is signed with its developer's key when it names one, else with this machine's") {
  const Scratch scratch;
  const std::filesystem::path engine_key = scratch.dir / "engine.keystore";
  std::string error;
  AndroidSettings plain;
  const auto engines = signing_key_for(scratch.dir, plain, engine_key, error);
  REQUIRE(engines.has_value());
  CHECK(engines->keystore == engine_key);  // (made on first use)

  AndroidSettings own;
  own.keystore = "keys/release.keystore";
  own.key_alias = "mine";
  platform::set_environment(kKeystorePasswordVariable, "", true);
  CHECK_FALSE(signing_key_for(scratch.dir, own, engine_key, error).has_value());
  CHECK(error.find("does not exist") != std::string::npos);
  scratch.file("keys/release.keystore");
  CHECK_FALSE(signing_key_for(scratch.dir, own, engine_key, error).has_value());
  CHECK(error.find(kKeystorePasswordVariable) != std::string::npos);  // where the password goes

  platform::set_environment(kKeystorePasswordVariable, "secret", true);
  platform::set_environment(kKeyPasswordVariable, "", true);
  const auto theirs = signing_key_for(scratch.dir, own, engine_key, error);
  REQUIRE(theirs.has_value());
  CHECK(theirs->keystore == std::filesystem::absolute(scratch.dir / "keys/release.keystore"));
  CHECK(theirs->alias == "mine");
  CHECK(theirs->store_password_variable == kKeystorePasswordVariable);
  CHECK(theirs->key_password_variable == kKeystorePasswordVariable);  // the key's own was not given
  platform::set_environment(kKeyPasswordVariable, "another", true);
  CHECK(signing_key_for(scratch.dir, own, engine_key, error)->key_password_variable == kKeyPasswordVariable);
  platform::set_environment(kKeystorePasswordVariable, "", true);
  platform::set_environment(kKeyPasswordVariable, "", true);
}

TEST_CASE("an app id's parts each start with a small letter, and none is empty") {
  const Scratch scratch;
  AndroidSettings settings;
  std::string error;
  for (const char* good : {"com.game", "a.b", "com.my_studio.game_2", "c0m.g4me"}) {
    CAPTURE(good);
    scratch.file("game.json", std::string(R"({"android": {"package": ")") + good + R"("}})");
    CHECK_MESSAGE(read_android_settings(scratch.dir, settings, error), error);
    CHECK(settings.package == good);
  }
  for (const char* bad :
       {"game", ".com.game", "com.game.", "com.Game", "com._game", "com.my-game", "com.my game", "com.game.2d"}) {
    CAPTURE(bad);
    scratch.file("game.json", std::string(R"({"android": {"package": ")") + bad + R"("}})");
    CHECK_FALSE(read_android_settings(scratch.dir, settings, error));
    CHECK(error.find("android.package") != std::string::npos);
  }
  // An id longer than Android takes, however well made.
  scratch.file("game.json", R"({"android": {"package": "com.)" + std::string(kTooLongPackagePart, 'a') + R"("}})");
  CHECK_FALSE(read_android_settings(scratch.dir, settings, error));
}

TEST_CASE("what a game's android section gets wrong is named") {
  const Scratch scratch;
  AndroidSettings settings;
  std::string error;
  const auto complaint = [&](const char* json) {
    scratch.file("game.json", json);
    CHECK_FALSE(read_android_settings(scratch.dir, settings, error));
    return error;
  };
  CHECK(complaint(R"({"android": []})") == "game.json: android must be a section ({ ... })");
  CHECK(complaint(R"({"android": {"package": 7}})") == "game.json: android.package must be a text");
  CHECK(complaint(R"({"android": {"version_name": 2}})") == "game.json: android.version_name must be a text");
  CHECK(complaint(R"({"android": {"key_alias": true}})") == "game.json: android.key_alias must be a text");
  CHECK(complaint(R"({"android": {"version_code": 1.5}})").find("android.version_code") != std::string::npos);
  CHECK(complaint(R"({"android": {"keystore": "k.jks"}})").find("android.key_alias is needed") != std::string::npos);
  // A file that is not JSON, or says nothing about Android, is a game with nothing to say.
  scratch.file("game.json", "{ not json");
  CHECK(read_android_settings(scratch.dir, settings, error));
  scratch.file("game.json", R"({"title": "Mine"})");
  CHECK(read_android_settings(scratch.dir, settings, error));
  CHECK(settings.version_name.empty());  // the game's own version, or 1.0
  CHECK(android_version_name(settings, {}) == "1.0");
}

TEST_CASE("an app's id starts with a letter and tells apart names that differ only in what it drops") {
  CHECK(android_package_name("games/42") == "com.redgem.game42");
  CHECK(android_package_name("games/Maze") != android_package_name("games/maze"));
  CHECK(android_package_name("games/Maze").rfind("com.redgem.maze_", 0) == 0);
  const std::string id = android_package_name("games/My Game");
  CHECK(id.size() == std::string("com.redgem.mygame_").size() + kIdDigits);
  CHECK(id.find_first_not_of("0123456789abcdef", id.size() - kIdDigits) == std::string::npos);
}

TEST_CASE("an app holds no file a link points at, and no file whose name would break its list of files") {
  const Scratch scratch;
  const std::map<std::string, std::filesystem::path> runtimes = {
      {"x86_64", scratch.file("built/libredgem.so", "engine")}};
  const std::filesystem::path stage = scratch.dir / "stage";
  const std::filesystem::path game = scratch.dir / "game_src";
  std::filesystem::copy(fixture("games/sandbox"), game, std::filesystem::copy_options::recursive);
  scratch.file("outside/passwords.txt", "secret");
  std::filesystem::create_symlink(scratch.dir / "outside" / "passwords.txt", game / "linked.txt");
  std::filesystem::create_directory_symlink(scratch.dir / "outside", game / "linked_folder");
  std::string error;
  REQUIRE_MESSAGE(stage_android_game(game, runtimes, "stamp", stage, error, GameLayout::Loose), error);
  CHECK(std::filesystem::exists(stage / "assets/game/scene.glb"));
  CHECK_FALSE(std::filesystem::exists(stage / "assets/game/linked.txt"));
  CHECK_FALSE(std::filesystem::exists(stage / "assets/game/linked_folder"));
  CHECK(read(stage / "assets/game.files").find("linked") == std::string::npos);

#ifndef _WIN32  // (Windows has no file names with line breaks in them.)
  std::ofstream(game / "scripts" / "two\nlines.rb") << "x";
  CHECK_FALSE(stage_android_game(game, runtimes, "stamp", scratch.dir / "invalid-stage", error, GameLayout::Loose));
  CHECK(error.find("line break") != std::string::npos);
  CHECK(error.find("scripts") != std::string::npos);
#endif
}

TEST_CASE("an app asks for the network only when its game goes online") {
  CHECK(android_manifest("com.redgem.game", "Game").find("android.permission.INTERNET") == std::string::npos);
  AndroidAppLook online;
  online.network = true;
  CHECK(android_manifest("com.redgem.game", "Game", {}, online).find("android.permission.INTERNET") !=
        std::string::npos);
}

TEST_CASE("an app's version is the Android section's, else the game's, else 1.0") {
  AndroidSettings settings;
  AndroidAppLook look;
  CHECK(android_version_name(settings, look) == "1.0");
  look.version = "2.3.1-beta.1";
  CHECK(android_version_name(settings, look) == "2.3.1-beta.1");
  CHECK(android_manifest("com.redgem.game", "Game", settings, look).find("android:versionName=\"2.3.1-beta.1\"") !=
        std::string::npos);
  settings.version_name = "2.3";
  CHECK(android_version_name(settings, look) == "2.3");
}

TEST_CASE("a game with an icon gets launcher icons at every density, and its manifest names them") {
  const Scratch scratch;
  const std::map<std::string, std::filesystem::path> runtimes = {
      {"x86_64", scratch.file("built/libredgem.so", "engine")}};
  const std::filesystem::path game = scratch.dir / "game_src";
  std::filesystem::copy(fixture("games/sandbox"), game, std::filesystem::copy_options::recursive);
  const Image picture = GenImageColor(kIconSide, kIconSide, kGreen);
  REQUIRE(ExportImage(picture, (game / "icon.png").string().c_str()));
  UnloadImage(picture);
  std::ofstream(game / "game.json") << R"({"icon": "icon.png", "version": "1.5.0", "network": true})";
  const std::filesystem::path stage = scratch.dir / "stage";
  std::string error;
  REQUIRE_MESSAGE(stage_android_game(game, runtimes, "stamp", stage, error), error);
  for (const auto& [density, side] : kLauncherIconSides) {
    const std::string png = read(stage / "res" / (std::string("mipmap-") + density) / "ic_launcher.png");
    const auto size = encoded_image_size(reinterpret_cast<const std::uint8_t*>(png.data()), png.size());
    REQUIRE(size);
    CHECK(size->width == static_cast<std::uint32_t>(side));
    CHECK(size->height == static_cast<std::uint32_t>(side));
  }
  const std::string manifest = read(stage / "AndroidManifest.xml");
  CHECK(manifest.find("android:icon=\"@mipmap/ic_launcher\"") != std::string::npos);
  CHECK(manifest.find("android:versionName=\"1.5.0\"") != std::string::npos);
  CHECK(manifest.find("android.permission.INTERNET") != std::string::npos);
  // A game without one has none, and no icon in its manifest.
  std::ofstream(game / "game.json") << R"({"version": "1.5.0"})";
  const auto second_stage = scratch.dir / "stage-without-icon";
  REQUIRE_MESSAGE(stage_android_game(game, runtimes, "stamp", second_stage, error), error);
  CHECK_FALSE(std::filesystem::exists(second_stage / "res"));
  CHECK(read(second_stage / "AndroidManifest.xml").find("android:icon") == std::string::npos);
}

TEST_CASE("bundletool is found as a .jar named by the environment, or as a program on the PATH") {
  const Scratch scratch;
  std::string error;
  const std::filesystem::path jar = scratch.file("tools/bundletool-all.jar", "jar");
  CHECK(find_bundletool(jar.string(), "", error) == "java -jar '" + jar.string() + "'");
#ifndef _WIN32  // (Android apps are packed with a POSIX shell: its PATH and its runnable files.)
  const std::filesystem::path program = scratch.file("bin/bundletool", "#!/bin/sh");
  CHECK_FALSE(find_bundletool("", program.parent_path().string(), error));  // a file that may not run is none
  std::filesystem::permissions(program, std::filesystem::perms::owner_exec, std::filesystem::perm_options::add);
  CHECK(find_bundletool("", "/nowhere:" + program.parent_path().string(), error) == "'" + program.string() + "'");
  CHECK_FALSE(find_bundletool("", "/nowhere", error));
  CHECK(error.find(kBundletoolVariable) != std::string::npos);
#endif
  // A variable naming no file is said, rather than passed over for what the PATH has.
  CHECK_FALSE(find_bundletool("/nowhere/bundletool.jar", (scratch.dir / "bin").string(), error));
  CHECK(error.find("/nowhere/bundletool.jar") != std::string::npos);
}

TEST_CASE("an App Bundle is linked for a bundle, laid out as its one module, made and signed") {
  const Scratch scratch;
  AndroidTools tools;
  tools.aapt2 = "/sdk/aapt2";
  tools.platform = "/sdk/android.jar";
  const SigningKey key{"/keys/release.keystore", "mine", "STORE_PASSWORD", "KEY_PASSWORD"};
  const auto steps = bundle_commands(tools, "bundletool", scratch.dir, key, "/out/game.aab");
  std::string all;
  for (const PackingStep& step : steps) all += step.command + "\n";
  CHECK(steps.front().command.find("link") != std::string::npos);
  CHECK(steps.front().command.find("--proto-format") != std::string::npos);
  CHECK(all.find("unzip") != std::string::npos);
  CHECK(all.find("manifest") != std::string::npos);
  CHECK(all.find("bundletool build-bundle") != std::string::npos);
  CHECK(steps.back().command.rfind("jarsigner", 0) == 0);
  CHECK(steps.back().command.find("-storepass:env 'STORE_PASSWORD'") != std::string::npos);
  CHECK(steps.back().command.find("'/out/game.aab'") != std::string::npos);
  // With a launcher icon, its resources are compiled first, and linked in.
  scratch.file("res/mipmap-mdpi/ic_launcher.png", "png");
  const auto with_icon = bundle_commands(tools, "bundletool", scratch.dir, key, "/out/game.aab");
  CHECK(with_icon.front().command.find("aapt2' compile --dir") != std::string::npos);
  CHECK(with_icon[1].command.find("compiled-res.zip") != std::string::npos);
}

TEST_CASE("an app goes online when its game says so, or when its scripts call the network unasked") {
  const Scratch scratch;
  const std::map<std::string, std::filesystem::path> runtimes = {
      {"x86_64", scratch.file("built/libredgem.so", "engine")}};
  const std::filesystem::path game = scratch.dir / "game_src";
  std::filesystem::copy(fixture("games/sandbox"), game, std::filesystem::copy_options::recursive);
  int attempt = 0;
  const auto asks_for_network = [&]() {
    const auto stage = scratch.dir / ("network-stage-" + std::to_string(attempt++));
    std::string error;
    REQUIRE_MESSAGE(stage_android_game(game, runtimes, "stamp", stage, error), error);
    return read(stage / "AndroidManifest.xml").find("android.permission.INTERNET") != std::string::npos;
  };
  CHECK_FALSE(scripts_use_network(game));
  CHECK_FALSE(asks_for_network());  // no network in its scripts, nothing said
  std::filesystem::create_directories(game / "scripts" / "online");
  std::ofstream(game / "scripts" / "online" / "lobby.rb")
      << "class Lobby < Behaviour\n  def start = Network.host\nend\n";
  CHECK(scripts_use_network(game));
  {
    test::LogCapture log;
    CHECK(asks_for_network());  // an existing game keeps the network, and is told to say so
    CHECK(log.contains("say \"network\": true in game.json"));
  }
  {
    std::ofstream(game / "game.json") << R"({"network": false})";
    test::LogCapture log;
    CHECK_FALSE(asks_for_network());  // said: kept offline, with a warning
    CHECK(log.contains("game.json says \"network\": false, yet the game's scripts use the network"));
  }
  {
    std::ofstream(game / "game.json") << R"({"network": true, "studio": "Pine Hill", "title": "Sandbox"})";
    test::LogCapture log;
    CHECK(asks_for_network());
    CHECK(log.count(log::Level::Warning) == 0);
  }
  std::filesystem::remove_all(game / "scripts" / "online");
  std::ofstream(game / "scripts" / "web.rb") << "HTTP.get(\"https://example.com\") { |r| r }\n";
  CHECK(scripts_use_network(game));  // web requests too
}

#ifndef _WIN32  // (Android apps are packed with a POSIX shell.)
TEST_CASE("an App Bundle is signed with whatever kind of key it is given, an EC one too") {
  if (std::system("command -v keytool >/dev/null 2>&1 && command -v jarsigner >/dev/null 2>&1 && "
                  "command -v jar >/dev/null 2>&1") != 0) {
    MESSAGE("no Java tools here: skipped");
    return;
  }
  const Scratch scratch;
  setenv("REDGEM_TEST_STORE_PASSWORD", "secret-store", 1);
  const SigningKey key{scratch.dir / "ec.keystore", "ec", "REDGEM_TEST_STORE_PASSWORD", "REDGEM_TEST_STORE_PASSWORD"};
  const std::string make_key = "keytool -genkeypair -keystore '" + key.keystore.string() +
                               "' -storepass:env REDGEM_TEST_STORE_PASSWORD -alias ec -keyalg EC -groupname secp256r1 "
                               "-validity 1 -dname CN=Test >/dev/null 2>&1";
  REQUIRE(std::system(make_key.c_str()) == 0);
  scratch.file("content/BundleConfig.pb", "x");
  const std::string make_bundle =
      "cd '" + scratch.dir.string() + "' && jar cfM unsigned.aab -C content . >/dev/null 2>&1";
  REQUIRE(std::system(make_bundle.c_str()) == 0);
  const auto steps = bundle_commands(AndroidTools{}, "bundletool", scratch.dir, key, scratch.dir / "game.aab");
  CHECK(steps.back().command.find("-sigalg") == std::string::npos);
  REQUIRE(std::system((steps.back().command + " >/dev/null 2>&1").c_str()) == 0);
  CHECK(std::system(("jarsigner -verify '" + (scratch.dir / "game.aab").string() + "' >/dev/null 2>&1").c_str()) == 0);
}
#endif
