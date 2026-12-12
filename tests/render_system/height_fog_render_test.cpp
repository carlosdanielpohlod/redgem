// System test: the air between the eye and a wall, drawn in a real window and read back as pixels.
// Fog that lies low hides a wall in it more than one above it; fog the sun shines through toward
// the eye is brighter than fog it does not; haze takes blue out of the light first.
#include <doctest/doctest.h>

#include <cstdlib>
#include <string>
#include <utility>

#include "render_system/render_stage.hpp"
#include "test_support.hpp"

using namespace redgem;
using redgem::test::RenderStage;

namespace {

constexpr Vec3 kCameraAt{0.0f, 0.0f, 30.0f};  // level with the wall, 30 m away
constexpr float kMiddle = 0.5f;
constexpr Vec3 kWallSize{120.0f, 120.0f, 0.1f};  // fills the view
constexpr redgem::Color kWhite{1.0f, 1.0f, 1.0f, 1.0f};
constexpr float kDark = 0.0f;  // the wall's glow: black
constexpr float kLit = 0.5f;   // a white wall's glow
constexpr double kNone = 0.0;
constexpr double kThickFog = 0.05;
constexpr double kLowFog = 0.5;         // per meter up: gone a few meters above its height
constexpr double kFogFarBelow = -20.0;  // meters: the camera and the wall are well above it
constexpr double kSunScatter = 1.0;
constexpr double kSkyLight = 1.0;  // the sky's light on the fog
constexpr int kTakenAway = 2;      // a channel a tint takes out of the fog's light: under half left
constexpr double kThickHaze = 0.03;
constexpr float kSunStrength = 3.0f;
constexpr Vec3 kSunFacingTheCamera{0.0f, 180.0f, 0.0f};  // degrees: it shines from behind the wall
// High enough above low fog that the fog's thickness there is too small for a float, looking down
// at the wall inside it.
constexpr Vec3 kHighAbove{0.0f, 250.0f, 30.0f};
constexpr int kNoticeably = 20;  // brighter by more than this, of 765 for white
constexpr int kNotBlack = 6;     // of 765: the dim fog seen from high above shows about 12

int luma(::Color c) { return c.r + c.g + c.b; }

// An environment of no light of its own but its air, `air` the settings of it (any it gives stay).
NodeDesc environment_of(PropertyMap air) {
  NodeDesc node;
  node.name = "Environment";
  node.props = std::move(air);
  node.props["environment"] = true;
  for (const char* off : {"ambient", "bloom", "vignette", "sun_glow", "grain"}) node.props.emplace(off, kNone);
  return node;
}

// A wall glowing white `glow` times over in front of the camera, a sun behind it shining toward the
// eye, and air between.
SceneDesc wall_through(float glow, PropertyMap air, Vec3 camera = kCameraAt) {
  SceneDesc desc;
  desc.materials = {test::glowing_material(kWhite, glow)};
  desc.meshes = {test::cube_mesh(0)};
  NodeDesc wall;
  wall.name = "Wall";
  wall.mesh = 0;
  wall.local.scale = kWallSize;
  NodeDesc sun;
  sun.name = "Sun";
  sun.light = LightDesc{};
  sun.light->intensity = kSunStrength;
  sun.local.rotation = quat_from_euler_degrees(kSunFacingTheCamera);
  desc.nodes = {test::camera_at(camera), wall, sun, environment_of(std::move(air))};
  return desc;
}

::Color middle_of(RenderStage& stage, const SceneDesc& desc, const std::string& name) {
  stage.upload(desc);
  return stage.draw(Scene::from_desc(desc), name).at(kMiddle, kMiddle);
}

}  // namespace

TEST_CASE("fog that lies low hides what is in it, and not what stands above it") {
  RenderStage stage;
  const PropertyMap in_it = {
      {"fog_density", kThickFog}, {"fog_color", std::string("#ffffff")}, {"fog_falloff", kLowFog}};
  PropertyMap above_it = in_it;
  above_it["fog_height"] = kFogFarBelow;
  const ::Color hidden = middle_of(stage, wall_through(kDark, in_it), "height_fog_in_it");
  const ::Color clear = middle_of(stage, wall_through(kDark, above_it), "height_fog_above_it");
  CHECK(luma(hidden) > luma(clear) + kNoticeably);
}

TEST_CASE("fog with no falloff is as thick at any height") {
  RenderStage stage;
  const PropertyMap here = {{"fog_density", kThickFog}, {"fog_color", std::string("#ffffff")}};
  PropertyMap far_below = here;
  far_below["fog_height"] = kFogFarBelow;
  const ::Color level = middle_of(stage, wall_through(kDark, here), "uniform_fog_here");
  const ::Color lowered = middle_of(stage, wall_through(kDark, far_below), "uniform_fog_height_ignored");
  CHECK(luma(level) == luma(lowered));
}

