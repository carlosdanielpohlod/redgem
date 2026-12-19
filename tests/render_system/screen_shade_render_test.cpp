// System test: the camera's ambient occlusion darkens only the ambient light, and its contact
// shadows only the sun, each read by the next frame's lit pass, drawn in a real window.
#include <doctest/doctest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "render_system/render_stage.hpp"
#include "scene/shapes/primitives.hpp"
#include "test_support.hpp"

using namespace redgem;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

constexpr Vec3 kCameraAt{-3.0f, 5.0f, -3.0f};  // above the block, on the side its shadow falls
constexpr std::size_t kCoordinates = 3;        // floats a position takes
constexpr Vec3 kBlockSize{2.0f, 1.0f, 2.0f};   // meters
constexpr float kSunStrength = 3.0f;
constexpr Vec3 kSunFromTheSide{-25.0f, 30.0f, 0.0f};  // degrees: low, casting the block's shadow beside it
constexpr int kLit = 300;                             // the sum of a sunlit pixel's channels is above this
constexpr int kDark = 120;                            // ... and of a pixel the sun does not reach, below this
constexpr std::size_t kSomeCrease = 50;               // pixels the occlusion darkens around the block's foot, at least
constexpr int kDarkened = 10;                         // ... each by this much at least
constexpr float kUnchanged = 0.01f;                   // a mean dimming below this is none, but for the noise
constexpr std::size_t kSomeContact = 20;              // pixels the contact shadows darken, at least
// A field of small blocks, every one with a crease at its foot, seen as the camera turns onto it.
constexpr int kFieldBlocks = 9;                      // blocks along each side of the field
constexpr float kFieldSpacing = 1.1f;                // meters from one block to the next
constexpr Vec3 kFieldBlockSize{0.35f, 0.7f, 0.35f};  // meters
constexpr Vec3 kFieldCamera{0.0f, 2.5f, 4.5f};       // looking down at the field's middle
constexpr float kWideGround = 10.0f;                 // times the plane's size: ground to the horizon
constexpr float kFieldTurn = 0.5f;                   // radians the camera turned in a frame (under a cut)
constexpr float kIncomingStrip = 0.15f;              // the share of the picture at its left the turn brought in
constexpr float kSomeOcclusion = 0.02f;              // the field's creases dim that strip by this share, at least
// ... and by this share of that at least, just turned onto: the shade there is read from another
// spot of the last picture, so only near it (none was, before: the strip flashed bright).
constexpr float kKeptOcclusion = 0.4f;
// The camera pans down onto a dense field below it (a tree's crown, deep in shade) and back up to the
// open ground beyond it, a frame each, turning less than a cut: the ground it comes back to, as far
// again from the eye as what was at its spot of the picture looking down, is not shaded by that.
constexpr Vec3 kOverField{0.0f, 2.5f, 0.0f};  // above the field's middle
constexpr float kDenseField = 0.5f;           // the field's spacing, as a share of the usual: deep creases
constexpr float kLookingAhead = -0.35f;       // radians: the ground beyond the field
constexpr float kLookingDown = -1.05f;        // radians: the field fills the picture
constexpr float kGroundFrom = 0.1f;           // the rows of the picture, from its top, that show that ground...
constexpr float kGroundTo = 0.8f;             // ... and were the field looking down
constexpr double kDimAmbient = 0.3;           // the sky's light, under the sun's
constexpr float kSteadyGround = 0.01f;        // the most that open ground may dim, as a share of its brightness
// A red bar held upright before the dense field, as a weapon is: the field beside it is shaded as with no bar.
constexpr Vec3 kHeldBarAt{0.0f, 0.0f, -0.5f};     // meters from the eye
constexpr Vec3 kHeldBarSize{0.06f, 0.5f, 0.05f};  // taller than the picture
constexpr redgem::Color kBarRed{1.0f, 0.0f, 0.0f, 1.0f};
constexpr float kBarGlow = 2.0f;
constexpr int kMostlyRed = 60;        // the bar's pixels are redder than green by this, at least
constexpr int kBesideFrom = 3;        // pixels from the bar, past its smoothed edge...
constexpr int kBesideTo = 16;         // ... and to here: where the bar hides what shades the field
constexpr float kFineField = 0.4f;    // the field and the way to it, as a share of the usual: small as grass is
constexpr float kSlightTurn = 0.04f;  // radians: a frame of looking round, the bar with the camera
constexpr float kHeldGlare = 0.02f;   // the most the field beside it may be brighter, as a share
// Gently rolling ground (a pebble bank), seen at a grazing angle under a high sun.
constexpr float kRollingSide = 40.0f;  // meters across the ground
constexpr float kTwoPi = 2.0f * kPi;
constexpr int kRollingSteps = 160;                  // grid squares along each side
constexpr float kRollHeight = 0.05f;                // meters its bumps rise and fall
constexpr float kRollLength = 1.5f;                 // meters from one bump to the next
constexpr Vec3 kGrazingCamera{0.0f, 0.8f, -10.0f};  // a crouching eye, looking at the middle 10 m ahead
constexpr Vec3 kHighSun{-55.0f, 30.0f, 0.0f};       // degrees: nothing of the bumps keeps it off
constexpr std::size_t kSomeGround = 10000;          // sunlit pixels of the ground, at least
constexpr float kRollingDimming = 0.02f;            // the most the occlusion may dim its sun, on average

