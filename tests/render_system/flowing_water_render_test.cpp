// Flowing water (River.new, Waterfall.new): a river's ripples and foam move with its flow and it
// whitens where it is steep; a falling sheet streaks, frays into holes and whitens as it falls; a
// foam pool whitens the water it lands on; all of it with temporal anti-aliasing and fog. The mist
// where it lands is a faint haze lit by the sun, never a white blob.
#include <doctest/doctest.h>
#include <raylib.h>

#include <cstddef>
#include <string>
#include <vector>

#include "render_system/render_stage.hpp"
#include "scene/fall_mist.hpp"
#include "scene/flowing_water.hpp"
#include "scene/particle_emitters.hpp"

using namespace redgem;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

constexpr int kWaterMaterial = 0;
constexpr int kBedMaterial = 1;
constexpr int kSheetMaterial = 2;
constexpr int kPoolMaterial = 3;
constexpr int kBedMesh = 0;
constexpr float kBedSize = 30.0f;  // meters a side
constexpr float kBedBelow = 0.6f;  // meters under the water
constexpr float kWidth = 6.0f;
constexpr Vec3 kAbove{0.0f, 16.0f, 9.0f};   // looking down at the river from above its bank
constexpr Vec3 kFacing{0.0f, 4.0f, 14.0f};  // looking at a falling sheet head-on
constexpr float kTallLip = 7.0f;            // meters over the water a sheet falls from
constexpr float kLowLip = 1.0f;             // too little a fall for it to take in air
constexpr double kWhiter = 1.3;             // how much brighter white water is than clear
constexpr double kLater = 0.37;             // seconds: less than a flow phase
constexpr std::size_t kMovingPixels = 2000;
constexpr int kSettlingFrames = 12;
constexpr double kFrameSeconds = 1.0 / 60.0;
constexpr int kBright = 170;  // a channel this bright is foam or a glint, never the dark bed through water
constexpr int kDark = 40;

NodeDesc environment() {
  NodeDesc node;
  node.name = "Environment";
  node.props = {{"environment", true},
                {"ambient", 1.0},
                {"shadows", 1.0},
                {"ambient_occlusion", 0.0},
                {"bloom", 0.0},
                {"vignette", 0.0},
                {"fog_density", 0.0},
                {"sky_top", std::string("#245ba0")},
                {"sky_horizon", std::string("#ffffff")}};
  return node;
}

NodeDesc sun() {
  NodeDesc node;
  node.name = "Sun";
  node.light = LightDesc{};
  node.light->intensity = 3.0f;
  node.local.rotation = quat_look_rotation(normalize(Vec3{0.3f, -1.0f, -0.4f}), {0.0f, 0.0f, 1.0f});
  return node;
}

// A dark, level bed under everything (the water shows it through itself).
MeshDesc bed_mesh() {
  MeshDesc mesh{"Bed", {make_primitive(PrimitiveShape::Plane)}, {}, {}, {}};
  mesh.primitives.front().material = kBedMaterial;
  for (std::size_t i = 0; i < mesh.primitives.front().positions.size(); i += 3)
    mesh.bounds.include(vec3_from(&mesh.primitives.front().positions[i]));
  return mesh;
}

NodeDesc node_of(const char* name, int mesh, Vec3 position, Vec3 scale = Vec3::one()) {
  NodeDesc node;
  node.name = name;
  node.mesh = mesh;
  node.local.position = position;
  node.local.scale = scale;
  return node;
}

MaterialDesc bed_material() {
  MaterialDesc bed;
  bed.name = "Bed";
  bed.base_color = {0.06f, 0.05f, 0.04f, 1.0f};
  bed.roughness = 0.9f;
  return bed;
}

// A scene of a bed, a sun and an environment, with flowing water materials; `water` meshes follow.
SceneDesc valley(Vec3 camera) {
  SceneDesc desc;
  desc.materials = {flowing_material("River", WaterFlow::River, FlowLook{}), bed_material(),
                    flowing_material("Sheet", WaterFlow::Fall, FlowLook{}),
                    flowing_material("Pool", WaterFlow::Pool, FlowLook{})};
  desc.meshes = {bed_mesh()};
  desc.nodes = {test::camera_at(camera), environment(), sun(),
                node_of("Bed", kBedMesh, {0.0f, -kBedBelow - 3.0f, 0.0f}, {kBedSize, 1.0f, kBedSize})};
  return desc;
}

// A river across the view, `drop` meters lower at its end, its bed 0.6 m below it all along.
std::vector<FlowPoint> river_path(float drop) {
  return {{{0.0f, 0.0f, -12.0f}, kWidth}, {{0.0f, -drop * 0.5f, 0.0f}, kWidth}, {{0.0f, -drop, 12.0f}, kWidth}};
}

