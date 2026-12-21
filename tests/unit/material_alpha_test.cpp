#include <doctest/doctest.h>

#include <optional>
#include <vector>

#include "render/material_alpha.hpp"

using namespace redgem;
using namespace redgem::render_math;

namespace {

constexpr float kWind = 0.4f;
constexpr float kMaskCutoff = 0.6f;
constexpr int kSomeImage = 3;  // index of a texture
constexpr AlphaPass kEveryPass[] = {AlphaPass::Shadow, AlphaPass::Opaque, AlphaPass::SeeThrough};

MaterialDesc material(AlphaMode mode, bool textured) {
  MaterialDesc desc;
  desc.alpha_mode = mode;
  desc.alpha_cutoff = kMaskCutoff;
  if (textured) desc.base_color_image = kSomeImage;
  return desc;
}

// A plant's leaves: a textured material its custom properties call foliage.
MaterialDesc leaves(AlphaMode mode) {
  MaterialDesc desc = material(mode, true);
  desc.foliage = true;
  return desc;
}

}  // namespace

TEST_CASE("opaque materials are drawn whole, still and one-sided, and never again see-through") {
  const MaterialDesc wall = material(AlphaMode::Opaque, true);
  const AlphaTest test = alpha_test(wall, kWind, AlphaPass::Opaque);
  CHECK(test.cutoff == kNoCutoff);
  CHECK(test.ceiling == kNoCeiling);
  CHECK(test.sway == kNoWind);
  CHECK_FALSE(test.two_sided);
  CHECK_FALSE(test.mixed);
  CHECK_FALSE(drawn_see_through(wall));
}

TEST_CASE("cut-out materials use their own cutoff in every pass and sway only when foliage") {
  for (const AlphaPass pass : kEveryPass) {
    const AlphaTest leaf = alpha_test(leaves(AlphaMode::Mask), kWind, pass);
    CHECK(leaf.cutoff == doctest::Approx(kMaskCutoff));
    CHECK(leaf.sway == doctest::Approx(kWind));
    CHECK(leaf.two_sided);
    const AlphaTest fur = alpha_test(material(AlphaMode::Mask, true), kWind, pass);
    CHECK(fur.cutoff == doctest::Approx(kMaskCutoff));
    CHECK(fur.sway == kNoWind);
    const AlphaTest plain = alpha_test(material(AlphaMode::Mask, false), kWind, pass);
    CHECK(plain.cutoff == doctest::Approx(kMaskCutoff));
    CHECK(plain.sway == kNoWind);
    CHECK(plain.two_sided);
  }
  CHECK_FALSE(drawn_see_through(material(AlphaMode::Mask, true)));
}

TEST_CASE("blended materials: their nearly opaque core with the opaque surfaces, the rest mixed afterwards") {
  const MaterialDesc hair = material(AlphaMode::Blend, true);
  CHECK(drawn_see_through(hair));
  const AlphaTest core = alpha_test(hair, kWind, AlphaPass::Opaque);
  CHECK(core.cutoff == doctest::Approx(kBlendCore));
  CHECK(core.ceiling == kNoCeiling);
  CHECK_FALSE(core.mixed);
  const AlphaTest rest = alpha_test(hair, kWind, AlphaPass::SeeThrough);
  CHECK(rest.cutoff == doctest::Approx(kInvisibleAlpha));
  CHECK(rest.ceiling == doctest::Approx(kBlendCore));  // what the core drew is not drawn again
  CHECK(rest.mixed);
  CHECK(rest.two_sided);        // a card, seen from both sides
  CHECK(rest.sway == kNoWind);  // a texture's alpha does not make it foliage
}

TEST_CASE("blended foliage is drawn on both sides and sways") {
  const AlphaTest rest = alpha_test(leaves(AlphaMode::Blend), kWind, AlphaPass::SeeThrough);
  CHECK(rest.two_sided);
  CHECK(rest.sway == doctest::Approx(kWind));
}

TEST_CASE("a material nothing has found foliage is not, whatever its texture's alpha") {
  constexpr float kTranslucency = 0.7f;
  for (const AlphaMode mode : {AlphaMode::Mask, AlphaMode::Blend}) {
    const MaterialDesc unsaid = material(mode, true);  // (as loaded: with_found_foliage has not looked)
    CHECK(alpha_test(unsaid, kWind, AlphaPass::Opaque).sway == kNoWind);
    CHECK(translucency_of(unsaid, kTranslucency) == kNoTranslucency);
  }
}