MeshDesc plane_mesh() {
  MeshDesc mesh{"Ground", {make_primitive(PrimitiveShape::Plane)}, {}, {}, {}};
  mesh.primitives[0].material = 0;
  for (std::size_t i = 0; i < mesh.primitives[0].positions.size(); i += kCoordinates) {
    mesh.bounds.include(vec3_from(&mesh.primitives[0].positions[i]));
  }
  return mesh;
}

NodeDesc environment_of(PropertyMap props) {
  NodeDesc node;
  node.name = "Environment";
  node.props = std::move(props);
  node.props["environment"] = true;
  for (const char* off : {"bloom", "vignette", "grain", "fog_density", "sun_glow"}) node.props[off] = 0.0;
  node.props["atmosphere"] = false;
  return node;
}

NodeDesc sun_of(float strength, Vec3 rotation = kSunFromTheSide) {
  NodeDesc light;
  light.name = "Sun";
  light.light = LightDesc{};
  light.light->intensity = strength;
  light.local.rotation = quat_from_euler_degrees(rotation);
  return light;
}

// A white block standing on white ground, seen from above, lit by a sun of `sun` strength and the
// environment's ambient light.
SceneDesc block_on_the_ground(float sun, PropertyMap environment) {
  SceneDesc desc;
  desc.materials = {MaterialDesc{}};
  desc.meshes = {plane_mesh(), test::cube_mesh(0)};
  NodeDesc ground;
  ground.name = "Ground";
  ground.mesh = 0;
  NodeDesc block;
  block.name = "Block";
  block.mesh = 1;
  block.local.position = {0.0f, kBlockSize.y * kHalf, 0.0f};
  block.local.scale = kBlockSize;
  desc.nodes = {test::camera_at(kCameraAt), ground, block, sun_of(sun), environment_of(std::move(environment))};
  return desc;
}

// The second frame of the scene: the first draws the occlusion the second reads.
Picture settled(RenderStage& stage, const SceneDesc& desc, const std::string& name) {
  stage.upload(desc);
  const Scene scene = Scene::from_desc(desc);
  stage.draw(scene, name);
  return stage.draw(scene, name);
}

int luma(::Color c) { return c.r + c.g + c.b; }

// How much darker `shut` is than `open` at `pixels`, as a share of `open`'s brightness, on average.
float mean_dimming(const Picture& open, const Picture& shut, const std::vector<std::size_t>& pixels) {
  float total = 0.0f;
  for (const std::size_t i : pixels) {
    const auto before = static_cast<float>(luma(open.pixels[i]));
    total += (before - static_cast<float>(luma(shut.pixels[i]))) / before;
  }
  return total / static_cast<float>(pixels.size());
}

PropertyMap with_occlusion(PropertyMap environment, double amount) {
  environment["ambient_occlusion"] = amount;
  return environment;
}

