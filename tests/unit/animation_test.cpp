#include <doctest/doctest.h>

#include <cmath>

#include "scene/animation/animation.hpp"
#include "test_support.hpp"

using namespace redgem;
using redgem::test::kTolerance;

namespace {

constexpr float kHalfTurn = 3.14159265f;

AnimationChannel slide() {
  AnimationChannel channel;
  channel.node = 0;
  channel.path = AnimationPath::Translation;
  channel.times = {0.0f, 1.0f, 2.0f};
  channel.values = {0, 0, 0, 10, 0, 0, 10, 4, 0};
  return channel;
}

}  // namespace

TEST_CASE("keys are interpolated, and held before the first and after the last") {
  const AnimationChannel channel = slide();
  CHECK(sample_channel(channel, 0.5f)[0] == doctest::Approx(5.0f));
  CHECK(sample_channel(channel, 1.5f)[1] == doctest::Approx(2.0f));
  CHECK(sample_channel(channel, -1.0f)[0] == doctest::Approx(0.0f));
  CHECK(sample_channel(channel, 9.0f)[1] == doctest::Approx(4.0f));
  CHECK(sample_channel(AnimationChannel{}, 1.0f)[0] == doctest::Approx(0.0f));  // no keys
}

TEST_CASE("rotations blend along the shortest arc and stay normalized") {
  AnimationChannel channel;
  channel.path = AnimationPath::Rotation;
  channel.times = {0.0f, 1.0f};
  const Quat quarter = quat_from_axis_angle(Vec3::up(), kHalfTurn / 2.0f);
  // The second key is written as -q: the same rotation, the long way round if blended naively.
  channel.values = {0, 0, 0, 1, -quarter.x, -quarter.y, -quarter.z, -quarter.w};
  const auto half = sample_channel(channel, 0.5f);
  const float length = std::sqrt(half[0] * half[0] + half[1] * half[1] + half[2] * half[2] + half[3] * half[3]);
  CHECK(length == doctest::Approx(1.0f));
  const Quat eighth = quat_from_axis_angle(Vec3::up(), kHalfTurn / 4.0f);
  CHECK(std::fabs(half[1]) == doctest::Approx(std::fabs(eighth.y)).epsilon(0.01));
  CHECK(std::fabs(half[3]) == doctest::Approx(std::fabs(eighth.w)).epsilon(0.01));
}

TEST_CASE("cubic-spline keys are sampled on their Hermite curve exactly") {
  AnimationChannel channel;
  channel.path = AnimationPath::Translation;
  channel.times = {0.0f, 1.0f};
  channel.values = {0, 0, 0, 1, 0, 0};
  channel.spline_tangents.assign(12, 0.0f);  // zero tangents: an ease-in-out from 0 to 1
  // At 0.3 the curve is at 3t^2 - 2t^3 = 0.216; eight linear keys laid along it would give
  // 0.2203125 there, between their keys at 0.25 and 0.375.
  CHECK(sample_channel(channel, 0.3f)[0] == doctest::Approx(0.216f));
  CHECK(std::fabs(sample_channel(channel, 0.3f)[0] - 0.2203125f) > 0.004f);
  CHECK(sample_channel(channel, 0.0f)[0] == doctest::Approx(0.0f));
  CHECK(sample_channel(channel, 1.0f)[0] == doctest::Approx(1.0f));
  CHECK(sample_channel(channel, -1.0f)[0] == doctest::Approx(0.0f));  // held before the first key
  CHECK(sample_channel(channel, 9.0f)[0] == doctest::Approx(1.0f));   // and after the last

  // Tangents that do not fit the keys are no spline at all: the keys join by a straight line.
  channel.spline_tangents = {1.0f, 2.0f, 3.0f};
  CHECK(sample_channel(channel, 0.5f)[0] == doctest::Approx(0.5f));
}

TEST_CASE("a cubic spline meets its keys from both sides") {
  AnimationChannel channel;
  channel.path = AnimationPath::Translation;
  channel.times = {0.0f, 1.0f, 2.0f};
  channel.values = {0, 0, 0, 1, 0, 0, 1, 0, 0};
  // In- and out-tangent a key: the middle key is arrived at fast and left backwards, so the curve
  // turns there, but its value is the key's from either side.
  channel.spline_tangents = {0, 0, 0, 0, 0, 0, 2, 0, 0, -1, 0, 0, 0, 0, 0, 0, 0, 0};
  CHECK(sample_channel(channel, 1.0f)[0] == doctest::Approx(1.0f));
  CHECK(std::fabs(sample_channel(channel, 0.999f)[0] - 1.0f) < 0.01f);
  CHECK(std::fabs(sample_channel(channel, 1.001f)[0] - 1.0f) < 0.01f);
}

TEST_CASE("a cubic spline of rotations is sampled on its curve and scaled to length 1") {
  AnimationChannel channel;
  channel.path = AnimationPath::Rotation;
  channel.times = {0.0f, 1.0f};
  const float half = std::sqrt(0.5f);
  channel.values = {0, 0, 0, 1, 0, half, 0, half};  // no turn to a quarter turn about y
  channel.spline_tangents.assign(16, 0.0f);          // flat at both ends
  const auto at = sample_channel(channel, 0.3f);
  const float length = std::sqrt(at[0] * at[0] + at[1] * at[1] + at[2] * at[2] + at[3] * at[3]);
  CHECK(length == doctest::Approx(1.0f));
  // The Hermite curve at 0.3, scaled to length 1: eased in, so turned less than a blend would.
  CHECK(at[1] == doctest::Approx(0.16092534f));
  CHECK(at[3] == doctest::Approx(0.98696658f));
  CHECK(sample_channel(channel, 0.0f)[3] == doctest::Approx(1.0f));
  CHECK(sample_channel(channel, 1.0f)[1] == doctest::Approx(half));
}

