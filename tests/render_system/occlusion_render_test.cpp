// The compute tier's occlusion culling (render/occlusion_culling.hpp): scattered copies hidden
// behind a wall are not shaded, and the picture is the basic tier's, the frame a copy comes into
// view included.
#include <doctest/doctest.h>

#include <memory>
#include <optional>
#include <string>

#include "render/gpu_tier.hpp"
#include "render_system/render_stage.hpp"

using namespace redgem;
using redgem::render_detail::GpuTier;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

constexpr Vec3 kFront{0.0f, 1.0f, 12.0f};  // the wall hides the copies from here
constexpr Vec3 kSide{14.0f, 1.0f, 4.0f};   // and not from here
constexpr float kWallZ = 4.0f;
constexpr Vec3 kWallSize{12.0f, 8.0f, 0.5f};
constexpr int kCopiesAcross = 8;  // copies behind the wall: kCopiesAcross squared
constexpr float kCopySpacing = 1.5f;
constexpr float kCopiesZ = -2.0f;
constexpr float kCopySize = 0.5f;
constexpr float kHalf = 0.5f;
constexpr float kGlow = 2.0f;
constexpr double kSamples = 4.0;
constexpr int kSettleFrames = 3;
constexpr int kWallMaterial = 0;
constexpr int kCopyMaterial = 1;
constexpr int kWallMesh = 0;
constexpr int kCopyMesh = 1;

NodeDesc sampled_environment() {
  NodeDesc node;
  node.name = "Environment";
  node.props["msaa"] = kSamples;
  for (const char* color : {"sky_top", "sky_horizon", "ground_color", "fog_color"}) node.props[color] = std::string("#000000");
  for (const char* off : {"fog_density", "ambient", "bloom", "vignette", "sun_glow", "grain", "ambient_occlusion"}) {
    node.props[off] = 0.0;
  }
  node.props["atmosphere"] = false;
  node.props["environment"] = true;
  return node;
}

SceneDesc walled(Vec3 camera) {
  SceneDesc desc;
  desc.materials = {test::glowing_material(redgem::Color{0.2f, 0.2f, 1.0f, 1.0f}, kGlow),
                    test::glowing_material(redgem::Color{1.0f, 0.0f, 0.0f, 1.0f}, kGlow)};
  desc.meshes = {test::cube_mesh(kWallMaterial), test::cube_mesh(kCopyMaterial)};
  NodeDesc wall;
  wall.name = "Wall";
  wall.mesh = kWallMesh;
  wall.local.position = {0.0f, 0.0f, kWallZ};
  wall.local.scale = kWallSize;
  desc.nodes = {test::camera_at(camera), wall, sampled_environment()};
  return desc;
}

ScatterSet copies_behind() {
  ScatterSet set;
  set.mesh = kCopyMesh;
  for (int row = 0; row < kCopiesAcross; ++row) {
    for (int column = 0; column < kCopiesAcross; ++column) {
      const float x = (static_cast<float>(column) - kCopiesAcross * kHalf) * kCopySpacing;
      const float z = kCopiesZ - static_cast<float>(row) * kCopySpacing;
      set.places.push_back(redgem::Transform{{x, 0.0f, z}, {}, Vec3::one() * kCopySize});
    }
  }
  return set;
}

Scene scene_from(RenderStage& stage, Vec3 camera) {
  const SceneDesc desc = walled(camera);
  stage.upload(desc);
  Scene scene = Scene::from_desc(desc);
  scene.scattered().add(copies_behind());
  return scene;
}

Picture settled(RenderStage& stage, const Scene& scene, const std::string& name) {
  for (int frame = 1; frame < kSettleFrames; ++frame) stage.draw(scene, name);
  return stage.draw(scene, name);
}

bool red(::Color c) { return c.r > c.g + 64 && c.r > c.b + 64; }

void check_same(const Picture& culled, const Picture& drawn) {
  REQUIRE(culled.pixels.size() == drawn.pixels.size());
  std::size_t differing = 0;
  for (std::size_t i = 0; i < culled.pixels.size(); ++i) {
    const bool same = culled.pixels[i].r == drawn.pixels[i].r && culled.pixels[i].g == drawn.pixels[i].g &&
                      culled.pixels[i].b == drawn.pixels[i].b;
    if (!same) ++differing;
  }
  CHECK(differing == 0);
}

// The picture with the tier held at `tier` from the stage's making.
struct TierStage {
  explicit TierStage(GpuTier tier) {
    render_detail::hold_gpu_tier(tier);
    stage = std::make_unique<RenderStage>();
  }
  ~TierStage() { render_detail::hold_gpu_tier(std::nullopt); }
  TierStage(const TierStage&) = delete;
  TierStage& operator=(const TierStage&) = delete;
  std::unique_ptr<RenderStage> stage;
};

// Whether the card can cull: the compute tier, found as the stage opened its window.
bool card_culls() {
  RenderStage probe;
  return render_detail::gpu_tier() == GpuTier::Compute;
}

}  // namespace

TEST_CASE("copies hidden behind a wall are not shaded, and the picture is the one drawn without culling") {
  if (!card_culls()) return;  // (a card of the basic tier draws every copy: nothing to compare)
  Picture culled;
  {
    TierStage compute(GpuTier::Compute);
    const Scene scene = scene_from(*compute.stage, kFront);
    culled = settled(*compute.stage, scene, "occlusion_culled");
    const std::optional<render_math::CulledCopies> copies = compute.stage->culled_copies();
    REQUIRE(copies);
    CHECK(copies->tested == static_cast<std::size_t>(kCopiesAcross * kCopiesAcross));
    CHECK(copies->shaded == 0);
  }
  TierStage basic(GpuTier::Basic);
  const Scene scene = scene_from(*basic.stage, kFront);
  const Picture drawn = settled(*basic.stage, scene, "occlusion_drawn");
  CHECK_FALSE(basic.stage->culled_copies());
  check_same(culled, drawn);
  CHECK(culled.find(red).count == 0);
}

namespace {

// Settled behind the wall, then moved to its side for one frame.
Picture moved_out(RenderStage& stage, const std::string& name) {
  Scene scene = scene_from(stage, kFront);
  settled(stage, scene, name + "_before");
  const ObjectId camera = scene.find("Camera");
  scene.set_world_position(camera, kSide);
  scene.set_world_rotation(camera, quat_look_rotation(Vec3::zero() - kSide, Vec3::up()));
  return stage.draw(scene, name);
}

}  // namespace

TEST_CASE("copies that come out from behind the wall are drawn the frame they do") {
  if (!card_culls()) return;
  Picture culled;
  {
    TierStage compute(GpuTier::Compute);
    culled = moved_out(*compute.stage, "occlusion_moved");
    const std::optional<render_math::CulledCopies> copies = compute.stage->culled_copies();
    REQUIRE(copies);
    CHECK(copies->shaded > 0);
  }
  TierStage basic(GpuTier::Basic);
  const Picture drawn = moved_out(*basic.stage, "occlusion_moved_drawn");
  CHECK(culled.find(red).count > 0);
  check_same(culled, drawn);
}