// The `index`th small block of the field, row by row.
NodeDesc field_block(int index) {
  const float first = -kFieldSpacing * static_cast<float>(kFieldBlocks - 1) * kHalf;
  NodeDesc block;
  block.name = "Block" + std::to_string(index);
  block.mesh = 1;
  const int whole_rows = index / kFieldBlocks;
  const auto column = static_cast<float>(index % kFieldBlocks);
  const auto row = static_cast<float>(whole_rows);
  block.local.position = {first + column * kFieldSpacing, kFieldBlockSize.y * kHalf, first + row * kFieldSpacing};
  block.local.scale = kFieldBlockSize;
  return block;
}

// A white field of small blocks on white ground, lit by the environment's ambient light alone,
// drawn with temporal anti-aliasing (whose motion the occlusion is read by).
SceneDesc block_field(double occlusion) {
  SceneDesc desc;
  desc.materials = {MaterialDesc{}};
  desc.meshes = {plane_mesh(), test::cube_mesh(0)};
  NodeDesc ground;
  ground.name = "Ground";
  ground.mesh = 0;
  desc.nodes = {test::camera_at(kFieldCamera), ground};
  for (int i = 0; i < kFieldBlocks * kFieldBlocks; ++i) desc.nodes.push_back(field_block(i));
  PropertyMap environment{{"ambient", 1.0}, {"shadows", 0.0}, {"ambient_occlusion", occlusion}};
  environment["antialias"] = std::string("temporal");
  desc.nodes.push_back(environment_of(std::move(environment)));
  return desc;
}

// The field's second frame, the camera looking at it; the first frame it looked `turned_away`
// radians to the right of that, so the left of the picture was not on the first.
Picture turned_onto_field(double occlusion, float turned_away, const std::string& name) {
  RenderStage stage;
  stage.set_clock(0.0);
  const SceneDesc desc = block_field(occlusion);
  stage.upload(desc);
  Scene scene = Scene::from_desc(desc);
  const ObjectId camera = scene.find("Camera");
  const Quat facing = desc.nodes[0].local.rotation;
  scene.set_world_rotation(camera, quat_from_axis_angle(Vec3::up(), -turned_away) * facing);
  stage.draw(scene, name);
  scene.set_world_rotation(camera, facing);
  return stage.draw(scene, name);
}

// The dense field, its creases deep, under the sky alone (no sun), and a bar held before the camera or not.
SceneDesc field_behind_bar(bool held) {
  SceneDesc desc = block_field(1.0);
  desc.nodes[0].local.position = kFieldCamera * kFineField;
  for (std::size_t i = 2; i + 1 < desc.nodes.size(); ++i) {
    redgem::Transform& block = desc.nodes[i].local;
    block.position = {block.position.x * kDenseField * kFineField, block.position.y * kFineField,
                      block.position.z * kDenseField * kFineField};
    block.scale = block.scale * kFineField;
  }
  desc.nodes.back().props["auto_exposure"] = false;
  desc.nodes.back().props.erase("antialias");
  desc.nodes.push_back(sun_of(0.0f));  // (with none, the scene gets a sun of its own)
  if (!held) return desc;
  desc.materials.push_back(test::glowing_material(kBarRed, kBarGlow));
  desc.meshes.push_back(test::cube_mesh(1));
  NodeDesc bar;
  bar.name = "Bar";
  bar.mesh = 2;
  bar.parent = 0;
  bar.local.position = kHeldBarAt;
  bar.local.scale = kHeldBarSize;
  bar.props["view_model"] = true;
  desc.nodes[0].children.push_back(static_cast<int>(desc.nodes.size()));
  desc.nodes.push_back(std::move(bar));
  return desc;
}

// The second frame of that field, the camera turned by `turn` radians since the first.
Picture seen_past_bar(bool held, float turn, const std::string& name) {
  RenderStage stage;
  stage.set_clock(0.0);
  const SceneDesc desc = field_behind_bar(held);
  stage.upload(desc);
  Scene scene = Scene::from_desc(desc);
  const ObjectId camera = scene.find("Camera");
  const Quat facing = desc.nodes[0].local.rotation;
  scene.set_world_rotation(camera, quat_from_axis_angle(Vec3::up(), turn) * facing);
  stage.draw(scene, name);
  scene.set_world_rotation(camera, facing);
  return stage.draw(scene, name);
}

