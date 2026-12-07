// Blade meshes: the vertex shader grows each blade from the patch's look and where it stands.
#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <string>
#include <vector>

#include "render/temporal.hpp"
#include "render_system/render_stage.hpp"
#include "scene/blade_mesh.hpp"

using namespace redgem;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

constexpr Vec3 kCamera{0.0f, 1.2f, 2.5f};
constexpr int kMaterial = 0;
constexpr float kGlow = 2.0f;
constexpr int kBlades = 48;
constexpr int kSegments = 4;
constexpr float kWidth = 0.03f;
constexpr float kAside = 0.37f;   // meters a second patch stands from the first
constexpr float kShare = 0.25f;   // of the blades a lighter level keeps
constexpr int kRows = 3;          // a field of kRows by kRows patches, so a few blades more or less hardly count
constexpr float kRowStep = 0.6f;  // meters
constexpr Vec3 kFieldCamera{0.0f, 2.0f, 3.5f};
constexpr std::size_t kLeastChanged = 50;  // pixels two patches must differ in

constexpr int kClearly = 32;
bool green(::Color c) { return c.g > c.r + kClearly && c.g > c.b + kClearly; }

BladeLook look_of(int blades, float widen) {
  BladeLook look;
  look.blades = blades;
  look.segments = kSegments;
  look.width = kWidth;
  look.widen = widen;
  return look;
}

// A green material that glows: the blades are seen whatever the light (their own colors aside).
MaterialDesc glowing_green() { return test::glowing_material({0.0f, 1.0f, 0.0f, 1.0f}, kGlow); }

Picture draw_patches(RenderStage& stage, const BladeLook& look, const std::vector<Vec3>& places, Vec3 camera,
                     const std::string& name, const MaterialDesc& material = glowing_green()) {
  SceneDesc desc;
  desc.materials = {material};
  desc.meshes = {blade_mesh("Blades", look, kMaterial)};
  desc.nodes = {test::camera_at(camera)};
  stage.upload(desc);
  Scene scene = Scene::from_desc(desc);
  ScatterSet set;
  set.mesh = 0;
  for (const Vec3& place : places) set.places.push_back(redgem::Transform{place, {}, Vec3::one()});
  scene.scattered().add(set);
  return stage.draw(scene, name);
}

Picture draw_patch(RenderStage& stage, const BladeLook& look, float x, const std::string& name) {
  return draw_patches(stage, look, {{x, 0.0f, 0.0f}}, kCamera, name);
}

// A field's patches: kRows by kRows, kRowStep apart, around the middle.
std::vector<Vec3> field_places() {
  std::vector<Vec3> places;
  for (int row = 0; row < kRows; ++row) {
    for (int column = 0; column < kRows; ++column)
      places.push_back(
          {(static_cast<float>(column) - 1.0f) * kRowStep, 0.0f, (static_cast<float>(row) - 1.0f) * kRowStep});
  }
  return places;
}

Picture draw_field(RenderStage& stage, const BladeLook& look, const std::string& name) {
  return draw_patches(stage, look, field_places(), kFieldCamera, name);
}

std::size_t differing(const Picture& one, const Picture& other) {
  std::size_t count = 0;
  for (std::size_t i = 0; i < one.pixels.size(); ++i) count += green(one.pixels[i]) != green(other.pixels[i]) ? 1 : 0;
  return count;
}

}  // namespace

TEST_CASE("a blade patch draws its blades standing up from where it is placed") {
  RenderStage stage;
  const Picture patch = draw_patch(stage, look_of(kBlades, 1.0f), 0.0f, "grass_blades_patch");
  const Picture::Found found = patch.find(green);
  CHECK(found.count > 0);
  CHECK(found.across == doctest::Approx(0.5f).epsilon(0.2f));
}

