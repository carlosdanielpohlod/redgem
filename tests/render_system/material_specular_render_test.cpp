// System test: how strongly, and in what color, a smooth dielectric reflects the sky
// (KHR_materials_specular and KHR_materials_ior), drawn in a real window and read back as pixels.
// A black floor seen at a grazing angle mirrors the sky unless its specular factor is 0; a black
// wall seen head-on with a red specular color and a high index of refraction mirrors it in red.
#include <doctest/doctest.h>

#include <string>
#include <utility>

#include "render_system/render_stage.hpp"
#include "scene/shapes/primitives.hpp"

using namespace redgem;
using redgem::test::RenderStage;

namespace {

constexpr float kMiddle = 0.5f;
constexpr Vec3 kGrazingCamera{0.0f, 1.0f, 10.0f};  // the floor's middle seen about 6 degrees above it
constexpr Vec3 kFrontCamera{0.0f, 0.0f, 10.0f};
constexpr Vec3 kFloorSize{40.0f, 1.0f, 40.0f};
constexpr Vec3 kWallTurn{90.0f, 0.0f, 0.0f};  // degrees: the plane, turned to face the camera
constexpr float kSmooth = 0.0f;
constexpr double kFullSky = 1.0;
constexpr double kStill = 0.0;
constexpr int kNoticeably = 20;          // brighter by more than this, of 765 for white
constexpr int kDark = 6;                 // at most this, of 765: nothing reflected
constexpr float kExportedIor = 1000.0f;  // how Blender writes a colored sheen: nearly all of it reflected
constexpr redgem::Color kBlack{0.0f, 0.0f, 0.0f, 1.0f};
constexpr Vec3 kRed{1.0f, 0.0f, 0.0f};

int luma(::Color c) { return c.r + c.g + c.b; }

NodeDesc environment_of(PropertyMap props) {
  NodeDesc node;
  node.name = "Environment";
  node.props = std::move(props);
  node.props["environment"] = true;
  return node;
}

// A smooth black plane lit by the sky alone (a sun of no strength), with `specular`: seen along
// it at a grazing angle when `grazing`, else head-on.
SceneDesc smooth_black(const SpecularDesc& specular, bool grazing) {
  SceneDesc desc;
  MaterialDesc black;
  black.base_color = kBlack;
  black.roughness = kSmooth;
  black.specular = specular;
  black.double_sided = true;
  desc.materials = {black};
  desc.meshes = {test::shape_mesh(PrimitiveShape::Plane, 0)};
  NodeDesc plane;
  plane.name = "Plane";
  plane.mesh = 0;
  plane.local.scale = kFloorSize;
  if (!grazing) plane.local.rotation = quat_from_euler_degrees(kWallTurn);
  NodeDesc sun;
  sun.name = "Sun";
  sun.light = LightDesc{};
  sun.light->intensity = 0.0f;
  const PropertyMap look = {{"ambient", kFullSky}, {"fog_density", kStill},  {"bloom", kStill},
                            {"sun_glow", kStill},  {"auto_exposure", false}, {"vignette", kStill}};
  desc.nodes = {test::camera_at(grazing ? kGrazingCamera : kFrontCamera), plane, sun, environment_of(look)};
  return desc;
}

::Color middle_of(RenderStage& stage, const SceneDesc& desc, const std::string& name) {
  stage.upload(desc);
  return stage.draw(Scene::from_desc(desc), name).at(kMiddle, kMiddle);
}

}  // namespace

TEST_CASE("a smooth dielectric mirrors the sky at a grazing angle, unless its specular factor is 0") {
  RenderStage stage;
  const ::Color glossy = middle_of(stage, smooth_black(SpecularDesc{}, true), "specular_default");
  SpecularDesc matte;
  matte.factor = 0.0f;
  const ::Color none = middle_of(stage, smooth_black(matte, true), "specular_none");
  CHECK(luma(glossy) > luma(none) + kNoticeably);
  CHECK(luma(none) <= kDark);
}

TEST_CASE("the specular color and the index of refraction tint and strengthen what is reflected head-on") {
  RenderStage stage;
  const ::Color plain = middle_of(stage, smooth_black(SpecularDesc{}, false), "specular_plain");
  SpecularDesc red;
  red.color = kRed;
  red.ior = kExportedIor;
  const ::Color tinted = middle_of(stage, smooth_black(red, false), "specular_red");
  CHECK(tinted.r > plain.r + kNoticeably);
  CHECK(tinted.r > tinted.g + kNoticeably);
  CHECK(tinted.r > tinted.b + kNoticeably);
}
