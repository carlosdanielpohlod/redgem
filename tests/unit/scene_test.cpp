#include <doctest/doctest.h>

#include <cmath>
#include <stdexcept>

#include "scene/scene.hpp"
#include "test_support.hpp"

using namespace redgem;
using redgem::test::kTolerance;

namespace {

constexpr int kMadeUpIndex = -7;  // what a broken file may hold

// The objects a skin's bone handles stand for.
std::vector<ObjectId> bone_ids(const Scene& scene, ObjectId skinned) {
  std::vector<ObjectId> ids;
  for (const ObjectHandle& bone : scene.at(skinned).joints) ids.push_back(scene.resolve(bone));
  return ids;
}

SceneDesc family() {
  SceneDesc desc;
  NodeDesc parent;
  parent.name = "Parent";
  parent.local.position = {0, 5, 0};
  parent.children = {1};
  parent.props = {{"tag", std::string("enemy")}};
  NodeDesc child;
  child.name = "Child";
  child.parent = 0;
  child.local.position = {1, 0, 0};
  child.props = {{"visible", false}};
  NodeDesc camera;
  camera.name = "Camera";
  camera.camera = CameraDesc{};
  desc.nodes = {parent, child, camera};
  return desc;
}

}  // namespace

TEST_CASE("scene objects keep names, tags and visibility from props") {
  const Scene scene = Scene::from_desc(family());
  CHECK(scene.size() == 3);
  CHECK(scene.find("Child") == 1);
  CHECK(scene.find("Nope") == kNoObject);
  CHECK(scene.find_all_by_tag("enemy") == std::vector<ObjectId>{0});
  CHECK_FALSE(scene.at(1).visible);
  CHECK(scene.main_camera() == 2);
}

TEST_CASE("an object's glow is as its materials' unless its prop says, and never below none") {
  constexpr double kBrighter = 2.5;
  constexpr double kBelowNone = -1.0;
  SceneDesc desc = family();
  desc.nodes[0].props["glow"] = kBrighter;
  desc.nodes[1].props["glow"] = kBelowNone;
  const Scene scene = Scene::from_desc(desc);
  CHECK(scene.at(0).glow == doctest::Approx(kBrighter));
  CHECK(scene.at(1).glow == 0.0f);
  CHECK(scene.at(2).glow == 1.0f);
}

TEST_CASE("world transforms follow the hierarchy") {
  Scene scene = Scene::from_desc(family());
  CHECK(approx_equal(scene.world_transform(1).position, Vec3{1, 5, 0}, kTolerance));
  scene.set_world_position(1, {0, 0, 0});
  CHECK(approx_equal(scene.at(1).local.position, Vec3{0, -5, 0}, kTolerance));
  scene.at(0).local.position = {0, 10, 0};
  CHECK(approx_equal(scene.world_transform(1).position, Vec3{0, 5, 0}, kTolerance));
}

TEST_CASE("runtime prefab copies keep the rest weights of their shared mesh") {
  constexpr int kMeshOffset = 1;
  constexpr float kRestWeight = 0.25f;
  SceneDesc assets;
  assets.meshes.resize(kMeshOffset + 1);
  assets.meshes.back().target_names = {"Smile"};
  assets.meshes.back().target_weights = {kRestWeight};
  NodeDesc face;
  face.mesh = 0;
  Scene scene;
  const auto first = scene.instantiate_rigid({face}, kMeshOffset, assets).front();
  const auto second = scene.instantiate_rigid({face}, kMeshOffset, assets).front();
  CHECK(scene.at(first).mesh == kMeshOffset);
  CHECK(scene.at(first).morph_names == std::vector<std::string>{"Smile"});
  REQUIRE(scene.at(first).morph_weights == std::vector<float>{kRestWeight});
  scene.at(first).morph_weights.front() = 1.0f;
  CHECK(scene.at(first).morph_rest == std::vector<float>{kRestWeight});
  CHECK(scene.at(second).morph_weights == std::vector<float>{kRestWeight});
}

