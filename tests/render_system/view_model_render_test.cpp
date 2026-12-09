// System test: the view model (a first-person weapon) in a real window. Pressed against a wall,
// the weapon is drawn over it instead of going into it; its field of view is its own, apart from
// the world's; a muzzle under it is drawn with it; it is lit in a dark room, and by a lamp there;
// it lies in the shadows the world casts on it, and in its own (one part shadows another); the
// camera's ambient occlusion darkens its creases; and it casts no shadow on the world.
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>

#include "render/render_config.hpp"
#include "render_system/render_stage.hpp"
#include "scene/props.hpp"
#include "scene/scene_config.hpp"

using namespace redgem;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

constexpr float kHalfTurn = 3.14159265f;
constexpr float kRadiansPerDegree = kHalfTurn / 180.0f;
constexpr float kGlow = 2.0f;
constexpr int kStrongly = 60;       // a channel is this much over the others, at least, in a colored pixel
constexpr std::size_t kSeen = 50;   // pixels of a part, at least
constexpr std::size_t kNone = 5;    // pixels of a part that is hidden, at most
constexpr float kSameSize = 0.1f;   // a part this share bigger or smaller is the same size
constexpr float kSameSpot = 0.02f;  // of the picture across

constexpr redgem::Color kRed{1.0f, 0.1f, 0.1f, 1.0f};
constexpr redgem::Color kGreen{0.1f, 1.0f, 0.1f, 1.0f};
constexpr redgem::Color kBlue{0.1f, 0.1f, 1.0f, 1.0f};
constexpr redgem::Color kYellow{1.0f, 1.0f, 0.1f, 1.0f};
enum Materials : int {
  kWallMaterial,
  kBarrelMaterial,
  kTargetMaterial,
  kMuzzleMaterial,
  kPlainMaterial,
  kInsideMaterial,  // plain, seen from inside a box
};

// The camera at the origin looks down -z. The weapon, an empty, hangs to its right and below,
// with a barrel along it and a muzzle at its end. The wall's face is nearer than the weapon.
constexpr Vec3 kWeaponAt{0.15f, -0.12f, -0.55f};
constexpr Vec3 kBarrelSize{0.08f, 0.08f, 0.4f};
constexpr Vec3 kMuzzleAt{0.0f, 0.07f, -0.17f};  // on top of the barrel's far end, in sight
constexpr float kMuzzleSize = 0.06f;
constexpr Vec3 kWallAt{0.0f, 0.0f, -0.4f};
constexpr Vec3 kWallSize{4.0f, 4.0f, 0.2f};   // its face 0.3 m in front of the camera
constexpr Vec3 kTargetAt{1.5f, 1.0f, -6.0f};  // above the weapon, never behind it
constexpr float kTargetSize = 0.5f;
constexpr float kWideFov = 80.0f;  // degrees

// The dark room: a closed box around the camera, no ambient light.
constexpr float kRoomSize = 6.0f;
constexpr int kReadable = 120;  // the sum of a pixel's channels on a lit weapon, at least
constexpr int kTinted = 10;     // a gray pixel's channels are closer than this to each other

// The shadow test: the camera high above a white ground, a plate under it in the sun's way.
constexpr Vec3 kHighUp{0.0f, 12.0f, 1.0f};
constexpr float kGroundScale = 30.0f;
constexpr Vec3 kPlateAt{2.0f, 1.5f, 0.0f};
constexpr float kPlateSize = 2.0f;
constexpr int kInShadow = 250;  // the sum of a pixel's channels in the sun's shadow is below this
constexpr std::size_t kSomeShadow = 100;
constexpr float kMiddle = 0.5f;

