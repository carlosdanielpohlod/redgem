#include <doctest/doctest.h>

#include "render/environment.hpp"
#include "test_support.hpp"

using namespace redgem;
using redgem::test::kTolerance;

TEST_CASE("hex colors are read as sRGB and become linear") {
  const auto white = parse_hex_color("#ffffff");
  REQUIRE(white.has_value());
  CHECK(approx_equal(*white, Vec3::one(), kTolerance));
  const auto mixed = parse_hex_color("#FF8000");
  REQUIRE(mixed.has_value());
  CHECK(mixed->x == doctest::Approx(1.0f));
  CHECK(mixed->y == doctest::Approx(0.2195f).epsilon(0.01));  // (128/255)^2.2
  CHECK(mixed->z == doctest::Approx(0.0f));
  CHECK_FALSE(parse_hex_color("ff8000").has_value());
  CHECK_FALSE(parse_hex_color("#ff80").has_value());
  CHECK_FALSE(parse_hex_color("#gg8000").has_value());
}

TEST_CASE("an environment object overrides only what it sets") {
  constexpr double kFog = 0.02;
  constexpr double kBloom = 0.8;
  const Environment defaults = default_environment();
  PropertyMap props;
  props["sky_horizon"] = std::string("#ff8000");
  props["fog_density"] = kFog;
  props["bloom"] = kBloom;
  props["exposure"] = -3.0;                // negative strengths make no sense: clamped to 0
  props["sky_top"] = std::string("oops");  // malformed: keeps the default
  const Environment env = environment_from_props(props);
  CHECK(env.sky_horizon.x == doctest::Approx(1.0f));
  CHECK(approx_equal(env.fog_color, kWhiteFog, kTolerance));  // the fog is lit by the sky: white unless given
  CHECK(env.fog_density == doctest::Approx(kFog));
  CHECK(env.bloom == doctest::Approx(kBloom));
  CHECK(env.exposure == doctest::Approx(0.0f));
  CHECK(approx_equal(env.sky_top, defaults.sky_top, kTolerance));
  CHECK(env.ambient == doctest::Approx(defaults.ambient));

  props["fog_color"] = std::string("#000000");
  CHECK(approx_equal(environment_from_props(props).fog_color, Vec3::zero(), kTolerance));
}

TEST_CASE("a scene uses its environment object, or a clear day without one") {
  SceneDesc desc;
  NodeDesc plain;
  plain.name = "Thing";
  desc.nodes.push_back(plain);
  CHECK(scene_environment(Scene::from_desc(desc)).fog_density == doctest::Approx(default_environment().fog_density));
  NodeDesc sky;
  sky.name = "Environment";
  sky.props["environment"] = true;
  sky.props["wind"] = 2.0;
  desc.nodes.push_back(sky);
  CHECK(scene_environment(Scene::from_desc(desc)).wind == doctest::Approx(2.0f));
}

TEST_CASE("the picture's grade is neutral unless the environment sets one") {
  const Environment plain = environment_from_props({});
  CHECK(plain.contrast == doctest::Approx(1.0f));
  CHECK(plain.saturation == doctest::Approx(1.0f));
  CHECK(plain.grain == doctest::Approx(0.0f));
  CHECK(plain.aberration == doctest::Approx(0.0f));
  const Environment graded =
      environment_from_props({{"contrast", 1.2}, {"saturation", 0.5}, {"grain", 0.4}, {"aberration", 0.7}});
  CHECK(graded.contrast == doctest::Approx(1.2f));
  CHECK(graded.saturation == doctest::Approx(0.5f));
  CHECK(graded.grain == doctest::Approx(0.4f));
  CHECK(graded.aberration == doctest::Approx(0.7f));
}

namespace {

constexpr double kTooStrong = 3.0;  // more than a 0..1 strength can be
constexpr float kFull = 1.0f;

}  // namespace

TEST_CASE("strengths that go from none to full are held at full") {
  const Environment env = environment_from_props(
      {{"shadows", kTooStrong}, {"vignette", kTooStrong}, {"ambient_occlusion", kTooStrong}, {"bloom", kTooStrong}});
  CHECK(env.shadows == doctest::Approx(kFull));
  CHECK(env.vignette == doctest::Approx(kFull));
  CHECK(env.ambient_occlusion == doctest::Approx(kFull));
  CHECK(env.bloom == doctest::Approx(kTooStrong));  // a plain amount: as much as asked
}

TEST_CASE("a sky picture and the renderer's quality are read as the environment asks, within their limits") {
  const Environment plain = default_environment();
  CHECK(plain.sky_image.empty());
  CHECK(plain.msaa == 0);
  CHECK(plain.shadow_cascades == 1);
  CHECK(plain.shadow_softness == doctest::Approx(0.0f));
  PropertyMap props;
  props["sky_image"] = std::string("meadow.hdr");
  props["sky_rotation"] = -90.0;
  props["sky_intensity"] = 2.5;
  props["msaa"] = 6.0;  // not a power of two: the largest one below
  props["shadow_cascades"] = 9.0;
  props["shadow_softness"] = 0.5;
  const Environment env = environment_from_props(props);
  CHECK(env.sky_image == "meadow.hdr");
  CHECK(env.sky_rotation == doctest::Approx(-kPi * 0.5f));
  CHECK(env.sky_intensity == doctest::Approx(2.5f));
  CHECK(env.msaa == 4);
  CHECK(env.shadow_cascades == 4);
  CHECK(env.shadow_distance > 0.0f);  // cascades reach somewhere unless told
  CHECK(env.shadow_softness == doctest::Approx(degrees_to_radians(0.5f)));
  props["msaa"] = 1.0;
  props["shadow_cascades"] = 0.0;
  props["sky_intensity"] = -1.0;
  const Environment low = environment_from_props(props);
  CHECK(low.msaa == 0);
  CHECK(low.shadow_cascades == 1);
  CHECK(low.sky_intensity == doctest::Approx(0.0f));
}

