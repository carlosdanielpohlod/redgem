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
