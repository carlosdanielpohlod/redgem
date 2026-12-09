// System test: the sun's shadow of a still object stays as it is while the camera turns in place.
// A pole's shadow, as soft as a wide sun makes it, falls on the ground some way ahead; the camera
// yaws left and right of it, and the same spot of the ground is as dark in every picture. (Cascades
// fitted to where the camera looks would hand the spot from a soft cascade to a sharp one.) And a
// slab high behind the camera, out of its view, still shadows the ground it sees: the near cascades
// leave out only casters whose shadows cannot fall in view (shadow_reach.hpp).
#include <doctest/doctest.h>

#include <cmath>
#include <cstdlib>
#include <string>

#include "render/render_config.hpp"
#include "render_system/render_stage.hpp"
#include "scene/props.hpp"
#include "scene/shapes/primitives.hpp"

using namespace redgem;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

constexpr Vec3 kEye{0.0f, 6.0f, 0.0f};
constexpr float kFovDegrees = 60.0f;
constexpr float kDegree = 0.017453292f;    // radians
constexpr Vec3 kToSun{0.5f, 0.6f, 0.3f};   // (not unit length)
constexpr Vec3 kSpot{0.0f, 0.0f, -10.0f};  // where on the ground the shadow is looked at
constexpr float kShadowHeight = 5.0f;      // meters up the pole: what casts the shadow on the spot
constexpr float kPoleHeight = 8.0f;
constexpr float kPoleWidth = 0.8f;    // meters: as wide as the wide sun's edge so far down
constexpr float kGroundScale = 8.0f;  // an 80 m ground: it fills the picture
constexpr float kLitAside = 2.0f;     // meters from the spot, across the shadow: in full sun
constexpr double kCascades = 4.0;
constexpr double kShadowDistance = 40.0;                   // meters
constexpr double kWideSun = 6.0;                           // degrees across: soft edges in the near cascades
constexpr int kPatch = 1;                                  // pixels each way around a spot that are averaged
constexpr int kLitAtLeast = 120;                           // the sum of a lit pixel's channels, at least
constexpr int kDarkerBy = 60;                              // the spot is this much darker than the lit ground, at least
constexpr int kSameShade = 30;                             // and as dark within this in every picture
constexpr float kYaws[] = {-20.0f, -10.0f, 10.0f, 20.0f};  // degrees aside from looking at the spot
constexpr float kSlabHeight = 12.0f;                       // meters over the spot it shadows
constexpr Vec3 kSlabSize{3.0f, 0.5f, 3.0f};
constexpr float kSlabBehind = 6.0f;    // meters the camera stands from under the slab, toward the spot
constexpr float kLowEye = 3.0f;        // meters up
constexpr float kSlabLitAside = 3.0f;  // meters from the spot, across: past the slab's shadow and its soft edge

int luma(::Color c) { return c.r + c.g + c.b; }

MeshDesc mesh_of(PrimitiveShape shape, int material) {
  MeshDesc mesh{"Shape", {make_primitive(shape)}, {}, {}, {}};
  mesh.primitives[0].material = material;
  for (std::size_t i = 0; i < mesh.primitives[0].positions.size(); i += 3) {
    mesh.bounds.include(vec3_from(&mesh.primitives[0].positions[i]));
  }
  return mesh;
}

// Where the pole stands: its point kShadowHeight up shadows the spot.
Vec3 pole_base() {
  const Vec3 to_sun = normalize(kToSun);
  const Vec3 caster = kSpot + to_sun * (kShadowHeight / to_sun.y);
  return {caster.x, 0.0f, caster.z};
}

// The way the camera looks: at the spot, turned `yaw` degrees aside.
Vec3 look_of(float yaw) {
  const Vec3 toward = kSpot - kEye;
  const float flat = std::hypot(toward.x, toward.z);
  const float heading = std::atan2(toward.x, -toward.z) + yaw * kDegree;
  return normalize(Vec3{std::sin(heading) * flat, toward.y, -std::cos(heading) * flat});
}

NodeDesc camera_looking(Vec3 forward, Vec3 eye = kEye) {
  NodeDesc camera = test::camera_at(eye);
  camera.camera->fov_y_radians = kFovDegrees * kDegree;
  camera.local.rotation = quat_look_rotation(forward, Vec3::up());
  return camera;
}

NodeDesc sun_node() {
  NodeDesc sun;
  sun.name = "Sun";
  sun.light = LightDesc{};
  sun.light->intensity = config::kDefaultSunIntensity / config::kSunStrengthScale;
  sun.local.rotation = quat_look_rotation(-normalize(kToSun), Vec3::up());
  return sun;
}

// The sun alone lights the scene: shadows are black, and their soft edges grey.
NodeDesc environment_node() {
  NodeDesc node;
  node.name = "Environment";
  node.props = {
      {props::environment::kShadowCascades, kCascades}, {props::environment::kShadowDistance, kShadowDistance},
      {props::environment::kShadowSoftness, kWideSun},  {props::environment::kAmbient, 0.0},
      {props::environment::kAmbientOcclusion, 0.0},     {props::environment::kBloom, 0.0},
      {props::environment::kFogDensity, 0.0},           {props::environment::kAtmosphere, false}};
  node.props[props::kEnvironment] = true;
  return node;
}

NodeDesc ground_node() {
  NodeDesc ground;
  ground.name = "Ground";
  ground.mesh = 0;
  ground.local.scale = Vec3::one() * kGroundScale;
  return ground;
}