TEST_CASE("destroying a parent destroys its children in two phases") {
  Scene scene = Scene::from_desc(family());
  scene.request_destroy(0);
  CHECK(scene.is_alive(0));  // still usable by on_destroy callbacks
  CHECK(scene.pending_destroy_ids() == std::vector<ObjectId>{0, 1});
  for (const ObjectId id : scene.pending_destroy_ids()) scene.finalize_destroy(id);
  CHECK_FALSE(scene.is_alive(0));
  CHECK_FALSE(scene.is_alive(1));
  CHECK(scene.find("Parent") == kNoObject);
  CHECK(scene.alive_ids() == std::vector<ObjectId>{2});
  scene.request_destroy(0);  // destroying twice is harmless
  CHECK(scene.pending_destroy_ids().empty());
}

TEST_CASE("invalid ids throw") { CHECK_THROWS_AS(Scene().at(0), std::out_of_range); }

TEST_CASE("an object's tint comes from its `tint` property and defaults to none") {
  SceneDesc desc;
  NodeDesc painted;
  painted.name = "Painted";
  painted.props["tint"] = std::string("#ff0000");
  NodeDesc plain;
  plain.name = "Plain";
  NodeDesc broken;
  broken.name = "Broken";
  broken.props["tint"] = std::string("red");  // not a color: ignored
  desc.nodes = {painted, plain, broken};
  const Scene scene = Scene::from_desc(desc);
  CHECK(scene.at(0).tint.x == doctest::Approx(1.0f));
  CHECK(scene.at(0).tint.y == doctest::Approx(0.0f));
  CHECK(scene.at(1).tint.y == doctest::Approx(1.0f));
  CHECK(scene.at(2).tint.z == doctest::Approx(1.0f));
}

TEST_CASE("a copied character is deformed by its own bones, not the template's") {
  SceneDesc desc;
  NodeDesc root;
  root.name = "Walker";
  root.children = {1, 2};
  NodeDesc bone;
  bone.name = "Bone";
  bone.parent = 0;
  NodeDesc body;
  body.name = "Body";
  body.parent = 0;
  body.skin = 0;
  NodeDesc outside;
  outside.name = "SharedBone";  // a joint that is not part of the copied subtree
  desc.nodes = {root, bone, body, outside};
  SkinDesc skin;
  skin.joints = {1, 3};
  skin.inverse_bind.resize(2);
  desc.skins = {skin};

  Scene scene = Scene::from_desc(desc);
  CHECK(bone_ids(scene, 2) == std::vector<ObjectId>{1, 3});
  const std::vector<ObjectId> copies = scene.clone(0);
  REQUIRE(copies.size() == 3);
  const ObjectId copied_bone = scene.at(copies[0]).children[0];
  const ObjectId copied_body = scene.at(copies[0]).children[1];
  CHECK(scene.at(copied_body).skin == 0);
  CHECK(bone_ids(scene, copied_body) == std::vector<ObjectId>{copied_bone, 3});
  CHECK(bone_ids(scene, 2) == std::vector<ObjectId>{1, 3});  // the template is untouched
}

TEST_CASE("objects cast shadows unless their props say not, and copies keep it") {
  SceneDesc desc;
  NodeDesc dome;
  dome.name = "SkyDome";
  dome.props = {{"cast_shadow", false}};
  NodeDesc plain;
  plain.name = "Plain";
  desc.nodes = {dome, plain};
  Scene scene = Scene::from_desc(desc);
  CHECK_FALSE(scene.at(0).cast_shadow);
  CHECK(scene.at(1).cast_shadow);
  CHECK_FALSE(scene.at(scene.clone(0).front()).cast_shadow);
}

TEST_CASE("objects read their range of visible distances from props, and copies keep it") {
  constexpr double kFrom = 15.0;
  constexpr double kTo = 45.0;
  SceneDesc desc;
  NodeDesc level;
  level.name = "CarMid";
  level.props = {{"visible_from", kFrom}, {"visible_to", kTo}};
  NodeDesc plain;
  plain.name = "Plain";
  desc.nodes = {level, plain};
  Scene scene = Scene::from_desc(desc);
  CHECK(scene.at(0).visible_from == doctest::Approx(kFrom));
  CHECK(scene.at(0).visible_to == doctest::Approx(kTo));
  CHECK(scene.at(1).visible_from == doctest::Approx(0.0));
  CHECK(std::isinf(scene.at(1).visible_to));  // no limit unless the scene sets one
  const ObjectId copy = scene.clone(0).front();
  CHECK(scene.at(copy).visible_to == doctest::Approx(kTo));
}