TEST_CASE("blade meshes readied ahead of their scene still grow blades") {
  RenderStage stage;
  SceneDesc desc;
  desc.materials = {test::glowing_material({0.0f, 1.0f, 0.0f, 1.0f}, kGlow)};
  desc.meshes = {blade_mesh("Blades", look_of(kBlades, 1.0f), kMaterial)};
  desc.nodes = {test::camera_at(kCamera)};
  constexpr int kScene = 1;
  constexpr std::size_t kAllAtOnce = std::size_t{1} << 30;
  REQUIRE(stage.stage(desc, kScene, kAllAtOnce));
  stage.upload(desc, kScene);
  Scene scene = Scene::from_desc(desc);
  ScatterSet set;
  set.mesh = 0;
  set.places = {redgem::Transform{{0.0f, 0.0f, 0.0f}, {}, Vec3::one()}};
  scene.scattered().add(set);
  const Picture staged = stage.draw(scene, "grass_blades_staged");
  const Picture::Found found = staged.find(green);
  CHECK(found.count > 0);
  CHECK(found.across == doctest::Approx(0.5f).epsilon(0.2f));
}

TEST_CASE("patches standing elsewhere grow other blades") {
  RenderStage stage;
  const Picture here = draw_patch(stage, look_of(kBlades, 1.0f), 0.0f, "grass_blades_here");
  const Picture there = draw_patch(stage, look_of(kBlades, 1.0f), kAside, "grass_blades_there");
  REQUIRE(here.pixels.size() == there.pixels.size());
  CHECK(differing(here, there) > kLeastChanged);
}

TEST_CASE("a lighter level's blades are fewer but wider: they cover more than their share of the ground") {
  RenderStage stage;
  const Picture full = draw_field(stage, look_of(kBlades, 1.0f), "grass_blades_full");
  const Picture light = draw_field(stage, look_of(static_cast<int>(kBlades * kShare), 2.0f), "grass_blades_light");
  const auto whole = static_cast<float>(full.find(green).count);
  REQUIRE(whole > 0.0f);
  const auto lighter = static_cast<float>(light.find(green).count);
  CHECK(lighter > whole * kShare);
  CHECK(lighter < whole);
}

namespace {

constexpr int kThinSteps = 8;
constexpr float kMostStep = 0.25f;  // of the full patch's cover, the most one step of thinning may take away
constexpr float kAlike = 0.02f;     // of the pixels, the most a level thinned to the next may draw otherwise
constexpr int kLightBlades = 12;    // the next level's: a quarter of kBlades
constexpr int kLightSegments = 1;
constexpr float kLightWiden = 2.0f;  // as much wider as there are fewer

// A full patch `seen` meters away `thinned` of the way toward a level of kLightBlades blades of
// one segment (or, with none kept, toward the field's end).
BladeLook thinned_look(float thinned, float kept, int next_segments, float seen = length(kCamera)) {
  BladeLook look = look_of(kBlades, 1.0f);
  look.thin_from = seen - thinned;
  look.thin_to = look.thin_from + 1.0f;
  look.kept = kept;
  look.next_segments = next_segments;
  return look;
}

std::size_t green_count(const Picture& picture) { return picture.find(green).count; }

}  // namespace

TEST_CASE("a level thinned all the way to the next is drawn as the next level") {
  RenderStage stage;
  const float kept = static_cast<float>(kLightBlades) / static_cast<float>(kBlades);
  const Picture thinned = draw_patch(stage, thinned_look(1.0f, kept, kLightSegments), 0.0f, "grass_blades_thinned");
  BladeLook light = look_of(kLightBlades, kLightWiden);
  light.segments = kLightSegments;
  const Picture next = draw_patch(stage, light, 0.0f, "grass_blades_next_level");
  REQUIRE(green_count(next) > 0);
  CHECK(static_cast<float>(differing(thinned, next)) <= kAlike * static_cast<float>(next.pixels.size()));
}

TEST_CASE("toward the next level a field thins out a little at a time, not at once") {
  RenderStage stage;
  const float kept = static_cast<float>(kLightBlades) / static_cast<float>(kBlades);
  const auto full =
      static_cast<float>(green_count(draw_field(stage, look_of(kBlades, 1.0f), "grass_blades_unthinned")));
  REQUIRE(full > 0.0f);
  float before = full;
  for (int step = 1; step <= kThinSteps; ++step) {
    const float thinned = static_cast<float>(step) / static_cast<float>(kThinSteps);
    const auto now = static_cast<float>(
        green_count(draw_field(stage, thinned_look(thinned, kept, kLightSegments, length(kFieldCamera)),
                               "grass_blades_thinning_" + std::to_string(step))));
    CHECK(before - now < kMostStep * full);
    before = now;
  }
}