TEST_CASE("fog the sun shines through toward the eye glows") {
  RenderStage stage;
  // no light around: only the sun lights the white fog
  const PropertyMap dark_fog = {{"fog_density", kThickFog}, {"fog_color", std::string("#ffffff")}};
  PropertyMap sunlit_fog = dark_fog;
  sunlit_fog["fog_sun_scatter"] = kSunScatter;
  const ::Color unlit = middle_of(stage, wall_through(kDark, dark_fog), "fog_without_sun");
  const ::Color glowing = middle_of(stage, wall_through(kDark, sunlit_fog), "fog_toward_the_sun");
  CHECK(luma(glowing) > luma(unlit) + kNoticeably);
}

TEST_CASE("fog takes the light of the sky around it, the horizon's included") {
  RenderStage stage;
  PropertyMap red_horizon = {{"fog_density", kThickFog},
                             {"atmosphere", false},
                             {"ambient", kSkyLight},
                             {"sky_top", std::string("#000000")},
                             {"ground_color", std::string("#000000")},
                             {"sky_horizon", std::string("#ff0000")}};
  PropertyMap blue_horizon = red_horizon;
  blue_horizon["sky_horizon"] = std::string("#0000ff");
  const ::Color reddish = middle_of(stage, wall_through(kDark, red_horizon), "fog_under_a_red_horizon");
  const ::Color bluish = middle_of(stage, wall_through(kDark, blue_horizon), "fog_under_a_blue_horizon");
  CHECK(reddish.r > bluish.r + kNoticeably);
  CHECK(bluish.b > reddish.b + kNoticeably);
}

TEST_CASE("fog's tint takes its share of the light it throws on") {
  RenderStage stage;
  const PropertyMap white_fog = {{"fog_density", kThickFog}, {"ambient", kSkyLight}};
  PropertyMap red_fog = white_fog;
  red_fog["fog_color"] = std::string("#ff0000");
  const ::Color white = middle_of(stage, wall_through(kDark, white_fog), "fog_white_tint");
  const ::Color red = middle_of(stage, wall_through(kDark, red_fog), "fog_red_tint");
  CHECK(red.g * kTakenAway < white.g);   // the tint takes most of the green away
  CHECK(red.r + kNoticeably > white.r);  // and lets the red through
}

TEST_CASE("haze takes blue out of the light before red") {
  RenderStage stage;
  const PropertyMap haze = {{"fog_density", kNone}, {"fog_color", std::string("#000000")}, {"haze", kThickHaze}};
  const ::Color seen = middle_of(stage, wall_through(kLit, haze), "haze_over_a_white_wall");
  CHECK(seen.r > seen.b + kNoticeably);
}

TEST_CASE("looking down from high above into low fog shows the fog, not a broken picture") {
  RenderStage stage;
  const PropertyMap low_fog = {{"fog_density", kThickFog},
                               {"fog_color", std::string("#ffffff")},
                               {"fog_falloff", kLowFog},
                               {"ambient", kSkyLight}};
  const ::Color seen = middle_of(stage, wall_through(kDark, low_fog, kHighAbove), "low_fog_from_high_above");
  CHECK(luma(seen) > kNotBlack);  // the white fog over the black wall (a broken pixel is black)
}

namespace {

// Low white fog round the eye under a black sky over a white ground (the fog's light), and nothing
// but the sky in view: the camera looks along the horizon.
::Color horizon_through(RenderStage& stage, double falloff, const std::string& name) {
  const PropertyMap fog = {{"fog_density", kThickFog},
                           {"fog_color", std::string("#ffffff")},
                           {"fog_falloff", falloff},
                           {"atmosphere", false},
                           {"ambient", kSkyLight},
                           {"sky_top", std::string("#000000")},
                           {"sky_horizon", std::string("#000000")},
                           {"ground_color", std::string("#ffffff")}};
  SceneDesc desc;
  desc.nodes = {test::camera_at(kCameraAt), environment_of(fog)};
  return middle_of(stage, desc, name);
}

}  // namespace

TEST_CASE("low fog lies over the sky at the horizon too, and fog as thick at every height leaves the sky clear") {
  RenderStage stage;
  const ::Color low = horizon_through(stage, kLowFog, "low_fog_over_the_horizon");
  const ::Color even = horizon_through(stage, kNone, "even_fog_leaves_the_sky");
  CHECK(luma(low) > luma(even) + kNoticeably);
  CHECK(luma(even) < kNotBlack);
}