// The shade test: the weapon under a wide roof, the sun above it.
constexpr int kWeaponNode = 1;          // stage_scene's camera, then weapon
constexpr std::size_t kBarrelNode = 2;  // stage_scene's camera, weapon, then barrel
constexpr std::size_t kMuzzleNode = 3;
constexpr Vec3 kRoofAt{0.0f, 3.0f, 0.0f};
constexpr Vec3 kRoofSize{80.0f, 0.2f, 80.0f};
constexpr int kVisible = 30;              // the sum of a pixel's channels on the barrel, at least
constexpr float kSunlitOverShade = 1.5f;  // the barrel in the sun is this many times as bright as in shade

// The lamp test: a lamp in the dark room, beside the weapon and above it.
constexpr Vec3 kLampAt{0.6f, 0.3f, -0.5f};
constexpr float kLampWatts = 300.0f;
constexpr float kLampRange = 5.0f;
constexpr float kLampOverFill = 1.5f;  // the barrel's brightest face by the lamp, over by the fill alone
constexpr float kHalfway = 0.5f;       // the blocker stands halfway from the eye to the lamp
constexpr float kBlockerSize = 0.2f;
constexpr float kNoFill = 0.0f;
constexpr float kBrightFill = 0.5f;

// The self-shadow test: a plate held over the weapon, between it and the default sun (which shines
// from +x, +y, +z down), above the eye so that it is seen only in the picture's upper half.
constexpr Vec3 kVisorAt{0.125f, 0.25f, 0.125f};  // from the weapon: along its light, toward the sun
constexpr Vec3 kVisorSize{0.4f, 0.02f, 0.7f};

// The crease test: the barrel lying on a board held with it, lit by the sky alone.
constexpr Vec3 kBoardAt{0.0f, -0.05f, 0.0f};  // from the weapon: right under the barrel
constexpr Vec3 kBoardSize{0.3f, 0.02f, 0.45f};
constexpr double kSkyLight = 1.0;
constexpr double kFullOcclusion = 1.0;
constexpr float kCreaseDimming = 0.05f;  // the mean dimming of the weapon's pixels in the crease scene, at least
constexpr float kOpenShare = 0.25f;      // ... and of the barrel alone, at most this share of that
constexpr int kSettleFrames = 3;         // the occlusion of a frame is read by the next one

int luma(::Color c) { return c.r + c.g + c.b; }
bool over(int a, int b, int c) { return a > b + kStrongly && a > c + kStrongly; }
bool red(::Color c) { return over(c.r, c.g, c.b); }
bool green(::Color c) { return over(c.g, c.r, c.b); }
bool blue(::Color c) { return over(c.b, c.r, c.g); }
bool yellow(::Color c) { return c.r > c.b + kStrongly && c.g > c.b + kStrongly; }
bool in_sun_shadow(::Color c) { return luma(c) < kInShadow; }
bool gray(::Color c) { return std::max({c.r, c.g, c.b}) - std::min({c.r, c.g, c.b}) < kTinted; }
// The barrel, lit: bright and gray, unlike the muzzle's glow (and its soft edge).
bool lit_barrel(::Color c) { return luma(c) >= kReadable && gray(c); }

bool about_the_same(std::size_t a, std::size_t b) {
  return std::fabs(static_cast<float>(a) - static_cast<float>(b)) <= static_cast<float>(b) * kSameSize;
}

NodeDesc node(const std::string& name, int mesh, Vec3 at, Vec3 size, int parent = kNoIndex) {
  NodeDesc desc;
  desc.name = name;
  desc.mesh = mesh;
  desc.local.position = at;
  desc.local.scale = size;
  desc.parent = parent;
  return desc;
}

// Puts a node in a scene, under its parent (if it has one); returns its index.
int add(SceneDesc& scene, NodeDesc desc) {
  const int index = static_cast<int>(scene.nodes.size());
  if (desc.parent != kNoIndex) scene.nodes[static_cast<std::size_t>(desc.parent)].children.push_back(index);
  scene.nodes.push_back(std::move(desc));
  return index;
}