TEST_CASE("at the field's end its blades have thinned out to none") {
  RenderStage stage;
  CHECK(green_count(draw_patch(stage, thinned_look(1.0f, 0.0f, 0), 0.0f, "grass_blades_ended")) == 0);
  CHECK(green_count(draw_patch(stage, thinned_look(0.5f, 0.0f, 0), 0.0f, "grass_blades_ending")) > 0);
}

namespace {

constexpr int kTufts = 3;
constexpr float kTightTuft = 0.04f;  // meters
constexpr float kDarkTint = 0.3f;
constexpr double kMostOfDried = 0.9;  // of the fresh patch's green, the darkly tinted one keeps less

// The rows of the picture with any blade in them, from the top: where the highest blade reaches.
int top_row(const Picture& picture) {
  for (int row = 0; row < picture.height; ++row) {
    for (int column = 0; column < picture.width; ++column) {
      if (green(picture.pixels[static_cast<std::size_t>(row * picture.width + column)])) return row;
    }
  }
  return picture.height;
}

// How many columns of the picture have a blade in them: how widely the blades are spread.
int columns_with_blades(const Picture& picture) {
  int columns = 0;
  for (int column = 0; column < picture.width; ++column) {
    for (int row = 0; row < picture.height; ++row) {
      if (green(picture.pixels[static_cast<std::size_t>(row * picture.width + column)])) {
        ++columns;
        break;
      }
    }
  }
  return columns;
}

// How much greener than red `picture` is where `blades` shows green blades (the same blades, in
// another color): exposure follows the whole picture, so its ground is no measure.
double green_over_red(const Picture& picture, const Picture& blades) {
  double sum = 0.0;
  for (std::size_t at = 0; at < blades.pixels.size(); ++at) {
    if (green(blades.pixels[at])) sum += picture.pixels[at].g - picture.pixels[at].r;
  }
  return sum;
}

// A patch drawn lit, not glowing: its blades' own colors show.
Picture draw_lit_patch(RenderStage& stage, const BladeLook& look, const std::string& name) {
  MaterialDesc lit;
  lit.base_color = {0.0f, 1.0f, 0.0f, 1.0f};
  return draw_patches(stage, look, {{0.0f, 0.0f, 0.0f}}, kCamera, name, lit);
}

}  // namespace

TEST_CASE("seed stems stand taller than the blades around them") {
  RenderStage stage;
  const Picture blades = draw_patch(stage, look_of(kBlades, 1.0f), 0.0f, "grass_blades_no_stems");
  BladeLook stems = look_of(kBlades, 1.0f);
  stems.stems = 1.0f;
  const Picture stemmed = draw_patch(stage, stems, 0.0f, "grass_blades_stems");
  CHECK(top_row(stemmed) < top_row(blades));
}

TEST_CASE("blades in tufts stand together, not all over the patch") {
  RenderStage stage;
  const Picture spread = draw_patch(stage, look_of(kBlades, 1.0f), 0.0f, "grass_blades_spread");
  BladeLook tufted = look_of(kBlades, 1.0f);
  tufted.tufts = kTufts;
  tufted.tuft_radius = kTightTuft;
  tufted.fan = 0.0f;
  const Picture tufts = draw_patch(stage, tufted, 0.0f, "grass_blades_tufts");
  CHECK(columns_with_blades(tufts) < columns_with_blades(spread));
}

TEST_CASE("dry blades take their tint") {
  RenderStage stage;
  BladeLook dry = look_of(kBlades, 1.0f);
  dry.dry = 1.0f;
  dry.dry_tint = Vec3::one() * kDarkTint;
  const Picture fresh = draw_lit_patch(stage, look_of(kBlades, 1.0f), "grass_blades_fresh");
  const Picture dried = draw_lit_patch(stage, dry, "grass_blades_dry");
  REQUIRE(green_over_red(fresh, fresh) > 0.0);
  CHECK(green_over_red(dried, fresh) < green_over_red(fresh, fresh) * kMostOfDried);
}