TEST_CASE("leaves are found foliage, scattered or placed by hand; fur, glass and what is said not are not") {
  MaterialDesc said_not = material(AlphaMode::Mask, true);
  said_not.foliage = false;
  const std::vector<MaterialDesc> loaded = {material(AlphaMode::Mask, true),    // a hand-placed tree's leaves
                                            material(AlphaMode::Mask, true),    // a scattered plant's
                                            material(AlphaMode::Blend, true),   // scattered grass cards
                                            material(AlphaMode::Blend, true),   // hand-placed window glass
                                            material(AlphaMode::Mask, true),    // a deer's fur, on its skeleton
                                            material(AlphaMode::Mask, false),   // untextured: a fence of color
                                            material(AlphaMode::Opaque, true),  // a rock
                                            said_not};
  const std::vector<bool> planted = {false, true, true, false, false, true, true, true};
  const std::vector<bool> skinned = {false, false, false, false, true, false, false, false};
  const std::vector<MaterialDesc> drawn = with_found_foliage(loaded, planted, skinned);
  const std::vector<std::optional<bool>> expected = {true,         true,         true,         std::nullopt,
                                                     std::nullopt, std::nullopt, std::nullopt, false};
  for (std::size_t i = 0; i < expected.size(); ++i) {
    INFO("material ", i);
    CHECK(drawn[i].foliage == expected[i]);
  }
  CHECK(with_found_foliage(loaded, {}, {}).size() == loaded.size());  // (fewer marks than materials)
}

TEST_CASE("a material is skinned when a mesh a skeleton poses is drawn with it") {
  SceneDesc scene;
  scene.materials.resize(4);
  PrimitiveDesc fur;
  fur.material = 1;
  fur.joints = {0, 0, 0, 0};
  PrimitiveDesc leaf;
  leaf.material = 2;
  PrimitiveDesc unposed = leaf;  // joints left on a tree whose skeleton was taken away
  unposed.material = 3;
  unposed.joints = {0, 0, 0, 0};
  scene.meshes.resize(3);
  scene.meshes[0].primitives = {fur};   // a deer
  scene.meshes[1].primitives = {leaf};  // a tree
  scene.meshes[2].primitives = {unposed};
  scene.skins.resize(1);
  scene.nodes.resize(3);
  scene.nodes[0].mesh = 0;
  scene.nodes[0].skin = 0;
  scene.nodes[1].mesh = 1;
  scene.nodes[2].mesh = 2;
  CHECK(skinned_materials(scene) == std::vector<bool>{false, true, false, false});
}

TEST_CASE("the materials as drawn change their foliage when one is found, said or lost, or materials come or go") {
  const std::vector<MaterialDesc> loaded = {material(AlphaMode::Mask, true), material(AlphaMode::Opaque, true)};
  const std::vector<MaterialDesc> found = with_found_foliage(loaded, {}, {});
  CHECK_FALSE(foliage_changed(found, with_found_foliage(loaded, {}, {})));
  CHECK(foliage_changed(loaded, found));
  CHECK(foliage_changed(found, with_found_foliage(loaded, {}, {true})));  // put on a skeleton
  CHECK(foliage_changed({}, found));
}

TEST_CASE("blended textures cast cut-out shadows; untextured ones (glass) whole shadows") {
  CHECK(alpha_test(material(AlphaMode::Blend, true), kWind, AlphaPass::Shadow).cutoff ==
        doctest::Approx(kBlendShadowCutoff));
  const AlphaTest glass = alpha_test(material(AlphaMode::Blend, false), kWind, AlphaPass::Shadow);
  CHECK(glass.cutoff == kNoCutoff);
  CHECK(glass.sway == kNoWind);
  CHECK_FALSE(glass.two_sided);
}

TEST_CASE("a dithered blended material is drawn once, with the opaque surfaces, by a pattern of its alpha") {
  MaterialDesc fur = material(AlphaMode::Blend, true);
  fur.dithered = true;
  CHECK_FALSE(drawn_see_through(fur));
  CHECK(alpha_test(fur, kWind, AlphaPass::Opaque).dithered);
  CHECK_FALSE(alpha_test(fur, kWind, AlphaPass::Shadow).dithered);
  MaterialDesc leaves = material(AlphaMode::Mask, true);
  leaves.dithered = true;  // (only a blended material can be)
  CHECK_FALSE(alpha_test(leaves, kWind, AlphaPass::Opaque).dithered);
}

TEST_CASE("the motion pass leaves out what the opaque pass leaves out, and sways as it does") {
  MaterialDesc fur = material(AlphaMode::Blend, true);
  fur.dithered = true;
  for (const MaterialDesc& desc : {leaves(AlphaMode::Mask), leaves(AlphaMode::Blend), fur}) {
    const AlphaTest opaque = alpha_test(desc, kWind, AlphaPass::Opaque);
    const AlphaTest motion = alpha_test(desc, kWind, AlphaPass::Motion);
    CHECK(motion.cutoff == doctest::Approx(opaque.cutoff));
    CHECK(motion.dithered == opaque.dithered);
    CHECK(motion.sway == doctest::Approx(opaque.sway));
    CHECK(motion.two_sided == opaque.two_sided);
    CHECK_FALSE(motion.mixed);
  }
}

TEST_CASE("double-sided materials are drawn without backface culling") {
  MaterialDesc sheet = material(AlphaMode::Opaque, false);
  sheet.double_sided = true;
  CHECK(alpha_test(sheet, kWind, AlphaPass::Opaque).two_sided);
}