TEST_CASE("cubic-spline shape-key weights are sampled on their curve") {
  AnimationChannel channel;
  channel.path = AnimationPath::Weights;
  channel.times = {0.0f, 1.0f};
  channel.values = {0, 1, 1, 0};            // two shape keys trading places
  channel.spline_tangents.assign(8, 0.0f);  // flat at both ends
  const std::vector<float> weights = sample_weights(channel, 0.3f);
  REQUIRE(weights.size() == 2);
  CHECK(weights[0] == doctest::Approx(0.216f));
  CHECK(weights[1] == doctest::Approx(0.784f));
}

TEST_CASE("a clip poses its nodes and loops") {
  SceneDesc desc;
  NodeDesc mover;
  mover.name = "Mover";
  desc.nodes = {mover, mover};
  Scene scene = Scene::from_desc(desc);
  AnimationDesc clip;
  clip.duration = 2.0f;
  clip.channels = {slide()};
  AnimationChannel gone = slide();
  gone.node = 7;  // not in the scene: ignored
  clip.channels.push_back(gone);

  apply_animation(clip, 0.5f, scene);
  CHECK(scene.at(0).local.position.x == doctest::Approx(5.0f));
  apply_animation(clip, 2.5f, scene);  // one loop later
  CHECK(scene.at(0).local.position.x == doctest::Approx(5.0f));
  CHECK(approx_equal(scene.at(1).local.position, Vec3::zero(), kTolerance));  // untouched
}

TEST_CASE("copies of animated nodes move like the original, each at its own offset") {
  constexpr float kOffset = 0.5f;
  SceneDesc desc;
  NodeDesc root;
  root.name = "Character";
  root.children = {1};
  NodeDesc bone;
  bone.name = "Bone";
  bone.parent = 0;
  desc.nodes = {root, bone};
  Scene scene = Scene::from_desc(desc);
  AnimationDesc clip;
  clip.duration = 2.0f;
  AnimationChannel bone_slide = slide();
  bone_slide.node = 1;
  AnimationChannel root_slide = slide();  // also animates the character's root
  clip.channels = {bone_slide, root_slide};

  const std::vector<ObjectId> copy = scene.clone(0);
  REQUIRE(copy.size() == 2);
  scene.at(copy[0]).local.position = {100.0f, 0.0f, 0.0f};  // where the copy was put
  const std::vector<ObjectId> copy_of_copy = scene.clone(copy[0]);
  scene.at(copy_of_copy[0]).animation_offset = kOffset;
  CHECK(scene.copies_of(1) == std::vector<ObjectId>{copy[1], copy_of_copy[1]});

  apply_animation(clip, 0.5f, scene);
  CHECK(scene.at(1).local.position.x == doctest::Approx(5.0f));
  CHECK(scene.at(copy[1]).local.position.x == doctest::Approx(5.0f));
  CHECK(scene.at(copy_of_copy[1]).local.position.x == doctest::Approx(10.0f));  // half a second ahead
  CHECK(scene.at(0).local.position.x == doctest::Approx(5.0f));
  CHECK(scene.at(copy[0]).local.position.x == doctest::Approx(100.0f));  // a copy's root stays put

  scene.finalize_destroy(copy[1]);
  CHECK(scene.copies_of(1) == std::vector<ObjectId>{copy_of_copy[1]});
}

namespace {

constexpr ObjectId kRoot = 0;
constexpr ObjectId kChild = 1;
constexpr ObjectId kStranger = 2;

// A root holding a child, and a third node on its own.
Scene family() {
  SceneDesc desc;
  desc.nodes.resize(3);
  desc.nodes[kRoot].children = {kChild};
  desc.nodes[kChild].parent = kRoot;
  return Scene::from_desc(desc);
}

}  // namespace

TEST_CASE("a character's clip nodes are its own and what it holds, a copy's those it was copied from") {
  Scene scene = family();
  CHECK(clip_nodes(scene, kRoot) == std::vector<int>{kRoot, kChild});
  CHECK(clip_nodes(scene, kStranger) == std::vector<int>{kStranger});
  const std::vector<ObjectId> copy = scene.clone(kRoot);
  REQUIRE(copy.size() == 2);
  CHECK(clip_nodes(scene, copy.front()) == std::vector<int>{kRoot, kChild});
}

TEST_CASE("a clip laid over some nodes only leaves the others where they are") {
  Scene scene = family();
  AnimationDesc clip;
  clip.duration = 2.0f;
  for (const ObjectId node : {kChild, kStranger}) {
    AnimationChannel channel = slide();
    channel.node = node;
    clip.channels.push_back(channel);
  }
  PoseOptions options;
  options.nodes = clip_nodes(scene, kRoot);
  apply_animation(clip, 1.0f, scene, options);
  CHECK(scene.at(kChild).local.position.x == doctest::Approx(10.0f));
  CHECK(scene.at(kStranger).local.position.x == doctest::Approx(0.0f));
}
