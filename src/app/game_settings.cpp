#include "app/game_settings.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#include <nlohmann/json.hpp>

#include "app/app_config.hpp"
#include "app/json_file.hpp"
#include "core/files.hpp"
#include "core/names.hpp"
#include "core/safe_path.hpp"
#include "physics/physics_threads.hpp"

namespace redgem {
namespace {

// What game.json says.
constexpr const char* kIdKey = "id";
constexpr const char* kTitleKey = "title";
constexpr const char* kStudioKey = "studio";
constexpr const char* kWindowWidthKey = "window_width";
constexpr const char* kWindowHeightKey = "window_height";
constexpr const char* kFullscreenKey = "fullscreen";
constexpr const char* kVsyncKey = "vsync";
constexpr const char* kFpsCapKey = "fps_cap";
constexpr const char* kRenderScaleKey = "render_scale";
constexpr const char* kQualityKey = "quality";
constexpr const char* kScriptBudgetKey = config::kScriptBudgetKey;
constexpr const char* kTickHzKey = "tick_hz";
constexpr const char* kPhysicsKey = "physics";
constexpr const char* kNetworkKey = "network";
constexpr const char* kSendHzKey = "send_hz";
constexpr const char* kMaxRewindKey = "max_rewind_ms";
constexpr const char* kMaxPlayersKey = "max_players";
constexpr const char* kInterestRadiusKey = "interest_radius";
constexpr const char* kUiKey = "ui";
constexpr const char* kPackFilesKey = "pack_files";
constexpr const char* kUiReferenceKey = "reference";
constexpr const char* kUiMatchKey = "match";
constexpr const char* kMenuKey = "menu";
constexpr std::size_t kReferenceSides = 2;  // [width, height]
constexpr int kJsonIndent = 2;
constexpr std::string_view kIdMarks = ".-_";  // what an id may hold besides small letters and digits
constexpr std::string_view kTwoSeparators = "..";

// A side of the game's window as game.json gives it, kept to what a window can be; `fallback`
// when the file gives none, or something that is not a whole number.
int window_size(const nlohmann::json& json, const char* key, int fallback) {
  if (!holds_whole_number(json, key)) return fallback;
  const auto asked = json[key].get<std::int64_t>();
  return static_cast<int>(std::clamp<std::int64_t>(asked, config::kMinWindowSide, config::kMaxWindowSide));
}

bool id_letter(unsigned char letter) {
  return small_letter_or_digit(letter) || kIdMarks.find(static_cast<char>(letter)) != std::string_view::npos;
}

bool holds_usable_id(const nlohmann::json& json) {
  return holds_text(json, kIdKey) && valid_game_id(json[kIdKey].get<std::string>());
}

// The game's id, when the file has one that can be used; what is wrong with it otherwise.
std::string read_id(const nlohmann::json& json, std::string& id) {
  if (!json.contains(kIdKey)) return {};
  if (holds_usable_id(json)) {
    id = json[kIdKey].get<std::string>();
    return {};
  }
  return std::string(kGameSettingsFile) +
         ": id must look like com.mystudio.mygame or my-game (small letters, digits, '.', '-' and '_')";
}

// The title, the studio and the window's size: each is used only when it is what it should be.
void read_window(const nlohmann::json& json, GameSettings& settings) {
  if (holds_text(json, kTitleKey)) settings.title = printable(json[kTitleKey].get<std::string>());
  if (holds_text(json, kStudioKey)) settings.studio = printable(json[kStudioKey].get<std::string>());
  settings.window_width = window_size(json, kWindowWidthKey, settings.window_width);
  settings.window_height = window_size(json, kWindowHeightKey, settings.window_height);
}

// Whether a build packs the game's files: true unless game.json says "pack_files": false. What
// is wrong with a pack_files that is no boolean (the builds stay packed); empty when nothing is.
std::string read_pack_files(const nlohmann::json& json, GameSettings& settings) {
  if (!json.contains(kPackFilesKey)) return {};
  if (json[kPackFilesKey].is_boolean()) {
    settings.pack_files = json[kPackFilesKey].get<bool>();
    return {};
  }
  return std::string(kGameSettingsFile) + ": " + kPackFilesKey + " must be true or false; builds pack the game's files";
}

// Whether game.json asks for the game to start in fullscreen.
bool asks_fullscreen(const nlohmann::json& json) {
  return json.contains(kFullscreenKey) && json[kFullscreenKey].is_boolean() && json[kFullscreenKey].get<bool>();
}

// What the game shows itself as until its player says otherwise: game.json's keys are those of the
// player's settings (display_json), under other names for some.
void read_display(const nlohmann::json& json, GameSettings& settings) {
  DisplaySettings& display = settings.display;
  display.resolution = {settings.window_width, settings.window_height};
  if (asks_fullscreen(json)) display.mode = WindowMode::Fullscreen;
  nlohmann::json same_keys = nlohmann::json::object();
  for (const char* key : {kVsyncKey, kFpsCapKey, kRenderScaleKey, kQualityKey}) {
    if (json.contains(key)) same_keys[key] = json[key];
  }
  display = display_from_json(same_keys, display);
}

// Whether a text is as long as an id may be, with no two dots in a row.
bool sized_as_id(const std::string& id) {
  return !id.empty() && id.size() <= kMaxGameIdLength && id.find(kTwoSeparators) == std::string::npos;
}

bool within_budget_range(std::int64_t asked) { return asked > 0 && asked <= config::kMaxScriptBudgetMs; }

bool holds_usable_budget(const nlohmann::json& json) {
  return holds_whole_number(json, kScriptBudgetKey) && within_budget_range(json[kScriptBudgetKey].get<std::int64_t>());
}

// The scripts' budget, when the file gives one that can be used; what is wrong with it otherwise.
std::string read_script_budget(const nlohmann::json& json, GameSettings& settings) {
  if (!json.contains(kScriptBudgetKey)) return {};
  if (holds_usable_budget(json)) {
    settings.script_budget_ms = json[kScriptBudgetKey].get<int>();
    return {};
  }
  return std::string(kGameSettingsFile) + ": " + kScriptBudgetKey + " must be a whole number from 1 to " +
         std::to_string(config::kMaxScriptBudgetMs) + "; the scripts get " +
         std::to_string(config::kDefaultScriptBudgetMs) + " ms";
}

bool within_tick_range(std::int64_t asked) { return asked >= config::kMinTickHz && asked <= config::kMaxTickHz; }

bool holds_usable_tick(const nlohmann::json& json) {
  return holds_whole_number(json, kTickHzKey) && within_tick_range(json[kTickHzKey].get<std::int64_t>());
}

// The game's steps a second, when the file gives a number that can be used; what is wrong with it
// otherwise.
std::string read_tick_hz(const nlohmann::json& json, GameSettings& settings) {
  if (!json.contains(kTickHzKey)) return {};
  if (holds_usable_tick(json)) {
    settings.tick_hz = json[kTickHzKey].get<int>();
    return {};
  }
  return std::string(kGameSettingsFile) + ": " + kTickHzKey + " must be a whole number from " +
         std::to_string(config::kMinTickHz) + " to " + std::to_string(config::kMaxTickHz) + "; the game ticks at " +
         std::to_string(config::kDefaultTickHz) + " Hz";
}

// Whether the game has a "network" object of settings (not just the network flag).
bool has_network_section(const nlohmann::json& json) {
  return json.contains(kNetworkKey) && json[kNetworkKey].is_object();
}

bool within_send_range(std::int64_t asked) { return asked >= config::kMinSendHz && asked <= config::kMaxSendHz; }

bool holds_usable_send_rate(const nlohmann::json& section) {
  return holds_whole_number(section, kSendHzKey) && within_send_range(section[kSendHzKey].get<std::int64_t>());
}

// The poses a second objects send, when the "network" section gives a number that can be used;
// what is wrong with it otherwise. (A "network" that is true or false is the game's network flag:
// see app/game_identity.hpp.)
std::string read_send_hz(const nlohmann::json& json, GameSettings& settings) {
  if (!has_network_section(json)) return {};
  const nlohmann::json& section = json[kNetworkKey];
  if (!section.contains(kSendHzKey)) return {};
  if (holds_usable_send_rate(section)) {
    settings.send_hz = section[kSendHzKey].get<int>();
    return {};
  }
  return std::string(kGameSettingsFile) + ": network." + kSendHzKey + " must be a whole number from " +
         std::to_string(config::kMinSendHz) + " to " + std::to_string(config::kMaxSendHz) + "; objects send " +
         std::to_string(config::kDefaultSendHz) + " poses a second";
}

bool within_rewind_range(std::int64_t asked) { return asked >= 0 && asked <= config::kMostMaxRewindMs; }

bool holds_usable_rewind(const nlohmann::json& section) {
  return holds_whole_number(section, kMaxRewindKey) && within_rewind_range(section[kMaxRewindKey].get<std::int64_t>());
}

// How far back the host rewinds, when the "network" section gives a number that can be used; what
// is wrong with it otherwise.
std::string read_max_rewind(const nlohmann::json& json, GameSettings& settings) {
  if (!has_network_section(json)) return {};
  const nlohmann::json& section = json[kNetworkKey];
  if (!section.contains(kMaxRewindKey)) return {};
  if (holds_usable_rewind(section)) {
    settings.max_rewind_ms = section[kMaxRewindKey].get<int>();
    return {};
  }
  return std::string(kGameSettingsFile) + ": network." + kMaxRewindKey + " must be a whole number from 0 to " +
         std::to_string(config::kMostMaxRewindMs) + "; the host rewinds " +
         std::to_string(config::kDefaultMaxRewindMs) + " ms at most";
}

bool within_player_range(std::int64_t asked) { return asked >= net::kMinRoomSize && asked <= kMostPlayers; }

bool holds_usable_player_count(const nlohmann::json& section) {
  return holds_whole_number(section, kMaxPlayersKey) &&
         within_player_range(section[kMaxPlayersKey].get<std::int64_t>());
}

// How many players a game holds, when the "network" section gives a number that can be used; what
// is wrong with it otherwise.
std::string read_max_players(const nlohmann::json& json, GameSettings& settings) {
  if (!has_network_section(json)) return {};
  const nlohmann::json& section = json[kNetworkKey];
  if (!section.contains(kMaxPlayersKey)) return {};
  if (holds_usable_player_count(section)) {
    settings.max_players = section[kMaxPlayersKey].get<int>();
    return {};
  }
  return std::string(kGameSettingsFile) + ": network." + kMaxPlayersKey + " must be a whole number from " +
         std::to_string(net::kMinRoomSize) + " to " + std::to_string(kMostPlayers) + "; a game holds " +
         std::to_string(net::kDefaultRoomSize) + " players";
}

// How far a machine is told of the others' objects, when the "network" section gives a number
// that can be used; what is wrong with it otherwise.
std::string read_interest_radius(const nlohmann::json& json, GameSettings& settings) {
  if (!has_network_section(json)) return {};
  const nlohmann::json& section = json[kNetworkKey];
  if (!section.contains(kInterestRadiusKey)) return {};
  const nlohmann::json& asked = section[kInterestRadiusKey];
  if (asked.is_number() && asked.get<double>() >= 0.0 && asked.get<double>() <= net::kMostInterestRadius) {
    settings.interest_radius = asked.get<float>();
    return {};
  }
  return std::string(kGameSettingsFile) + ": network." + kInterestRadiusKey + " must be a number from 0 to " +
         std::to_string(static_cast<int>(net::kMostInterestRadius)) + "; every machine is told of every pose";
}

void read_physics(const nlohmann::json& json, GameManifest& manifest) {
  if (!json.contains(kPhysicsKey)) return;
  CollisionLayersReading reading = collision_layers_from_json(json[kPhysicsKey]);
  manifest.settings.collision_layers = std::move(reading.layers);
  manifest.physics_warnings = std::move(reading.warnings);
  manifest.settings.physics_threads = physics_threads_from_json(json[kPhysicsKey], manifest.physics_warnings);
  const BodyLimitReading limit = body_limit_from_json(json[kPhysicsKey]);
  manifest.settings.max_bodies = limit.max_bodies;
  manifest.max_bodies_error = limit.error;
}

// The physics' threads, in the "physics" section (made when there is none, and the threads are not
// the default). The rest of the section stays as it is, and so does a section that is no object.
void write_physics_threads(nlohmann::json& json, int threads) {
  if (!json.contains(kPhysicsKey)) {
    if (config::bounded_physics_threads(threads) == config::kDefaultPhysicsThreads) return;
    json[kPhysicsKey] = nlohmann::json::object();
  }
  if (json[kPhysicsKey].is_object()) physics_threads_to_json(threads, json[kPhysicsKey]);
}

void read_textures(const nlohmann::json& json, GameManifest& manifest) {
  if (!json.contains(kTexturesKey)) return;
  TextureLimitsReading reading = texture_limits_from_json(json[kTexturesKey]);
  manifest.settings.textures = reading.limits;
  manifest.texture_warnings = std::move(reading.warnings);
}

void read_servers(const nlohmann::json& json, GameManifest& manifest) {
  if (!json.contains(net::kServersKey)) return;
  manifest.settings.servers = net::read_server_pins(json[net::kServersKey], manifest.servers_warnings);
}

void read_navigation(const nlohmann::json& json, GameManifest& manifest) {
  if (!json.contains(nav::kSectionKey)) return;
  NavSettingsReading reading = nav_settings_from_json(json[nav::kSectionKey]);
  manifest.settings.navigation = reading.settings;
  manifest.navigation_warnings = std::move(reading.warnings);
}

// A side of the interface's reference screen, as a window's side may be; 0 when it is not one.
int reference_side(const nlohmann::json& side) {
  if (!side.is_number_integer()) return 0;
  const auto asked = side.get<std::int64_t>();
  return asked >= config::kMinWindowSide && asked <= config::kMaxWindowSide ? static_cast<int>(asked) : 0;
}

// Whether the reference is [width, height], each a size a window can be.
bool usable_reference(const nlohmann::json& reference) {
  return reference.is_array() && reference.size() == kReferenceSides && reference_side(reference[0]) > 0 &&
         reference_side(reference[1]) > 0;
}

std::string ui_warning(const char* key, const std::string& what) {
  return std::string(kGameSettingsFile) + ": ui." + key + " must be " + what + "; it keeps its default";
}

void read_ui_reference(const nlohmann::json& section, GameManifest& manifest) {
  if (!section.contains(kUiReferenceKey)) return;
  const nlohmann::json& reference = section[kUiReferenceKey];
  if (!usable_reference(reference)) {
    manifest.ui_warnings.push_back(ui_warning(kUiReferenceKey, "[width, height], each a window's side"));
    return;
  }
  manifest.settings.ui.size = {reference_side(reference[0]), reference_side(reference[1])};
}

void read_ui_match(const nlohmann::json& section, GameManifest& manifest) {
  if (!section.contains(kUiMatchKey)) return;
  const nlohmann::json& match = section[kUiMatchKey];
  const auto known = match.is_string() ? ui_match_from_name(match.get<std::string>()) : std::nullopt;
  if (!known) {
    manifest.ui_warnings.push_back(ui_warning(kUiMatchKey, "\"width\", \"height\" or \"fit\""));
    return;
  }
  manifest.settings.ui.match = *known;
}

// The interface's reference: the game's window unless the "ui" section says otherwise.
void read_ui(const nlohmann::json& json, GameManifest& manifest) {
  manifest.settings.ui.size = {manifest.settings.window_width, manifest.settings.window_height};
  if (!json.contains(kUiKey)) return;
  const nlohmann::json& section = json[kUiKey];
  if (!section.is_object()) {
    manifest.ui_warnings.push_back(std::string(kGameSettingsFile) + ": ui must be an object; it keeps its default");
    return;
  }
  read_ui_reference(section, manifest);
  read_ui_match(section, manifest);
}

void read_movement(const nlohmann::json& json, GameManifest& manifest) {
  if (!json.contains(net::kMovementSectionKey)) return;
  net::MovementRulesReading reading = net::movement_rules_from_json(json[net::kMovementSectionKey]);
  manifest.settings.movement = reading.rules;
  manifest.movement_warnings = std::move(reading.warnings);
}

// game.json's sections, each with the warnings of what it says that cannot be used.
// The menu's look, as the file has it: GameMenu reads it (and `redgem check` checks it) in Ruby.
void read_menu(const nlohmann::json& json, GameSettings& settings) {
  if (json.contains(kMenuKey)) settings.menu = json[kMenuKey].dump();
}

void read_sections(const nlohmann::json& json, GameManifest& manifest) {
  read_menu(json, manifest.settings);
  read_physics(json, manifest);
  read_textures(json, manifest);
  read_servers(json, manifest);
  read_navigation(json, manifest);
  read_movement(json, manifest);
  read_ui(json, manifest);
}

// What a game that says nothing is: named after its folder, with the engine's window.
GameManifest default_manifest(const std::filesystem::path& game_dir) {
  GameManifest manifest;
  manifest.settings.title = game_dir.filename().string();
  manifest.settings.window_width = config::kWindowWidth;
  manifest.settings.window_height = config::kWindowHeight;
  manifest.settings.display.resolution = {config::kWindowWidth, config::kWindowHeight};
  manifest.settings.ui.size = {config::kWindowWidth, config::kWindowHeight};
  return manifest;
}

// The fields a game can get wrong, each with what was wrong with it.
void read_checked_fields(const nlohmann::json& json, GameManifest& manifest) {
  manifest.id_error = read_id(json, manifest.settings.id);
  manifest.android_error = read_android_section(json, manifest.settings.android);
  manifest.script_budget_error = read_script_budget(json, manifest.settings);
  manifest.tick_hz_error = read_tick_hz(json, manifest.settings);
  manifest.send_hz_error = read_send_hz(json, manifest.settings);
  manifest.max_players_error = read_max_players(json, manifest.settings);
  manifest.max_rewind_error = read_max_rewind(json, manifest.settings);
  manifest.interest_radius_error = read_interest_radius(json, manifest.settings);
  manifest.prefab_budget_error = read_prefab_budget(json, manifest.settings.prefab_budget);
  manifest.pack_files_error = read_pack_files(json, manifest.settings);
}

}  // namespace

GameManifest read_game_manifest(const std::filesystem::path& game_dir) {
  GameManifest manifest = default_manifest(game_dir);
  const nlohmann::json json = read_json_file(game_dir / kGameSettingsFile);
  if (!json.is_object()) return manifest;
  manifest.file_parsed = true;
  read_window(json, manifest.settings);
  manifest.title_given = holds_text(json, kTitleKey);
  read_display(json, manifest.settings);
  read_checked_fields(json, manifest);
  read_sections(json, manifest);
  return manifest;
}

std::vector<std::string> network_problems(const GameManifest& manifest) {
  std::vector<std::string> problems;
  for (const std::string* error : {&manifest.send_hz_error, &manifest.max_players_error, &manifest.max_rewind_error,
                                   &manifest.interest_radius_error}) {
    if (!error->empty()) problems.push_back(*error);
  }
  return problems;
}

std::vector<std::string> physics_problems(const GameManifest& manifest) {
  std::vector<std::string> problems = manifest.physics_warnings;
  if (!manifest.max_bodies_error.empty()) problems.push_back(manifest.max_bodies_error);
  return problems;
}

bool valid_game_id(const std::string& id) {
  if (!sized_as_id(id)) return false;
  const auto first = static_cast<unsigned char>(id.front());
  const auto last = static_cast<unsigned char>(id.back());
  return small_letter_or_digit(first) && small_letter_or_digit(last) && std::all_of(id.begin(), id.end(), id_letter);
}

GameSettings read_game_settings(const std::filesystem::path& game_dir) { return read_game_manifest(game_dir).settings; }

prefabs::Limits read_prefab_limits(const std::filesystem::path& game_dir) {
  return prefab_limits(read_game_settings(game_dir).prefab_budget);
}

namespace {

// The file's settings, to be written back with one section changed; none (with why) when the file
// is there but is no JSON object now (half-typed in another program): it is not written over.
std::optional<nlohmann::json> settings_to_update(const std::filesystem::path& file, std::string& error) {
  std::error_code missing;
  if (!std::filesystem::exists(file, missing)) return nlohmann::json::object();
  nlohmann::json json = read_json_file(file);
  if (json.is_object()) return json;
  error = file.filename().string() + " cannot be read as a JSON object now: it was left as it is";
  return std::nullopt;
}

}  // namespace

bool write_game_settings(const std::filesystem::path& game_dir, const GameSettings& settings, std::string& error) {
  // What else the file holds (its "android" section, an id these settings have none for...) stays
  // as it is.
  nlohmann::json json = read_json_file(game_dir / kGameSettingsFile);
  if (!json.is_object()) json = nlohmann::json::object();
  if (!settings.id.empty()) json[kIdKey] = settings.id;
  if (!settings.studio.empty()) json[kStudioKey] = settings.studio;
  json[kTitleKey] = settings.title;
  json[kWindowWidthKey] = settings.window_width;
  json[kWindowHeightKey] = settings.window_height;
  write_physics_threads(json, settings.physics_threads);
  return write_text_file(game_dir / kGameSettingsFile, json.dump(kJsonIndent) + "\n", error);
}

bool write_menu_section(const std::filesystem::path& game_dir, const std::string& menu, std::string& error) {
  const nlohmann::json section = nlohmann::json::parse(menu, nullptr, false);
  if (!section.is_object()) {
    error = "the menu section must be a JSON object";
    return false;
  }
  std::optional<nlohmann::json> json = settings_to_update(game_dir / kGameSettingsFile, error);
  if (!json) return false;
  if (section.empty()) {
    json->erase(kMenuKey);
  } else {
    (*json)[kMenuKey] = section;
  }
  return write_text_file(game_dir / kGameSettingsFile, json->dump(kJsonIndent) + "\n", error);
}

}  // namespace redgem
