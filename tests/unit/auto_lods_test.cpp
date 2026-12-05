#include "scene/auto_lods.hpp"

#include <doctest/doctest.h>

#include <string>

#include "detail_meshes.hpp"
#include "scene/props.hpp"
#include "scene/scatter.hpp"
#include "scene/scene.hpp"

using namespace redgem;

namespace {

constexpr int kCells = 24;
constexpr int kSheet = 0;
constexpr double kOwnRadius = 3.0;
constexpr double kTint = 0.5;

NodeDesc mesh_node(const std::string& name, int mesh) {
  NodeDesc node;
  node.name = name;
  node.mesh = mesh;
  return node;
}

// A scene of one sheet, and the objects of it `nodes` adds.
SceneDesc sheet_scene(std::vector<NodeDesc> nodes) {
  SceneDesc scene;
  scene.materials.emplace_back();
  scene.meshes.push_back(test::rolling_sheet(kCells, 0));
  scene.nodes = std::move(nodes);
  return scene;
}

double number(const NodeDesc& node, const char* key) { return get_number(node.props, key).value_or(0.0); }

}  // namespace

TEST_CASE("an object of a mesh with levels gets a child for each, drawn by its size on screen") {
  NodeDesc sheet = mesh_node("Sheet", kSheet);
  sheet.props[props::kTint] = kTint;
  SceneDesc scene = sheet_scene({sheet});
  const auto_lods::Added added = auto_lods::add_levels(scene, {});
  REQUIRE(added.levels >= 2);
  CHECK(added.meshes == 1);
  CHECK(added.objects == 1);
  CHECK(scene.meshes.size() == 1 + added.levels);
  const NodeDesc& owner = scene.nodes.front();
  REQUIRE(owner.children.size() == added.levels);
  CHECK(number(owner, props::kLodRadius) > 0.0);
  CHECK(get_bool(owner.props, props::kLodMade).value_or(false));  // its switches move with the quality
  double nearer = number(owner, props::kScreenSizeFrom);
  CHECK(nearer > 0.0);
  for (std::size_t level = 0; level < owner.children.size(); ++level) {
    const NodeDesc& child = scene.nodes[static_cast<std::size_t>(owner.children[level])];
    CHECK(child.name == "Sheet LOD " + std::to_string(level + 1));
    CHECK(child.parent == 0);
    CHECK(child.mesh == static_cast<int>(1 + level));
    CHECK(number(child, props::kLodLevel) == static_cast<double>(level + 1));
    CHECK(number(child, props::kScreenSizeTo) == doctest::Approx(nearer));
    CHECK(number(child, props::kTint) == kTint);  // drawn as its object is
    CHECK(get_bool(child.props, props::kLodMade).value_or(false));
    nearer = number(child, props::kScreenSizeFrom);
  }
  CHECK(nearer == 0.0);  // the last level is drawn however small the object looks
  CHECK(auto_lods::has_levels(scene, owner));
}

TEST_CASE("an object with levels of its own, a skinned one or a view model's gets none") {
  NodeDesc shipped = mesh_node("Shipped", kSheet);
  shipped.props[props::kLodRadius] = kOwnRadius;
  NodeDesc skinned = mesh_node("Skinned", kSheet);
  skinned.skin = 0;
  NodeDesc weapon = mesh_node("Weapon", kSheet);
  weapon.props[props::kViewModel] = true;
  SceneDesc scene = sheet_scene({shipped, skinned, weapon});
  const auto_lods::Added added = auto_lods::add_levels(scene, {});
  CHECK(added.meshes == 0);  // levels no object would be drawn with are not made
  CHECK(added.objects == 0);
  CHECK(scene.nodes.size() == 3);
  CHECK(number(scene.nodes.front(), props::kLodRadius) == kOwnRadius);
}

TEST_CASE("a terrain, whose ground layers are bound to its own mesh, gets no levels") {
  NodeDesc ground = mesh_node("Ground", kSheet);
  ground.props[props::kTerrainLayers] = std::string("ground");
  SceneDesc scene = sheet_scene({ground});
  const auto_lods::Added added = auto_lods::add_levels(scene, {});
  CHECK(added.levels == 0);
  CHECK(scene.nodes.size() == 1);
  CHECK_FALSE(auto_lods::has_levels(scene, scene.nodes.front()));
}

TEST_CASE("a mesh drawn see-through gets no levels") {
  SceneDesc scene = sheet_scene({mesh_node("Glass", kSheet)});
  scene.materials.front().alpha_mode = AlphaMode::Blend;
  const auto_lods::Added added = auto_lods::add_levels(scene, {});
  CHECK(added.levels == 0);
  CHECK(scene.meshes.size() == 1);
  CHECK(scene.nodes.size() == 1);
}

TEST_CASE("a template's levels go with its scattered copies, nearest first") {
  SceneDesc desc = sheet_scene({mesh_node("Grass", kSheet)});
  auto_lods::add_levels(desc, {});
  const Scene scene = Scene::from_desc(desc);
  const std::vector<ScatterDetail> details = scatter_details(scene, scene.at(0));
  REQUIRE(details.size() == desc.nodes.front().children.size());
  for (std::size_t level = 0; level < details.size(); ++level) {
    const NodeDesc& child = desc.nodes[static_cast<std::size_t>(desc.nodes.front().children[level])];
    CHECK(details[level].mesh == child.mesh);
    CHECK(details[level].below == doctest::Approx(number(child, props::kScreenSizeTo)));
    CHECK(details[level].radius == doctest::Approx(number(child, props::kLodRadius)));
    CHECK(details[level].made);
    if (level > 0) CHECK(details[level].below < details[level - 1].below);
  }
}

TEST_CASE("what adding levels did reads as a sentence") {
  CHECK(auto_lods::summary({2, 5, 7}) == "2 meshes got 5 levels of detail (7 objects)");
}