// The pixels beside the bar, on both its sides.
std::vector<std::size_t> beside_bar(const Picture& picture) {
  std::vector<std::size_t> beside;
  for (int y = 0; y < picture.height; ++y) {
    const auto red = [&](int x) {
      const ::Color c = picture.pixels[static_cast<std::size_t>(y * picture.width + x)];
      return c.r - c.g > kMostlyRed;
    };
    int left = 0;
    while (left < picture.width && !red(left)) ++left;
    int right = left;
    while (right < picture.width && red(right)) ++right;
    if (left < kBesideTo || right + kBesideTo > picture.width) continue;
    for (int off = kBesideFrom; off < kBesideTo; ++off) {
      beside.push_back(static_cast<std::size_t>(y * picture.width + left - 1 - off));
      beside.push_back(static_cast<std::size_t>(y * picture.width + right + off));
    }
  }
  return beside;
}

// How much brighter the field beside the held bar is than with no bar, as a share, after a turn.
float glare_beside_bar(float turn, const std::string& name) {
  const Picture held = seen_past_bar(true, turn, name + "_held");
  const Picture clear = seen_past_bar(false, turn, name + "_clear");
  const std::vector<std::size_t> beside = beside_bar(held);
  REQUIRE(beside.size() > kSomeGround / 4);
  return -mean_dimming(clear, held, beside);
}

// The mean brightness of the strip at the picture's left that a turn brings in.
float incoming_strip_luma(const Picture& picture) {
  const auto strip = static_cast<int>(static_cast<float>(picture.width) * kIncomingStrip);
  double total = 0.0;
  for (int y = 0; y < picture.height; ++y) {
    const std::size_t row_start = static_cast<std::size_t>(y) * static_cast<std::size_t>(picture.width);
    for (int x = 0; x < strip; ++x) total += luma(picture.pixels[row_start + static_cast<std::size_t>(x)]);
  }
  return static_cast<float>(total / (static_cast<double>(strip) * picture.height));
}

// How much the occlusion dims the strip a turn of `turned_away` brings in, as a share of its
// brightness without it.
float strip_dimming(float turned_away, const std::string& name) {
  const float open = incoming_strip_luma(turned_onto_field(0.0, turned_away, name + "_off"));
  const float shut = incoming_strip_luma(turned_onto_field(1.0, turned_away, name + "_on"));
  return (open - shut) / open;
}

// The mean brightness of the rows of a picture that show the ground beyond the field.
float ground_luma(const Picture& picture) {
  const auto first = static_cast<int>(static_cast<float>(picture.height) * kGroundFrom);
  const auto last = static_cast<int>(static_cast<float>(picture.height) * kGroundTo);
  double total = 0.0;
  for (int y = first; y < last; ++y) {
    const std::size_t row_start = static_cast<std::size_t>(y) * static_cast<std::size_t>(picture.width);
    for (int x = 0; x < picture.width; ++x) total += luma(picture.pixels[row_start + static_cast<std::size_t>(x)]);
  }
  return static_cast<float>(total / (static_cast<double>(picture.width) * (last - first)));
}

// The camera over the field, pitched `radians` up (down when below zero).
Quat pitched(float radians) { return quat_from_axis_angle(Vec3::right(), radians); }

// The field under the camera (drawn closer together), with the ground to the horizon, a low sun (each block's contact
// shadow long beside it) and a fixed exposure (the bright field below would darken the view after).
SceneDesc field_below(double occlusion) {
  SceneDesc desc = block_field(occlusion);
  desc.nodes[0].local.position = kOverField;
  desc.nodes[0].local.rotation = pitched(kLookingAhead);
  desc.nodes[1].local.scale = {kWideGround, 1.0f, kWideGround};
  for (std::size_t i = 2; i + 1 < desc.nodes.size(); ++i)
    desc.nodes[i].local.position = desc.nodes[i].local.position * kDenseField;
  PropertyMap& environment = desc.nodes.back().props;
  environment["auto_exposure"] = false;
  environment["ambient"] = kDimAmbient;
  desc.nodes.push_back(sun_of(kSunStrength));
  return desc;
}

