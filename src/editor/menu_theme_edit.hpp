#pragma once

// The Menu panel's edits: game.json's "menu" section (how the game's menus look, see
// docs/scripting/gameplay.md), changed key by key, each change an undo step, and written back to
// game.json. The section holds the menus' theme ("theme") and each screen's own over it
// ("screens": {"title": {...}}).

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace redgem {

using MenuJson = nlohmann::ordered_json;

// Where a key of a theme is: in the menus' theme (`screen` empty) or in one screen's own, and its
// path in the theme ({"colors", "button"}).
struct ThemePlace {
  std::string screen;
  std::vector<std::string> path;
  bool operator==(const ThemePlace& other) const { return screen == other.screen && path == other.path; }
};

class MenuThemeEdit {
 public:
  static constexpr std::size_t kMostUndoSteps = 200;

  // The game's section as game.json has it now.
  explicit MenuThemeEdit(std::filesystem::path game_dir);

  const MenuJson& menu() const { return menu_; }
  // What the layer at that place sets the key to; null when it leaves the key to the layer under it.
  const MenuJson* value_at(const ThemePlace& place) const;
  // Sets a key: one undo step, unless `continuing` the last change of the same key (a drag). False,
  // with nothing changed, when a section on its path is not an object (game.json written by hand).
  bool set(const ThemePlace& place, MenuJson value, bool continuing = false);
  // Takes a key away (back to the layer under it); a section left empty goes too.
  void clear(const ThemePlace& place);
  // The next change is a step of its own, even of the key the last one changed (a drag let go).
  void end_gesture() { last_set_.reset(); }
  bool can_undo() const { return !undo_.empty(); }
  bool can_redo() const { return !redo_.empty(); }
  void undo();
  void redo();

  // Whether changes wait to be written to game.json.
  bool unsaved() const { return unsaved_; }
  // Writes the section into game.json; false, with why in `error`, when it could not.
  bool save(std::string& error);
  // Whether changes wait to be written, and were not refused as they are (a failed write is tried
  // again after the next change).
  bool save_due() const;
  // Why game.json could not be written, the last time; empty once it was.
  const std::string& save_error() const { return save_error_; }
  // Reads the section again when game.json was written by someone else (an agent, a text editor)
  // and no change waits to be written; the undo steps go. True when it read it again.
  bool reload_if_changed();
  // Bumped by every change: whoever shows the section shows it again.
  std::uint64_t version() const { return version_; }
  // The screens the section has a theme of their own for.
  std::vector<std::string> screens() const;

 private:
  void load();
  void changed();
  // The snapshot an undo step goes back to, unless it continues the last one.
  void remember(const ThemePlace& place, bool continuing);
  std::filesystem::path settings_file() const;

  std::filesystem::path game_dir_;
  MenuJson menu_ = MenuJson::object();
  std::vector<MenuJson> undo_;
  std::vector<MenuJson> redo_;
  std::optional<ThemePlace> last_set_;  // the key the last change set, which a drag goes on changing
  bool unsaved_ = false;
  std::uint64_t version_ = 0;
  std::optional<std::uint64_t> failed_version_;  // the version game.json could not be written with
  std::string save_error_;
  std::filesystem::file_time_type read_time_{};  // game.json's, as last read or written here
};

}  // namespace redgem