void add_object(SceneDesc& desc, MeshDesc mesh, Vec3 origin) {
  desc.meshes.push_back(std::move(mesh));
  desc.nodes.push_back(node_of("Water", static_cast<int>(desc.meshes.size() - 1), origin));
}

SceneDesc river_scene(float drop, float foam) {
  SceneDesc desc = valley(kAbove);
  const RiverShape river{river_path(drop), 1.5f, foam};
  add_object(desc, river_mesh("River", river, kWaterMaterial, {}), {});
  desc.nodes[3].local.position.y = -drop * 0.5f - kBedBelow;  // (the bed under the river's middle)
  return desc;
}

SceneDesc fall_scene(float pool, float lip = kTallLip) {
  SceneDesc desc = valley(kFacing);
  FallShape fall;
  fall.points = {{0.0f, lip, 0.0f}, {0.0f, 0.0f, 1.5f}};
  fall.width = 4.0f;
  fall.pool = pool;
  add_object(desc, fall_mesh("Fall", fall, kSheetMaterial, kPoolMaterial, fall.points.front()), fall.points.front());
  const RiverShape below{{{{0.0f, 0.0f, -4.0f}, 8.0f}, {{0.0f, 0.0f, 8.0f}, 8.0f}}, 0.5f, 0.0f};
  add_object(desc, river_mesh("Pond", below, kWaterMaterial, {}), {});
  return desc;
}

Picture draw(RenderStage& stage, const SceneDesc& desc, const std::string& name, double clock = 0.0) {
  stage.set_clock(clock);
  stage.upload(desc);
  return stage.draw(Scene::from_desc(desc), name);
}

std::size_t changed(const Picture& a, const Picture& b) {
  std::size_t count = 0;
  for (std::size_t i = 0; i < a.pixels.size(); ++i) {
    if (a.pixels[i].r != b.pixels[i].r || a.pixels[i].g != b.pixels[i].g || a.pixels[i].b != b.pixels[i].b) ++count;
  }
  return count;
}

bool bright(::Color c) { return c.r > kBright && c.g > kBright && c.b > kBright; }
bool dark(::Color c) { return c.r < kDark && c.g < kDark && c.b < kDark; }

double brightness(const Picture& picture) {
  double sum = 0.0;
  for (const ::Color c : picture.pixels) sum += c.r + c.g + c.b;
  return sum / static_cast<double>(picture.pixels.size());
}

}  // namespace

TEST_CASE("a river's ripples and foam move with its flow") {
  RenderStage stage;
  const SceneDesc desc = river_scene(1.0f, 0.3f);
  const Picture now = draw(stage, desc, "river_now");
  const Picture later = draw(stage, desc, "river_later", kLater);
  CHECK(changed(now, later) > kMovingPixels);
}

TEST_CASE("a river runs whiter down a slope than on the level, and whiter still with foam") {
  RenderStage stage;
  const double level = brightness(draw(stage, river_scene(0.0f, 0.0f), "river_level"));
  const double steep = brightness(draw(stage, river_scene(8.0f, 0.0f), "river_steep"));
  const double foamy = brightness(draw(stage, river_scene(0.0f, 1.0f), "river_foamy"));
  CHECK(steep > level);
  CHECK(foamy > level);
}

TEST_CASE("a falling sheet is streaked white, with holes showing what is behind it, and it moves") {
  RenderStage stage;
  const SceneDesc desc = fall_scene(0.0f);
  const Picture now = draw(stage, desc, "waterfall_now");
  const Picture later = draw(stage, desc, "waterfall_later", kLater);
  const Picture middle_column = now;
  std::size_t white = 0;
  std::size_t holes = 0;
  for (float down = 0.25f; down < 0.6f; down += 0.01f) {
    for (float across = 0.42f; across < 0.58f; across += 0.01f) {
      const ::Color c = middle_column.at(across, down);
      if (bright(c)) ++white;
      if (!bright(c)) ++holes;
    }
  }
  CHECK(white > 0);
  CHECK(holes > 0);
  CHECK(changed(now, later) > kMovingPixels);
}

// The mean brightness of the picture's middle from `top` to `bottom` of it (shares of it).
static double band_brightness(const Picture& picture, float top, float bottom) {
  double sum = 0.0;
  int count = 0;
  for (float down = top; down < bottom; down += 0.01f) {
    for (float across = 0.45f; across < 0.55f; across += 0.01f, ++count) {
      const ::Color c = picture.at(across, down);
      sum += c.r + c.g + c.b;
    }
  }
  return sum / count;
}

TEST_CASE("a falling sheet is clear water where it is slow and white with air where it has fallen fast") {
  RenderStage stage;
  const Picture low = draw(stage, fall_scene(0.0f, kLowLip), "waterfall_low_clear");
  const Picture tall = draw(stage, fall_scene(0.0f), "waterfall_tall_white");
  CHECK(band_brightness(tall, 0.35f, 0.45f) > band_brightness(low, 0.35f, 0.45f) * kWhiter);
}

