// A tool's camera moving along a straight line (`redgem shot --to`).
#include <doctest/doctest.h>

#include "project/tool_play.hpp"

using namespace redgem;
using namespace redgem::tools;

namespace {

const CameraPose kStart{{0.0f, 2.0f, 0.0f}, {0.0f, 2.0f, -10.0f}};
const Vec3 kEnd{20.0f, 2.0f, 0.0f};

}  // namespace

TEST_CASE("a camera moved along its way starts at --from, ends at --to, and keeps looking the same way") {
  const CameraPose first = pose_along(kStart, kEnd, 0.0f);
  CHECK(first.from.x == doctest::Approx(0.0f));
  CHECK(first.look_at.z == doctest::Approx(-10.0f));
  const CameraPose half = pose_along(kStart, kEnd, 0.5f);
  CHECK(half.from.x == doctest::Approx(10.0f));
  CHECK(half.look_at.x == doctest::Approx(10.0f));
  CHECK(half.look_at.z == doctest::Approx(-10.0f));
  CHECK(pose_along(kStart, kEnd, 1.0f).from.x == doctest::Approx(20.0f));
  CHECK(pose_along(kStart, kEnd, 3.0f).from.x == doctest::Approx(20.0f));  // never past the end
}

TEST_CASE("the camera a pose placed is moved where asked, and a scene without one is left alone") {
  SceneDesc desc;
  place_camera(desc, kStart);
  Scene scene = Scene::from_desc(desc);
  CHECK(move_placed_camera(scene, pose_along(kStart, kEnd, 0.5f)));
  CHECK(scene.world_transform(scene.find(kPoseCameraName)).position.x == doctest::Approx(10.0f));
  Scene empty = Scene::from_desc(SceneDesc{});
  CHECK_FALSE(move_placed_camera(empty, kStart));  // (nothing to move)
  CHECK(empty.find(kPoseCameraName) == kNoObject);
}

namespace {

// A scene of two cameras with lenses of their own, and a rock between them.
SceneDesc two_cameras() {
  SceneDesc scene;
  NodeDesc first;
  first.name = "First";
  first.camera = CameraDesc{};
  first.camera->fov_y_radians = degrees_to_radians(50.0f);
  scene.nodes.push_back(first);
  NodeDesc rock;
  rock.name = "Rock";
  scene.nodes.push_back(rock);
  NodeDesc second;
  second.name = "Second";
  second.camera = CameraDesc{};
  second.camera->fov_y_radians = degrees_to_radians(35.0f);
  scene.nodes.push_back(second);
  return scene;
}

float lens_of(const SceneDesc& scene, const char* name) {
  for (const NodeDesc& node : scene.nodes) {
    if (node.name == name && node.camera) return radians_to_degrees(node.camera->fov_y_radians);
  }
  return -1.0f;  // no camera of that name
}

}  // namespace

TEST_CASE("a shot's fov is the lens of the camera that shows it: placed, named, or the scene's first") {
  SceneDesc placed = two_cameras();
  PlayRequest pose;
  pose.pose = kStart;
  pose.fov_degrees = 90.0f;
  CHECK_FALSE(choose_camera(placed, pose).has_value());
  CHECK(lens_of(placed, kPoseCameraName) == doctest::Approx(90.0f));
  CHECK(lens_of(placed, "First") == doctest::Approx(-1.0f));  // left out, as a pose leaves it

  SceneDesc named = two_cameras();
  PlayRequest by_name;
  by_name.camera = "Second";
  by_name.fov_degrees = 30.0f;
  CHECK_FALSE(choose_camera(named, by_name).has_value());
  CHECK(lens_of(named, "Second") == doctest::Approx(30.0f));
  CHECK(lens_of(named, "First") == doctest::Approx(-1.0f));

  SceneDesc plain = two_cameras();
  PlayRequest first;
  first.fov_degrees = 60.0f;
  CHECK_FALSE(choose_camera(plain, first).has_value());
  CHECK(lens_of(plain, "First") == doctest::Approx(60.0f));
  CHECK(lens_of(plain, "Second") == doctest::Approx(35.0f));  // not the showing camera: its own
}

TEST_CASE("without a fov the showing camera keeps its own lens, and a fov with no camera is refused") {
  SceneDesc plain = two_cameras();
  CHECK_FALSE(choose_camera(plain, PlayRequest{}).has_value());
  CHECK(lens_of(plain, "First") == doctest::Approx(50.0f));

  SceneDesc placed = two_cameras();
  PlayRequest pose;
  pose.pose = kStart;
  CHECK_FALSE(choose_camera(placed, pose).has_value());
  CHECK(lens_of(placed, kPoseCameraName) == doctest::Approx(0.0f));  // unset: the default 45

  SceneDesc empty;
  PlayRequest lens;
  lens.fov_degrees = 90.0f;
  const auto problem = choose_camera(empty, lens);
  REQUIRE(problem.has_value());
  CHECK(problem->find("--fov") != std::string::npos);
}