// The ground ahead, the camera having just panned down onto the field and back up to it.
Picture panned_over_field() {
  RenderStage stage;
  stage.set_clock(0.0);
  const SceneDesc desc = field_below(1.0);
  stage.upload(desc);
  Scene scene = Scene::from_desc(desc);
  const ObjectId camera = scene.find("Camera");
  stage.draw(scene, "pan_settle");
  stage.draw(scene, "pan_still");
  scene.set_world_rotation(camera, pitched(kLookingDown));
  stage.draw(scene, "pan_down");
  scene.set_world_rotation(camera, pitched(kLookingAhead));
  return stage.draw(scene, "pan_back_up");
}

// The ground ahead with no ambient occlusion at all: nothing around it shades it.
Picture unshaded_ground() {
  RenderStage stage;
  stage.set_clock(0.0);
  return settled(stage, field_below(0.0), "pan_unshaded");
}

// The rolling ground's height at (x, z), and its normal there.
float roll_height(float x, float z) {
  const float wave = kTwoPi / kRollLength;
  return kRollHeight * kHalf * (std::sin(x * wave) + std::sin(z * wave));
}

Vec3 roll_normal(float x, float z) {
  const float wave = kTwoPi / kRollLength;
  const float slope = kRollHeight * kHalf * wave;
  return normalize(Vec3{-slope * std::cos(x * wave), 1.0f, -slope * std::cos(z * wave)});
}

// The vertex at grid point (i, j) of the rolling ground.
void add_roll_vertex(PrimitiveDesc& primitive, int i, int j) {
  const float step = kRollingSide / static_cast<float>(kRollingSteps);
  const float x = step * static_cast<float>(i) - kRollingSide * kHalf;
  const float z = step * static_cast<float>(j) - kRollingSide * kHalf;
  const Vec3 normal = roll_normal(x, z);
  primitive.positions.insert(primitive.positions.end(), {x, roll_height(x, z), z});
  primitive.normals.insert(primitive.normals.end(), {normal.x, normal.y, normal.z});
}

// The two triangles of grid square (i, j), facing up.
void add_roll_square(PrimitiveDesc& primitive, int i, int j) {
  const auto row = static_cast<std::uint32_t>(kRollingSteps + 1);
  const auto corner = static_cast<std::uint32_t>(j) * row + static_cast<std::uint32_t>(i);
  primitive.indices.insert(primitive.indices.end(),
                           {corner, corner + row, corner + 1, corner + 1, corner + row, corner + row + 1});
}

MeshDesc rolling_mesh() {
  MeshDesc mesh{"Rolling", {PrimitiveDesc{}}, {}, {}, {}};
  PrimitiveDesc& ground = mesh.primitives[0];
  ground.material = 0;
  for (int j = 0; j <= kRollingSteps; ++j)
    for (int i = 0; i <= kRollingSteps; ++i) add_roll_vertex(ground, i, j);
  for (int j = 0; j < kRollingSteps; ++j)
    for (int i = 0; i < kRollingSteps; ++i) add_roll_square(ground, i, j);
  for (std::size_t i = 0; i < ground.positions.size(); i += kCoordinates)
    mesh.bounds.include(vec3_from(&ground.positions[i]));
  return mesh;
}

// White rolling ground under a high sun and no sky light, seen by a crouching eye.
SceneDesc rolling_ground(double occlusion) {
  SceneDesc desc;
  desc.materials = {MaterialDesc{}};
  desc.meshes = {rolling_mesh()};
  NodeDesc ground;
  ground.name = "Ground";
  ground.mesh = 0;
  PropertyMap environment{{"ambient", 0.0}, {"ambient_occlusion", occlusion}, {"auto_exposure", false}};
  desc.nodes = {test::camera_at(kGrazingCamera), ground, sun_of(kSunStrength, kHighSun),
                environment_of(std::move(environment))};
  return desc;
}

}  // namespace

TEST_CASE("ambient occlusion leaves gently rolling sunlit ground seen at a grazing angle as bright") {
  RenderStage stage;
  const Picture open = settled(stage, rolling_ground(0.0), "rolling_off");
  const Picture shut = settled(stage, rolling_ground(1.0), "rolling_on");
  std::vector<std::size_t> lit;
  for (std::size_t i = 0; i < open.pixels.size(); ++i) {
    if (luma(open.pixels[i]) >= kLit) lit.push_back(i);
  }
  REQUIRE(lit.size() > kSomeGround);
  CHECK(mean_dimming(open, shut, lit) < kRollingDimming);
}

