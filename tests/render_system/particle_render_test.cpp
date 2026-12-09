// System test: particles as the renderer draws them, read back as pixels: the cells of a sprite
// sheet over a particle's life, soft particles fading where they meet a wall, and fog over them.
#include <doctest/doctest.h>

#include <cstdlib>
#include <cmath>
#include <filesystem>
#include <string>

#include "render_system/render_stage.hpp"
#include "scene/particles.hpp"
#include "scene/particle_emitters.hpp"
#include "temp_dirs.hpp"

using namespace redgem;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

constexpr Vec3 kCameraAt{0.0f, 0.0f, 10.0f};
constexpr float kMiddle = 0.5f;
constexpr float kLongLife = 100.0f;  // seconds: no particle of these tests ends while they look at it
constexpr float kWallGlow = 2.0f;
constexpr Vec3 kWallSize{8.0f, 8.0f, 1.0f};
constexpr float kWallFront = 0.5f;    // meters: where the wall's face is along z
constexpr float kJustInFront = 0.2f;  // meters between a particle and the wall's face
constexpr float kWellInFront = 4.0f;
constexpr float kSoftOver = 2.0f;     // meters a soft particle fades over
constexpr float kBigParticle = 3.0f;  // meters across
constexpr int kCellPixels = 32;       // of the sprite sheet: two cells, red then green
constexpr float kEarly = 0.2f;        // shares of the life
constexpr float kLate = 0.7f;
constexpr const char* kSheet = "sheet";
constexpr ::Color kRed{255, 0, 0, 255};
constexpr ::Color kGreen{0, 255, 0, 255};
constexpr redgem::Color kBlue{0.0f, 0.0f, 1.0f, 1.0f};
constexpr redgem::Color kBlack{0.0f, 0.0f, 0.0f, 1.0f};

bool redder_than_blue(::Color c) { return c.r > c.b; }
bool greener_than_red(::Color c) { return c.g > c.r; }

// One still, opaque particle at `place`, of a plain color that does not change over its life.
ParticleBurst still_particle(Vec3 place, Vec3 color) {
  ParticleBurst burst;
  burst.position = place;
  burst.count = 1;
  burst.speed = 0.0f;
  burst.gravity = 0.0f;
  burst.life = kLongLife;
  burst.look.size = steady(kBigParticle);
  burst.look.color = steady(color);
  burst.look.alpha = steady(1.0f);
  return burst;
}

// A camera and a wall of `color` that shines the same whatever the light, its face toward the camera.
SceneDesc wall_scene(redgem::Color color) {
  SceneDesc desc;
  desc.materials = {test::glowing_material(color, kWallGlow)};
  desc.meshes = {test::cube_mesh(0)};
  desc.nodes = {test::camera_at(kCameraAt)};
  NodeDesc wall;
  wall.name = "Wall";
  wall.mesh = 0;
  wall.local.scale = kWallSize;
  desc.nodes.push_back(wall);
  return desc;
}

::Color middle_of(RenderStage& stage, const SceneDesc& desc, const ParticleSystem& particles, const std::string& name) {
  return stage.draw(Scene::from_desc(desc), name, &particles).at(kMiddle, kMiddle);
}

// Glowing particles, many over each other in front of the wall.
ParticleSystem crowd_of_flames() {
  constexpr int kCrowd = 60;
  ParticleBurst flames = still_particle({0.0f, 0.0f, kWallFront + kWellInFront}, Vec3{1.0f, 0.45f, 0.1f});
  flames.count = kCrowd;
  flames.look.glow = true;
  ParticleSystem particles;
  particles.burst(flames);
  return particles;
}

// Gives a scene an environment that limits how bright glowing particles add up.
void limit_glow(SceneDesc& desc) {
  constexpr double kGlowLimit = 1.5;
  NodeDesc environment;
  environment.name = "Environment";
  environment.props["environment"] = true;
  environment.props["glow_limit"] = kGlowLimit;
  desc.nodes.push_back(environment);
}

// The middle of a scene drawn by a renderer that never drew a particle.
::Color middle_without_particles(const SceneDesc& desc, const Scene& scene) {
  RenderStage stage;
  stage.upload(desc);
  return stage.draw(scene, "particle_glow_never").at(kMiddle, kMiddle);
}

