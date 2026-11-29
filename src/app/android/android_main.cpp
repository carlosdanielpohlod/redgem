// The player's entry point on Android (the library a game's app loads, made of the runtime alone). The game's files
// travel inside the APK, packed into one asset (game.rgpak, see core/game_archive.hpp), or loose when the build kept
// them so; on the first run (and after every update) they are copied to the app's own storage, and the game plays
// from there.

#include <android/asset_manager.h>
#include <android/configuration.h>
#include <android_native_app_glue.h>
#include <unistd.h>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <new>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "app/android/android_bundle.hpp"
#include "app/android/android_soft_keyboard.hpp"
#include "app/crash_report.hpp"
#include "app/game_data_location.hpp"
#include "app/user_settings.hpp"
#include "app/window_presenter.hpp"
#include "app/bundled_game.hpp"
#include "app/game_texts.hpp"
#include "core/core_texts.hpp"
#include "core/game_archive.hpp"
#include "core/exit_codes.hpp"
#include "core/log.hpp"
#include "core/platform.hpp"
#include "core/translations.hpp"
#include "input/raylib_input_source.hpp"
#include "input/soft_keyboard_input_source.hpp"
#include "input/touch_input_source.hpp"
#include "storage/durable_file.hpp"

// The running activity, kept by raylib's Android layer.
extern "C" struct android_app* GetAndroidApp(void);

