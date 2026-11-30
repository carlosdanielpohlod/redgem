// The environment's settings: the list the scripts and the tools check values with, and the
// properties an environment is written back as.

#include <doctest/doctest.h>

#include <string>

#include "render/environment.hpp"
#include "render/environment_settings.hpp"
#include "scene/props.hpp"

using namespace redgem;
namespace env = props::environment;

namespace {

bool takes(const char* key, const PropertyValue& value) {
  const EnvironmentSetting* setting = environment_setting(key);
  REQUIRE(setting != nullptr);
  return environment_value_problem(*setting, value).empty();
}

// A look far from the defaults: low fog, a sky picture, quality and auto exposure asked for.
PropertyMap foggy_evening() {
  return {{env::kFogDensity, 0.05},
          {env::kFogHeight, -3.0},
          {env::kFogFalloff, 0.2},
          {env::kFogSunScatter, 0.6},
          {env::kHaze, 0.001},
          {env::kFogColor, std::string("#c8d0d8")},
          {env::kSkyImage, std::string("dusk.hdr")},
          {env::kSkyRotation, 90.0},
          {env::kMsaa, 4.0},
          {env::kShadowCascades, 3.0},
          {env::kShadowSoftness, 2.0},
          {env::kAntialias, std::string("temporal")},
          {env::kAutoExposure, true},
          {env::kExposureMinEv, -2.0},
          {env::kVignette, 0.5}};
}

// Whether two property maps say the same, numbers within float rounding (angles go through radians).
void check_same(const PropertyMap& a, const PropertyMap& b) {
  REQUIRE(a.size() == b.size());
  for (const auto& entry : a) {
    const std::string& key = entry.first;  // (a structured binding cannot be captured before C++20)
    const PropertyValue& value = entry.second;
    const PropertyValue& other = b.at(key);
    if (const auto* number = std::get_if<double>(&value)) {
      CHECK_MESSAGE(std::get<double>(other) == doctest::Approx(*number), key);
    } else {
      CHECK_MESSAGE(other == value, key);
    }
  }
}

}  // namespace

TEST_CASE("every environment setting is one the environment is written back as, and no other") {
  const PropertyMap written = environment_props(environment_from_props({}));
  CHECK(written.size() == environment_settings().size());
  for (const EnvironmentSetting& setting : environment_settings())
    CHECK_MESSAGE(written.count(setting.key) == 1, setting.key);
  CHECK(environment_setting("fog_dencity") == nullptr);
}

TEST_CASE("an environment written as properties reads back as the same environment") {
  const PropertyMap defaults = environment_props(environment_from_props({}));
  check_same(environment_props(environment_from_props(defaults)), defaults);
  const PropertyMap evening = environment_props(environment_from_props(foggy_evening()));
  check_same(environment_props(environment_from_props(evening)), evening);
  CHECK(std::get<double>(evening.at(env::kFogHeight)) == doctest::Approx(-3.0));
  CHECK(std::get<double>(evening.at(env::kSkyRotation)) == doctest::Approx(90.0));
  CHECK(std::get<std::string>(evening.at(env::kFogColor)) == "#c8d0d8");
  CHECK(std::get<std::string>(evening.at(env::kAntialias)) == "temporal");
}

TEST_CASE("hex colors written from linear ones read back as the same text") {
  for (const char* text : {"#000000", "#ffffff", "#33457f", "#ffab73", "#4a3c3a"}) {
    const auto color = parse_hex_color(text);
    REQUIRE(color.has_value());
    CHECK(hex_color(*color) == text);
  }
  CHECK(hex_color({2.0f, -1.0f, 0.0f}) == "#ff0000");  // (held to 0..1)
}

TEST_CASE("a setting takes values of its kind within its range, the height fog's included") {
  CHECK(takes(env::kFogDensity, 0.02));
  CHECK_FALSE(takes(env::kFogDensity, -0.01));
  CHECK(takes(env::kFogHeight, -40.0));
  CHECK(takes(env::kFogFalloff, 0.3));
  CHECK_FALSE(takes(env::kFogFalloff, -1.0));
  CHECK(takes(env::kFogSunScatter, 0.8));
  CHECK_FALSE(takes(env::kHaze, std::string("thick")));
  CHECK_FALSE(takes(env::kVignette, 1.5));
  CHECK(takes(env::kMsaa, 4.0));
  CHECK_FALSE(takes(env::kMsaa, 2.5));
  CHECK_FALSE(takes(env::kMsaa, 16.0));
  CHECK_FALSE(takes(env::kShadowCascades, 0.0));
  CHECK(takes(env::kAntialias, std::string("temporal")));
  CHECK_FALSE(takes(env::kAntialias, std::string("fxaa")));
  CHECK(takes(env::kAntialias, std::string()));
  CHECK(takes(env::kToneMapping, std::string("filmic")));
  CHECK(takes(env::kToneMapping, std::string("agx")));
  CHECK_FALSE(takes(env::kToneMapping, std::string("AgX")));
  CHECK(takes(env::kFogColor, std::string("#aabbcc")));
  CHECK_FALSE(takes(env::kFogColor, std::string("grey")));
  CHECK(takes(env::kAutoExposure, true));
  CHECK_FALSE(takes(env::kAutoExposure, 1.0));
  CHECK_FALSE(takes(env::kExposureMinEv, -20.0));
  const EnvironmentSetting* density = environment_setting(env::kFogDensity);
  CHECK(environment_value_problem(*density, -1.0) == "fog_density takes a number 0 or more");
  const EnvironmentSetting* curve = environment_setting(env::kToneMapping);
  CHECK(environment_value_problem(*curve, std::string("aces")) == "tone_mapping takes \"filmic\", \"agx\" or \"\"");
  const EnvironmentSetting* smoothing = environment_setting(env::kAntialias);
  CHECK(environment_value_problem(*smoothing, std::string("fxaa")) == "antialias takes \"temporal\" or \"\"");
}

TEST_CASE("a new scene's sky is the air's, clear, and a scene can turn the air off") {
  const Environment day = environment_from_props({});
  CHECK(day.atmosphere);
  CHECK(day.clouds == doctest::Approx(0.0f));
  CHECK(day.cloud_height > 0.0f);
  CHECK(day.atmosphere_haze == doctest::Approx(1.0f));
  CHECK(day.aerial_perspective == doctest::Approx(1.0f));
  const Environment plain = environment_from_props({{"atmosphere", false}, {"clouds", 3.0}, {"atmosphere_haze", 4.0}});
  CHECK_FALSE(plain.atmosphere);
  CHECK(plain.clouds == doctest::Approx(1.0f));  // past full: full
  CHECK(plain.atmosphere_haze == doctest::Approx(4.0f));
}