// A sprite sheet of two cells in a row, red then green, in a folder of the test's own.
std::filesystem::path write_sheet() {
  const std::filesystem::path dir = redgem::test::temp_root() / "redgem-render-sheet";
  std::filesystem::create_directories(dir);
  Image sheet = GenImageColor(kCellPixels * 2, kCellPixels, kRed);
  ImageDrawRectangle(&sheet, kCellPixels, 0, kCellPixels, kCellPixels, kGreen);
  ExportImage(sheet, (dir / (std::string(kSheet) + ".png")).string().c_str());
  UnloadImage(sheet);
  return dir;
}

}  // namespace

TEST_CASE("a soft particle fades where it meets a wall; a hard one, and a soft one well away, do not") {
  RenderStage stage;
  const SceneDesc desc = wall_scene(kBlue);
  stage.upload(desc);
  const Vec3 red{1.0f, 0.0f, 0.0f};
  ParticleSystem hard;
  hard.burst(still_particle({0.0f, 0.0f, kWallFront + kJustInFront}, red));
  CHECK(redder_than_blue(middle_of(stage, desc, hard, "particle_hard_at_wall")));
  ParticleSystem soft;
  ParticleBurst fading = still_particle({0.0f, 0.0f, kWallFront + kJustInFront}, red);
  fading.look.soft = kSoftOver;
  soft.burst(fading);
  CHECK_FALSE(redder_than_blue(middle_of(stage, desc, soft, "particle_soft_at_wall")));
  ParticleSystem away;
  fading.position = {0.0f, 0.0f, kWallFront + kWellInFront};
  away.burst(fading);
  CHECK(redder_than_blue(middle_of(stage, desc, away, "particle_soft_away_from_wall")));
}

TEST_CASE("with several samples a pixel a soft particle fades where it meets a wall as with one") {
  constexpr double kSamples = 4.0;
  RenderStage stage;
  SceneDesc desc = wall_scene(kBlue);
  NodeDesc environment;
  environment.name = "Environment";
  environment.props["environment"] = true;
  environment.props["msaa"] = kSamples;
  desc.nodes.push_back(environment);
  stage.upload(desc);
  ParticleBurst fading = still_particle({0.0f, 0.0f, kWallFront + kJustInFront}, Vec3{1.0f, 0.0f, 0.0f});
  fading.look.soft = kSoftOver;
  ParticleSystem soft;
  soft.burst(fading);
  // (The wall's depth reaches the particles only when the samples' depth is copied out whole.)
  CHECK_FALSE(redder_than_blue(middle_of(stage, desc, soft, "particle_soft_at_wall_msaa")));
}

TEST_CASE("a particle wearing a sprite sheet shows its cells one after the other over its life") {
  RenderStage stage;
  SceneDesc desc;
  desc.nodes = {test::camera_at(kCameraAt)};
  stage.upload(desc);
  stage.set_images_dir(write_sheet());
  ParticleBurst burst = still_particle(Vec3::zero(), Vec3::one());
  burst.image = kSheet;
  burst.look.flipbook = Flipbook{2, 1, 0.0f};  // the two cells once over the life
  burst.spin_degrees = 0.0f;
  ParticleSystem particles;
  particles.burst(burst);
  particles.update(kLongLife * kEarly);
  const ::Color early = middle_of(stage, desc, particles, "particle_flipbook_first_cell");
  particles.update(kLongLife * (kLate - kEarly));
  const ::Color late = middle_of(stage, desc, particles, "particle_flipbook_second_cell");
  CHECK_FALSE(greener_than_red(early));
  CHECK(greener_than_red(late));
}

TEST_CASE("many glowing particles over each other wash out to white, unless the environment limits their glow") {
  constexpr int kStillOrange = 60;  // red over blue by this much (of 255) is a color, not white
  RenderStage stage;
  SceneDesc desc = wall_scene(kBlack);  // so that the glow alone makes the color
  const ParticleSystem particles = crowd_of_flames();
  stage.upload(desc);
  const ::Color unlimited = middle_of(stage, desc, particles, "particle_glow_unlimited");
  limit_glow(desc);
  const ::Color limited = middle_of(stage, desc, particles, "particle_glow_limited");
  CHECK(unlimited.r - unlimited.b < kStillOrange);
  CHECK(limited.r - limited.b > kStillOrange);
}