TEST_CASE("see-through surfaces are drawn the farthest first, and in the order they came when as far") {
  std::vector<SeeThroughDraw> draws = {{4.0f, 0, 0, 1}, {9.0f, 1, 1, 1}, {4.0f, 2, 2, 1}, {1.0f, 3, 3, 1}};
  sort_back_to_front(draws);
  std::vector<int> meshes;
  for (const SeeThroughDraw& draw : draws) meshes.push_back(draw.mesh);
  CHECK(meshes == std::vector<int>{1, 0, 2, 3});
}

TEST_CASE("a lake's water is drawn before every other see-through surface, a nearer one too") {
  std::vector<SeeThroughDraw> draws = {{9.0f, 0, 0, 1}, {1.0f, 1, 1, 1}, {4.0f, 2, 2, 1}};
  draws[1].water = true;  // nearer than both, yet first: what is in front of it is mixed over it
  sort_back_to_front(draws);
  std::vector<int> meshes;
  for (const SeeThroughDraw& draw : draws) meshes.push_back(draw.mesh);
  CHECK(meshes == std::vector<int>{1, 0, 2});
}

TEST_CASE("what is under a lake's water is drawn apart only when there is both water and something else") {
  std::vector<SeeThroughDraw> draws = {{9.0f, 0, 0, 1}, {1.0f, 1, 1, 1}};
  CHECK_FALSE(water_and_more(draws));  // no water
  draws[1].water = true;
  CHECK(water_and_more(draws));
  draws[0].water = true;
  CHECK_FALSE(water_and_more(draws));  // only water
  CHECK(water_and_more(draws, true));  // ... with particles, which may be under it
  CHECK_FALSE(water_and_more({}, true));
}

TEST_CASE("the cover pass leaves out what the see-through pass leaves out") {
  const MaterialDesc glass = material(AlphaMode::Blend, false);
  const AlphaTest see_through = alpha_test(glass, kWind, AlphaPass::SeeThrough);
  const AlphaTest cover = alpha_test(glass, kWind, AlphaPass::Cover);
  CHECK(cover.cutoff == doctest::Approx(see_through.cutoff));
  CHECK(cover.ceiling == doctest::Approx(see_through.ceiling));
  CHECK(cover.mixed);
}

TEST_CASE("water always uses the see-through pass without the nearly opaque alpha split") {
  MaterialDesc material;
  material.water.enabled = true;
  CHECK(drawn_see_through(material));
  const auto test = alpha_test(material, 1.0f, AlphaPass::SeeThrough);
  CHECK(test.mixed);
  CHECK(test.cutoff == kNoCutoff);
  CHECK(test.ceiling == kNoCeiling);
  CHECK(test.sway == kNoWind);
  material.dithered = true;
  CHECK(drawn_see_through(material));
}

TEST_CASE("sunlight comes through foliage lit from behind, and through nothing else") {
  constexpr float kTranslucency = 0.7f;
  CHECK(translucency_of(leaves(AlphaMode::Mask), kTranslucency) == doctest::Approx(kTranslucency));
  CHECK(translucency_of(leaves(AlphaMode::Blend), kTranslucency) == doctest::Approx(kTranslucency));
  CHECK(translucency_of(material(AlphaMode::Mask, true), kTranslucency) == kNoTranslucency);   // fur
  CHECK(translucency_of(material(AlphaMode::Mask, false), kTranslucency) == kNoTranslucency);  // a fence of color
  CHECK(translucency_of(material(AlphaMode::Opaque, true), kTranslucency) == kNoTranslucency);
}

TEST_CASE("a foliage material lets its own share of the environment's translucency through") {
  constexpr float kTranslucency = 0.8f;
  constexpr float kShare = 0.25f;
  MaterialDesc thick = leaves(AlphaMode::Mask);
  thick.translucency = kShare;
  CHECK(translucency_of(thick, kTranslucency) == doctest::Approx(kTranslucency * kShare));
  thick.translucency = 0.0f;  // a fence cut out as leaves are
  CHECK(translucency_of(thick, kTranslucency) == kNoTranslucency);
}

TEST_CASE("the camera's opaque pass draws the depth of all it draws first, cut out or opaque, but water") {
  MaterialDesc fur = material(AlphaMode::Blend, true);
  fur.dithered = true;
  for (const MaterialDesc& drawn :
       {material(AlphaMode::Mask, true), material(AlphaMode::Blend, true), fur, material(AlphaMode::Opaque, true)}) {
    CHECK(depth_drawn_first(drawn, alpha_test(drawn, kWind, AlphaPass::Opaque)));
  }
  MaterialDesc water;
  water.water.enabled = true;
  CHECK_FALSE(depth_drawn_first(water, alpha_test(water, kWind, AlphaPass::Opaque)));
  // What is mixed with what is behind it needs that drawn first: its depth is not.
  const MaterialDesc glass = material(AlphaMode::Blend, true);
  CHECK_FALSE(depth_drawn_first(glass, alpha_test(glass, kWind, AlphaPass::SeeThrough)));
}
