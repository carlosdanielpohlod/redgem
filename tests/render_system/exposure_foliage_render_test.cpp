// System test: auto exposure and leaves lit from behind, drawn in a real window and read back as
// pixels. A dim wall is brightened toward middle grey; a wall that suddenly glows brighter is too
// bright for a moment, then settles; a leaf between the camera and the sun, or a lamp, glows green.
#include <doctest/doctest.h>

#include <cstdlib>
#include <optional>
#include <string>
#include <utility>

#include "core/image_header.hpp"
#include "core/safe_path.hpp"
#include "render_system/render_stage.hpp"
#include "scene/shapes/primitives.hpp"
#include "test_support.hpp"

using namespace redgem;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

constexpr Vec3 kCameraAt{0.0f, 0.0f, 10.0f};
constexpr float kMiddle = 0.5f;
constexpr redgem::Color kWhite{1.0f, 1.0f, 1.0f, 1.0f};
constexpr float kDimGlow = 0.02f;              // far darker than middle grey
constexpr float kBrighterGlow = 0.32f;         // sixteen times that
constexpr Vec3 kWallSize{40.0f, 40.0f, 0.1f};  // fills the view
constexpr double kStill = 0.0;
constexpr float kFrame = 1.0f / 60.0f;  // seconds
constexpr float kSettleStep = 0.25f;    // seconds a frame while it settles
constexpr int kSettleFrames = 40;       // ten seconds: settled at any speed it has
constexpr int kNoticeably = 20;         // brighter by more than this, of 765 for white
// Green brighter by more than this, of 255: the sun through a leaf is dim, about 15 on the screen's
// sRGB curve (where an opaque leaf shows 0).
constexpr int kSeenThrough = 10;
constexpr Vec3 kLeafTurn{90.0f, 0.0f, 0.0f};  // degrees: a plane, turned to face the camera
constexpr Vec3 kLeafSize{4.0f, 1.0f, 4.0f};
constexpr Vec3 kSunFacingTheCamera{0.0f, 180.0f, 0.0f};  // degrees: it shines from behind the leaf
constexpr float kSunStrength = 3.0f;
constexpr double kFullSky = 1.0;
constexpr float kHalfThrough = 0.5f;            // a material's share of the light through it
constexpr Vec3 kLampBehind{0.0f, 0.0f, -1.5f};  // behind the leaf, seen from the camera
constexpr float kLampStrength = 40.0f;
constexpr float kLampRange = 10.0f;  // meters

int luma(::Color c) { return c.r + c.g + c.b; }

NodeDesc environment_of(PropertyMap props) {
  NodeDesc node;
  node.name = "Environment";
  node.props = std::move(props);
  node.props["environment"] = true;
  return node;
}

// A wall glowing white, `glow` times over, in front of the camera; nothing else lights it (a sun of
// no strength stands in for the default one).
SceneDesc glowing_wall(float glow, bool auto_exposure) {
  SceneDesc desc;
  desc.materials = {test::glowing_material(kWhite, glow)};
  desc.meshes = {test::cube_mesh(0)};
  NodeDesc wall;
  wall.name = "Wall";
  wall.mesh = 0;
  wall.local.scale = kWallSize;
  const PropertyMap look = {{"auto_exposure", auto_exposure},
                            {"fog_density", kStill},
                            {"bloom", kStill},
                            {"vignette", kStill},
                            {"ambient", kStill},
                            {"grain", kStill}};
  NodeDesc dark_sun;
  dark_sun.name = "Sun";
  dark_sun.light = LightDesc{};
  desc.nodes = {test::camera_at(kCameraAt), wall, dark_sun, environment_of(look)};
  return desc;
}

::Color middle_of(RenderStage& stage, const SceneDesc& desc, const std::string& name) {
  stage.upload(desc);
  return stage.draw(Scene::from_desc(desc), name).at(kMiddle, kMiddle);
}

