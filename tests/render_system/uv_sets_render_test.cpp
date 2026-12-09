// System test: a texture slot reads the UV set its material says (glTF texCoord), drawn in a real
// window and read back as pixels. A card's first UV set points every vertex at the red half of a
// picture, its second at the green half: a slot reading the second set shows green.
#include <doctest/doctest.h>

#include <string>
#include <utility>

#include "render_system/render_stage.hpp"
#include "scene/scene_config.hpp"
#include "scene/shapes/primitives.hpp"

using namespace redgem;
using redgem::test::RenderStage;

namespace {

constexpr float kMiddle = 0.5f;
constexpr Vec3 kCamera{0.0f, 0.0f, 10.0f};
constexpr Vec3 kCardTurn{90.0f, 0.0f, 0.0f};  // degrees: the plane, turned to face the camera
constexpr Vec3 kCardSize{4.0f, 1.0f, 4.0f};
constexpr float kRedHalf = 0.25f;    // u of the middle of the picture's left texel
constexpr float kGreenHalf = 0.75f;  // and of its right one
constexpr float kAcross = 0.5f;      // v of both
constexpr int kPictureWidth = 2;
constexpr int kPictureHeight = 1;
constexpr float kGlow = 2.0f;
constexpr double kFullSky = 1.0;
constexpr double kStill = 0.0;
constexpr int kClearly = 32;  // a channel this far over another is the one shown
constexpr redgem::Color kBlack{0.0f, 0.0f, 0.0f, 1.0f};
constexpr ::Color kRed{255, 0, 0, 255};
constexpr ::Color kGreen{0, 255, 0, 255};

NodeDesc environment_of(PropertyMap props) {
  NodeDesc node;
  node.name = "Environment";
  node.props = std::move(props);
  node.props["environment"] = true;
  return node;
}

// A picture red on its left half and green on its right.
ImageData red_green_picture() {
  constexpr const char* kPng = ".png";
  Image image = GenImageColor(kPictureWidth, kPictureHeight, kRed);
  ImageDrawPixel(&image, 1, 0, kGreen);
  int count = 0;
  unsigned char* bytes = ExportImageToMemory(image, kPng, &count);
  ImageData data{{bytes, bytes + count}, kPng};
  MemFree(bytes);
  UnloadImage(image);
  return data;
}

// A card facing the camera whose first UV set is all at the picture's red half and whose second
// is all at its green half, drawn with `material` under the sky alone (a sun of no strength).
SceneDesc card_with(const MaterialDesc& material) {
  SceneDesc desc;
  desc.images = {red_green_picture()};
  desc.materials = {material};
  MeshDesc card{"Card", {make_primitive(PrimitiveShape::Plane)}, {}};
  PrimitiveDesc& part = card.primitives[0];
  part.material = 0;
  const std::size_t vertices = part.positions.size() / config::kFloatsPerPosition;
  part.texcoords.clear();
  for (std::size_t v = 0; v < vertices; ++v) {
    part.texcoords.insert(part.texcoords.end(), {kRedHalf, kAcross});
    part.texcoords1.insert(part.texcoords1.end(), {kGreenHalf, kAcross});
    card.bounds.include(vec3_from(&part.positions[v * config::kFloatsPerPosition]));
  }
  desc.meshes = {card};
  NodeDesc node;
  node.name = "Card";
  node.mesh = 0;
  node.local.rotation = quat_from_euler_degrees(kCardTurn);
  node.local.scale = kCardSize;
  NodeDesc sun;
  sun.name = "Sun";
  sun.light = LightDesc{};
  sun.light->intensity = 0.0f;
  const PropertyMap look = {{"ambient", kFullSky}, {"fog_density", kStill},  {"bloom", kStill},
                            {"sun_glow", kStill},  {"auto_exposure", false}, {"vignette", kStill}};
  desc.nodes = {test::camera_at(kCamera), node, sun, environment_of(look)};
  return desc;
}

::Color middle_of(RenderStage& stage, const SceneDesc& desc, const std::string& name) {
  stage.upload(desc);
  return stage.draw(Scene::from_desc(desc), name).at(kMiddle, kMiddle);
}

bool green(::Color c) { return c.g > c.r + kClearly; }
bool red(::Color c) { return c.r > c.g + kClearly; }

}  // namespace

TEST_CASE("an emissive map reads the UV set its material says") {
  RenderStage stage;
  MaterialDesc glow;
  glow.base_color = kBlack;
  glow.emissive = Vec3::one() * kGlow;
  glow.emissive_image = 0;
  CHECK(red(middle_of(stage, card_with(glow), "uv_set_emissive_first")));
  glow.uv_sets.emissive = kSecondUvSet;
  CHECK(green(middle_of(stage, card_with(glow), "uv_set_emissive_second")));
}

TEST_CASE("a base color map reads the UV set its material says") {
  RenderStage stage;
  MaterialDesc painted;
  painted.base_color_image = 0;
  CHECK(red(middle_of(stage, card_with(painted), "uv_set_base_first")));
  painted.uv_sets.base_color = kSecondUvSet;
  CHECK(green(middle_of(stage, card_with(painted), "uv_set_base_second")));
}

TEST_CASE("a material's texture transform moves where its pictures are read") {
  constexpr float kHalfOver = 0.5f;  // from the red half to the green one
  RenderStage stage;
  MaterialDesc painted;
  painted.base_color_image = 0;
  painted.uv_transform.offset_u = kHalfOver;
  CHECK(green(middle_of(stage, card_with(painted), "uv_transform_offset")));
  painted.uv_transform = UvTransform{};
  painted.uv_transform.u_u = -1.0f;  // a mirror: 0.25 becomes -0.25, which repeats as 0.75
  CHECK(green(middle_of(stage, card_with(painted), "uv_transform_mirror")));
}

TEST_CASE("an object's glow multiplies its material's, apart from other objects sharing it") {
  RenderStage stage;
  MaterialDesc glowing;
  glowing.base_color = kBlack;
  glowing.emissive = Vec3::one() * kGlow;
  glowing.emissive_image = 0;
  SceneDesc desc = card_with(glowing);
  const ::Color lit = middle_of(stage, desc, "glow_as_its_material");
  CHECK(red(lit));
  desc.nodes[1].props["glow"] = 0.0;
  const ::Color dark = middle_of(stage, desc, "glow_off");
  CHECK(dark.r + kClearly < lit.r);  // only the sky's light on the black card is left
  CHECK_FALSE(red(dark));
}
