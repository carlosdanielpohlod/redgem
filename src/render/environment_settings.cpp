#include "render/environment_settings.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

#include "render/auto_exposure.hpp"
#include "render/render_config.hpp"
#include "scene/props.hpp"

namespace redgem {
namespace {

namespace env = props::environment;

constexpr double kNoEnd = std::numeric_limits<double>::infinity();
constexpr double kFull = 1.0;  // the most a 0..1 strength is
constexpr double kWidestEv = kWidestExposureEv;
constexpr double kFastest = kFastestExposureSpeed;
constexpr char kChoiceSeparator = '|';  // between the texts a setting's choice names

using Kind = SettingKind;

constexpr EnvironmentSetting kSettings[] = {
    {env::kSkyTop, Kind::Color, 0, 0, "the sky straight up"},
    {env::kSkyHorizon, Kind::Color, 0, 0, "the sky around the horizon"},
    {env::kGroundColor, Kind::Color, 0, 0, "below the horizon; lights surfaces from below"},
    {env::kFogColor, Kind::Color, 0, 0, "the fog's tint: lit by the sky and the sun, white throws on their light"},
    {env::kFogDensity, Kind::Number, 0, kNoEnd, "fog per meter, at fog_height (0: none)"},
    {env::kFogHeight, Kind::Number, -kNoEnd, kNoEnd, "meters up where the fog is fog_density thick"},
    {env::kFogFalloff, Kind::Number, 0, kNoEnd, "per meter up, how fast the fog thins (0: as thick at every height)"},
    {env::kFogSunScatter, Kind::Number, 0, kNoEnd, "how much sunlight the fog throws toward the eye (0: none)"},
    {env::kHaze, Kind::Number, 0, kNoEnd, "the thin air of long distances, per meter at height 0 (0: none)"},
    {env::kFogStart, Kind::Number, 0, kNoEnd, "meters from the eye with no fog, haze or atmosphere's haze at all"},
    {env::kFogRamp, Kind::Number, 0, kNoEnd, "meters past fog_start over which the air comes in (0: all at once)"},
    {env::kAmbient, Kind::Number, 0, kNoEnd, "strength of the sky's light on surfaces"},
    {env::kExposure, Kind::Number, 0, kNoEnd, "brightness before tone mapping"},
    {env::kBloom, Kind::Number, 0, kNoEnd, "glow around bright things (0: off)"},
    {env::kVignette, Kind::Number, 0, kFull, "darkening toward the corners"},
    {env::kSunGlow, Kind::Number, 0, kNoEnd, "brightness of the sun's disc and halo in the sky"},
    {env::kWind, Kind::Number, 0, kNoEnd, "how much foliage sways (0: still)"},
    {env::kShadows, Kind::Number, 0, kFull, "darkness of the sun's shadows"},
    {env::kAmbientOcclusion, Kind::Number, 0, kFull, "darkening of creases and contacts"},
    {env::kContrast, Kind::Number, 0, kNoEnd, "1 leaves the picture as it is; above, darks darker and lights lighter"},
    {env::kSaturation, Kind::Number, 0, kNoEnd, "1 leaves colors as they are; 0 is black and white"},
    {env::kGrain, Kind::Number, 0, kNoEnd, "film grain (0: none)"},
    {env::kAberration, Kind::Number, 0, kNoEnd, "color fringes toward the corners (0: none)"},
    {env::kGlowLimit, Kind::Number, 0, kNoEnd, "the brightest glowing particles together make a pixel (0: no limit)"},
    {env::kSkyImage, Kind::Text, 0, 0, "a picture of the images folder as the sky, lighting the scene (empty: none)"},
    {env::kSkyRotation, Kind::Number, -kNoEnd, kNoEnd, "degrees the sky picture is turned around the vertical"},
    {env::kSkyIntensity, Kind::Number, 0, kNoEnd, "the sky picture's brightness and light"},
    {env::kMsaa, Kind::Whole, 0, config::kMostSamples, "samples per pixel: 0, 2, 4 or 8 (others round down)"},
    {env::kShadowCascades, Kind::Whole, 1, config::kMostCascades, "sun shadow maps, farther and farther away"},
    {env::kShadowDistance, Kind::Number, config::kNearestShadows, config::kFarthestShadows,
     "meters from the camera the sun's shadows reach"},
    {env::kShadowSoftness, Kind::Number, 0, config::kWidestSunDegrees,
     "degrees across the sun: shadow edges widen away from their casters (0: sharp)"},
    {env::kLocalShadows, Kind::Whole, 0, config::kMostLocalShadows, "point and spot lights casting shadows at once"},
    {env::kToneMapping, Kind::Text, 0, 0,
     "\"filmic\" keeps hues as they brighten, \"agx\" is flatter and paler (\"\": the standard curve)",
     env::kToneCurveChoices},
    {env::kAntialias, Kind::Text, 0, 0,
     "\"temporal\" smooths edges with the frames before (\"\": after the picture is drawn)", env::kTemporalAntialias},
    {env::kAutoExposure, Kind::Flag, 0, 0, "the exposure adapts to the scene's brightness, as eyes do"},
    {env::kExposureMinEv, Kind::Number, -kWidestEv, kWidestEv, "EV: the darkest scene brightness it adapts to"},
    {env::kExposureMaxEv, Kind::Number, -kWidestEv, kWidestEv, "EV: the brightest scene brightness it adapts to"},
    {env::kExposureCompensation, Kind::Number, -kWidestEv, kWidestEv, "EV the adapted picture is brightened by"},
    {env::kExposureSpeedUp, Kind::Number, kNoExposureSpeed, kFastest, "per second, when the scene got brighter"},
    {env::kExposureSpeedDown, Kind::Number, kNoExposureSpeed, kFastest, "per second, when the scene got darker"},
    {env::kFoliageTranslucency, Kind::Number, 0, kFull, "sunlight and skylight through leaves lit from behind"},
    {env::kFoliageOcclusion, Kind::Number, 0, kFull,
     "how much leaves darken toward their crown's heart and underside (0: off)"},
    {env::kAtmosphere, Kind::Flag, 0, 0,
     "the sky, its light, the sun's color and the haze on far things come from the air"},
    {env::kAtmosphereHaze, Kind::Number, 0, kNoEnd, "the air's aerosols: 1 a clear day, more a hazier one"},
    {env::kAerialPerspective, Kind::Number, 0, kNoEnd,
     "the world's distances times this, through the air: more haze on far things (0: none)"},
    {env::kClouds, Kind::Number, 0, kFull, "how much of the sky the clouds cover (0: a clear sky)"},
    {env::kCloudHeight, Kind::Number, 0, kNoEnd, "meters up to the clouds' underside"},
};

// An end of a range as short as it can be written: "0", "0.5", "2000".
std::string end_text(double end) {
  std::ostringstream text;
  text << end;
  return text.str();
}

// "from 0 to 1", "0 or more", "any number".
std::string range_text(const EnvironmentSetting& setting) {
  const bool has_low = std::isfinite(setting.low);
  const bool has_high = std::isfinite(setting.high);
  if (has_low && has_high) return "from " + end_text(setting.low) + " to " + end_text(setting.high);
  if (has_low) return end_text(setting.low) + " or more";
  return "any number";
}

bool within(const EnvironmentSetting& setting, double number) {
  return std::isfinite(number) && number >= setting.low && number <= setting.high;
}

bool whole_where_needed(const EnvironmentSetting& setting, double number) {
  return setting.kind != Kind::Whole || std::trunc(number) == number;
}

std::string number_problem(const EnvironmentSetting& setting, const PropertyValue& value) {
  const auto* number = std::get_if<double>(&value);
  const char* what = setting.kind == Kind::Whole ? " takes a whole number " : " takes a number ";
  const bool taken = number != nullptr && within(setting, *number) && whole_where_needed(setting, *number);
  return taken ? std::string() : setting.key + std::string(what) + range_text(setting);
}

// The texts a setting's choice names ("filmic|agx" names two).
std::vector<std::string> choices_of(const EnvironmentSetting& setting) {
  std::vector<std::string> choices;
  std::istringstream list(setting.choice);
  for (std::string choice; std::getline(list, choice, kChoiceSeparator);) choices.push_back(choice);
  return choices;
}

// Whether a text is one the setting takes: any, or one of its choices, or none ("": off).
bool is_choice(const EnvironmentSetting& setting, const std::string& text) {
  if (setting.choice == nullptr || text.empty()) return true;
  const auto choices = choices_of(setting);
  return std::find(choices.begin(), choices.end(), text) != choices.end();
}

// "\"filmic\", \"agx\" or \"\"": the texts a setting with choices takes.
std::string choices_text(const EnvironmentSetting& setting) {
  std::string text;
  for (const auto& choice : choices_of(setting)) text += (text.empty() ? "\"" : ", \"") + choice + "\"";
  return text + " or \"\"";
}

std::string text_problem(const EnvironmentSetting& setting, const PropertyValue& value) {
  const auto* text = std::get_if<std::string>(&value);
  if (text != nullptr && is_choice(setting, *text)) return {};
  if (setting.choice != nullptr) return setting.key + std::string(" takes ") + choices_text(setting);
  return setting.key + std::string(" takes a text");
}

std::string color_problem(const EnvironmentSetting& setting, const PropertyValue& value) {
  const auto* text = std::get_if<std::string>(&value);
  if (text != nullptr && parse_hex_color(*text)) return {};
  return setting.key + std::string(" takes a color as \"#rrggbb\"");
}

std::string flag_problem(const EnvironmentSetting& setting, const PropertyValue& value) {
  if (std::holds_alternative<bool>(value)) return {};
  return setting.key + std::string(" takes true or false");
}

}  // namespace

EnvironmentSettings environment_settings() { return {std::begin(kSettings), std::end(kSettings)}; }

const EnvironmentSetting* environment_setting(const std::string& key) {
  const auto* found = std::find_if(std::begin(kSettings), std::end(kSettings),
                                   [&key](const EnvironmentSetting& setting) { return key == setting.key; });
  return found == std::end(kSettings) ? nullptr : found;
}

std::string environment_value_problem(const EnvironmentSetting& setting, const PropertyValue& value) {
  switch (setting.kind) {
    case Kind::Color:
      return color_problem(setting, value);
    case Kind::Text:
      return text_problem(setting, value);
    case Kind::Flag:
      return flag_problem(setting, value);
    case Kind::Number:
    case Kind::Whole:
      break;
  }
  return number_problem(setting, value);
}

}  // namespace redgem