TEST_CASE("a foam pool whitens the water where the sheet lands") {
  RenderStage stage;
  const double bare = brightness(draw(stage, fall_scene(0.0f), "waterfall_no_pool"));
  const double pooled = brightness(draw(stage, fall_scene(3.0f), "waterfall_pool"));
  CHECK(pooled > bare);
}

TEST_CASE("flowing water settles under temporal anti-aliasing and fog: never black, still moving") {
  RenderStage stage;
  SceneDesc desc = fall_scene(3.0f);
  desc.nodes[1].props["fog_density"] = 0.02;
  stage.upload(desc);
  const Scene scene = Scene::from_desc(desc);
  Picture last;
  Picture before;
  for (int frame = 0; frame < kSettlingFrames; ++frame) {
    stage.set_clock(frame * kFrameSeconds);
    before = last;
    last = stage.draw(scene, "flowing_water_temporal");
  }
  CHECK(last.find(dark).count < last.pixels.size() / 2);
  CHECK(changed(before, last) > 0);
}

namespace {

constexpr Vec3 kMistCamera{0.0f, 2.0f, 12.0f};
constexpr Vec3 kFoot{0.0f, -1.0f, 0.0f};   // where the mist rises from, under the middle of the view
constexpr float kMistStep = 1.0f / 30.0f;  // seconds
constexpr int kMistSteps = 240;            // eight seconds: the mist has filled out and keeps its look
constexpr Vec3 kWorldGravity{0.0f, -9.81f, 0.0f};
constexpr int kClipped = 250;                      // a channel this bright has blown out
constexpr double kMistShows = 6.0;                 // how much brighter the mist makes its middle (sum of channels)
constexpr double kChannels = 3.0;                  // band_brightness sums red, green and blue
constexpr double kHazeAtMost = kChannels * 200.0;  // how bright it is at most there: a haze, not a white wall
constexpr float kMistTop = 0.3f;                   // the band of the picture the mist fills (shares of its height)
constexpr float kMistBottom = 0.7f;

// The valley's dark bed and sun, the camera looking at where the mist rises, and that spot.
SceneDesc misty_valley() {
  SceneDesc desc = valley(kMistCamera);
  NodeDesc foot;
  foot.name = "Foot";
  foot.local.position = kFoot;
  desc.nodes.push_back(foot);
  return desc;
}

// The mist a waterfall's foot lets out, after it has been rising for a while.
ParticleSystem risen_mist(const Scene& scene) {
  ParticleSystem particles;
  particles.set_gravity(kWorldGravity);
  ParticleEmitters emitters;
  const FallMist mist = fall_mist();
  emitters.create(scene, scene.handle(scene.find("Foot")), mist.burst, mist.rate);
  for (int step = 0; step < kMistSteps; ++step) {
    emitters.advance(kMistStep, scene, particles);
    particles.update(kMistStep);
  }
  return particles;
}

// How much brighter the mist makes the band it fills.
double mist_gain(RenderStage& stage, const Scene& scene, const ParticleSystem& mist, const std::string& name) {
  const double bare = band_brightness(stage.draw(scene, name + "_bare"), kMistTop, kMistBottom);
  return band_brightness(stage.draw(scene, name, &mist), kMistTop, kMistBottom) - bare;
}

bool clipped(::Color c) { return c.r >= kClipped && c.g >= kClipped && c.b >= kClipped; }

}  // namespace

TEST_CASE("a waterfall's mist is a faint haze: it shows, and never blows out to white") {
  RenderStage stage;
  const SceneDesc desc = misty_valley();
  stage.upload(desc);
  const Scene scene = Scene::from_desc(desc);
  const ParticleSystem mist = risen_mist(scene);
  REQUIRE_FALSE(mist.particles().empty());
  const Picture bare = stage.draw(scene, "waterfall_mist_bare");
  const Picture misty = stage.draw(scene, "waterfall_mist", &mist);
  const double haze = band_brightness(misty, kMistTop, kMistBottom);
  CHECK(haze > band_brightness(bare, kMistTop, kMistBottom) + kMistShows);
  CHECK(haze < kHazeAtMost);
  CHECK(misty.find(clipped).count == 0);
}

TEST_CASE("a waterfall's mist is lit by the sun, not shining on its own") {
  RenderStage stage;
  SceneDesc desc = misty_valley();
  desc.nodes[1].props["auto_exposure"] = false;  // (or the eye would open up in the shade)
  stage.upload(desc);
  Scene scene = Scene::from_desc(desc);
  const ParticleSystem mist = risen_mist(scene);
  const double sunlit = mist_gain(stage, scene, mist, "waterfall_mist_sunlit");
  scene.at(scene.find("Sun")).light->intensity = 0.0f;
  CHECK(mist_gain(stage, scene, mist, "waterfall_mist_shade") < sunlit);
}
