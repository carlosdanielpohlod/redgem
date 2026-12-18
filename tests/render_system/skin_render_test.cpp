// System test: a material lit as skin (`shading = "skin"`) lets the sun wrap past the shadow edge of
// a small curve (by its scatter, red the farthest) but not of a broad one, lets it through a thin
// part, and never shines as a polished surface does, drawn in a real window.
#include <doctest/doctest.h>

#include <cstddef>
#include <string>
#include <utility>

#include "render_system/render_stage.hpp"
#include "scene/shapes/primitives.hpp"

using namespace redgem;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

constexpr Vec3 kCameraAt{0.0f, 0.0f, -3.0f};
constexpr float kSunStrength = 3.0f;
constexpr Vec3 kSunFromTheSide{-10.0f, 70.0f, 0.0f};  // degrees: its shadow edge runs down the ball
constexpr Vec3 kSunFromBehind{-30.0f, 0.0f, 0.0f};    // degrees: high behind the slab, shining at the camera
constexpr float kPolished = 0.045f;                   // the smoothest roughness a material has
constexpr float kMatte = 0.5f;
constexpr int kRedder = 12;             // a pixel is reddened when its red is up by this much, at least
constexpr std::size_t kSomeWrap = 200;  // pixels past the shadow edge the light wraps to, at least
constexpr std::size_t kNoBand = 60;     // pixels past a broad stretch's shadow edge it lights, at most
constexpr int kDark = 6;                // the sum of the channels of a pixel in the dark, at most
constexpr int kShining = 600;           // the sum of the channels of a highlight's pixel is above this
// A fingertip: a ball 2 cm across (the unit sphere is 1 m across), seen through a narrow view.
constexpr float kFingertip = 0.02f;
constexpr float kNarrowView = 0.01f;  // radians: the fingertip about fills the picture from 3 m
// An ear's rim: a slab 8 mm thick between the sun and the camera, and the share of the sun's light
// that comes through it at least, in red (0-255).
constexpr Vec3 kEarRim{0.5f, 0.5f, 0.008f};
constexpr int kSomeThrough = 24;
const redgem::Color kWhite{1.0f, 1.0f, 1.0f, 1.0f};
const Vec3 kBlueFarthest{0.25f, 0.4f, 1.0f};

NodeDesc environment() {
  NodeDesc node;
  node.name = "Environment";
  node.props["environment"] = true;
  // (Shadows on: the light wrapping past the shadow edge must not be shadowed by the ball itself.)
  for (const char* off : {"bloom", "vignette", "grain", "fog_density", "sun_glow", "ambient"}) node.props[off] = 0.0;
  node.props["atmosphere"] = false;
  return node;
}

NodeDesc sun(Vec3 degrees) {
  NodeDesc light;
  light.name = "Sun";
  light.light = LightDesc{};
  light.light->intensity = kSunStrength;
  light.local.rotation = quat_from_euler_degrees(degrees);
  return light;
}

// A camera seeing a thing `size` across (meters) about fill the picture: the narrower, the smaller.
NodeDesc camera_for(float size) {
  NodeDesc camera = test::camera_at(kCameraAt);
  if (size < 1.0f) camera.camera->fov_y_radians = kNarrowView;
  return camera;
}

// A `shape` of `material` scaled by `scale`, lit by the sun alone, from `sun_degrees`.
SceneDesc shape_of(MaterialDesc material, PrimitiveShape shape, Vec3 scale, Vec3 sun_degrees) {
  SceneDesc desc;
  desc.materials = {std::move(material)};
  desc.meshes = {test::shape_mesh(shape, 0)};
  NodeDesc thing;
  thing.name = "Thing";
  thing.mesh = 0;
  thing.local.scale = scale;
  desc.nodes = {camera_for(scale.x), thing, sun(sun_degrees), environment()};
  return desc;
}

// A ball of `material` `size` across (meters), lit by the sun alone, from the side.
SceneDesc ball_of(MaterialDesc material, float size = 1.0f) {
  return shape_of(std::move(material), PrimitiveShape::Sphere, Vec3::one() * size, kSunFromTheSide);
}

MaterialDesc material(redgem::Color color, float roughness, bool skin) {
  MaterialDesc out;
  out.base_color = color;
  out.roughness = roughness;
  out.skin = skin;
  return out;
}

MaterialDesc skin_scattering(float scatter, Vec3 color) {
  MaterialDesc out = material(kWhite, kMatte, true);
  out.scatter = scatter;
  out.scatter_color = color;
  return out;
}

Picture drawn(RenderStage& stage, const SceneDesc& desc, const std::string& name) {
  stage.upload(desc);
  return stage.draw(Scene::from_desc(desc), name);
}

int luma(::Color c) { return c.r + c.g + c.b; }

// Whether a pixel of `is` shows `channel` over its blue (or, for blue, its red) by kRedder at least.
bool tinted(::Color is, unsigned char ::Color::* channel) {
  unsigned char ::Color::* other = channel == &::Color::b ? &::Color::r : &::Color::b;
  return is.*channel >= kRedder && is.*channel >= is.*other + kRedder;
}