NodeDesc pole_node() {
  NodeDesc pole;
  pole.name = "Pole";
  pole.mesh = 1;
  pole.local.position = pole_base() + Vec3{0.0f, kPoleHeight * kHalf, 0.0f};
  pole.local.scale = Vec3{kPoleWidth, kPoleHeight, kPoleWidth};  // (the cube is a meter across)
  return pole;
}

// Where a point of the world shows in a square picture of the camera looking along `forward`:
// across and down, 0 to 1.
struct OnPicture {
  float across = 0.0f;
  float down = 0.0f;
};

OnPicture shown_at(Vec3 point, Vec3 eye, Vec3 forward) {
  const Vec3 right = normalize(cross(forward, Vec3::up()));
  const Vec3 up = cross(right, forward);
  const Vec3 from_eye = point - eye;
  const float spread = std::tan(kFovDegrees * kDegree * kHalf) * dot(from_eye, forward);
  return {(dot(from_eye, right) / spread + 1.0f) * kHalf, (1.0f - dot(from_eye, up) / spread) * kHalf};
}

// The mean of the sums of the channels of the pixels around where `point` shows to a camera at `eye`.
int shade_at(const Picture& picture, Vec3 point, Vec3 eye, Vec3 forward) {
  const OnPicture at = shown_at(point, eye, forward);
  const float pixel = 1.0f / static_cast<float>(picture.width);
  int sum = 0;
  int count = 0;
  for (int dx = -kPatch; dx <= kPatch; ++dx) {
    for (int dy = -kPatch; dy <= kPatch; ++dy) {
      sum += luma(picture.at(at.across + static_cast<float>(dx) * pixel, at.down + static_cast<float>(dy) * pixel));
      ++count;
    }
  }
  return sum / count;
}

// The ground beside the spot, across the shadow (which runs away from the sun): in full sun.
Vec3 lit_ground() {
  const Vec3 across = normalize(Vec3{-kToSun.z, 0.0f, kToSun.x});
  return kSpot + across * kLitAside;
}

struct Shades {
  int spot = 0;
  int lit = 0;
};

SceneDesc pole_seen(float yaw) {
  SceneDesc desc;
  desc.materials = {MaterialDesc{}};
  desc.meshes = {mesh_of(PrimitiveShape::Plane, 0), mesh_of(PrimitiveShape::Cube, 0)};
  desc.nodes = {camera_looking(look_of(yaw)), ground_node(), pole_node(), sun_node(), environment_node()};
  return desc;
}

// The scene uploaded once, its camera turned frame after frame (what is kept between frames stays).
class TurningView {
 public:
  TurningView() { stage_.upload(pole_seen(0.0f)); }

  Shades seen(float yaw) {
    const Picture picture =
        stage_.draw(Scene::from_desc(pole_seen(yaw)), "shadow_turn_" + std::to_string(static_cast<int>(yaw)));
    const Vec3 forward = look_of(yaw);
    return {shade_at(picture, kSpot, kEye, forward), shade_at(picture, lit_ground(), kEye, forward)};
  }

 private:
  RenderStage stage_;
};

// Where the slab hangs: its middle kSlabHeight up the sun's light from the spot.
Vec3 slab_middle() { return kSpot + normalize(kToSun) * (kSlabHeight / normalize(kToSun).y); }

// Where the camera stands: kSlabBehind from under the slab toward the spot, low, the slab behind it.
Vec3 eye_before_slab() {
  const Vec3 under{slab_middle().x, 0.0f, slab_middle().z};
  const Vec3 toward = normalize(kSpot - under);
  return under + toward * kSlabBehind + Vec3{0.0f, kLowEye, 0.0f};
}

NodeDesc slab_node() {
  NodeDesc slab;
  slab.name = "Slab";
  slab.mesh = 1;
  slab.local.position = slab_middle();
  slab.local.scale = kSlabSize;
  return slab;
}

SceneDesc slab_behind_camera() {
  SceneDesc desc;
  desc.materials = {MaterialDesc{}};
  desc.meshes = {mesh_of(PrimitiveShape::Plane, 0), mesh_of(PrimitiveShape::Cube, 0)};
  const Vec3 forward = normalize(kSpot - eye_before_slab());
  desc.nodes = {camera_looking(forward, eye_before_slab()), ground_node(), slab_node(), sun_node(), environment_node()};
  return desc;
}

}  // namespace

TEST_CASE("a caster behind the camera, out of its view, still shadows the ground it sees") {
  const Vec3 eye = eye_before_slab();
  const Vec3 forward = normalize(kSpot - eye);
  REQUIRE(dot(slab_middle() - eye, forward) < -length(kSlabSize));  // wholly behind the camera
  RenderStage stage;
  stage.upload(slab_behind_camera());
  const Picture picture = stage.draw(Scene::from_desc(slab_behind_camera()), "shadow_from_behind");
  const int lit = shade_at(picture, kSpot + normalize(lit_ground() - kSpot) * kSlabLitAside, eye, forward);
  REQUIRE(lit > kLitAtLeast);
  CHECK(shade_at(picture, kSpot, eye, forward) < lit - kDarkerBy);
}

TEST_CASE("the shadow of a still pole stays as it is while the camera turns in place") {
  TurningView view;
  const Shades ahead = view.seen(0.0f);
  REQUIRE(ahead.lit > kLitAtLeast);
  REQUIRE(ahead.spot < ahead.lit - kDarkerBy);
  for (const float yaw : kYaws) {
    CAPTURE(yaw);
    const Shades turned = view.seen(yaw);
    CHECK(std::abs(turned.spot - ahead.spot) <= kSameShade);
  }
}