NodeDesc environment(double ambient, double occlusion = 0.0) {
  NodeDesc node;
  node.name = "Environment";
  node.props = {{props::environment::kAmbient, ambient},
                {props::environment::kFogDensity, 0.0},
                {props::environment::kAmbientOcclusion, occlusion},
                {props::environment::kBloom, 0.0},
                {"environment", true}};
  return node;
}

// A mesh for each material (mesh i is drawn with material i), and nothing else.
SceneDesc materials_scene() {
  SceneDesc scene;
  MaterialDesc inside;
  inside.double_sided = true;
  scene.materials = {test::glowing_material(kRed, kGlow),
                     test::glowing_material(kGreen, kGlow),
                     test::glowing_material(kBlue, kGlow),
                     test::glowing_material(kYellow, kGlow),
                     MaterialDesc{},
                     inside};
  for (int material = kWallMaterial; material <= kInsideMaterial; ++material)
    scene.meshes.push_back(test::cube_mesh(material));
  return scene;
}

// A camera looking down -z, holding the weapon.
SceneDesc stage_scene(bool view_model) {
  SceneDesc scene = materials_scene();
  NodeDesc camera = node("Camera", kNoIndex, Vec3::zero(), Vec3::one());
  camera.camera = CameraDesc{};
  const int eye = add(scene, camera);
  NodeDesc weapon = node("Weapon", kNoIndex, kWeaponAt, Vec3::one(), eye);
  weapon.props[props::kViewModel] = view_model;
  const int held = add(scene, weapon);
  add(scene, node("Barrel", kBarrelMaterial, Vec3::zero(), kBarrelSize, held));
  add(scene, node("Muzzle", kMuzzleMaterial, kMuzzleAt, Vec3::one() * kMuzzleSize, held));
  return scene;
}

SceneDesc against_a_wall(bool view_model) {
  SceneDesc scene = stage_scene(view_model);
  add(scene, node("Wall", kWallMaterial, kWallAt, kWallSize));
  return scene;
}

SceneDesc with_a_target() {
  SceneDesc scene = stage_scene(true);
  add(scene, node("Target", kTargetMaterial, kTargetAt, Vec3::one() * kTargetSize));
  return scene;
}

NodeDesc dark_sun() {
  NodeDesc sun;
  sun.name = "Sun";
  sun.light = LightDesc{};  // no intensity: it lights nothing (and keeps the default sun away)
  return sun;
}

// The weapon made of a plain material (it does not glow), in a closed room with no light at all:
// only the view model's fill can light it.
SceneDesc in_a_dark_room(bool view_model) {
  SceneDesc scene = stage_scene(view_model);
  scene.nodes[kBarrelNode].mesh = kPlainMaterial;
  add(scene, node("Room", kInsideMaterial, Vec3::zero(), Vec3::one() * kRoomSize));
  add(scene, dark_sun());
  add(scene, environment(0.0));
  return scene;
}

SceneDesc plate_in_the_sun(bool view_model) {
  SceneDesc scene = materials_scene();
  add(scene, test::camera_at(kHighUp));
  add(scene, node("Ground", kPlainMaterial, Vec3{0.0f, -kMiddle, 0.0f}, Vec3{kGroundScale, 1.0f, kGroundScale}));
  NodeDesc plate = node("Plate", kPlainMaterial, kPlateAt, Vec3{kPlateSize, kMuzzleSize, kPlateSize});
  plate.props[props::kViewModel] = view_model;
  add(scene, plate);
  add(scene, environment(0.0));
  return scene;
}

NodeDesc lamp() {
  NodeDesc node;
  node.name = "Lamp";
  node.light = LightDesc{LightType::Point, {1.0f, 1.0f, 1.0f, 1.0f}, kLampWatts, kLampRange};
  node.local.position = kLampAt;
  return node;
}

// The dark room with the weapon held, lit by a lamp or not.
SceneDesc dark_room_with_lamp(bool lit) {
  SceneDesc scene = in_a_dark_room(true);
  if (lit) add(scene, lamp());
  return scene;
}