// The pixels the light wraps to in `is`, tinted `channel`, that are dark in `plain` (past its
// shadow edge).
std::size_t wrapped(const Picture& plain, const Picture& is, unsigned char ::Color::* channel) {
  std::size_t count = 0;
  for (std::size_t i = 0; i < is.pixels.size(); ++i) {
    const bool dark = luma(plain.pixels[i]) <= kDark;
    if (dark && tinted(is.pixels[i], channel)) ++count;
  }
  return count;
}

::Color middle(const Picture& picture) {
  const auto width = static_cast<std::size_t>(picture.width);
  return picture.pixels[static_cast<std::size_t>(picture.height / 2) * width + width / 2];
}

std::size_t shining(const Picture& picture) {
  std::size_t count = 0;
  for (const ::Color pixel : picture.pixels) {
    if (luma(pixel) > kShining) ++count;
  }
  return count;
}

}  // namespace

TEST_CASE("round a fingertip, skin lets the light wrap past its shadow edge, red the farthest") {
  RenderStage stage;
  const Picture plain = drawn(stage, ball_of(material(kWhite, kMatte, false), kFingertip), "skin_wrap_plain");
  const Picture skin = drawn(stage, ball_of(material(kWhite, kMatte, true), kFingertip), "skin_wrap_skin");
  CHECK(wrapped(plain, skin, &::Color::r) > kSomeWrap);
}

TEST_CASE("a broad stretch of skin shows no red band at its shadow edge") {
  RenderStage stage;
  const Picture plain = drawn(stage, ball_of(material(kWhite, kMatte, false)), "skin_broad_plain");
  const Picture skin = drawn(stage, ball_of(material(kWhite, kMatte, true)), "skin_broad_skin");
  CHECK(wrapped(plain, skin, &::Color::r) < kNoBand);
}

TEST_CASE("skin that scatters no light wraps none") {
  RenderStage stage;
  const Picture plain = drawn(stage, ball_of(material(kWhite, kMatte, false), kFingertip), "skin_none_plain");
  const Picture skin = drawn(stage, ball_of(skin_scattering(0.0f, Vec3::one()), kFingertip), "skin_none_skin");
  CHECK(wrapped(plain, skin, &::Color::r) < kNoBand);
}

TEST_CASE("the material's scatter color says which channel wraps farthest") {
  RenderStage stage;
  const Picture plain = drawn(stage, ball_of(material(kWhite, kMatte, false), kFingertip), "skin_blue_plain");
  const Picture skin = drawn(stage, ball_of(skin_scattering(1.0f, kBlueFarthest), kFingertip), "skin_blue_skin");
  CHECK(wrapped(plain, skin, &::Color::b) > kSomeWrap);
  CHECK(wrapped(plain, skin, &::Color::r) < kNoBand);
}

TEST_CASE("only where its mask says is a material lit as skin") {
  RenderStage stage;
  const auto masked = [](unsigned char red) {
    MaterialDesc skin = material(kWhite, kMatte, true);
    skin.skin_mask_image = 0;
    SceneDesc desc = ball_of(skin, kFingertip);
    desc.images = {test::solid_picture(::Color{red, 0, 0, 255})};
    return desc;
  };
  const Picture plain = drawn(stage, ball_of(material(kWhite, kMatte, false), kFingertip), "skin_mask_plain");
  const Picture none = drawn(stage, masked(0), "skin_mask_none");
  const Picture all = drawn(stage, masked(255), "skin_mask_all");
  CHECK(wrapped(plain, none, &::Color::r) < kNoBand);
  CHECK(wrapped(plain, all, &::Color::r) > kSomeWrap);
}

TEST_CASE("the sun shines through a thin part of skin, red the most") {
  RenderStage stage;
  const auto rim = [](MaterialDesc material) {
    return shape_of(std::move(material), PrimitiveShape::Cube, kEarRim, kSunFromBehind);
  };
  const Picture plain = drawn(stage, rim(material(kWhite, kMatte, false)), "skin_through_plain");
  const Picture skin = drawn(stage, rim(material(kWhite, kMatte, true)), "skin_through_skin");
  const ::Color was = middle(plain);
  const ::Color is = middle(skin);
  CHECK(is.r >= was.r + kSomeThrough);
  CHECK(is.r >= is.b + kSomeThrough);
}

TEST_CASE("skin never shines as a polished surface does: its highlight is soft and wide") {
  RenderStage stage;
  const redgem::Color black{0.0f, 0.0f, 0.0f, 1.0f};  // the highlight alone
  const Picture plain = drawn(stage, ball_of(material(black, kPolished, false)), "skin_shine_plain");
  const Picture skin = drawn(stage, ball_of(material(black, kPolished, true)), "skin_shine_skin");
  CHECK(shining(skin) > shining(plain));
}