ImageData picture(const char* file, const char* extension) {
  const auto bytes = read_file_up_to(test::fixture("images") + "/" + file, kMaxEncodedImageBytes);
  REQUIRE(bytes.has_value());
  return ImageData{*bytes, extension};
}

// A green cut-out card between the camera and the sun, lit by nothing else (or, with `sun` off,
// by the sky's light around it alone): a leaf (its material says it is foliage), unless `foliage`
// says otherwise.
SceneDesc leaf_against_the_sun(double translucency, bool sun_on = true, double ambient = kStill,
                               std::optional<bool> foliage = true) {
  SceneDesc desc;
  desc.images = {picture("sniff.png", ".png")};  // all green
  MaterialDesc leaf;
  leaf.base_color_image = 0;
  leaf.alpha_mode = AlphaMode::Mask;
  leaf.foliage = foliage;
  desc.materials = {leaf};
  MeshDesc plane{"Leaf", {make_primitive(PrimitiveShape::Plane)}, {}};
  plane.primitives[0].material = 0;
  for (std::size_t i = 0; i < plane.primitives[0].positions.size(); i += 3) {
    plane.bounds.include(vec3_from(&plane.primitives[0].positions[i]));
  }
  desc.meshes = {plane};
  NodeDesc card;
  card.name = "Leaf";
  card.mesh = 0;
  card.local.rotation = quat_from_euler_degrees(kLeafTurn);
  card.local.scale = kLeafSize;
  NodeDesc sun;
  sun.name = "Sun";
  sun.light = LightDesc{};
  sun.light->intensity = sun_on ? kSunStrength : 0.0f;
  sun.local.rotation = quat_from_euler_degrees(kSunFacingTheCamera);
  const PropertyMap look = {{"foliage_translucency", translucency},
                            {"ambient", ambient},
                            {"fog_density", kStill},
                            {"bloom", kStill},
                            {"sun_glow", kStill},
                            {"auto_exposure", false},
                            {"vignette", kStill}};
  desc.nodes = {test::camera_at(kCameraAt), card, sun, environment_of(look)};
  return desc;
}

// A scene made by leaf_against_the_sun whose leaf's material lets `share` of the light through.
SceneDesc letting_through(SceneDesc desc, float share) {
  desc.materials[0].translucency = share;
  return desc;
}

// A scene made by leaf_against_the_sun whose leaf's translucency map is all `texel`, read in `channel`.
SceneDesc mapped(SceneDesc desc, ::Color texel, int channel = kTranslucencyInRed) {
  desc.images.push_back(test::solid_picture(texel));
  desc.materials[0].translucency_image = static_cast<int>(desc.images.size()) - 1;
  desc.materials[0].translucency_channel = channel;
  return desc;
}

// A scene made by leaf_against_the_sun whose leaf's light through is tinted `tint`
// (KHR_materials_diffuse_transmission's color factor).
SceneDesc tinted(SceneDesc desc, Vec3 tint) {
  desc.materials[0].translucency_color = tint;
  return desc;
}

// A scene made by leaf_against_the_sun (its sun off) with a lamp just behind the leaf.
SceneDesc lamp_behind(SceneDesc desc) {
  NodeDesc lamp;
  lamp.name = "Lamp";
  lamp.light = LightDesc{};
  lamp.light->type = LightType::Point;
  lamp.light->intensity = kLampStrength;
  lamp.light->range = kLampRange;
  lamp.local.position = kLampBehind;
  desc.nodes.push_back(lamp);
  return desc;
}

// A scene made by leaf_against_the_sun with its card blended instead of cut out.
SceneDesc blended(SceneDesc desc) {
  desc.materials[0].alpha_mode = AlphaMode::Blend;
  return desc;
}