TEST_CASE("a frame drawn without particles adds none of the glow an earlier frame gathered") {
  constexpr int kSameShade = 4;  // of 255: what two pictures of the same wall may differ by
  SceneDesc desc = wall_scene(kBlack);
  limit_glow(desc);
  const Scene scene = Scene::from_desc(desc);
  const ::Color plain = middle_without_particles(desc, scene);
  RenderStage stage;
  stage.upload(desc);
  const ParticleSystem particles = crowd_of_flames();
  stage.draw(scene, "particle_glow_gathered", &particles);
  const ::Color after = stage.draw(scene, "particle_glow_then_none").at(kMiddle, kMiddle);
  CHECK(std::abs(after.r - plain.r) <= kSameShade);
}

namespace {

constexpr Vec3 kShadowParticleAt{-2.5f, 2.5f, 3.0f};  // sun projects its center onto the wall's center
constexpr float kShadowParticleSize = 1.6f;           // meters: the visible sprite stays outside the receiver region
constexpr float kReceiverFrom = 0.35f;                // central wall, excluding the camera-visible particle
constexpr float kReceiverTo = 0.65f;
constexpr int kShadowDifference = 20;      // byte brightness lost to a full sun shadow
constexpr std::size_t kShadowPixels = 30;  // a shadow must cover more than raster noise
constexpr const char* kShadowSheet = "shadow_sheet";
constexpr const char* kShadowRectangle = "shadow_rectangle";
constexpr ::Color kShadowTransparent{0, 0, 0, 0};     // empty texels cast no shadow
constexpr ::Color kShadowOpaque{255, 255, 255, 255};  // opaque white isolates silhouette from tint

NodeDesc particle_shadow_environment() {
  NodeDesc environment;
  environment.name = "Environment";
  environment.props = {{"environment", true},    {"shadows", 1.0}, {"shadow_cascades", 4.0},
                       {"shadow_softness", 0.0}, {"ambient", 0.0}, {"ambient_occlusion", 0.0},
                       {"fog_density", 0.0},     {"bloom", 0.0}};
  return environment;
}

SceneDesc particle_shadow_scene() {
  SceneDesc desc = wall_scene({1.0f, 1.0f, 1.0f, 1.0f});
  desc.materials = {MaterialDesc{}};
  NodeDesc sun;
  sun.name = "Sun";
  sun.light = LightDesc{};
  sun.light->intensity = 1.0f;
  sun.local.rotation = quat_look_rotation(normalize(Vec3{1.0f, -1.0f, -1.0f}), Vec3::up());
  desc.nodes.push_back(sun);
  desc.nodes.push_back(particle_shadow_environment());
  return desc;
}

ParticleSystem shadow_particles(bool casts_shadow, const std::string& image = "") {
  ParticleBurst burst = still_particle(kShadowParticleAt, Vec3::one());
  burst.look.size = steady(kShadowParticleSize);
  burst.look.cast_shadow = casts_shadow;
  burst.image = image;
  burst.look.flipbook = Flipbook{2, 1, 0.0f};
  ParticleSystem particles;
  particles.burst(burst);
  return particles;
}

bool in_particle_shadow_receiver(int x, int y, const Picture& picture) {
  const float across = static_cast<float>(x) / static_cast<float>(picture.width);
  const float down = static_cast<float>(y) / static_cast<float>(picture.height);
  return across > kReceiverFrom && across < kReceiverTo && down > kReceiverFrom && down < kReceiverTo;
}

bool darkened_receiver_pixel(const Picture& plain, const Picture& shadowed, int x, int y) {
  if (!in_particle_shadow_receiver(x, y, plain)) return false;
  const auto index = static_cast<std::size_t>(y * plain.width + x);
  return plain.pixels[index].r - shadowed.pixels[index].r > kShadowDifference;
}

// Only darkening on the wall counts: the camera-visible sprite cannot satisfy this assertion.
std::size_t receiver_shadow_pixels(const Picture& plain, const Picture& shadowed) {
  std::size_t changed = 0;
  for (int y = 0; y < plain.height; ++y) {
    for (int x = 0; x < plain.width; ++x) {
      if (darkened_receiver_pixel(plain, shadowed, x, y)) ++changed;
    }
  }
  return changed;
}

std::filesystem::path write_shadow_sheet() {
  const auto dir = redgem::test::temp_root() / "redgem-render-shadow-sheet";
  std::filesystem::create_directories(dir);
  Image sheet = GenImageColor(kCellPixels * 2, kCellPixels, kShadowTransparent);
  ImageDrawCircle(&sheet, kCellPixels + kCellPixels / 2, kCellPixels / 2, kCellPixels / 3, kShadowOpaque);
  ExportImage(sheet, (dir / (std::string(kShadowSheet) + ".png")).string().c_str());
  UnloadImage(sheet);
  Image rectangle = GenImageColor(kCellPixels, kCellPixels, kShadowOpaque);
  ExportImage(rectangle, (dir / (std::string(kShadowRectangle) + ".png")).string().c_str());
  UnloadImage(rectangle);
  return dir;
}

}  // namespace

