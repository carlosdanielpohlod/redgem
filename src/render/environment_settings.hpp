#pragma once

// Every setting of an environment object (see environment.hpp), with what it holds, the values it
// takes and what it does: what the scripts' Environment module and the tools check a value with.

#include <cstddef>
#include <string>

#include "render/environment.hpp"
#include "scene/property.hpp"

namespace redgem {

// What a setting holds.
enum class SettingKind {
  Color,   // "#rrggbb"
  Number,  // a number from `low` to `high`
  Whole,   // a whole number from `low` to `high`
  Text,    // a text (when it names choices, one of them or "")
  Flag,    // true or false
};

struct EnvironmentSetting {
  const char* key = nullptr;
  SettingKind kind = SettingKind::Number;
  double low = 0.0;
  double high = 0.0;
  const char* about = nullptr;   // what it does, in a few words
  const char* choice = nullptr;  // the texts a Text setting takes besides "" (none), "a|b", if any
};

// The settings, in the order environment.hpp lists them, to go through.
struct EnvironmentSettings {
  const EnvironmentSetting* first;
  const EnvironmentSetting* last;  // (past the end)
  const EnvironmentSetting* begin() const { return first; }
  const EnvironmentSetting* end() const { return last; }
  std::size_t size() const { return static_cast<std::size_t>(last - first); }
};
EnvironmentSettings environment_settings();

// The setting of that name, or nullptr.
const EnvironmentSetting* environment_setting(const std::string& key);

// What is wrong with a value for that setting (the kind, or the range); empty when it takes it.
std::string environment_value_problem(const EnvironmentSetting& setting, const PropertyValue& value);

}  // namespace redgem