TEST_CASE("green blades' tips dry toward the dry tint, the rest of them staying green") {
  RenderStage stage;
  BladeLook tipped = look_of(kBlades, 1.0f);
  tipped.dry_tips = 1.0f;
  tipped.dry_tint = Vec3::one() * kDarkTint;
  BladeLook dry = tipped;
  dry.dry = 1.0f;
  const Picture fresh = draw_lit_patch(stage, look_of(kBlades, 1.0f), "grass_blades_green_tips");
  const Picture tips = draw_lit_patch(stage, tipped, "grass_blades_dry_tips");
  const Picture dried = draw_lit_patch(stage, dry, "grass_blades_all_dry");
  REQUIRE(green_over_red(fresh, fresh) > 0.0);
  // (only each blade's top share dries, so less of the green goes than of the wholly dry patch's)
  CHECK(green_over_red(tips, fresh) < green_over_red(fresh, fresh));
  CHECK(green_over_red(tips, fresh) > green_over_red(dried, fresh));
}

TEST_CASE("a seed head branches into spikelets that splay out from it") {
  RenderStage stage;
  constexpr int kSpikelets = 5;
  constexpr float kWideSplay = 1.2f;  // radians
  constexpr float kLongSpikelets = 0.3f;
  BladeLook stems = look_of(kBlades, 1.0f);
  stems.stems = 1.0f;
  stems.spikelets = kSpikelets;
  stems.spread = kWideSplay;
  stems.spikelet_length = 0.0f;  // the same stems, their spikelets of no length
  const Picture bare = draw_patch(stage, stems, 0.0f, "grass_blades_bare_heads");
  stems.spikelet_length = kLongSpikelets;
  const Picture branched = draw_patch(stage, stems, 0.0f, "grass_blades_panicles");
  CHECK(branched.find(green).count > bare.find(green).count);
}