TEST_CASE("particle sun shadows are opt-in, leave the circular silhouette, and clear after the caster is gone") {
  RenderStage stage;
  stage.set_clock(0.0);
  const SceneDesc desc = particle_shadow_scene();
  const Scene scene = Scene::from_desc(desc);
  stage.upload(desc);
  const Picture plain = stage.draw(scene, "particle_shadow_plain");
  const ParticleSystem disabled = shadow_particles(false);
  CHECK(receiver_shadow_pixels(plain, stage.draw(scene, "particle_shadow_disabled", &disabled)) == 0);
  ParticleSystem enabled = shadow_particles(true);
  const Picture shadowed = stage.draw(scene, "particle_shadow_circle", &enabled);
  const std::size_t circle_pixels = receiver_shadow_pixels(plain, shadowed);
  CHECK(circle_pixels > kShadowPixels);
  stage.set_images_dir(write_shadow_sheet());
  const ParticleSystem rectangle = shadow_particles(true, kShadowRectangle);
  const Picture square_shadow = stage.draw(scene, "particle_shadow_rectangle", &rectangle);
  CHECK(receiver_shadow_pixels(plain, square_shadow) > circle_pixels + kShadowPixels);
  enabled.clear();
  CHECK(receiver_shadow_pixels(plain, stage.draw(scene, "particle_shadow_cleared", &enabled)) == 0);
}

TEST_CASE("particle shadow flipbooks discard transparent texels and lifetime alpha removes the shadow") {
  RenderStage stage;
  stage.set_clock(0.0);
  const SceneDesc desc = particle_shadow_scene();
  const Scene scene = Scene::from_desc(desc);
  stage.upload(desc);
  stage.set_images_dir(write_shadow_sheet());
  const Picture plain = stage.draw(scene, "particle_shadow_sheet_plain");
  ParticleSystem particles = shadow_particles(true, kShadowSheet);
  CHECK(receiver_shadow_pixels(plain, stage.draw(scene, "particle_shadow_transparent_cell", &particles)) == 0);
  const float life = particles.particles().front().life;
  particles.update(life * kLate);
  CHECK(receiver_shadow_pixels(plain, stage.draw(scene, "particle_shadow_opaque_cell", &particles)) > kShadowPixels);
  particles.clear();
  ParticleBurst fading = still_particle(kShadowParticleAt, Vec3::one());
  fading.look.cast_shadow = true;
  fading.look.size = steady(kShadowParticleSize);
  fading.look.alpha = OverLife<float>{{1.0f, 0.0f}, 2};
  particles.burst(fading);
  particles.update(particles.particles().front().life * kLate);
  CHECK(receiver_shadow_pixels(plain, stage.draw(scene, "particle_shadow_faded", &particles)) == 0);
}

TEST_CASE("disabling particle shadows produces identical pixels before and after an enabled frame") {
  RenderStage stage;
  stage.set_clock(0.0);
  const SceneDesc desc = particle_shadow_scene();
  const Scene scene = Scene::from_desc(desc);
  stage.upload(desc);
  const ParticleSystem disabled = shadow_particles(false);
  const ParticleSystem enabled = shadow_particles(true);
  const Picture before = stage.draw(scene, "particle_shadow_off_before", &disabled);
  stage.draw(scene, "particle_shadow_on_between", &enabled);
  const Picture after = stage.draw(scene, "particle_shadow_off_after", &disabled);
  REQUIRE(before.pixels.size() == after.pixels.size());
  for (std::size_t i = 0; i < before.pixels.size(); ++i) {
    CHECK(before.pixels[i].r == after.pixels[i].r);
    CHECK(before.pixels[i].g == after.pixels[i].g);
    CHECK(before.pixels[i].b == after.pixels[i].b);
    CHECK(before.pixels[i].a == after.pixels[i].a);
  }
}

