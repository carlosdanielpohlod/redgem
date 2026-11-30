// System test: a material's detail layer, drawn in a real window. A wall lit by a sun that skims
// it shows the detail picture's ridges as light and dark stripes; without the layer, or with a
// picture that is not there, it is even.

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

#include "render_system/render_stage.hpp"

using namespace redgem;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

constexpr int kSide = 64;                    // the detail picture's pixels a side
constexpr int kStripeWidth = 8;              // pixels of each ridge's face
constexpr unsigned char kFlat = 128;         // a normal map's 0
constexpr unsigned char kTiltedRight = 220;  // a normal leaning toward +x
constexpr unsigned char kTiltedLeft = 36;    // and toward -x
constexpr unsigned char kTiltedUp = 200;     // z, so the normal stays about a unit long
constexpr unsigned char kOpaque = 255;
constexpr const char* kPictureName = "ridges";
constexpr const char* kMissingName = "not_there";
constexpr float kRepeats = 2.0f;
constexpr Vec3 kCameraAt{0.0f, 0.0f, 3.0f};
constexpr Vec3 kWallSize{3.0f, 3.0f, 0.2f};
constexpr Vec3 kGrazingSun{0.0f, 80.0f, 0.0f};  // degrees: it skims the wall from the right
constexpr float kSunStrength = 3.0f;
constexpr float kSpanFrom = 0.35f;  // of the picture's width: the row measured, across the wall
constexpr float kSpanTo = 0.65f;
constexpr float kMiddle = 0.5f;
constexpr int kStriped = 60;        // brightest minus darkest along the row, at least, of 765
constexpr int kEven = 20;           // and at most, with no layer
constexpr int kRunNames = 1000000;  // runs at once take folders of different names

int luma(::Color c) { return c.r + c.g + c.b; }

// Ridges running up the picture: one face of each leans right, the next left.
void write_ridges(const std::filesystem::path& file) {
  std::vector<unsigned char> texels;
  for (int y = 0; y < kSide; ++y) {
    for (int x = 0; x < kSide; ++x) {
      const bool right = (x / kStripeWidth) % 2 == 0;
      texels.insert(texels.end(), {right ? kTiltedRight : kTiltedLeft, kFlat, kTiltedUp, kOpaque});
    }
  }
  const Image picture{texels.data(), kSide, kSide, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
  REQUIRE(ExportImage(picture, file.string().c_str()));
}

// A plain white wall facing the camera, the sun skimming it, its material's detail `picture`.
SceneDesc skimmed_wall(const std::string& picture) {
  SceneDesc desc;
  MaterialDesc wall_material;
  wall_material.base_color = {1, 1, 1, 1};
  wall_material.detail.picture = picture;
  wall_material.detail.scale = kRepeats;
  desc.materials = {wall_material};
  desc.meshes = {test::cube_mesh(0)};
  NodeDesc wall;
  wall.name = "Wall";
  wall.mesh = 0;
  wall.local.scale = kWallSize;
  NodeDesc sun;
  sun.name = "Sun";
  sun.light = LightDesc{};
  sun.light->intensity = kSunStrength;
  sun.local.rotation = quat_from_euler_degrees(kGrazingSun);
  desc.nodes = {test::camera_at(kCameraAt), wall, sun};
  return desc;
}

// The brightest minus the darkest pixel along the middle row, across the wall.
int spread_across(const Picture& picture) {
  const int y = static_cast<int>(static_cast<float>(picture.height) * kMiddle);
  int lowest = luma(picture.at(kSpanFrom, kMiddle));
  int highest = lowest;
  const int from = static_cast<int>(static_cast<float>(picture.width) * kSpanFrom);
  const int to = static_cast<int>(static_cast<float>(picture.width) * kSpanTo);
  for (int x = from; x < to; ++x) {
    const int value = luma(picture.pixels[static_cast<std::size_t>(y * picture.width + x)]);
    lowest = std::min(lowest, value);
    highest = std::max(highest, value);
  }
  return highest - lowest;
}

int drawn_spread(RenderStage& stage, const std::string& picture, const std::string& name) {
  const SceneDesc desc = skimmed_wall(picture);
  stage.upload(desc);
  return spread_across(stage.draw(Scene::from_desc(desc), name));
}

}  // namespace

TEST_CASE("a material's detail picture shows its ridges under a skimming sun; without it the wall is even") {
  const std::filesystem::path folder = std::filesystem::temp_directory_path() /
                                       ("redgem_detail_map_test_" + std::to_string(GetRandomValue(0, kRunNames)));
  std::filesystem::create_directories(folder);
  write_ridges(folder / (std::string(kPictureName) + ".png"));
  RenderStage stage;
  stage.set_images_dir(folder);
  CHECK(drawn_spread(stage, kPictureName, "detail_map_ridges") >= kStriped);
  CHECK(drawn_spread(stage, "", "detail_map_none") <= kEven);
  CHECK(drawn_spread(stage, kMissingName, "detail_map_missing") <= kEven);
  std::filesystem::remove_all(folder);
}
