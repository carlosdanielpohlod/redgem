#pragma once

// What the Menu panel asks of the engine (ruby/engine/editor_preview_menu.rb). An engine of its
// own, with no scene, tells it the keys a theme has (what its fields are drawn from) and what is
// wrong with the "menu" section as it is edited. The game the editor plays shows a screen of its
// menu with that section, again after every change: the live preview.

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "editor/menu_theme_edit.hpp"

namespace redgem {

class Engine;

// A key of a theme, as the panel draws its field: its kind (a name of UI::Theme::Kinds: "color",
// "size", "share"..., or "enum"), whether it may be nothing (null), and the names an "enum" takes.
// A section has keys instead.
struct ThemeKey {
  std::string name;
  std::string kind;
  bool optional = false;
  std::vector<std::string> names;
  std::vector<ThemeKey> keys;
  bool section() const { return !keys.empty(); }
};

struct ThemeSchema {
  std::vector<ThemeKey> keys;           // in the order the theme lists them
  MenuJson defaults;                    // the engine's own look, key by key
  MenuJson colors;                      // the colors a theme may name: name -> [r, g, b]
  std::vector<std::string> option_ids;  // of the menus' own options, which icons go by
  std::vector<std::string> screens;     // every menu has
};

// The schema as EditorPreview.__menu_schema tells it.
ThemeSchema theme_schema_from(const MenuJson& json);

class MenuPreview {
 public:
  // The game's frames before its menu is shown: its scene scripts make their own menu as they start.
  static constexpr int kSettleFrames = 2;

  explicit MenuPreview(std::filesystem::path game_dir);
  ~MenuPreview();
  MenuPreview(const MenuPreview&) = delete;
  MenuPreview& operator=(const MenuPreview&) = delete;

  // Asked once; null, with error() saying why, when the engine could not tell it.
  const ThemeSchema* schema();
  // What cannot be used of the section, a line each; asked again only when `version` changed.
  const std::vector<std::string>& problems(const MenuJson& menu, std::uint64_t version);

  // The game the editor plays shows this screen of its menu, until the game stops or stop().
  void show(const std::string& screen) { screen_ = screen; }
  void stop() { screen_.clear(); }
  const std::string& screen() const { return screen_; }
  // Each frame: the game played (null when none) and the section as it is edited. The screen is
  // shown once the game has settled, and again whenever the section or the screen changed.
  void follow(Engine* runtime, const MenuJson& menu, std::uint64_t version);

  // Why the engine could not tell the schema or the problems; why the game played could not show
  // the screen (its scene has no camera to hold a menu, say).
  const std::string& error() const { return error_; }
  const std::string& show_error() const { return show_error_; }

 private:
  bool ready();
  // A game other than the one followed: nothing is shown in it yet.
  void meet(Engine* runtime);
  // Whether the game has played long enough, and shows something other than what is asked.
  bool due(std::uint64_t version);
  // Whether the game shows the screen asked for, with that version of the section.
  bool shows(std::uint64_t version) const;
  std::optional<std::string> ask(const std::string& method, const std::vector<std::string>& args);

  std::filesystem::path game_dir_;
  std::unique_ptr<Engine> engine_;
  bool engine_failed_ = false;  // (tried once: an engine that cannot start is not made every frame)
  std::optional<ThemeSchema> schema_;
  std::vector<std::string> problems_;
  std::optional<std::uint64_t> checked_version_;
  std::string screen_;
  Engine* runtime_ = nullptr;  // the game last followed
  int frames_ = 0;             // it has played since it was met, while a screen was asked for
  std::optional<std::uint64_t> shown_version_;
  std::string shown_screen_;
  std::string error_;
  std::string show_error_;
};

}  // namespace redgem
