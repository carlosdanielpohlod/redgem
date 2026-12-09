// Building a game: which of its files go into a build.

#include "project/game_build.hpp"

#include <algorithm>
#include <cctype>

#include "app/game_settings.hpp"
#include "core/config.hpp"
#include "project/api_rbs.hpp"
#include "project/assistant_guide.hpp"

namespace redgem {
namespace {

// Of files that hold keys or certificates to sign apps with, in lowercase (they are compared so).
constexpr const char* kSigningKeyExtensions[] = {".keystore", ".jks", ".p12", ".pfx", ".pem", ".key"};
constexpr char kHiddenPrefix = '.';  // of files and folders that are not part of a game (.git, .env)
constexpr char kBackupSuffix = '~';  // of the copies editors leave behind

// Whether a file or folder of a game goes into a build of it. A copy of a game goes to other
// people: not what a link points at (that can be anything on the machine that builds), not hidden
// files and folders, not editors' backups nor what the editor is still writing, not a signing key
// left in the folder, not the guide to the game for whoever makes it (AGENTS.md and CLAUDE.md, see
// assistant_guide.hpp), not the game's tests.
// The file the game's own settings sign its app with, however game.json writes it: relative to
// the game or absolute, through "..", in another case where the system ignores case. Told by
// being the same file, not by its name. (A game.json with no keystore names nothing.)
struct Shipping {
  std::filesystem::path game_dir;
  std::filesystem::path keystore = keystore_of(game_dir);

  static std::filesystem::path keystore_of(const std::filesystem::path& game_dir) {
    const std::filesystem::path named = read_game_settings(game_dir).android.keystore;
    return named.empty() ? named : game_dir / named;  // (an absolute one stays as it is)
  }

  bool is_the_keystore(const std::filesystem::path& file) const {
    std::error_code fs_error;
    return !keystore.empty() && std::filesystem::equivalent(file, keystore, fs_error);
  }
};

bool is_leftover(const std::string& name) {
  return !name.empty() && (name.front() == kHiddenPrefix || name.back() == kBackupSuffix);
}

// Whether a file inside the game's folder is a type signature (RBS) of the sig folder at its top,
// for the maker's editor: the API's and the game's own. The folder's other files are the game's.
bool is_type_signature(const std::filesystem::path& inside) {
  return inside.parent_path() == tools::kSignaturesFolder && inside.extension() == tools::kSignaturesExtension;
}

// Whether a file is the guide of the game for whoever makes it: one of its files at the top of
// the game's folder, or a type signature (one of those names deeper in is the game's own, and
// ships).
bool is_makers_guide(const std::filesystem::path& file, const Shipping& shipping) {
  const std::filesystem::path inside = file.lexically_relative(shipping.game_dir);
  return inside == tools::kGuideFileName || inside == tools::kPointerFileName || is_type_signature(inside);
}

// Whether a file or folder is the game's tests folder, at the top of the game's folder: told by
// being the folder `redgem test` reads (in another case where the system ignores case). A folder
// of that name deeper in is the game's own, and ships.
bool is_game_tests(const std::filesystem::path& file, const Shipping& shipping) {
  std::error_code fs_error;
  return std::filesystem::equivalent(file, shipping.game_dir / config::kGameTestsDirName, fs_error);
}

// Whether the editor is still writing a file, under a name it takes off when it is done (a build
// may read the game while the editor saves it).
bool being_written(const std::filesystem::path& file) {
  const std::filesystem::path suffix = file.extension();
  return suffix == config::kSceneWritingSuffix || suffix == config::kAgentWritingSuffix;
}

bool ships(const std::filesystem::directory_entry& entry, const Shipping& shipping) {
  std::error_code fs_error;
  if (entry.is_symlink(fs_error) || is_leftover(entry.path().filename().string())) return false;
  if (being_written(entry.path())) return false;
  if (is_makers_guide(entry.path(), shipping) || is_game_tests(entry.path(), shipping)) return false;
  return !signing_key_file(entry.path()) && !shipping.is_the_keystore(entry.path());
}

std::string lowercase(std::string text) {
  for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return text;
}

// Whether a walk of a folder has more to look at (one that cannot go on is over).
bool still_walking(const std::filesystem::recursive_directory_iterator& walk, const std::error_code& fs_error) {
  return !fs_error && walk != std::filesystem::end(walk);
}

}  // namespace

std::vector<std::filesystem::path> shipped_files(const std::filesystem::path& game_dir) {
  std::vector<std::filesystem::path> files;
  std::error_code fs_error;
  std::error_code unreadable;  // (one entry that cannot be looked at does not end the walk)
  const Shipping shipping{game_dir};
  std::filesystem::recursive_directory_iterator walk(game_dir, fs_error);
  for (; still_walking(walk, fs_error); walk.increment(fs_error)) {
    if (!ships(*walk, shipping)) {
      walk.disable_recursion_pending();  // nothing inside a folder that stays behind is looked at
    } else if (walk->is_regular_file(unreadable)) {
      files.push_back(walk->path().lexically_relative(game_dir));
    }
  }
  std::sort(files.begin(), files.end());
  return files;
}

bool signing_key_file(const std::filesystem::path& file) {
  const std::string extension = lowercase(file.extension().string());
  return std::any_of(std::begin(kSigningKeyExtensions), std::end(kSigningKeyExtensions),
                     [&extension](const char* known) { return extension == known; });
}

}  // namespace redgem