namespace {

constexpr double kStartPastTheWall = 40.0;  // meters: the wall is 30 m away
constexpr double kStart = 10.0;             // meters: the wall is 20 m past it
constexpr double kRampStart = 6.0;          // meters, coming in over kRamp: 4 m of air in the ramp,
constexpr double kRamp = 8.0;               //   then 16 m to the wall, 20 m in all
constexpr double kWallMeters = 30.0;
constexpr double kMetersPast = 20.0;  // of air between the eye and the wall, either way it starts
constexpr int kSame = 2;              // of 765: as near as two draws of the same air come

// White fog `density` thick, lit by the sun, `more` settings with it.
PropertyMap white_fog(double density, PropertyMap more = {}) {
  more["fog_density"] = density;
  more["fog_color"] = std::string("#ffffff");
  return more;
}

bool alike(::Color a, ::Color b) { return std::abs(luma(a) - luma(b)) <= kSame; }

}  // namespace

TEST_CASE("fog that starts past a wall leaves it as clear as no fog, and haze too") {
  RenderStage stage;
  const ::Color clear = middle_of(stage, wall_through(kLit, white_fog(kNone)), "fog_start_none");
  const ::Color fogged = middle_of(stage, wall_through(kLit, white_fog(kThickFog)), "fog_start_at_the_eye");
  const ::Color past = middle_of(stage, wall_through(kLit, white_fog(kThickFog, {{"fog_start", kStartPastTheWall}})),
                                 "fog_start_past_the_wall");
  const PropertyMap far_haze = {{"fog_density", kNone}, {"haze", kThickHaze}, {"fog_start", kStartPastTheWall}};
  const ::Color unhazed = middle_of(stage, wall_through(kLit, far_haze), "haze_start_past_the_wall");
  CHECK(std::abs(luma(fogged) - luma(clear)) > kNoticeably);  // (the fog shows where it starts at the eye)
  CHECK(alike(past, clear));
  CHECK(alike(unhazed, clear));
}

TEST_CASE("fog that starts before a wall hides it as fog from the eye does over the meters past its start") {
  RenderStage stage;
  const double thinner = kThickFog * kMetersPast / kWallMeters;  // as much fog, all the way from the eye
  const ::Color from_eye = middle_of(stage, wall_through(kLit, white_fog(thinner)), "fog_start_thinner_from_eye");
  const ::Color started =
      middle_of(stage, wall_through(kLit, white_fog(kThickFog, {{"fog_start", kStart}})), "fog_start_10m");
  const ::Color ramped =
      middle_of(stage, wall_through(kLit, white_fog(kThickFog, {{"fog_start", kRampStart}, {"fog_ramp", kRamp}})),
                "fog_start_6m_ramp_8m");
  CHECK(alike(started, from_eye));
  CHECK(alike(ramped, from_eye));
}

TEST_CASE("fog that starts before a wall glows in the sun as fog from the eye does over the meters past its start") {
  RenderStage stage;
  const double thinner = kThickFog * kMetersPast / kWallMeters;
  const ::Color from_eye = middle_of(stage, wall_through(kDark, white_fog(thinner, {{"fog_sun_scatter", kSunScatter}})),
                                     "fog_start_sunlit_from_eye");
  const ::Color started = middle_of(
      stage, wall_through(kDark, white_fog(kThickFog, {{"fog_sun_scatter", kSunScatter}, {"fog_start", kStart}})),
      "fog_start_sunlit_10m");
  CHECK(alike(started, from_eye));
}

namespace {

// Looking down at the wall's middle from up and away, through fog lying low round its foot: the
// first meters from the eye cross none of it.
constexpr Vec3 kAboveTheFog{0.0f, 40.0f, 40.0f};
constexpr double kDenseLowFog = 0.5;       // per meter at the wall's middle, thinning by e every 2 m up
constexpr double kStartInClearAir = 20.0;  // meters: about 14 m up still, where the fog is none

::Color down_through(RenderStage& stage, PropertyMap air, const std::string& name) {
  SceneDesc desc = wall_through(kLit, std::move(air), kAboveTheFog);
  desc.nodes.front().local.rotation = quat_look_rotation(Vec3::zero() - kAboveTheFog, Vec3::up());
  return middle_of(stage, desc, name);
}

}  // namespace

TEST_CASE("low fog that starts in the clear air above it hides a wall in it as fog from the eye does") {
  RenderStage stage;
  const PropertyMap low = white_fog(kDenseLowFog, {{"fog_falloff", kLowFog}});
  PropertyMap started = low;
  started["fog_start"] = kStartInClearAir;
  const ::Color clear = down_through(stage, white_fog(kNone), "fog_start_low_clear");
  const ::Color from_eye = down_through(stage, low, "fog_start_low_from_eye");
  const ::Color seen = down_through(stage, started, "fog_start_low_started_above");
  CHECK(std::abs(luma(from_eye) - luma(clear)) > kNoticeably);  // (the low fog shows)
  CHECK(alike(seen, from_eye));
}
