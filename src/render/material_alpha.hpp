#pragma once

// How the see-through parts of a material are drawn, pass by pass, and the order see-through
// surfaces are drawn in. No window and no graphics card needed, so it can be tested.
//   - Opaque materials are drawn whole.
//   - Cut-out ones (glTF MASK) leave out what is less opaque than their cutoff.
//   - Blended ones (glTF BLEND: glass, hair cards) are drawn twice. With the opaque surfaces, what
//     is nearly opaque (kBlendCore and above), which writes depth and so sorts itself, layer by
//     layer, however many cards overlap; then, after every opaque surface, the rest is mixed with
//     what is behind it, object by object, the farthest first, writing no depth. A dithered one
//     (MaterialDesc::dithered) is drawn once instead, with the opaque surfaces: its texels are
//     left out in a fine pattern that thins with their alpha, which needs no sorting.
// Foliage (MaterialDesc::foliage) is drawn on both sides, sways in the wind (on objects that sway:
// see props::kSway), and is lit through by the sun from behind. A texture's alpha alone does not
// make a material foliage: fur and glass have one too (see with_found_foliage).

#include <cstddef>
#include <vector>

#include "render/instance_batches.hpp"
#include "scene/scene_desc.hpp"

namespace redgem::render_math {

inline constexpr float kNoCutoff = 0.0f;   // an alpha test that lets everything through
inline constexpr float kNoCeiling = 2.0f;  // above any alpha: nothing is too opaque to be drawn
inline constexpr float kNoWind = 0.0f;
inline constexpr float kNoTranslucency = 0.0f;  // no light comes through from behind
inline constexpr float kBlendCore = 0.9f;       // a blended texel this opaque is drawn with the opaque surfaces
inline constexpr float kInvisibleAlpha = 1.0f / 255.0f;  // a texel less opaque than this shows nothing
// Blended textures cast shadows as cut-outs, leaving out what is less opaque than this.
inline constexpr float kBlendShadowCutoff = 0.35f;

// The passes a material is drawn in: into the sun's shadow map, with the opaque surfaces, and
// mixed with what is behind it after them. For temporal anti-aliasing, Motion: the opaque surfaces
// again, for where they moved (what the opaque pass leaves out, it leaves out); Cover: the
// see-through ones again, for how much of each pixel they cover (as the see-through pass draws them).
enum class AlphaPass { Shadow, Opaque, SeeThrough, Motion, Cover };

struct AlphaTest {
  float cutoff = kNoCutoff;    // alpha below this is not drawn
  float ceiling = kNoCeiling;  // alpha at or above this is not drawn (it was, with the opaque surfaces)
  float sway = kNoWind;        // foliage sways in the wind; everything else stays still
  bool two_sided = false;      // drawn without backface culling
  bool dithered = false;       // left out by a fine pattern of its alpha, instead of the cutoff
  bool mixed = false;          // mixed with what is behind it by its alpha
};
AlphaTest alpha_test(const MaterialDesc& material, float wind, AlphaPass pass);
// Whether the camera's opaque pass (with several samples a pixel) draws a material's depth first,
// before shading anything, then shades only where that depth was drawn: every one it draws, not
// mixed with what is behind it (water is drawn later). Alpha to coverage keeps the card from
// skipping hidden fragments early, so leaves and grass would be shaded layer under layer; and an
// opaque surface drawn before the rock or trunk in front of it would be shaded for nothing.
bool depth_drawn_first(const MaterialDesc& material, const AlphaTest& test);
// The stages of the camera's opaque pass (see depth_drawn_first): a material drawn whole (its
// depth and colors at once), only the depth of the ones drawn first, then their colors where their
// own depth is the one drawn. (Their alpha test runs again then: a surface in the same plane may
// have drawn that depth where they were cut away.)
enum class DepthStage { Whole, DepthOnly, OnDrawnDepth };
// How much sunlight comes through a material lit from behind: the environment's
// `foliage_translucency` (0 to 1) times the material's own share for foliage, none for everything else.
float translucency_of(const MaterialDesc& material, float foliage_translucency);
// The picture a material's mask shows (mesh_pass.hpp's kMaskMap): a skin material's skin mask,
// another's translucency map (kNoIndex for none).
int mask_image_of(const MaterialDesc& material);
// Whether a material's leaves let light through by its translucency map: foliage, not skin, with one.
bool translucency_mapped(const MaterialDesc& material);
// How a scene draws a material: with scattered copies (a plant's), and on parts a skeleton moves.
struct MaterialUse {
  bool planted = false;
  bool skinned = false;
};
// For each of a scene's materials, whether a part a skeleton moves is drawn with it.
std::vector<bool> skinned_materials(const SceneDesc& scene);
// The materials as drawn. One nothing said of (no custom property `foliage`) is foliage when it is
// on no part a skeleton moves (`skinned`: a deer's fur, a character's hair), and cut out by its
// texture (a tree's leaves, scattered or placed by hand), or blended by it and `planted` (grass
// cards scattered). Glass, blended, is not. (`planted` and `skinned`: one per material. A material
// drawn more ways than one takes them all: scattered anywhere, it is a plant's; on a skeleton
// anywhere, it is not foliage unless it says so.)
std::vector<MaterialDesc> with_found_foliage(std::vector<MaterialDesc> materials, const std::vector<bool>& planted,
                                             const std::vector<bool>& skinned);
// Whether a material may be drawn as foliage, however a scene draws it: it says it is, or says
// nothing and is cut out or blended by its texture (see with_found_foliage).
bool could_be_foliage(const MaterialDesc& material);
// Whether any material became foliage or stopped being it, or materials came or went.
bool foliage_changed(const std::vector<MaterialDesc>& was, const std::vector<MaterialDesc>& now);
// Whether a material is drawn again after the opaque surfaces, mixed with what is behind them.
bool drawn_see_through(const MaterialDesc& material);

// See-through surfaces to draw: an object's copy of a mesh (`count` 1), or the scattered copies of
// one cell, which are not sorted among themselves. `first`: where its record numbers start among
// the pass's.
struct SeeThroughDraw {
  float distance = 0.0f;  // from the viewer, in meters (squared: only the order matters)
  int mesh = 0;
  std::size_t first = 0;
  std::size_t count = 0;
  bool mirrored = false;  // drawn with clockwise front faces (see InstanceBatch)
  int range = kOwnRange;  // the distances a scattered level drawn from another's records is drawn over
  // Water that comes out opaque and keeps its depth (a lake's, a river's): drawn before the rest,
  // which is then mixed over it where in front of it and hidden by it where under it. A falling
  // sheet or a foam pool is sorted with the rest, over the water it lands on.
  bool water = false;
};
// Water first; then the farthest first, so that each is mixed over what lies behind it; at the
// same distance, in the order they came.
void sort_back_to_front(std::vector<SeeThroughDraw>& draws);
// Whether there is water that comes out opaque and something else see-through (or `particles`),
// which may be under it.
bool water_and_more(const std::vector<SeeThroughDraw>& draws, bool particles = false);

}  // namespace redgem::render_math