// The dark room with the weapon held and a lamp that casts shadows; with `blocked`, a box between
// the lamp and the eye (above the picture's lower half, where the barrel is).
SceneDesc dark_room_with_shadowing_lamp(bool blocked) {
  SceneDesc scene = dark_room_with_lamp(true);
  scene.nodes.back().props[props::kCastShadow] = true;
  for (NodeDesc& each : scene.nodes) {
    if (each.name == "Environment")
      each.props[props::environment::kLocalShadows] = static_cast<double>(config::kMostLocalShadows);
  }
  if (blocked) add(scene, node("Blocker", kPlainMaterial, kLampAt * kHalfway, Vec3::one() * kBlockerSize));
  return scene;
}

// The dark room with the weapon held, its fill light as bright as `fill`.
SceneDesc dark_room_with_fill(float fill) {
  SceneDesc scene = in_a_dark_room(true);
  scene.nodes[0].camera->view_model_fill = Vec3::one() * fill;
  return scene;
}

// The plain weapon out in the sun with no sky light, under a roof or not.
SceneDesc weapon_in_the_sun(bool roofed) {
  SceneDesc scene = stage_scene(true);
  scene.nodes[kBarrelNode].mesh = kPlainMaterial;
  if (roofed) add(scene, node("Roof", kPlainMaterial, kRoofAt, kRoofSize));
  add(scene, environment(0.0));
  return scene;
}

// The plain weapon out in the sun with no sky light, a plate held over it in the sun's way or not.
SceneDesc weapon_under_a_visor(bool visor) {
  SceneDesc scene = weapon_in_the_sun(false);
  if (visor) add(scene, node("Visor", kPlainMaterial, kVisorAt, kVisorSize, kWeaponNode));
  return scene;
}

// The plain barrel alone (no muzzle on it: no crease of its own), lit by the sky alone (no sun),
// lying on a board held with it or not, with the camera's ambient occlusion on or off.
SceneDesc weapon_on_a_board(bool board, double occlusion) {
  SceneDesc scene = stage_scene(true);
  scene.nodes[kBarrelNode].mesh = kPlainMaterial;
  scene.nodes[kMuzzleNode].mesh = kNoIndex;
  if (board) add(scene, node("Board", kPlainMaterial, kBoardAt, kBoardSize, kWeaponNode));
  add(scene, dark_sun());
  add(scene, environment(kSkyLight, occlusion));
  return scene;
}

// A pixel of the plain barrel: gray, and lit at least by the fill.
bool barrel_pixel(::Color c) { return gray(c) && luma(c) >= kVisible; }

// How bright the barrel is: the mean of its gray pixels' channels, in the picture's lower right
// (where it is held, below the roof and the horizon).
float barrel_brightness(const Picture& picture) {
  long total = 0;
  long pixels = 0;
  for (int y = picture.height / 2; y < picture.height; ++y) {
    for (int x = picture.width / 2; x < picture.width; ++x) {
      const ::Color c = picture.pixels[static_cast<std::size_t>(y * picture.width + x)];
      if (!barrel_pixel(c)) continue;
      total += luma(c);
      ++pixels;
    }
  }
  return pixels > 0 ? static_cast<float>(total) / static_cast<float>(pixels) : 0.0f;
}

// The brightest gray pixel in the picture's lower right: the barrel's face nearest the light.
int brightest_barrel(const Picture& picture) {
  int brightest = 0;
  for (int y = picture.height / 2; y < picture.height; ++y) {
    for (int x = picture.width / 2; x < picture.width; ++x) {
      const ::Color c = picture.pixels[static_cast<std::size_t>(y * picture.width + x)];
      if (gray(c)) brightest = std::max(brightest, luma(c));
    }
  }
  return brightest;
}

Picture draw(RenderStage& stage, const SceneDesc& desc, const std::string& name) {
  stage.upload(desc);
  return stage.draw(Scene::from_desc(desc), name);
}