// The card of a scene made by leaf_against_the_sun, drawn as one scattered copy instead (a plant).
::Color middle_of_planted(RenderStage& stage, SceneDesc desc, const std::string& name) {
  constexpr std::size_t kCard = 1;  // (after the camera)
  const NodeDesc card = desc.nodes[kCard];
  desc.nodes.erase(desc.nodes.begin() + kCard);
  stage.upload(desc);
  Scene scene = Scene::from_desc(desc);
  ScatterSet set;
  set.mesh = card.mesh;
  set.places = {card.local};
  scene.scattered().add(set);
  return stage.draw(scene, name).at(kMiddle, kMiddle);
}

// The card of a scene made by leaf_against_the_sun, drawn as one scattered copy's impostor once it
// has settled: a meter across (a fortieth of the card), so that its impostor is sharp enough 10 m
// off to take over there (asked for from 1 m out).
::Color middle_of_impostor(RenderStage& stage, SceneDesc desc, const std::string& name) {
  constexpr std::size_t kCard = 1;  // (after the camera)
  constexpr float kImpostorFrom = 1.0f;
  constexpr float kSmaller = 0.025f;
  constexpr int kSettleDraws = 8;
  NodeDesc card = desc.nodes[kCard];
  card.local.scale = card.local.scale * kSmaller;
  desc.nodes.erase(desc.nodes.begin() + kCard);
  stage.upload(desc);
  Scene scene = Scene::from_desc(desc);
  ScatterSet set;
  set.mesh = card.mesh;
  set.places = {card.local};
  set.impostor.from = kImpostorFrom;
  scene.scattered().add(set);
  for (int draw = 1; draw < kSettleDraws; ++draw) stage.draw(scene, name);
  return stage.draw(scene, name).at(kMiddle, kMiddle);
}

}  // namespace

TEST_CASE("auto exposure brightens a dim scene toward middle grey") {
  RenderStage stage;
  const ::Color fixed = middle_of(stage, glowing_wall(kDimGlow, false), "exposure_fixed");
  const ::Color adapted = middle_of(stage, glowing_wall(kDimGlow, true), "exposure_adapted");
  CHECK(luma(adapted) > luma(fixed) + kNoticeably);
}

TEST_CASE("a scene that gets brighter is too bright for a moment, then the exposure settles") {
  RenderStage stage;
  SceneDesc desc = glowing_wall(kDimGlow, true);
  const Scene scene = Scene::from_desc(desc);
  stage.set_clock(0.0);
  stage.upload(desc);
  stage.draw(scene, "exposure_dim_settled");
  desc.materials[0] = test::glowing_material(kWhite, kBrighterGlow);
  stage.sync(desc);  // the same scene, through the same camera: it adapts instead of starting anew
  stage.set_clock(kFrame);
  const ::Color dazzled = stage.draw(scene, "exposure_dazzled").at(kMiddle, kMiddle);
  double clock = kFrame;
  for (int i = 0; i < kSettleFrames; ++i) {
    clock += kSettleStep;
    stage.set_clock(clock);
    stage.draw(scene, "exposure_settling");
  }
  const ::Color settled = stage.draw(scene, "exposure_bright_settled").at(kMiddle, kMiddle);
  CHECK(luma(dazzled) > luma(settled) + kNoticeably);
}

TEST_CASE("sunlight comes through a leaf between the camera and the sun") {
  RenderStage stage;
  const ::Color opaque = middle_of(stage, leaf_against_the_sun(0.0), "foliage_opaque");
  const ::Color translucent = middle_of(stage, leaf_against_the_sun(1.0), "foliage_translucent");
  CHECK(translucent.g > opaque.g + kSeenThrough);
  CHECK(translucent.g > translucent.r);  // the leaf's own color
}

TEST_CASE("the sky's light comes through a leaf from its far side, in the leaf's color") {
  RenderStage stage;
  const ::Color opaque = middle_of(stage, leaf_against_the_sun(0.0, false, kFullSky), "foliage_sky_opaque");
  const ::Color translucent = middle_of(stage, leaf_against_the_sun(1.0, false, kFullSky), "foliage_sky_translucent");
  CHECK(translucent.g > opaque.g + kSeenThrough);
  CHECK(translucent.g - opaque.g > translucent.r - opaque.r);  // lit in the leaf's green
}

