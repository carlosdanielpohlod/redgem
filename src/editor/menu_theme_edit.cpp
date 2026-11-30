#include "editor/menu_theme_edit.hpp"

#include <system_error>
#include <utility>

#include "app/game_settings.hpp"

namespace redgem {
namespace {

constexpr const char* kThemeKey = "theme";
constexpr const char* kScreensKey = "screens";

// Where a place's layer is in the section: {"theme"}, or {"screens", "<screen>"}.
std::vector<std::string> layer_path(const ThemePlace& place) {
  if (place.screen.empty()) return {kThemeKey};
  return {kScreensKey, place.screen};
}

// The layer's path and then the key's.
std::vector<std::string> full_path(const ThemePlace& place) {
  std::vector<std::string> path = layer_path(place);
  path.insert(path.end(), place.path.begin(), place.path.end());
  return path;
}

std::filesystem::file_time_type write_time(const std::filesystem::path& file) {
  std::error_code error;
  const auto time = std::filesystem::last_write_time(file, error);
  return error ? std::filesystem::file_time_type{} : time;
}

// The value at that path (Json: MenuJson, or const MenuJson), or null when the path is not there.
template <typename Json>
Json* found(Json& json, const std::vector<std::string>& path) {
  Json* at = &json;
  for (const std::string& key : path) {
    if (!at->is_object()) return nullptr;
    const auto entry = at->find(key);
    if (entry == at->end()) return nullptr;
    at = &*entry;
  }
  return at;
}

// The object at that path, made (in place of whatever else was there) as it is walked.
MenuJson& made(MenuJson& json, const std::vector<std::string>& path) {
  MenuJson* at = &json;
  for (const std::string& key : path) {
    if (!at->is_object()) *at = MenuJson::object();
    at = &(*at)[key];
  }
  return *at;
}

// Takes the key at the end of the path away, and then every section the path leaves empty.
void erase(MenuJson& json, std::vector<std::string> path) {
  while (!path.empty()) {
    const std::string key = path.back();
    path.pop_back();
    MenuJson* parent = found(json, path);
    if (parent == nullptr || !parent->is_object()) return;
    parent->erase(key);
    if (!parent->empty()) return;
  }
}

}  // namespace

MenuThemeEdit::MenuThemeEdit(std::filesystem::path game_dir) : game_dir_(std::move(game_dir)) { load(); }

const MenuJson* MenuThemeEdit::value_at(const ThemePlace& place) const { return found(menu_, full_path(place)); }

void MenuThemeEdit::set(const ThemePlace& place, MenuJson value, bool continuing) {
  remember(place, continuing);
  made(menu_, full_path(place)) = std::move(value);
  changed();
}

void MenuThemeEdit::clear(const ThemePlace& place) {
  if (value_at(place) == nullptr) return;
  remember(place, false);
  last_set_.reset();
  erase(menu_, full_path(place));
  changed();
}

void MenuThemeEdit::undo() {
  if (undo_.empty()) return;
  redo_.push_back(std::exchange(menu_, undo_.back()));
  undo_.pop_back();
  last_set_.reset();
  changed();
}

void MenuThemeEdit::redo() {
  if (redo_.empty()) return;
  undo_.push_back(std::exchange(menu_, redo_.back()));
  redo_.pop_back();
  last_set_.reset();
  changed();
}

bool MenuThemeEdit::save(std::string& error) {
  if (!write_menu_section(game_dir_, menu_.dump(), error)) return false;
  read_time_ = write_time(settings_file());
  unsaved_ = false;
  return true;
}

bool MenuThemeEdit::reload_if_changed() {
  if (unsaved_ || write_time(settings_file()) == read_time_) return false;
  load();
  undo_.clear();
  redo_.clear();
  last_set_.reset();
  ++version_;
  return true;
}

std::vector<std::string> MenuThemeEdit::screens() const {
  std::vector<std::string> names;
  const MenuJson* screens = found(menu_, {kScreensKey});
  if (screens == nullptr || !screens->is_object()) return names;
  for (const auto& [name, layer] : screens->items()) names.push_back(name);
  return names;
}

void MenuThemeEdit::load() {
  read_time_ = write_time(settings_file());
  const std::string text = read_game_settings(game_dir_).menu;
  menu_ = text.empty() ? MenuJson::object() : MenuJson::parse(text, nullptr, false);
  if (!menu_.is_object()) menu_ = MenuJson::object();
}

void MenuThemeEdit::changed() {
  unsaved_ = true;
  ++version_;
}

void MenuThemeEdit::remember(const ThemePlace& place, bool continuing) {
  if (continuing && last_set_ == place) return;
  undo_.push_back(menu_);
  if (undo_.size() > kMostUndoSteps) undo_.erase(undo_.begin());
  redo_.clear();
  last_set_ = place;
}

std::filesystem::path MenuThemeEdit::settings_file() const { return game_dir_ / kGameSettingsFile; }

}  // namespace redgem