TEST_CASE("an index names one of so many things only from zero up to their count") {
  CHECK(is_index_of(0, 1));
  CHECK(is_index_of(2, 3));
  CHECK_FALSE(is_index_of(3, 3));
  CHECK_FALSE(is_index_of(kNoIndex, 3));
  CHECK_FALSE(is_index_of(kMadeUpIndex, 3));
  CHECK_FALSE(is_index_of(0, 0));
}

TEST_CASE("what is destroyed is no longer found, by name, by tag or as the camera") {
  Scene scene = Scene::from_desc(family());
  const ObjectId parent = scene.find("Parent");
  const ObjectId camera = scene.main_camera();
  REQUIRE(parent != kNoObject);
  REQUIRE(camera == scene.find("Camera"));
  CHECK(scene.find_all_by_tag("enemy") == std::vector<ObjectId>{parent});
  CHECK(scene.pending_destroy_ids().empty());

  scene.request_destroy(camera);
  CHECK(scene.pending_destroy_ids() == std::vector<ObjectId>{camera});
  CHECK(scene.main_camera() == camera);  // still there until the step ends
  scene.finalize_destroy(camera);
  scene.finalize_destroy(parent);
  CHECK(scene.pending_destroy_ids().empty());
  CHECK(scene.main_camera() == kNoObject);
  CHECK(scene.find("Parent") == kNoObject);
  CHECK(scene.find_all_by_tag("enemy").empty());
}

TEST_CASE("what is under a prefab is a prefab too, and prefabs are not found by their tag") {
  SceneDesc desc = family();
  desc.nodes[0].props["prefab"] = true;
  desc.nodes[1].props["tag"] = std::string("enemy");
  const Scene scene = Scene::from_desc(desc);
  CHECK(scene.is_prefab(scene.find("Parent")));
  CHECK(scene.is_prefab(scene.find("Child")));
  CHECK_FALSE(scene.is_prefab(scene.find("Camera")));
  CHECK(scene.find_all_by_tag("enemy").empty());
  CHECK(scene.find("Child") != kNoObject);  // by name, a template is found
}

TEST_CASE("a chosen camera is the main one while it is alive, and a new scene has none chosen") {
  SceneDesc desc = family();
  NodeDesc second;
  second.name = "Second";
  second.camera = CameraDesc{};
  desc.nodes.push_back(second);
  Scene scene = Scene::from_desc(desc);
  const ObjectId first = scene.find("Camera");
  const ObjectId chosen = scene.find("Second");
  REQUIRE(scene.main_camera() == first);

  scene.choose_main_camera(chosen);
  CHECK(scene.main_camera() == chosen);
  scene.choose_main_camera(kNoObject);  // back to the scene's first camera
  CHECK(scene.main_camera() == first);

  scene.choose_main_camera(chosen);
  scene.at(chosen).camera.reset();  // no longer a camera: the first one shows the game
  CHECK(scene.main_camera() == first);
  scene.at(chosen).camera = CameraDesc{};
  CHECK(scene.main_camera() == chosen);
  scene.request_destroy(chosen);
  scene.finalize_destroy(chosen);
  CHECK(scene.main_camera() == first);
  CHECK(Scene::from_desc(desc).main_camera() == first);
}

TEST_CASE("an object cannot go under itself or under what it carries") {
  const Scene scene = Scene::from_desc(family());
  const ObjectId parent = scene.find("Parent");
  const ObjectId child = scene.find("Child");
  CHECK(scene.would_cycle(parent, parent));
  CHECK(scene.would_cycle(parent, child));
  CHECK_FALSE(scene.would_cycle(child, parent));
  CHECK_FALSE(scene.would_cycle(child, scene.find("Camera")));
  CHECK_FALSE(scene.would_cycle(child, kNoObject));
}