TEST_CASE("continuous emitter trail renders between its old and current object position") {
  constexpr float kTravelAcross = 2.0f;
  constexpr float kRate = 8.0f;
  constexpr float kBirthStep = 0.125f;
  constexpr float kTrailSize = 0.3f;
  constexpr float kLeftOfCenter = 0.4f;
  constexpr std::size_t kVisibleTrailPixels = 20;
  auto desc = wall_scene(kBlack);
  NodeDesc clear_air;  // no fog or air: lit by the sky and the sun, they would tint the black wall
  clear_air.name = "Environment";
  clear_air.props["environment"] = true;
  clear_air.props["fog_density"] = 0.0;
  clear_air.props["atmosphere"] = false;
  desc.nodes.push_back(clear_air);
  NodeDesc source;
  source.name = "Source";
  source.local.position = {-kTravelAcross, 0, kWellInFront};
  desc.nodes.push_back(source);
  Scene scene = Scene::from_desc(desc);
  auto settings = still_particle(Vec3::zero(), {1, 0, 0});
  settings.look.size = steady(kTrailSize);
  ParticleSystem particles;
  ParticleEmitters emitters;
  const int id = emitters.create(scene, scene.handle(scene.find("Source")), settings, kRate);
  emitters.advance(kBirthStep, scene, particles);
  RenderStage stage;
  stage.upload(desc);
  const auto first = stage.draw(scene, "emitter_trail_start", &particles).find(redder_than_blue);
  CHECK(first.count > kVisibleTrailPixels);
  CHECK(first.across < kLeftOfCenter);
  scene.at(scene.find("Source")).local.position.x = kTravelAcross;
  emitters.advance(1.0f, scene, particles);
  const auto trail = stage.draw(scene, "emitter_trail_moving", &particles).find(redder_than_blue);
  CHECK(trail.count > first.count);
  CHECK(trail.across > first.across);
  CHECK(emitters.stop(id));
  emitters.advance(1.0f, scene, particles);
  CHECK(stage.draw(scene, "emitter_trail_stopped", &particles).find(redder_than_blue).count == trail.count);
}

namespace {
constexpr Vec3 kReceivingPuffAt{0, 0, 3};
constexpr Vec3 kPuffBlockerAt{-2, 2, 5};  // toward the sun from the puff, outside its camera silhouette
constexpr float kPuffBlockerSide = 2.0f;
constexpr int kPuffShadowLoss = 30;
constexpr int kSamePuffShade = 2;
constexpr float kPuffPointWatts = 1000.0f;  // exported point lights use Watts, not the sun's intensity units

SceneDesc receiving_puff_scene() {
  auto desc = particle_shadow_scene();
  NodeDesc blocker;
  blocker.name = "PuffBlocker";
  blocker.mesh = 0;
  blocker.local.position = kPuffBlockerAt;
  blocker.local.scale = Vec3::one() * kPuffBlockerSide;
  desc.nodes.push_back(blocker);
  return desc;
}
ParticleSystem receiving_puff(bool lit, bool glow = false) {
  auto birth = still_particle(kReceivingPuffAt, Vec3::one());
  birth.look.size = steady(kShadowParticleSize);
  birth.look.lit = lit;
  birth.look.glow = glow;
  ParticleSystem particles;
  particles.burst(birth);
  return particles;
}
::Color puff_center(RenderStage& stage, const Scene& scene, const ParticleSystem& particles, const std::string& name) {
  return stage.draw(scene, name, &particles).at(kMiddle, kMiddle);
}
}  // namespace