TEST_CASE("sunlight comes through an unsaid leaf placed by hand, not through one said not foliage") {
  RenderStage stage;
  const std::optional<bool> unsaid;
  const ::Color opaque = middle_of(stage, leaf_against_the_sun(0.0, true, kStill, unsaid), "cut_out_opaque");
  const ::Color lit = middle_of(stage, leaf_against_the_sun(1.0, true, kStill, unsaid), "cut_out_translucent");
  CHECK(lit.g > opaque.g + kSeenThrough);  // a hand-placed tree's leaves
  const ::Color said = middle_of(stage, leaf_against_the_sun(1.0, true, kStill, false), "cut_out_said_not");
  CHECK(luma(said) == luma(opaque));  // a net, a grille
}

TEST_CASE("no sunlight comes through a textured blended card placed by hand (a window's glass)") {
  RenderStage stage;
  const std::optional<bool> unsaid;
  const ::Color opaque = middle_of(stage, blended(leaf_against_the_sun(0.0, true, kStill, unsaid)), "blend_opaque");
  const ::Color lit = middle_of(stage, blended(leaf_against_the_sun(1.0, true, kStill, unsaid)), "blend_translucent");
  CHECK(luma(lit) == luma(opaque));
}

TEST_CASE("a plant's scattered copies are foliage, blended or cut out, though their material says nothing of it") {
  RenderStage stage;
  const std::optional<bool> unsaid;
  const SceneDesc dark = leaf_against_the_sun(0.0, true, kStill, unsaid);
  const SceneDesc lit = leaf_against_the_sun(1.0, true, kStill, unsaid);
  const ::Color opaque = middle_of_planted(stage, dark, "plant_opaque");
  CHECK(middle_of_planted(stage, lit, "plant_translucent").g > opaque.g + kSeenThrough);
  CHECK(middle_of_planted(stage, blended(lit), "plant_blend_translucent").g >
        middle_of_planted(stage, blended(dark), "plant_blend_opaque").g + kSeenThrough);
  const ::Color said = middle_of_planted(stage, leaf_against_the_sun(1.0, true, kStill, false), "plant_said_not");
  CHECK(luma(said) == luma(opaque));
}

TEST_CASE("a leaf's material says how much of the sunlight comes through it: none for a fence") {
  RenderStage stage;
  const ::Color opaque = middle_of(stage, leaf_against_the_sun(0.0), "share_opaque");
  const ::Color whole = middle_of(stage, leaf_against_the_sun(1.0), "share_whole");
  const ::Color half = middle_of(stage, letting_through(leaf_against_the_sun(1.0), kHalfThrough), "share_half");
  const ::Color none = middle_of(stage, letting_through(leaf_against_the_sun(1.0), 0.0f), "share_none");
  CHECK(half.g > opaque.g);
  CHECK(whole.g > half.g);
  CHECK(luma(none) == luma(opaque));
}

TEST_CASE("a leaf lets sunlight through where its translucency map says: none where it is black") {
  constexpr ::Color kBlack{0, 0, 0, 255};
  constexpr ::Color kGrey{128, 128, 128, 255};
  constexpr ::Color kWhiteTexel{255, 255, 255, 255};
  RenderStage stage;
  const ::Color opaque = middle_of(stage, leaf_against_the_sun(0.0), "map_opaque");
  const ::Color whole = middle_of(stage, leaf_against_the_sun(1.0), "map_unmapped");
  const ::Color black = middle_of(stage, mapped(leaf_against_the_sun(1.0), kBlack), "map_black");
  const ::Color grey = middle_of(stage, mapped(leaf_against_the_sun(1.0), kGrey), "map_grey");
  const ::Color white = middle_of(stage, mapped(leaf_against_the_sun(1.0), kWhiteTexel), "map_white");
  CHECK(luma(black) == luma(opaque));
  CHECK(grey.g > opaque.g);
  CHECK(whole.g > grey.g);
  CHECK(luma(white) == luma(whole));
}

