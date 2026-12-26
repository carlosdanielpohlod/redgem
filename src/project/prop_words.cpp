#include "project/prop_words.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>

#include "core/config.hpp"
#include "physics/physics_config.hpp"
#include "project/closest_words.hpp"
#include "project/scene_text.hpp"
#include "render/environment_settings.hpp"
#include "scene/impostor.hpp"
#include "scene/props.hpp"

namespace redgem::tools {
namespace {

using config::kLargestCoordinate;

enum class Kind { Flag, Number, Whole, Choice, Color, Text };

constexpr double kFar = kLargestCoordinate;  // meters, any way
constexpr double kLightest = 0.001;          // kilograms, and kilograms per cubic meter
constexpr double kHeaviest = 1.0e6;          // kilograms
constexpr double kDensest = 1.0e5;           // kilograms per cubic meter (iron is 7870)
constexpr double kMostScreenShare = 100.0;   // of the view's height a sphere covers
constexpr double kMostLodLevels = 16.0;      // the levels of detail the editor makes, at most
constexpr double kFastestMotor = 1.0e5;      // degrees per second
constexpr double kStrongest = 1.0e12;        // newtons or newton meters
constexpr double kStiffestSpring = 1000.0;   // hertz
using config::kLeastGearRatio;
using config::kLeastRedlineRpm;
using config::kLeastShiftRpm;
using config::kLeastTorquePeakAt;
using config::kLeastVehicleTuning;
using config::kMostEngineRpm;
using config::kMostEngineTorque;
using config::kMostGearCount;
using config::kMostGearRatio;
using config::kMostSuspensionDamping;
using config::kMostSuspensionFrequency;
using config::kMostSuspensionTravel;
using config::kMostTireGrip;
using config::kMostTorquePeakAt;
using config::kMostTorqueShare;
constexpr int kDecimals = 3;

struct Word {
  const char* key = nullptr;
  Kind kind = Kind::Text;
  double low = 0.0;
  double high = 0.0;
  const char* const* choices = nullptr;
  std::size_t choice_count = 0;
};

constexpr Word flag(const char* key) { return {key, Kind::Flag}; }
constexpr Word text(const char* key) { return {key, Kind::Text}; }
constexpr Word number(const char* key, double low, double high) { return {key, Kind::Number, low, high}; }
template <std::size_t N>
constexpr Word choice(const char* key, const char* const (&choices)[N]) {
  return {key, Kind::Choice, 0.0, 0.0, choices, N};
}

constexpr Word kWords[] = {
    choice(props::kBody, props::kBodyTypes),
    choice(props::kCollider, props::kColliders),
    flag(props::kTrigger),
    flag(props::kWheel),
    choice(props::kDrive, props::kDrives),
    number(props::kEngineTorque, kLeastVehicleTuning, kMostEngineTorque),
    number(props::kSuspensionTravel, kLeastVehicleTuning, kMostSuspensionTravel),
    number(props::kSuspensionFrequency, kLeastVehicleTuning, kMostSuspensionFrequency),
    number(props::kSuspensionDamping, 0.0, kMostSuspensionDamping),
    number(props::kTireGrip, 0.0, kMostTireGrip),
    {props::kGearCount, Kind::Whole, 1.0, static_cast<double>(kMostGearCount)},
    number(props::kFirstGearRatio, kLeastGearRatio, kMostGearRatio),
    number(props::kTopGearRatio, kLeastGearRatio, kMostGearRatio),
    number(props::kLowRpmTorque, 0.0, kMostTorqueShare),
    number(props::kTorquePeakAt, kLeastTorquePeakAt, kMostTorquePeakAt),
    number(props::kHighRpmTorque, 0.0, kMostTorqueShare),
    number(props::kRedlineRpm, kLeastRedlineRpm, kMostEngineRpm),
    number(props::kShiftUpRpm, kLeastShiftRpm, kMostEngineRpm),
    number(props::kShiftDownRpm, kLeastShiftRpm, kMostEngineRpm),
    number(props::kMass, kLightest, kHeaviest),
    number(props::kDensity, kLightest, kDensest),
    text(props::kLayer),
    text(props::kTag),
    text(props::kScript),
    flag(props::kVisible),
    flag(props::kColliderOnly),
    flag(props::kCastShadow),
    flag(props::kSway),
    flag(props::kViewModel),
    {props::kTint, Kind::Color},
    number(props::kGlow, 0.0, props::kBrightestGlow),
    flag(props::kPrefab),
    text(props::kPrefabFile),
    number(props::kVisibleFrom, 0.0, kFar),
    number(props::kVisibleTo, 0.0, kFar),
    number(props::kImpostorFrom, kNearestImpostor, kFar),
    {props::kImpostorAtlas, Kind::Whole, kSmallestImpostorAtlas, kLargestImpostorAtlas},
    {props::kImpostorViews, Kind::Whole, kFewestImpostorViews, kMostImpostorViews},
    number(props::kScreenSizeFrom, 0.0, kMostScreenShare),
    number(props::kScreenSizeTo, 0.0, kMostScreenShare),
    number(props::kLodRadius, 0.0, kFar),
    number(props::kLodFade, 0.0, 1.0),
    {props::kLodLevel, Kind::Whole, 1.0, kMostLodLevels},
    flag(props::kHitbox),
    text(props::kRegion),
    flag(props::kEnvironment),
    choice(props::kJoint, props::kJointKinds),
    text(props::kJointTo),
    number(props::kJointAnchor[0], -kFar, kFar),
    number(props::kJointAnchor[1], -kFar, kFar),
    number(props::kJointAnchor[2], -kFar, kFar),
    number(props::kJointOtherAnchor[0], -kFar, kFar),
    number(props::kJointOtherAnchor[1], -kFar, kFar),
    number(props::kJointOtherAnchor[2], -kFar, kFar),
    number(props::kJointAxis[0], -kFar, kFar),
    number(props::kJointAxis[1], -kFar, kFar),
    number(props::kJointAxis[2], -kFar, kFar),
    number(props::kJointLow, -kFar, kFar),
    number(props::kJointHigh, -kFar, kFar),
    number(props::kJointMotorSpeed, -kFastestMotor, kFastestMotor),
    number(props::kJointMotorTorque, 0.0, kStrongest),
    number(props::kJointMin, 0.0, kFar),
    number(props::kJointMax, 0.0, kFar),
    number(props::kJointSpring, 0.0, kStiffestSpring),
    number(props::kJointDamping, 0.0, 1.0),
    number(props::kJointBreakForce, 0.0, kStrongest),
};

const Word* word_named(const std::string& key) {
  const auto found =
      std::find_if(std::begin(kWords), std::end(kWords), [&key](const Word& word) { return word.key == key; });
  return found != std::end(kWords) ? found : nullptr;
}

std::string shown(const PropertyValue& value) { return property_text(value); }

// A flag as Blender stores one: true or false, or 0 or 1.
bool is_flag(const PropertyValue& value) {
  if (std::holds_alternative<bool>(value)) return true;
  const double* number = std::get_if<double>(&value);
  return number != nullptr && (*number == 0.0 || *number == 1.0);
}

std::string flag_problem(const Word& word, const PropertyValue& value) {
  if (is_flag(value)) return {};
  return std::string(word.key) + " takes true or false, not " + shown(value);
}

bool whole_when_asked(const Word& word, double number) {
  return word.kind != Kind::Whole || std::floor(number) == number;
}

bool within(const Word& word, double number) {
  const bool in_range = std::isfinite(number) && number >= word.low && number <= word.high;
  return in_range && whole_when_asked(word, number);
}

std::string number_problem(const Word& word, const PropertyValue& value) {
  const double* number = std::get_if<double>(&value);
  if (number != nullptr && within(word, *number)) return {};
  const char* what = word.kind == Kind::Whole ? " takes a whole number from " : " takes a number from ";
  return std::string(word.key) + what + number_text(word.low, kDecimals) + " to " + number_text(word.high, kDecimals) +
         ", not " + shown(value);
}

std::vector<std::string> choices_of(const Word& word) {
  return std::vector<std::string>(word.choices, word.choices + word.choice_count);
}

bool is_one_of(const std::vector<std::string>& choices, const PropertyValue& value) {
  const std::string* given = std::get_if<std::string>(&value);
  return given != nullptr && std::find(choices.begin(), choices.end(), *given) != choices.end();
}

std::string choice_problem(const Word& word, const PropertyValue& value) {
  const std::vector<std::string> choices = choices_of(word);
  if (is_one_of(choices, value)) return {};
  return std::string(word.key) + " is one of " + joined(choices) + ", not " + shown(value);
}

std::string color_problem(const Word& word, const PropertyValue& value) {
  const std::string* given = std::get_if<std::string>(&value);
  if (given != nullptr && parse_hex_color(*given)) return {};
  return std::string(word.key) + " takes a color as \"#rrggbb\", not " + shown(value);
}

std::string text_problem(const Word& word, const PropertyValue& value) {
  if (std::holds_alternative<std::string>(value)) return {};
  return std::string(word.key) + " takes a text, not " + shown(value);
}

std::string word_problem(const Word& word, const PropertyValue& value) {
  switch (word.kind) {
    case Kind::Flag:
      return flag_problem(word, value);
    case Kind::Choice:
      return choice_problem(word, value);
    case Kind::Color:
      return color_problem(word, value);
    case Kind::Text:
      return text_problem(word, value);
    case Kind::Number:
    case Kind::Whole:
      break;
  }
  return number_problem(word, value);
}

}  // namespace

std::string prop_value_problem(const std::string& key, const PropertyValue& value, bool environment_object) {
  if (const Word* word = word_named(key)) return word_problem(*word, value);
  const EnvironmentSetting* setting = environment_object ? environment_setting(key) : nullptr;
  return setting != nullptr ? environment_value_problem(*setting, value) : std::string();
}

std::vector<std::string> prop_word_keys() {
  std::vector<std::string> keys;
  keys.reserve(std::size(kWords));
  for (const Word& word : kWords) keys.emplace_back(word.key);
  return keys;
}

}  // namespace redgem::tools
