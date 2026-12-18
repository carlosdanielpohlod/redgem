#include "editor/menu_preview.hpp"

#include <algorithm>
#include <exception>
#include <utility>

#include "app/engine.hpp"
#include "core/translations.hpp"
#include "editor/preview_calls.hpp"

namespace redgem {
namespace {

constexpr const char* kPreviewScene = "menu_preview";  // a scene no game has: no scene script runs

// What a key of an object holds; null when it is not there (or that is no object).
MenuJson member(const MenuJson& json, const char* key) {
  return json.is_object() ? json.value(key, MenuJson()) : MenuJson();
}

MenuJson list_of(const MenuJson& json, const char* key) {
  MenuJson list = member(json, key);
  return list.is_array() ? list : MenuJson::array();
}

// The texts of a list (none for what is no list).
std::vector<std::string> texts_in(const MenuJson& list) {
  std::vector<std::string> texts;
  if (!list.is_array()) return texts;
  for (const MenuJson& text : list) {
    if (text.is_string()) texts.push_back(text.get<std::string>());
  }
  return texts;
}

std::vector<std::string> texts_of(const MenuJson& json, const char* key) { return texts_in(list_of(json, key)); }

MenuJson object_of(const MenuJson& json, const char* key) {
  MenuJson object = member(json, key);
  return object.is_object() ? object : MenuJson::object();
}

ThemeKey key_from(const MenuJson& json) {
  ThemeKey key;
  key.name = json.value("name", std::string());
  key.kind = json.value("kind", std::string());
  key.optional = json.value("optional", false);
  key.names = texts_of(json, "names");
  for (const MenuJson& inner : list_of(json, "keys")) key.keys.push_back(key_from(inner));
  return key;
}

MenuJson parsed(const std::optional<std::string>& text) {
  return text ? MenuJson::parse(*text, nullptr, false) : MenuJson();
}

}  // namespace

ThemeSchema theme_schema_from(const MenuJson& json) {
  ThemeSchema schema;
  for (const MenuJson& key : list_of(json, "keys")) schema.keys.push_back(key_from(key));
  schema.defaults = object_of(json, "defaults");
  schema.colors = object_of(json, "colors");
  schema.option_ids = texts_of(json, "option_ids");
  schema.screens = texts_of(json, "screens");
  return schema;
}

MenuPreview::MenuPreview(std::filesystem::path game_dir) : game_dir_(std::move(game_dir)) {}

MenuPreview::~MenuPreview() = default;

const ThemeSchema* MenuPreview::schema() {
  if (!schema_ && ready()) {
    const MenuJson json = parsed(ask("__menu_schema", {}));
    if (json.is_object()) schema_ = theme_schema_from(json);
  }
  return schema_ ? &*schema_ : nullptr;
}

const std::vector<std::string>& MenuPreview::problems(const MenuJson& menu, std::uint64_t version) {
  if (checked_version_ == version) return problems_;
  if (!ready()) return problems_;
  checked_version_ = version;
  problems_ = texts_in(parsed(ask("__menu_problems", {menu.dump()})));
  return problems_;
}

void MenuPreview::follow(Engine* runtime, const MenuJson& menu, std::uint64_t version) {
  if (runtime != runtime_) meet(runtime);
  if (runtime == nullptr) {
    screen_.clear();  // the game stopped: so did its preview
    return;
  }
  if (!due(version)) return;
  shown_version_ = version;
  shown_screen_ = screen_;
  show_error_.clear();
  preview_answer(runtime->scripts().vm(), "__show_menu", {menu.dump(), screen_}, show_error_);
}

void MenuPreview::meet(Engine* runtime) {
  runtime_ = runtime;
  frames_ = 0;
  show_error_.clear();
  shown_version_.reset();
  shown_screen_.clear();
}

bool MenuPreview::due(std::uint64_t version) {
  if (screen_.empty()) return false;
  frames_ = std::min(frames_ + 1, kSettleFrames + 1);  // (counted up to settled only)
  if (frames_ <= kSettleFrames) return false;
  return !shows(version);
}

bool MenuPreview::shows(std::uint64_t version) const { return shown_version_ == version && shown_screen_ == screen_; }

bool MenuPreview::ready() {
  if (engine_) return true;
  if (engine_failed_) return false;
  EngineOptions options;
  options.game_dir = game_dir_;
  options.scene_name = kPreviewScene;
  options.fixed_step = true;
  try {
    engine_ = Engine::create(options, SceneDesc{});
    return true;
  } catch (const std::exception& error) {  // (a game.json, say, the engine cannot start with)
    engine_failed_ = true;
    error_ = tr("editor.menu_theme.no_engine") + std::string(": ") + error.what();
    return false;
  }
}

std::optional<std::string> MenuPreview::ask(const std::string& method, const std::vector<std::string>& args) {
  std::string error;
  std::optional<std::string> answer = preview_answer(engine_->scripts().vm(), method, args, error);
  error_ = answer ? std::string() : (error.empty() ? tr("editor.menu_theme.no_answer") : error);
  return answer;
}

}  // namespace redgem