TEST_CASE("a far leaf's impostor lets through all over what its translucency map lets through on average") {
  constexpr ::Color kBlack{0, 0, 0, 255};
  constexpr ::Color kGrey{128, 128, 128, 255};
  constexpr int kAlike = 3;  // of 765: the same but for the impostor's dithering
  RenderStage stage;
  const ::Color opaque = middle_of_impostor(stage, leaf_against_the_sun(0.0), "impostor_map_opaque");
  const ::Color whole = middle_of_impostor(stage, leaf_against_the_sun(1.0), "impostor_map_unmapped");
  const ::Color black = middle_of_impostor(stage, mapped(leaf_against_the_sun(1.0), kBlack), "impostor_map_black");
  const ::Color grey = middle_of_impostor(stage, mapped(leaf_against_the_sun(1.0), kGrey), "impostor_map_grey");
  CHECK(whole.g > opaque.g + kSeenThrough);
  CHECK(std::abs(luma(black) - luma(opaque)) <= kAlike);
  CHECK(grey.g > opaque.g);
  CHECK(whole.g > grey.g);
}

TEST_CASE("the glTF extension's translucency map is read in its alpha") {
  constexpr ::Color kWhiteClear{255, 255, 255, 0};  // white, its alpha none
  RenderStage stage;
  const ::Color opaque = middle_of(stage, leaf_against_the_sun(0.0), "map_alpha_opaque");
  const ::Color in_alpha =
      middle_of(stage, mapped(leaf_against_the_sun(1.0), kWhiteClear, kTranslucencyInAlpha), "map_alpha_none");
  const ::Color in_red = middle_of(stage, mapped(leaf_against_the_sun(1.0), kWhiteClear), "map_alpha_red");
  CHECK(luma(in_alpha) == luma(opaque));
  CHECK(in_red.g > opaque.g + kSeenThrough);
}

TEST_CASE("the tint of the light through a leaf holds back the channels it says none of") {
  constexpr Vec3 kNoGreen{1.0f, 0.0f, 1.0f};  // magenta: no green comes through a green leaf
  constexpr int kAlike = 3;                   // of 255: the same but for the impostor's dithering
  RenderStage stage;
  const ::Color opaque = middle_of(stage, leaf_against_the_sun(0.0), "tint_opaque");
  const ::Color untinted = middle_of(stage, leaf_against_the_sun(1.0), "tint_none");
  const ::Color held = middle_of(stage, tinted(leaf_against_the_sun(1.0), kNoGreen), "tint_no_green");
  CHECK(untinted.g > opaque.g + kSeenThrough);  // green comes through untinted
  CHECK(held.g == opaque.g);                    // and none of it through the tint
  const ::Color far_opaque = middle_of_impostor(stage, leaf_against_the_sun(0.0), "tint_impostor_opaque");
  const ::Color far_untinted = middle_of_impostor(stage, leaf_against_the_sun(1.0), "tint_impostor_none");
  const ::Color far_held = middle_of_impostor(stage, tinted(leaf_against_the_sun(1.0), kNoGreen), "tint_impostor_held");
  CHECK(far_untinted.g > far_opaque.g + kSeenThrough);
  CHECK(std::abs(far_held.g - far_opaque.g) <= kAlike);  // a far tree's impostor is tinted alike
}

TEST_CASE("a lamp behind a leaf shines through it, in the leaf's color") {
  RenderStage stage;
  const ::Color opaque = middle_of(stage, lamp_behind(leaf_against_the_sun(0.0, false)), "lamp_opaque");
  const ::Color lit = middle_of(stage, lamp_behind(leaf_against_the_sun(1.0, false)), "lamp_translucent");
  CHECK(lit.g > opaque.g + kSeenThrough);
  CHECK(lit.g - opaque.g > lit.r - opaque.r);
}