namespace {

using namespace redgem;

// Where what the engine keeps of its own (not of the game's) goes inside the app's storage. The
// game's save, settings, bindings and crash reports are kept in the storage itself, the app being
// the game (see app/game_data_location.hpp).
constexpr const char* kUserDataFolder = ".config/redgem";
constexpr std::size_t kCopyChunkBytes = 64 * 1024;
constexpr std::size_t kLanguageLetters = 2;  // of the language and the country the phone is set to ("pt", "BR")

std::string read_asset(AAssetManager* assets, const std::string& name) {
  AAsset* asset = AAssetManager_open(assets, name.c_str(), AASSET_MODE_BUFFER);
  if (asset == nullptr) return {};
  std::string text(static_cast<std::size_t>(AAsset_getLength(asset)), '\0');
  AAsset_read(asset, text.data(), text.size());
  AAsset_close(asset);
  return text;
}

// Streams an open asset into `to`; false when not all of it was written.
// (A read that failed partway: AAsset_read gives a negative count.)
bool stream_asset(AAsset* asset, const std::filesystem::path& to) {
  std::ofstream out(to, std::ios::binary);
  std::vector<char> chunk(kCopyChunkBytes);
  int count = AAsset_read(asset, chunk.data(), chunk.size());
  for (; count > 0; count = AAsset_read(asset, chunk.data(), chunk.size())) out.write(chunk.data(), count);
  out.close();
  return count == 0 && !out.fail();
}

// Copies an asset into `to` and pushes it to the disk: the stamp written after it can never
// outlive it in a power cut, or the app killed with the phone (its folders: sync_folders).
bool copy_asset(AAssetManager* assets, const std::string& name, const std::filesystem::path& to) {
  AAsset* asset = AAssetManager_open(assets, name.c_str(), AASSET_MODE_STREAMING);
  if (asset == nullptr) return false;
  std::error_code ignored;
  std::filesystem::create_directories(to.parent_path(), ignored);
  const bool written = stream_asset(asset, to);
  AAsset_close(asset);
  return written && durable::flush_file(to);
}

// The folders a copy of `path` (one the APK's list names) may have made or added to inside `home`:
// its own and each one above it, `home` too.
void add_folders_of(const std::string& path, const std::filesystem::path& home,
                    std::set<std::filesystem::path>& folders) {
  for (auto inside = std::filesystem::path(path).parent_path(); !inside.empty(); inside = inside.parent_path()) {
    folders.insert(home / inside);
  }
  folders.insert(home);
}

// Pushes the lists of files of `folders` to the disk, each once, so that the files copied stay
// where they are. (A folder that cannot be flushed is only a warning, as for durable::replace_file.)
void sync_folders(const std::set<std::filesystem::path>& folders) {
  for (const auto& folder : folders) {
    if (!durable::sync_folder(folder)) log::warning("the folder " + folder.string() + " could not be flushed to disk");
  }
}

// What a file says; nothing when it is not there.
std::string read_file(const std::filesystem::path& file) {
  std::ifstream in(file);
  std::stringstream text;
  text << in.rdbuf();
  return text.str();
}

// Copies the files the APK's list names into `home`. How many there were; 0, with the reason
// logged, when the game could not be unpacked.
int copy_game_files(AAssetManager* assets, const std::filesystem::path& home) {
  std::istringstream manifest(read_asset(assets, kAndroidManifestAsset));
  std::set<std::filesystem::path> folders;
  int copied = 0;
  for (std::string path; std::getline(manifest, path);) {
    if (path.empty()) continue;
    if (!copy_asset(assets, path, home / path)) {
      log::error("cannot unpack " + path);
      return 0;
    }
    add_folders_of(path, home, folders);
    ++copied;
  }
  if (copied == 0) log::error("the app carries no game files");
  sync_folders(folders);
  return copied;
}

// Whether the game of this very build is in the app's storage already: its stamp is the one kept there.
bool already_unpacked(const std::string& stamp, const std::filesystem::path& stamp_file) {
  return !stamp.empty() && read_file(stamp_file) == stamp;
}

// Copies the game out of the APK unless this build of it is already there.
bool unpack_game(AAssetManager* assets, const std::filesystem::path& home) {
  const std::string stamp = read_asset(assets, kAndroidStampAsset);
  const std::filesystem::path stamp_file = home / kAndroidStampAsset;
  if (already_unpacked(stamp, stamp_file)) return true;
  std::error_code ignored;
  std::filesystem::remove_all(home / kBundledGameFolder, ignored);
  std::filesystem::remove(home / kArchiveFileName, ignored);
  const int copied = copy_game_files(assets, home);
  if (copied == 0) return false;
  // Only now, the game on the disk whole, the stamp (if it cannot be written the game still runs:
  // it is only unpacked again next time).
  if (!durable::replace_file(stamp_file, stamp)) log::warning("cannot keep the stamp of the unpacked game");
  log::info("unpacked " + std::to_string(copied) + " game files");
  return true;
}

// How much wider than tall the screen is, held sideways.
float screen_aspect(const android_app* app) {
  const float one_side = static_cast<float>(AConfiguration_getScreenWidthDp(app->config));
  const float other_side = static_cast<float>(AConfiguration_getScreenHeightDp(app->config));
  // (A screen that does not say how large it is has no shape to follow.)
  const bool measured = one_side > 0.0f && other_side > 0.0f;
  return measured ? std::max(one_side, other_side) / std::min(one_side, other_side) : 0.0f;
}

// Two letters the configuration gives (a language, a country); empty when it gives none.
template <typename Read>
std::string two_letters(const android_app* app, Read read) {
  char letters[kLanguageLetters] = {};
  read(app->config, letters);
  return std::string(letters, strnlen(letters, kLanguageLetters));
}

// The language the phone is set to, with its country ("pt_BR"); empty when it says none.
std::string phone_language(const android_app* app) {
  const std::string language = two_letters(app, AConfiguration_getLanguage);
  const std::string country = two_letters(app, AConfiguration_getCountry);
  return platform::language_of_locale(country.empty() ? language : language + "_" + country);
}

// Plays a game with a phone's input: its fingers, on-screen controls for whoever has no gamepad,
// and the system's keyboard for its text fields.
int play_with_phone_input(const GameWindowOptions& options, android_app* app) {
  const RaylibInputSource devices;
  TouchInputSource touch_screen(devices);
  AndroidSoftKeyboard keyboard(app);
  SoftKeyboardInputSource input(touch_screen, keyboard);
  keyboard.feed(input);
  return play_in_window(options, input);
}

// Plays the game that was unpacked into the app's storage, on the whole screen.
int play_unpacked_game(android_app* app, const std::filesystem::path& game) {
  GameWindowOptions options;
  options.game_dir = game;
  options.screen_aspect = screen_aspect(app);
  options.data_folder = players_data_folder(options.game_dir);
  const PlayerDisplay display = player_display(options.game_dir, game_data_files(options.data_folder).settings);
  options.display = display.display;
  options.display_kept_in = display.kept_in;
  return play_with_phone_input(options, app);
}

// Plays the game with the crash handling a shipped game has: a crash writes its report in the
// game's folder of the app's storage (crashes/, beside its save) and in the system's log, and the
// next run says in the log that the one before crashed (see app/crash_report.hpp).
int play_reporting_crashes(android_app* app, const std::filesystem::path& game) {
  add_core_texts();  // (why a game turned this machine away)
  add_game_texts();
  translations::use_language(phone_language(app));
  crash::install_crash_handling({game, players_data_folder(game), false});
  return play_unpacked_game(app, game);
}

// The unpacked game, opened (its archive checked and mounted, see app/bundled_game.hpp): the
// relative folder "game", in the working folder. Nothing, with the reason logged, when it cannot be.
std::optional<std::filesystem::path> open_unpacked_game() {
  std::string error;
  auto game = open_game_in(std::filesystem::path(), error);
  if (!game) log::error(error);
  return game;
}

// The unpacked game opened, then played; kExitFailure when it cannot be opened.
int open_and_play(android_app* app) {
  const auto game = open_unpacked_game();
  if (!game) return kExitFailure;
  return play_reporting_crashes(app, *game);
}

}  // namespace

int main(int, char**) {
  android_app* app = GetAndroidApp();
  const std::filesystem::path home = app->activity->internalDataPath;
  // The game's data lives in the app's storage: the engine is told where.
  platform::set_user_data_dir(home / kUserDataFolder);
  set_players_data_folder(home);
  // The game is played from a path relative to the app's storage ("game"), with that storage as
  // the working folder. It cannot be an absolute path: raylib opens every file it loads on Android
  // (pictures, sounds, music) through its own fopen, which first looks in the APK's assets and
  // then prepends the app's storage path to whatever name it was given, absolute or not. The
  // engine's own reading (the scene, the scripts, game.json) goes through the C++ library, which
  // resolves a relative path against the working folder. Changing to the storage folder is what
  // makes both mean the same file.
  const bool unpacked = chdir(home.c_str()) == 0 && unpack_game(app->activity->assetManager, home);
  if (!unpacked) {
    log::error("the game could not be unpacked into " + home.string());
    return kExitFailure;
  }
  try {
    return open_and_play(app);
  } catch (const std::bad_alloc&) {
    return crash::end_out_of_memory();
  } catch (const std::exception& error) {
    return crash::end_with_exception(error.what());
  }
}