TEST_CASE("lit particles receive object sun shadows and recover when the caster is disabled") {
  auto desc = receiving_puff_scene();
  const auto environment = static_cast<std::size_t>(desc.find_node("Environment"));
  SUBCASE("four cascades") {}
  SUBCASE("one cascade") { desc.nodes[environment].props["shadow_cascades"] = 1.0; }
  SUBCASE("soft sun") { desc.nodes[environment].props["shadow_softness"] = 0.5; }
  Scene scene = Scene::from_desc(desc);
  const auto particles = receiving_puff(true);
  RenderStage stage;
  stage.upload(desc);
  const auto shadowed = puff_center(stage, scene, particles, "particle_receives_sun_shadow");
  scene.at(scene.find("PuffBlocker")).cast_shadow = false;
  const auto lit = puff_center(stage, scene, particles, "particle_receives_sun_clear");
  CHECK(static_cast<int>(lit.r) - shadowed.r > kPuffShadowLoss);
  CHECK(static_cast<int>(lit.g) - shadowed.g > kPuffShadowLoss);
  CHECK(static_cast<int>(lit.b) - shadowed.b > kPuffShadowLoss);
}

TEST_CASE("unlit particles and their glow ignore object sun shadows") {
  const auto desc = receiving_puff_scene();
  Scene scene = Scene::from_desc(desc);
  bool glow = false;
  SUBCASE("unlit") {}
  SUBCASE("unlit glow") { glow = true; }
  const auto particles = receiving_puff(false, glow);
  RenderStage stage;
  stage.upload(desc);
  const auto blocked = puff_center(stage, scene, particles, "particle_unlit_blocked");
  scene.at(scene.find("PuffBlocker")).cast_shadow = false;
  const auto plain = puff_center(stage, scene, particles, "particle_unlit_clear");
  CHECK(std::abs(static_cast<int>(blocked.r) - plain.r) <= kSamePuffShade);
  CHECK(std::abs(static_cast<int>(blocked.g) - plain.g) <= kSamePuffShade);
  CHECK(std::abs(static_cast<int>(blocked.b) - plain.b) <= kSamePuffShade);
}

TEST_CASE("a particle in sun shadow retains ambient and point lighting") {
  auto desc = receiving_puff_scene();
  auto& environment = desc.nodes[static_cast<std::size_t>(desc.find_node("Environment"))].props;
  environment["ambient"] = 0.2;
  environment["atmosphere"] = false;  // the air's sky is lit by the sun: the ambient must not go with it
  NodeDesc point;
  point.name = "Point";
  point.light = LightDesc{};
  point.light->type = LightType::Point;
  point.light->color = {0, 1, 0, 1};
  point.light->intensity = kPuffPointWatts;
  point.local.position = {0, 0, 5};
  desc.nodes.push_back(point);
  Scene scene = Scene::from_desc(desc);
  const auto particles = receiving_puff(true);
  RenderStage stage;
  stage.upload(desc);
  const auto shadowed = puff_center(stage, scene, particles, "particle_shadow_ambient_point");
  scene.at(scene.find("Sun")).light->intensity = 0;
  const auto without_sun = puff_center(stage, scene, particles, "particle_without_sun_ambient_point");
  CHECK(shadowed.g > kPuffShadowLoss);
  CHECK(std::abs(static_cast<int>(shadowed.r) - without_sun.r) <= kSamePuffShade);
  CHECK(std::abs(static_cast<int>(shadowed.g) - without_sun.g) <= kSamePuffShade);
  CHECK(std::abs(static_cast<int>(shadowed.b) - without_sun.b) <= kSamePuffShade);
  scene.at(scene.find("Point")).light->intensity = 0;
  const auto ambient_only = puff_center(stage, scene, particles, "particle_shadow_ambient_only");
  CHECK(static_cast<int>(shadowed.g) - ambient_only.g > kSamePuffShade);
}