TEST_CASE("the world beside a held view model is shaded as if it were not there: no bright outline") {
  CHECK(glare_beside_bar(0.0f, "held_still") < kHeldGlare);
}

TEST_CASE("what a turn uncovers from behind a held view model is shaded at once") {
  CHECK(glare_beside_bar(kSlightTurn, "held_turn_left") < kHeldGlare);
  CHECK(glare_beside_bar(-kSlightTurn, "held_turn_right") < kHeldGlare);
}

TEST_CASE("the ground a quick pan up brings back is not darkened by the shade of what was in view") {
  const float open = ground_luma(unshaded_ground());
  CHECK((open - ground_luma(panned_over_field())) / open < kSteadyGround);
}

TEST_CASE("ambient occlusion is as dark where a turn of the camera has just brought the view") {
  const float still = strip_dimming(0.0f, "turn_still");
  const float turned = strip_dimming(kFieldTurn, "turn_turned");
  REQUIRE(still > kSomeOcclusion);
  CHECK(turned > still * kKeptOcclusion);
}

TEST_CASE("ambient occlusion leaves the sunlit ground away from creases as bright as it was") {
  RenderStage stage;
  const PropertyMap sky_only{{"ambient", 1.0}, {"shadows", 0.0}};
  const PropertyMap sun_only{{"ambient", 0.0}};
  const Picture sky_open = settled(stage, block_on_the_ground(0.0f, with_occlusion(sky_only, 0.0)), "open_sky_off");
  const Picture sky_shut = settled(stage, block_on_the_ground(0.0f, with_occlusion(sky_only, 1.0)), "open_sky_on");
  const Picture sun_open =
      settled(stage, block_on_the_ground(kSunStrength, with_occlusion(sun_only, 0.0)), "open_sun_off");
  const Picture sun_shut =
      settled(stage, block_on_the_ground(kSunStrength, with_occlusion(sun_only, 1.0)), "open_sun_on");
  std::vector<std::size_t> open;  // in the sun, and not darkened by the occlusion of the sky's light
  for (std::size_t i = 0; i < sky_open.pixels.size(); ++i) {
    const bool in_crease = luma(sky_shut.pixels[i]) + kDarkened <= luma(sky_open.pixels[i]);
    if (!in_crease && luma(sun_open.pixels[i]) >= kLit) open.push_back(i);
  }
  REQUIRE(open.size() > kSomeCrease);
  CHECK(mean_dimming(sun_open, sun_shut, open) < kUnchanged);
}

TEST_CASE("ambient occlusion darkens the ambient light in the crease at a block's foot") {
  RenderStage stage;
  const PropertyMap sky_only{{"ambient", 1.0}, {"shadows", 0.0}};
  const Picture without = settled(stage, block_on_the_ground(0.0f, with_occlusion(sky_only, 0.0)), "shade_sky_off");
  const Picture with = settled(stage, block_on_the_ground(0.0f, with_occlusion(sky_only, 1.0)), "shade_sky_on");
  std::size_t darker = 0;
  for (std::size_t i = 0; i < with.pixels.size(); ++i) {
    if (luma(with.pixels[i]) + kDarkened <= luma(without.pixels[i])) ++darker;
  }
  CHECK(darker > kSomeCrease);
}

TEST_CASE("contact shadows darken the sun where something stands right in its way") {
  RenderStage stage;
  const PropertyMap no_shadow_map{{"ambient", 0.0}, {"shadows", 0.0}};
  const Picture without =
      settled(stage, block_on_the_ground(kSunStrength, with_occlusion(no_shadow_map, 0.0)), "contact_off");
  const Picture with =
      settled(stage, block_on_the_ground(kSunStrength, with_occlusion(no_shadow_map, 1.0)), "contact_on");
  std::size_t shadowed = 0;
  for (std::size_t i = 0; i < with.pixels.size(); ++i) {
    const bool newly_dark = luma(with.pixels[i]) < kDark && luma(without.pixels[i]) >= kLit;
    if (newly_dark) ++shadowed;
  }
  CHECK(shadowed > kSomeContact);
}