// The scene drawn a few frames running: what the camera's occlusion drew is read by the next.
Picture settled(RenderStage& stage, const SceneDesc& desc, const std::string& name) {
  stage.upload(desc);
  const Scene scene = Scene::from_desc(desc);
  for (int frame = 1; frame < kSettleFrames; ++frame) stage.draw(scene, name);
  return stage.draw(scene, name);
}

// The mean of the channels of the picture's lower right, where the weapon is held.
float held_brightness(const Picture& picture) {
  long total = 0;
  long pixels = 0;
  for (int y = picture.height / 2; y < picture.height; ++y) {
    for (int x = picture.width / 2; x < picture.width; ++x) {
      total += luma(picture.pixels[static_cast<std::size_t>(y * picture.width + x)]);
      ++pixels;
    }
  }
  return static_cast<float>(total) / static_cast<float>(pixels);
}

// How much darker the picture's lower right, where the weapon is, gets with the occlusion than
// without, as a share of its brightness without it (the sky there is the same in both).
float occlusion_dimming(RenderStage& stage, bool board, const std::string& name) {
  const float open = held_brightness(settled(stage, weapon_on_a_board(board, 0.0), name + "_open"));
  const float shut = held_brightness(settled(stage, weapon_on_a_board(board, kFullOcclusion), name));
  REQUIRE(open > 0.0f);
  return (open - shut) / open;
}

Picture draw_with_fovs(RenderStage& stage, float world_degrees, float view_model_degrees, const std::string& name) {
  const SceneDesc desc = with_a_target();
  stage.upload(desc);
  Scene scene = Scene::from_desc(desc);
  CameraDesc& lens = *scene.at(scene.main_camera()).camera;
  lens.fov_y_radians = world_degrees * kRadiansPerDegree;
  lens.view_model_fov_y_radians = view_model_degrees * kRadiansPerDegree;
  return stage.draw(scene, name);
}

}  // namespace

TEST_CASE("a weapon pressed against a wall goes into it, unless it is the view model") {
  RenderStage stage;
  const Picture world = draw(stage, against_a_wall(false), "view_model_off_in_wall");
  const Picture held = draw(stage, against_a_wall(true), "view_model_over_wall");
  REQUIRE(world.find(red).count > kSeen);
  CHECK(world.find(green).count <= kNone);  // the barrel is behind the wall's face
  CHECK(world.find(yellow).count <= kNone);
  CHECK(held.find(green).count > kSeen);
  CHECK(held.find(yellow).count > kSeen);  // the muzzle under it is drawn with it
  CHECK(held.find(red).count > kSeen);     // and the wall is still there around it
}

TEST_CASE("the view model's field of view is its own, apart from the world's") {
  RenderStage stage;
  const Picture normal =
      draw_with_fovs(stage, config::kDefaultFovYDegrees, config::kDefaultViewModelFovYDegrees, "view_model_fov_normal");
  const Picture wide_world =
      draw_with_fovs(stage, kWideFov, config::kDefaultViewModelFovYDegrees, "view_model_fov_wide_world");
  const Picture wide_weapon = draw_with_fovs(stage, config::kDefaultFovYDegrees, kWideFov, "view_model_fov_wide");
  const Picture::Found barrel = normal.find(green);
  const Picture::Found target = normal.find(blue);
  REQUIRE(barrel.count > kSeen);
  REQUIRE(target.count > kSeen);
  // A wider world shows the target smaller and nearer the middle; the weapon stays as it was.
  CHECK(wide_world.find(blue).count < target.count);
  CHECK(wide_world.find(blue).across < target.across);
  CHECK(about_the_same(wide_world.find(green).count, barrel.count));
  CHECK(std::fabs(wide_world.find(green).across - barrel.across) < kSameSpot);
  // A wider view model shows the weapon smaller; the target stays as it was.
  CHECK(wide_weapon.find(green).count < barrel.count);
  CHECK(about_the_same(wide_weapon.find(blue).count, target.count));
}

