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

bool is_section(const MenuJson* json) { return json != nullptr && json->is_object(); }

// Whether a key can be set there: each section on its path is an object, or is not there yet (a
// section that is something else stays as it is: what cannot be used of it is listed).
bool settable(const MenuJson& json, const std::vector<std::string>& path) {
  const MenuJson* at = &json;
  for (const std::string& key : path) {
    if (at->is_null()) return true;
    if (!at->is_object()) return false;
    const auto entry = at->find(key);
    if (entry == at->end()) return true;
    at = &*entry;
  }
  return true;
}

// The value at that path, its sections made as it is walked (see settable).
MenuJson& made(MenuJson& json, const std::vector<std::string>& path) {
  MenuJson* at = &json;
  for (const std::string& key : path) {
    if (at->is_null()) *at = MenuJson::object();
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
    if (!is_section(parent)) return;
    parent->erase(key);
    if (!parent->empty()) return;
  }
}

}  // namespace

MenuThemeEdit::MenuThemeEdit(std::filesystem::path game_dir) : game_dir_(std::move(game_dir)) { load(); }

const MenuJson* MenuThemeEdit::value_at(const ThemePlace& place) const { return found(menu_, full_path(place)); }

bool MenuThemeEdit::set(const ThemePlace& place, MenuJson value, bool continuing) {
  const std::vector<std::string> path = full_path(place);
  if (!settable(menu_, path)) return false;
  remember(place, continuing);
  made(menu_, path) = std::move(value);
  changed();
  return true;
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
  if (!write_menu_section(game_dir_, menu_.dump(), error)) {
    failed_version_ = version_;
    save_error_ = error;
    return false;
  }
  read_time_ = write_time(settings_file());
  unsaved_ = false;
  failed_version_.reset();
  save_error_.clear();
  return true;
}

bool MenuThemeEdit::save_due() const { return unsaved_ && failed_version_ != version_; }

bool MenuThemeEdit::reload_if_changed() {
  if (unsaved_) return false;
  if (write_time(settings_file()) == read_time_) return false;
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
  if (!is_section(screens)) return names;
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