TEST_CASE("numbers far past the renderer's quality limits are held to them") {
  constexpr double kHuge = 1.0e30;  // far more than an int holds
  PropertyMap props;
  props["msaa"] = kHuge;
  props["shadow_cascades"] = kHuge;
  props["shadow_distance"] = 0.0;
  const Environment high = environment_from_props(props);
  CHECK(high.msaa == 8);
  CHECK(high.shadow_cascades == 4);
  CHECK(high.shadow_distance > 0.0f);  // a cascade of no size would divide by nothing
  props["shadow_cascades"] = -kHuge;
  CHECK(environment_from_props(props).shadow_cascades == 1);
}

TEST_CASE("edges are smoothed with the frames before only when the environment asks for it") {
  CHECK_FALSE(default_environment().temporal_antialias);
  PropertyMap props;
  props["antialias"] = std::string("temporal");
  CHECK(environment_from_props(props).temporal_antialias);
  props["antialias"] = std::string("fxaa");  // anything else: after the picture is drawn
  CHECK_FALSE(environment_from_props(props).temporal_antialias);
  props["antialias"] = 1.0;  // not a name
  CHECK_FALSE(environment_from_props(props).temporal_antialias);
}

TEST_CASE("the light is shown through the standard curve unless the environment names another") {
  CHECK(environment_from_props({}).tone_curve == ToneCurve::Standard);
  CHECK(environment_from_props({{"tone_mapping", std::string("filmic")}}).tone_curve == ToneCurve::Filmic);
  CHECK(environment_from_props({{"tone_mapping", std::string("agx")}}).tone_curve == ToneCurve::Agx);
  CHECK(environment_from_props({{"tone_mapping", std::string("aces")}}).tone_curve == ToneCurve::Standard);
  CHECK(environment_from_props({{"tone_mapping", 1.0}}).tone_curve == ToneCurve::Standard);
}

TEST_CASE("glowing particles have no limit unless the environment sets one") {
  constexpr double kLimit = 3.0;
  CHECK(default_environment().glow_limit == doctest::Approx(0.0f));
  PropertyMap props;
  props["glow_limit"] = kLimit;
  CHECK(environment_from_props(props).glow_limit == doctest::Approx(kLimit));
}

TEST_CASE("fog lies everywhere alike, without haze, unless the environment says otherwise") {
  const Environment defaults = default_environment();
  CHECK(defaults.fog_falloff == doctest::Approx(0.0f));
  CHECK(defaults.fog_sun_scatter == doctest::Approx(0.0f));
  CHECK(defaults.haze == doctest::Approx(0.0f));
  CHECK(defaults.fog_height == doctest::Approx(0.0f));
}

TEST_CASE("low fog, its sunlight and the haze are read from the environment object") {
  constexpr double kBelowTheSea = -12.5;
  constexpr double kFalloff = 0.08;
  constexpr double kScatter = 0.6;
  constexpr double kHaze = 0.0004;
  PropertyMap props;
  props["fog_height"] = kBelowTheSea;  // a height may be below zero
  props["fog_falloff"] = kFalloff;
  props["fog_sun_scatter"] = kScatter;
  props["haze"] = kHaze;
  const Environment env = environment_from_props(props);
  CHECK(env.fog_height == doctest::Approx(kBelowTheSea));
  CHECK(env.fog_falloff == doctest::Approx(kFalloff));
  CHECK(env.fog_sun_scatter == doctest::Approx(kScatter));
  CHECK(env.haze == doctest::Approx(kHaze));

  props["haze"] = 1e40;  // too large for a float: the default
  CHECK(environment_from_props(props).haze == doctest::Approx(0.0f));
  props["fog_falloff"] = -1.0;  // fog cannot thicken without end going up: none
  props["haze"] = -1.0;
  CHECK(environment_from_props(props).fog_falloff == doctest::Approx(0.0f));
  CHECK(environment_from_props(props).haze == doctest::Approx(0.0f));
}

TEST_CASE("the air starts at the eye unless the environment says how far off, and comes in over its ramp") {
  constexpr double kStart = 120.0;
  constexpr double kRamp = 40.0;
  const Environment defaults = default_environment();
  CHECK(defaults.fog_start == doctest::Approx(0.0f));
  CHECK(defaults.fog_ramp == doctest::Approx(0.0f));
  PropertyMap props{{"fog_start", kStart}, {"fog_ramp", kRamp}};
  const Environment env = environment_from_props(props);
  CHECK(env.fog_start == doctest::Approx(kStart));
  CHECK(env.fog_ramp == doctest::Approx(kRamp));
  props["fog_start"] = -1.0;  // no air before the eye: from it
  props["fog_ramp"] = -1.0;
  CHECK(environment_from_props(props).fog_start == doctest::Approx(0.0f));
  CHECK(environment_from_props(props).fog_ramp == doctest::Approx(0.0f));
}