TEST_CASE("the view model has a light of its own: it is seen in a room with no light at all") {
  RenderStage stage;
  const Picture world = draw(stage, in_a_dark_room(false), "view_model_off_dark_room");
  const Picture held = draw(stage, in_a_dark_room(true), "view_model_dark_room");
  REQUIRE(world.find(yellow).count > kSeen);  // the muzzle glows: the barrel is there
  CHECK(world.find(lit_barrel).count <= kNone);
  CHECK(held.find(lit_barrel).count > kSeen);
}

TEST_CASE("the view model lies in the shadows the world casts on it") {
  RenderStage stage;
  const float sunlit = barrel_brightness(draw(stage, weapon_in_the_sun(false), "view_model_in_sun"));
  const float shaded = barrel_brightness(draw(stage, weapon_in_the_sun(true), "view_model_in_shade"));
  REQUIRE(shaded > 0.0f);  // the fill light still shows it
  CHECK(sunlit > shaded * kSunlitOverShade);
}

TEST_CASE("the view model shadows itself: a part held in the sun's way darkens another") {
  RenderStage stage;
  const float sunlit = barrel_brightness(draw(stage, weapon_under_a_visor(false), "view_model_unshaded"));
  const float shaded = barrel_brightness(draw(stage, weapon_under_a_visor(true), "view_model_self_shadow"));
  REQUIRE(shaded > 0.0f);  // the fill light still shows it
  CHECK(sunlit > shaded * kSunlitOverShade);
}

TEST_CASE("the camera's ambient occlusion darkens the view model's creases, not its open faces") {
  RenderStage stage;
  const float crease = occlusion_dimming(stage, true, "view_model_crease");
  const float open = occlusion_dimming(stage, false, "view_model_open");
  CHECK(crease > kCreaseDimming);
  CHECK(open < crease * kOpenShare);
}

TEST_CASE("the world's lamps light the view model") {
  RenderStage stage;
  const int fill = brightest_barrel(draw(stage, dark_room_with_lamp(false), "view_model_fill_only"));
  const int lamp_lit = brightest_barrel(draw(stage, dark_room_with_lamp(true), "view_model_by_a_lamp"));
  REQUIRE(fill > 0);
  CHECK(static_cast<float>(lamp_lit) > static_cast<float>(fill) * kLampOverFill);
}

TEST_CASE("a lamp's shadow falls on the view model where it falls on the eye") {
  RenderStage stage;
  const int open = brightest_barrel(draw(stage, dark_room_with_shadowing_lamp(false), "view_model_lamp_open"));
  const int blocked = brightest_barrel(draw(stage, dark_room_with_shadowing_lamp(true), "view_model_lamp_blocked"));
  REQUIRE(blocked > 0);  // the fill light still shows it
  CHECK(static_cast<float>(open) > static_cast<float>(blocked) * kLampOverFill);
}

TEST_CASE("Camera.view_model_fill sets how bright the view model's own light is, or turns it off") {
  RenderStage stage;
  const Picture unlit = draw(stage, dark_room_with_fill(kNoFill), "view_model_no_fill");
  const Picture usual = draw(stage, in_a_dark_room(true), "view_model_usual_fill");
  const Picture bright = draw(stage, dark_room_with_fill(kBrightFill), "view_model_bright_fill");
  CHECK(unlit.find(lit_barrel).count <= kNone);
  CHECK(brightest_barrel(bright) > brightest_barrel(usual));
}

TEST_CASE("the view model casts no shadow on the world") {
  RenderStage stage;
  const Picture world = draw(stage, plate_in_the_sun(false), "view_model_off_shadow");
  const Picture held = draw(stage, plate_in_the_sun(true), "view_model_no_shadow");
  REQUIRE(world.find(in_sun_shadow).count > kSomeShadow);
  CHECK(held.find(in_sun_shadow).count <= kNone);
}