TEST_CASE("a new parent keeps an object where it is in the world, or where it is relative to it") {
  constexpr float kQuarterTurn = 90.0f;
  const Vec3 parent_place{0, 5, 0};
  const Vec3 child_place{1, 5, 0};
  Scene scene = Scene::from_desc(family());
  const ObjectId parent = scene.find("Parent");
  const ObjectId child = scene.find("Child");
  const ObjectId camera = scene.find("Camera");
  scene.at(camera).local.position = {2, 0, 0};
  scene.at(camera).local.rotation = quat_from_euler_degrees({0, kQuarterTurn, 0});
  REQUIRE(approx_equal(scene.world_transform(child).position, child_place, kTolerance));

  scene.set_parent(child, camera, true);
  CHECK(scene.at(child).parent == camera);
  CHECK(scene.at(camera).children == std::vector<ObjectId>{child});
  CHECK(scene.at(parent).children.empty());
  CHECK(approx_equal(scene.world_transform(child).position, child_place, kTolerance));

  const Vec3 under_camera = scene.at(child).local.position;
  scene.set_parent(child, parent, false);  // the same place relative to Parent as to the camera
  CHECK(approx_equal(scene.at(child).local.position, under_camera, kTolerance));
  CHECK(approx_equal(scene.world_transform(child).position, parent_place + under_camera, kTolerance));

  const Vec3 moved = scene.world_transform(child).position;
  scene.set_parent(child, kNoObject, true);
  CHECK(scene.at(child).parent == kNoObject);
  CHECK(scene.at(parent).children.empty());
  CHECK(approx_equal(scene.at(child).local.position, moved, kTolerance));
}

TEST_CASE("a part taken out of a copy is the root of a copy of its own") {
  Scene scene = Scene::from_desc(family());
  const std::vector<ObjectId> copies = scene.clone(scene.find("Parent"));
  REQUIRE(copies.size() == 2);
  const ObjectId root = copies[0];
  const ObjectId part = copies[1];
  REQUIRE(scene.at(part).copy_root == root);
  scene.set_parent(root, scene.find("Camera"), true);  // the root of a copy stays one
  CHECK(scene.at(root).copy_root == root);
  CHECK(scene.at(part).copy_root == root);
  scene.set_parent(part, kNoObject, true);
  CHECK(scene.at(part).copy_root == part);
  CHECK(scene.at(root).copy_root == root);
}

TEST_CASE("wind sways an object's foliage unless it says not to, or a skeleton moves it") {
  SceneDesc desc;
  NodeDesc tree;
  tree.name = "Tree";
  NodeDesc fence;
  fence.name = "Fence";
  fence.props = {{"sway", false}};
  NodeDesc samurai;
  samurai.name = "Samurai";
  samurai.skin = 0;
  NodeDesc flag;
  flag.name = "Flag";
  flag.skin = 0;
  flag.props = {{"sway", true}};
  desc.nodes = {tree, fence, samurai, flag};
  desc.skins = {SkinDesc{}};
  const Scene scene = Scene::from_desc(desc);
  CHECK(scene.at(0).sways);
  CHECK_FALSE(scene.at(1).sways);
  CHECK_FALSE(scene.at(2).sways);  // a character's hair follows its head
  CHECK(scene.at(3).sways);
}

TEST_CASE("a node's own shape key weights are where its keys start and rest, over its mesh's") {
  constexpr float kMeshWeight = 0.25f;
  constexpr float kNodeWeight = 0.75f;
  SceneDesc desc;
  desc.meshes.resize(1);
  desc.meshes[0].target_names = {"Smile", "Blink"};
  desc.meshes[0].target_weights = {kMeshWeight, kMeshWeight};
  NodeDesc own;
  own.mesh = 0;
  own.morph_weights = {kNodeWeight, 0.0f};
  NodeDesc plain;
  plain.mesh = 0;
  NodeDesc misfit;  // weights for keys its mesh does not have: the mesh's are taken
  misfit.mesh = 0;
  misfit.morph_weights = {kNodeWeight};
  desc.nodes = {own, plain, misfit};
  const Scene scene = Scene::from_desc(desc);
  CHECK(scene.at(0).morph_weights == std::vector<float>{kNodeWeight, 0.0f});
  CHECK(scene.at(0).morph_rest == std::vector<float>{kNodeWeight, 0.0f});
  CHECK(scene.at(1).morph_weights == std::vector<float>{kMeshWeight, kMeshWeight});
  CHECK(scene.at(2).morph_weights == std::vector<float>{kMeshWeight, kMeshWeight});
  // A prefab's copies start where their node does too.
  Scene copies;
  const ObjectId copy = copies.instantiate_rigid({own}, 0, desc).front();
  CHECK(copies.at(copy).morph_weights == std::vector<float>{kNodeWeight, 0.0f});
}