namespace {

// A dense field of blades thinner than a pixel, smoothed with the frames before: seen from low
// against the sky, or from above over a ground.
constexpr int kDenseBlades = 160;
constexpr float kThinWidth = 0.008f;              // meters at the root: under a pixel from the cameras
constexpr double kTwoSamples = 2.0;               // high quality's samples a pixel
constexpr Vec3 kSkylineCamera{0.0f, 0.3f, 3.5f};  // at the blades' height: their tips against the sky
constexpr int kGroundMaterial = 1;
constexpr int kPoleMaterial = 2;
constexpr int kGroundMesh = 1;
constexpr int kPoleMesh = 2;
constexpr redgem::Color kGroundColor{0.5f, 0.25f, 0.1f, 1.0f};  // a dim brown, told apart from the blades
constexpr redgem::Color kPoleColor{0.0f, 0.0f, 1.0f, 1.0f};
constexpr float kGroundGlow = 0.5f;
constexpr float kGroundScale = 0.4f;  // of the 10 meter plane: under the whole field
constexpr int kSettleCycles = 3;      // jitter cycles after which the frames before have settled
constexpr int kSettleFrames = kSettleCycles * render_math::kJitterPhases;
// A pixel whose green changes this much from one frame to the next flickers: it shows the
// jitter's own sample of a blade, not the blade smoothed with the frames before.
constexpr int kFlicker = 64;
// Settled, at most this share of the pixels flickers (about 0.0006; with the blades' history
// thrown away, about 0.005).
constexpr float kMostFlickering = 0.002f;
// A thin pole drifting slowly in front of the field, as temporal_render_test.cpp's past cut-outs.
constexpr Vec3 kPoleSize{0.03f, 3.0f, 0.03f};  // meters
constexpr Vec3 kPoleStart{-0.5f, 0.0f, 1.5f};  // in front of the field, seen from kFieldCamera
constexpr float kPoleStride = 0.004f;          // meters a frame: under half a pixel
constexpr int kPoleLooseColumns = 2;           // columns the drifting pole may cover beyond the still one's

NodeDesc temporal_environment() {
  NodeDesc node;
  node.name = "Environment";
  node.props["antialias"] = std::string("temporal");
  node.props["msaa"] = kTwoSamples;
  for (const char* off : {"bloom", "vignette", "grain", "ambient_occlusion"}) node.props[off] = 0.0;
  node.props["environment"] = true;
  return node;
}

NodeDesc mesh_node(const char* name, int mesh, Vec3 position, Vec3 scale) {
  NodeDesc node;
  node.name = name;
  node.mesh = mesh;
  node.local.position = position;
  node.local.scale = scale;
  return node;
}

// The dense field over a ground (seen from kFieldCamera) with a blue pole before it, or alone
// against the sky (seen from kSkylineCamera).
SceneDesc dense_field_scene(bool ground) {
  BladeLook look = look_of(kDenseBlades, 1.0f);
  look.width = kThinWidth;
  SceneDesc desc;
  desc.materials = {glowing_green(), test::glowing_material(kGroundColor, kGroundGlow),
                    test::glowing_material(kPoleColor, kGlow)};
  desc.meshes = {blade_mesh("Blades", look, kMaterial)};
  desc.nodes = {test::camera_at(ground ? kFieldCamera : kSkylineCamera), temporal_environment()};
  if (!ground) return desc;
  desc.meshes.push_back(test::shape_mesh(PrimitiveShape::Plane, kGroundMaterial));
  desc.meshes.push_back(test::cube_mesh(kPoleMaterial));
  desc.nodes.push_back(mesh_node("Ground", kGroundMesh, Vec3::zero(), Vec3::one() * kGroundScale));
  desc.nodes.push_back(mesh_node("Pole", kPoleMesh, kPoleStart, kPoleSize));
  return desc;
}

ScatterSet field_set() {
  ScatterSet set;
  set.mesh = 0;
  for (const Vec3& place : field_places()) set.places.push_back(redgem::Transform{place, {}, Vec3::one()});
  return set;
}

// The field, its pole drifting `stride` meters a frame (over a ground), frame after frame.
std::vector<Picture> field_frames(bool ground, float stride, int frames) {
  RenderStage stage;
  const SceneDesc desc = dense_field_scene(ground);
  stage.upload(desc);
  Scene scene = Scene::from_desc(desc);
  scene.scattered().add(field_set());
  const ObjectId pole = scene.find("Pole");
  std::vector<Picture> pictures;
  pictures.reserve(static_cast<std::size_t>(frames));
  for (int frame = 0; frame < frames; ++frame) {
    if (ground) scene.set_world_position(pole, kPoleStart + Vec3{stride * static_cast<float>(frame), 0.0f, 0.0f});
    pictures.push_back(stage.draw(scene, ground ? "grass_blades_field_ground" : "grass_blades_field_sky"));
  }
  return pictures;
}

// The share of the pixels whose green changes by over kFlicker from `one` to `other`.
float flickering(const Picture& one, const Picture& other) {
  std::size_t count = 0;
  for (std::size_t i = 0; i < one.pixels.size(); ++i)
    count += std::abs(static_cast<int>(one.pixels[i].g) - static_cast<int>(other.pixels[i].g)) > kFlicker ? 1 : 0;
  return static_cast<float>(count) / static_cast<float>(one.pixels.size());
}

bool blue(::Color c) { return c.b > c.g + kClearly && c.b > c.r + kClearly; }

// How many columns of the picture have a blue (the pole's) pixel.
int blue_columns(const Picture& picture) {
  int columns = 0;
  for (int column = 0; column < picture.width; ++column) {
    bool found = false;
    for (int row = 0; row < picture.height && !found; ++row)
      found = blue(picture.pixels[static_cast<std::size_t>(row) * static_cast<std::size_t>(picture.width) +
                                  static_cast<std::size_t>(column)]);
    columns += found ? 1 : 0;
  }
  return columns;
}

}  // namespace

// Near their sides blades cover a pixel only in some of the jittered frames, as a cut-out's edge
// does: the frames before are kept for them, so that a still field settles into smooth blades
// instead of showing each frame's stair-steps.
TEST_CASE("smoothed with the frames before, a still field of thin blades settles instead of shimmering") {
  const std::vector<Picture> frames = field_frames(false, 0.0f, kSettleFrames);
  REQUIRE(green_count(frames.back()) > 0);
  float most = 0.0f;
  for (std::size_t frame = frames.size() - render_math::kJitterPhases; frame < frames.size(); ++frame)
    most = std::max(most, flickering(frames[frame - 1], frames[frame]));
  MESSAGE("most pixels flickering from frame to frame, settled: " << most);
  CHECK(most < kMostFlickering);
}

// What moves past the blades leaves no trail on them, nor on the ground between them.
TEST_CASE("smoothed with the frames before, a thin pole drifting in front of thin blades leaves no trail") {
  const int still = blue_columns(field_frames(true, 0.0f, kSettleFrames).back());
  REQUIRE(still > 0);
  const int drifting = blue_columns(field_frames(true, kPoleStride, kSettleFrames).back());
  MESSAGE("pole columns: still " << still << ", drifting " << drifting);
  CHECK(drifting <= still + kPoleLooseColumns);
}