TEST_CASE("fog between the eye and a particle hides it as it hides the wall behind") {
  constexpr double kThickFog = 0.4;  // per meter: a particle 5.5 m off keeps about a ninth of its color
  constexpr int kNoticeably = 20;    // of 255
  SceneDesc desc = wall_scene(kBlack);
  NodeDesc environment;
  environment.name = "Environment";
  environment.props["environment"] = true;
  environment.props["atmosphere"] = false;
  environment.props["fog_density"] = kThickFog;
  environment.props["fog_color"] = std::string("#ffffff");
  environment.props["ambient"] = 1.0;
  environment.props["ground_color"] = std::string("#ffffff");
  ParticleSystem particles;
  particles.burst(still_particle({0.0f, 0.0f, kWallFront + kWellInFront}, Vec3{0.0f, 0.0f, 1.0f}));
  RenderStage stage;
  stage.upload(desc);
  const ::Color clear = middle_of(stage, desc, particles, "particle_without_fog");
  desc.nodes.push_back(environment);
  stage.upload(desc);
  const ::Color foggy = middle_of(stage, desc, particles, "particle_in_fog");
  CHECK(foggy.r > clear.r + kNoticeably);  // the white fog's light over its blue
  CHECK(foggy.g > clear.g + kNoticeably);
}

namespace {

constexpr float kLampWatts = 20000.0f;
constexpr float kLampRange = 15.0f;
constexpr float kLampCone = 0.6f;               // radians: a spot reaching well past what it is aimed at
constexpr Vec3 kLampBeside{-4.0f, 0.0f, 3.0f};  // level with the receiving puff, a block between them
constexpr Vec3 kLampBlockerAt{-2.0f, 0.0f, 3.0f};
constexpr Vec3 kLampAbove{-5.0f, 5.0f, 6.0f};  // the particle at kShadowParticleAt is between it and the wall's middle

// A scene with no sunlight: what lights it is a lamp of `type` at `at` aimed at `toward`, casting shadows.
SceneDesc lamp_scene(LightType type, Vec3 at, Vec3 toward) {
  SceneDesc desc = particle_shadow_scene();
  desc.nodes[static_cast<std::size_t>(desc.find_node("Sun"))].light->intensity = 0.0f;
  desc.nodes[static_cast<std::size_t>(desc.find_node("Environment"))].props["atmosphere"] = false;
  NodeDesc lamp;
  lamp.name = "Lamp";
  lamp.light = LightDesc{type, {1.0f, 1.0f, 1.0f, 1.0f}, kLampWatts, kLampRange};
  lamp.light->outer_cone = kLampCone;
  lamp.local.position = at;
  lamp.local.rotation = quat_look_rotation(toward - at, Vec3::up());
  lamp.props["cast_shadow"] = true;
  desc.nodes.push_back(lamp);
  return desc;
}

}  // namespace

TEST_CASE("lit particles receive the shadows of point and spot lights") {
  LightType type = LightType::Point;
  SUBCASE("point") {}
  SUBCASE("spot") { type = LightType::Spot; }
  SceneDesc desc = lamp_scene(type, kLampBeside, kReceivingPuffAt);
  NodeDesc blocker;
  blocker.name = "LampBlocker";
  blocker.mesh = 0;
  blocker.local.position = kLampBlockerAt;
  desc.nodes.push_back(blocker);
  Scene scene = Scene::from_desc(desc);
  const auto particles = receiving_puff(true);
  RenderStage stage;
  stage.upload(desc);
  const auto shadowed = puff_center(stage, scene, particles, "particle_receives_lamp_shadow");
  scene.at(scene.find("LampBlocker")).cast_shadow = false;
  const auto lit = puff_center(stage, scene, particles, "particle_receives_lamp_clear");
  CHECK(static_cast<int>(lit.r) - shadowed.r > kPuffShadowLoss);
  CHECK(static_cast<int>(lit.g) - shadowed.g > kPuffShadowLoss);
  CHECK(static_cast<int>(lit.b) - shadowed.b > kPuffShadowLoss);
}

TEST_CASE("particles that cast shadows cast them from point and spot lights too") {
  LightType type = LightType::Point;
  SUBCASE("point") {}
  SUBCASE("spot") { type = LightType::Spot; }
  const SceneDesc desc = lamp_scene(type, kLampAbove, Vec3::zero());
  const Scene scene = Scene::from_desc(desc);
  RenderStage stage;
  stage.set_clock(0.0);
  stage.upload(desc);
  const ParticleSystem disabled = shadow_particles(false);
  const Picture plain = stage.draw(scene, "particle_lamp_shadow_plain", &disabled);
  const ParticleSystem enabled = shadow_particles(true);
  CHECK(receiver_shadow_pixels(plain, stage.draw(scene, "particle_lamp_shadow", &enabled)) > kShadowPixels);
}
