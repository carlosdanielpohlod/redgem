#include "project/mcp_environment_tool.hpp"

#include <stdexcept>
#include <utility>
#include <vector>

#include "editor/new_object_kinds.hpp"
#include "project/closest_words.hpp"
#include "project/scene_text.hpp"
#include "render/environment.hpp"
#include "render/environment_settings.hpp"
#include "scene/props.hpp"

namespace redgem::tools {
namespace {

using mcp::Json;

constexpr const char* kSettingsAction = "settings";
constexpr const char* kEnvironmentName = "Environment";
constexpr std::size_t kNearestNames = 3;
// The most lights a settings answer lists: a level lit by more names the rest by count.
constexpr std::size_t kMostLights = 16;
constexpr const char* kNoEnvironment =
    "no environment object: the scene has the defaults of a clear day (set makes one holding what it sets)";

// Whose value it is: the scene's ("set", with what it gave when the renderer reads it otherwise:
// held to its range, say), or the default, which follows the scene's other settings (fog_color
// follows sky_horizon).
std::string source_text(const std::string& key, const PropertyMap& own, const std::string& shown) {
  const auto found = own.find(key);
  if (found == own.end()) return "(default)";
  const std::string given = property_text(found->second);
  return given == shown ? "(set)" : "(set as " + given + ")";
}

// A setting as the renderer draws it, whose value that is, and what it does.
std::string setting_line(const EnvironmentSetting& setting, const PropertyMap& own, const PropertyMap& drawn) {
  const std::string shown = property_text(drawn.at(setting.key));
  return std::string(setting.key) + " = " + shown + "  " + source_text(setting.key, own, shown) + "  " + setting.about +
         "\n";
}

std::string environment_header(const SceneDocument& document, int index) {
  if (index == kNoIndex) return std::string(kNoEnvironment) + "\n";
  return "environment object: " + object_line(document.desc(), index) + "\n";
}

std::string settings_lines(const SceneDocument& document, int index) {
  const PropertyMap none;
  const PropertyMap& own = index == kNoIndex ? none : document.node(index).props;
  const PropertyMap drawn = environment_props(environment_from_props(own));
  std::string text;
  for (const EnvironmentSetting& setting : environment_settings()) text += setting_line(setting, own, drawn);
  return text;
}

std::vector<int> light_objects(const SceneDocument& document) {
  std::vector<int> lights;
  for (int index = 0; index < document.node_count(); ++index)
    if (document.node(index).light) lights.push_back(index);
  return lights;
}

// The scene's lights, a line each (at most kMostLights), which scene_edit's light words change.
std::string lights_lines(const SceneDocument& document) {
  const std::vector<int> lights = light_objects(document);
  if (lights.empty()) return "lights: none (the scene is lit by a default sun)\n";
  std::string text = "lights (scene_edit changes them with light_color, light_intensity...):\n";
  for (std::size_t at = 0; at < lights.size() && at < kMostLights; ++at)
    text += object_line(document.desc(), lights[at]) + "\n";
  if (lights.size() > kMostLights) text += "and " + std::to_string(lights.size() - kMostLights) + " more\n";
  return text;
}

EnvironmentOutcome settings_of(const SceneDocument& document) {
  const int index = new_objects::environment_of(document);
  return {index, environment_header(document, index) + settings_lines(document, index) + lights_lines(document)};
}

std::vector<std::string> setting_names() {
  std::vector<std::string> names;
  for (const EnvironmentSetting& setting : environment_settings()) names.emplace_back(setting.key);
  return names;
}

const EnvironmentSetting& setting_named(const std::string& key) {
  if (const EnvironmentSetting* setting = environment_setting(key)) return *setting;
  const auto near = closest_words(key, setting_names(), kNearestNames);
  const std::string hint = near.empty() ? "; settings lists them" : "; did you mean " + joined(near) + "?";
  throw std::invalid_argument("the environment has no setting " + key + hint);
}

// A value of the call as a property; null is none (the default again).
std::optional<PropertyValue> value_of(const std::string& key, const Json& value) {
  if (value.is_null()) return std::nullopt;
  if (value.is_boolean()) return PropertyValue{value.get<bool>()};
  if (value.is_number()) return PropertyValue{value.get<double>()};
  if (value.is_string()) return PropertyValue{value.get<std::string>()};
  throw std::invalid_argument(key + " takes a number, a text or true or false, not " + value.dump());
}

// One setting of the call, checked: its key, and its value (none: back to the default).
struct Change {
  std::string key;
  std::optional<PropertyValue> value;
};

Change checked_change(const std::string& key, const Json& value) {
  const EnvironmentSetting& setting = setting_named(key);
  Change change{key, value_of(key, value)};
  if (!change.value) return change;
  const std::string problem = environment_value_problem(setting, *change.value);
  if (!problem.empty()) throw std::invalid_argument(problem);
  return change;
}

std::vector<Change> checked_changes(const Json& args) {
  const Json settings = args.value("settings", Json::object());
  if (settings.empty()) throw std::invalid_argument("set needs settings, as {\"fog_density\": 0.02}");
  std::vector<Change> changes;
  for (const auto& [key, value] : settings.items()) changes.push_back(checked_change(key, value));
  return changes;
}

// The scene's environment object, made (holding nothing else) when it has none.
int environment_made(SceneDocument& document) {
  const int found = new_objects::environment_of(document);
  if (found != kNoIndex) return found;
  const int made = document.add_empty(document.unique_name(kEnvironmentName), kNoIndex);
  document.set_prop(made, props::kEnvironment, true);
  return made;
}

void apply(SceneDocument& document, int index, const Change& change) {
  if (change.value) {
    document.set_prop(index, change.key, *change.value);
  } else {
    document.remove_prop(index, change.key);
  }
}

EnvironmentOutcome set_settings(SceneDocument& document, const Json& args) {
  const std::vector<Change> changes = checked_changes(args);
  const bool had_one = new_objects::environment_of(document) != kNoIndex;
  int index = kNoIndex;
  std::string error;
  const auto edit = [&] {
    index = environment_made(document);
    for (const Change& change : changes) apply(document, index, change);
    return std::string();
  };
  if (!document.edit_nodes(edit, error)) throw std::invalid_argument(error);
  const std::string made = had_one ? "" : " (made: the scene had no environment object)";
  return {index, "set " + std::to_string(changes.size()) + " setting(s) on " + object_line(document.desc(), index) +
                     made + "\n"};
}

}  // namespace

bool reads_environment(const std::string& action) { return action == kSettingsAction; }

EnvironmentOutcome edit_environment(SceneDocument& document, const Json& args) {
  if (reads_environment(args.at("action"))) return settings_of(document);
  return set_settings(document, args);
}

}  // namespace redgem::tools

namespace redgem::tools::mcp {

Json environment_tool(const Options& options, const Json& args) {
  SceneDocument document = saved_scene(options, args);
  const EnvironmentOutcome outcome = edit_environment(document, args);
  std::string error;
  if (!reads_environment(args.at("action")) && !document.save(error)) return tool_result(error, true);
  return tool_result(outcome.text);
}

}  // namespace redgem::tools::mcp
