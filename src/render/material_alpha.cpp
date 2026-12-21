#include "render/material_alpha.hpp"

#include <algorithm>

namespace redgem::render_math {
namespace {

bool textured(const MaterialDesc& material) { return material.base_color_image != kNoIndex; }
bool masked(const MaterialDesc& material) { return material.alpha_mode == AlphaMode::Mask; }
bool blended(const MaterialDesc& material) { return material.alpha_mode == AlphaMode::Blend; }

// The opaque surfaces' passes: the lit one, and the one of where they moved.
bool with_the_opaque(AlphaPass pass) { return pass == AlphaPass::Opaque || pass == AlphaPass::Motion; }

// The see-through surfaces' passes: the lit one, and the one of how much they cover.
bool mixed_in(AlphaPass pass) { return pass == AlphaPass::SeeThrough || pass == AlphaPass::Cover; }

// Leaves, grass, ferns: as the material says, or as with_found_foliage found it (nothing else is).
bool foliage(const MaterialDesc& material) { return material.foliage.value_or(false); }

// Blended by its texture's alpha: a card (hair, a leaf, a pane's dirt), seen from both sides.
bool blended_card(const MaterialDesc& material) { return textured(material) && blended(material); }

bool unsaid(const MaterialDesc& material) { return !material.foliage.has_value(); }

bool marked(const std::vector<bool>& marks, std::size_t material) { return material < marks.size() && marks[material]; }

// Cut out by its texture (leaves, a hand-placed tree's too), or blended and a plant's (grass cards).
bool leaf_like(const MaterialDesc& material, bool planted) {
  return textured(material) && (masked(material) || (blended(material) && planted));
}

// A material nothing said of that looks like a leaf, on nothing a skeleton moves (fur, hair).
bool found_foliage(const MaterialDesc& material, const MaterialUse& use) {
  return unsaid(material) && !use.skinned && leaf_like(material, use.planted);
}

// A node whose mesh a skeleton of the scene bends (joints on a mesh no skin poses do not count).
bool posed_by_a_skeleton(const NodeDesc& node, const SceneDesc& scene) {
  return is_index_of(node.mesh, scene.meshes.size()) && is_index_of(node.skin, scene.skins.size());
}

// Marks the materials of a mesh a skeleton bends.
void mark_skinned(const MeshDesc& mesh, std::vector<bool>& skinned) {
  for (const PrimitiveDesc& part : mesh.primitives) {
    if (is_index_of(part.material, skinned.size())) skinned[static_cast<std::size_t>(part.material)] = true;
  }
}

float blended_cutoff(const MaterialDesc& material, AlphaPass pass) {
  if (with_the_opaque(pass)) return kBlendCore;
  if (mixed_in(pass)) return kInvisibleAlpha;
  return textured(material) ? kBlendShadowCutoff : kNoCutoff;
}

float cutoff_of(const MaterialDesc& material, AlphaPass pass) {
  if (masked(material)) return material.alpha_cutoff;
  return blended(material) ? blended_cutoff(material, pass) : kNoCutoff;
}

bool farther(const SeeThroughDraw& a, const SeeThroughDraw& b) {
  if (a.water != b.water) return a.water;
  if (a.distance != b.distance) return a.distance > b.distance;
  return a.first < b.first;
}

}  // namespace

AlphaTest alpha_test(const MaterialDesc& material, float wind, AlphaPass pass) {
  AlphaTest test;
  if (material.water.enabled) {
    test.mixed = mixed_in(pass);
    test.two_sided = material.double_sided;
    return test;
  }
  test.cutoff = cutoff_of(material, pass);
  test.ceiling = mixed_in(pass) ? kBlendCore : kNoCeiling;
  test.sway = foliage(material) ? wind : kNoWind;
  test.two_sided = material.double_sided || masked(material) || blended_card(material) || foliage(material);
  test.dithered = with_the_opaque(pass) && blended(material) && material.dithered;
  test.mixed = mixed_in(pass);
  return test;
}

bool depth_drawn_first(const MaterialDesc& material, const AlphaTest& test) {
  return !test.mixed && !material.water.enabled;
}

float translucency_of(const MaterialDesc& material, float foliage_translucency) {
  return foliage(material) ? foliage_translucency * material.translucency : kNoTranslucency;
}

int mask_image_of(const MaterialDesc& material) {
  return material.skin ? material.skin_mask_image : material.translucency_image;
}

bool translucency_mapped(const MaterialDesc& material) {
  return foliage(material) && !material.skin && material.translucency_image != kNoIndex;
}

bool drawn_see_through(const MaterialDesc& material) {
  return material.water.enabled || (blended(material) && !material.dithered);
}

std::vector<bool> skinned_materials(const SceneDesc& scene) {
  std::vector<bool> skinned(scene.materials.size(), false);
  for (const NodeDesc& node : scene.nodes) {
    if (posed_by_a_skeleton(node, scene)) mark_skinned(scene.meshes[static_cast<std::size_t>(node.mesh)], skinned);
  }
  return skinned;
}

std::vector<MaterialDesc> with_found_foliage(std::vector<MaterialDesc> materials, const std::vector<bool>& planted,
                                             const std::vector<bool>& skinned) {
  for (std::size_t i = 0; i < materials.size(); ++i) {
    const MaterialUse use{marked(planted, i), marked(skinned, i)};
    if (found_foliage(materials[i], use)) materials[i].foliage = true;
  }
  return materials;
}

bool could_be_foliage(const MaterialDesc& material) {
  return unsaid(material) ? leaf_like(material, true) : foliage(material);
}

bool foliage_changed(const std::vector<MaterialDesc>& was, const std::vector<MaterialDesc>& now) {
  if (was.size() != now.size()) return true;
  for (std::size_t i = 0; i < now.size(); ++i) {
    if (foliage(was[i]) != foliage(now[i])) return true;
  }
  return false;
}

void sort_back_to_front(std::vector<SeeThroughDraw>& draws) { std::sort(draws.begin(), draws.end(), farther); }

bool water_and_more(const std::vector<SeeThroughDraw>& draws, bool particles) {
  const auto is_water = [](const SeeThroughDraw& draw) { return draw.water; };
  const bool more = particles || !std::all_of(draws.begin(), draws.end(), is_water);
  return more && std::any_of(draws.begin(), draws.end(), is_water);
}

}  // namespace redgem::render_math
