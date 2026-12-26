#pragma once

// Plain data produced by the glTF loader. No third-party types leak out of the loader.

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/ktx2_image.hpp"
#include "core/math.hpp"
#include "scene/blade_look.hpp"
#include "scene/ground/terrain_layers.hpp"
#include "scene/property.hpp"
#include "scene/scene_config.hpp"
#include "scene/transform.hpp"

namespace redgem {

inline constexpr int kNoIndex = -1;
// Whether an index names one of `count` things (kNoIndex names none).
inline bool is_index_of(int index, std::size_t count) { return index >= 0 && static_cast<std::size_t>(index) < count; }
// glTF's alpha cutoff when a masked material gives none: texels less opaque than this are not drawn.
inline constexpr float kDefaultAlphaCutoff = 0.5f;
inline constexpr std::size_t kFloatsPerMatrix = 16;  // a 4x4 matrix

struct Color {
  float r = 1.0f;
  float g = 1.0f;
  float b = 1.0f;
  float a = 1.0f;
};

struct ImageData {
  std::vector<std::uint8_t> encoded;  // PNG/JPEG/static WebP bytes as stored in the .glb
  std::string file_extension;         // file-type hint for the image decoder
  // Its file's bytes were let go (release_picture_files): the picture lives on the card only.
  bool released = false;
  // A KTX2 picture's transcoder, opened as the scene is read (to fall back when it refuses the
  // data) and kept for the upload, which transcodes from the same opening; let go with the
  // bytes. Mutable because the read and the upload both meet the picture as const.
  mutable std::optional<OpenKtx2> ktx2_transcoder{};
  // The fallback picture of a texture that shows its KTX2 one instead, which no material shows:
  // the scene still lists it (the file names it, and the editor keeps it), but it is not decoded,
  // uploaded or counted as decoded memory. One a material comes to show (in the editor) is.
  bool unshown_fallback = false;
};

// Lets go of the file bytes of the first `count` pictures (those the graphics card holds by now),
// keeping their file-type hints; says how many bytes that freed.
std::size_t release_picture_files(std::vector<ImageData>& images, std::size_t count);

// A scene's picture decoded on the CPU, its rows top first, in the decoder's own pixel format
// (`format` is the renderer's code for it, nothing the scene reads).
struct DecodedPicture {
  int width = 0;
  int height = 0;
  int format = 0;
  std::vector<std::uint8_t> pixels{};
  bool unreadable = false;  // decoding was tried and failed: it is not tried again
  int levels = 1;           // `pixels` holds this many: the picture, then its smaller copies

  bool empty() const { return pixels.empty(); }
};

enum class AlphaMode { Opaque, Mask, Blend };

// How a scene's picture is read: as numbers (normals, roughness, occlusion), as sRGB colors
// (base color, emission, specular tint), whose smaller copies are then made in linear light, or as
// the colors of a cut-out (the base color of a material cut out by its alpha), whose smaller
// copies also leave out what lies round the cut-out (render/srgb_mipmaps.hpp): only when every
// material showing it as a color cuts it out.
enum class PictureUse { Data, Color, CutOutColor };

// A transparent dielectric coating above the base material (KHR_materials_clearcoat).
struct ClearcoatDesc {
  float factor = 0.0f;
  float roughness = 0.0f;
  int factor_image = kNoIndex;     // linear R channel
  int roughness_image = kNoIndex;  // linear G channel
  int normal_image = kNoIndex;
  float normal_scale = 1.0f;
};

// How strongly a material's dielectric part reflects, and in what color (KHR_materials_specular),
// and its index of refraction (KHR_materials_ior), which sets how much it reflects head-on.
inline constexpr float kDefaultIor = 1.5f;  // glTF's: 4 % reflected head-on
struct SpecularDesc {
  float factor = 1.0f;          // 0: the dielectric reflects nothing, even at grazing angles
  Vec3 color = Vec3::one();     // linear RGB, tints what is reflected head-on
  int factor_image = kNoIndex;  // A channel, times `factor`
  int color_image = kNoIndex;   // sRGB RGB, times `color`
  float ior = kDefaultIor;
};

// How far each channel of light spreads in skin, as a share of the farthest (linear RGB): red
// goes farthest in human skin, green less, blue least.
inline constexpr Vec3 kSkinScatterColor{1.0f, 0.4f, 0.25f};

// Calm-water defaults, in world meters and inverse meters for absorption.
inline constexpr float kWaterWaveHeight = 0.08f;
inline constexpr float kWaterWavelength = 3.0f;
inline constexpr Vec3 kWaterAbsorption{0.35f, 0.08f, 0.035f};
inline constexpr float kWaterFoamWidth = 0.4f;
inline constexpr float kWaterRefraction = 0.035f;  // scale giving the physical IOR-based refraction

// How water moves: still (a lake, the sea: waves only), a river running along its mesh, a basin a
// waterfall lands in (flowing out from its middle), a falling sheet, or the foam pool where one
// lands. Flowing meshes (scene/flowing_water.hpp) carry their flow in their UV sets: the first is
// meters across and along the flow (a basin's and a pool's: east and south of its middle), the
// second the speed (m/s) and how white it is.
enum class WaterFlow { Still, River, Basin, Fall, Pool };

// A falling sheet's ropes of water: meters from one to the next across it and how long each runs
// down it before it thins and breaks off, and how irregular they are, from 0 (each like the next) to
// 1 (each a little wider or narrower, nearer or farther from the next, breaking off higher or lower).
inline constexpr float kSheetRopeSpacing = 0.42f;  // meters
inline constexpr float kSheetRopeLength = 6.25f;
struct SheetRopes {
  float spacing = kSheetRopeSpacing;
  float length = kSheetRopeLength;
  float irregularity = 0.0f;
};

// A water surface: a horizontal one, unless it flows. Distances are world meters, absorption is
// per meter. A flowing one's wave_height and wavelength are its ripples', and it does not heave.
struct FlowField;  // scene/river_field.hpp

struct WaterDesc {
  bool enabled = false;
  float wave_height = kWaterWaveHeight;
  float wavelength = kWaterWavelength;
  float speed = 1.0f;
  Vec3 absorption = kWaterAbsorption;
  float foam_width = kWaterFoamWidth;  // local horizontal shore width in world meters
  float refraction = kWaterRefraction;
  float whitecaps = 0.0f;  // how much of an open sea's crests break white: 0 none, 1 a rough sea
  WaterFlow flow = WaterFlow::Still;
  float aeration = 1.0f;  // a falling sheet's: how soon it takes in air and whitens (1 as usual)
  float wet = 0.0f;       // meters round its mesh that its spray wets (darker, glossy): 0 none
  SheetRopes ropes;       // a falling sheet's
  // A river's: how its water runs, foams and churns over its surface (none: evenly along it).
  std::shared_ptr<const FlowField> field;
};

// glTF metallic-roughness material. Image fields index SceneDesc::images (kNoIndex when absent).
// The UV set (glTF texCoord) each of a material's main texture slots reads: 0 (TEXCOORD_0) or
// kSecondUvSet (TEXCOORD_1). The coat's and other slots read the first.
inline constexpr int kFirstUvSet = 0;
inline constexpr int kSecondUvSet = 1;
struct UvSets {
  int base_color = kFirstUvSet;
  int metallic_roughness = kFirstUvSet;
  int normal = kFirstUvSet;
  int occlusion = kFirstUvSet;
  int emissive = kFirstUvSet;
};

// How a material's texture coordinates are moved, turned and stretched before its pictures are read
// (glTF's KHR_texture_transform, the base color's): u' = u_u * u + u_v * v + offset_u, and so v'.
struct UvTransform {
  float u_u = 1.0f;
  float u_v = 0.0f;
  float v_u = 0.0f;
  float v_v = 1.0f;
  float offset_u = 0.0f;
  float offset_v = 0.0f;
};

// The channel of its picture a material's translucency map says how much light leaves let through in.
inline constexpr int kTranslucencyInRed = 0;
inline constexpr int kTranslucencyInAlpha = 3;

struct MaterialDesc {
  std::string name;
  Color base_color;
  int base_color_image = kNoIndex;
  float metallic = 0.0f;
  float roughness = 1.0f;
  int metallic_roughness_image = kNoIndex;  // G = roughness, B = metallic (glTF convention)
  int normal_image = kNoIndex;
  float normal_scale = 1.0f;
  int occlusion_image = kNoIndex;  // R = ambient occlusion
  float occlusion_strength = 1.0f;
  Vec3 emissive = Vec3::zero();  // linear RGB, already multiplied by emissive strength
  int emissive_image = kNoIndex;
  AlphaMode alpha_mode = AlphaMode::Opaque;
  float alpha_cutoff = kDefaultAlphaCutoff;
  bool double_sided = false;
  // A blended material drawn as a fine pattern of its texels left out by how see-through they are,
  // instead of mixed with what is behind: nothing to sort, for many layers of hair cards or fur
  // (the material's custom property `transparency = "dithered"`).
  bool dithered = false;
  // Lit as skin: light goes into the flesh under it, spreads and comes back out, red the farthest,
  // and it shines with two soft highlights of its own (the material's custom property
  // `shading = "skin"`).
  bool skin = false;
  // How far light spreads in the flesh, times the usual (`scatter`): 0 for none, more for a child's
  // or a translucent creature's.
  float scatter = 1.0f;
  // How far each channel spreads, as a share of the farthest (`scatter_color`, linear RGB): red
  // goes farthest in human skin.
  Vec3 scatter_color = kSkinScatterColor;
  // Where the material is skin, in the red of this picture (`skin_mask`): 1 skin, 0 lit as its
  // material says (eyebrows, lips, a painted nail). None: all of it.
  int skin_mask_image = kNoIndex;
  UvSets uv_sets;
  UvTransform uv_transform;  // of the base color's UV set: every picture read through that set
  // Leaves, grass, ferns: swaying in the wind, drawn on both sides and lit through by the sun from
  // behind (the material's custom property `foliage`). Not said, the engine tells from the material
  // and how it is drawn (see render_math::with_found_foliage).
  std::optional<bool> foliage;
  // Of the light the environment lets through foliage (foliage_translucency), the share this
  // material lets through, 0 to 1 (the material's custom property `translucency`): thick leaves
  // less, a fence cut out as leaves are none.
  float translucency = 1.0f;
  // Where its leaves let that light through, 0 to 1, in one channel of this picture read through
  // the base color's UV set (the custom property `translucency_map`, red; or
  // KHR_materials_diffuse_transmission's texture, alpha): veins and thick parts less. None: alike
  // all over. Foliage only; a skin material's mask takes its texture unit.
  int translucency_image = kNoIndex;
  int translucency_channel = kTranslucencyInRed;
  // The tint that light takes coming through, linear RGB, 0 to 1 a channel
  // (KHR_materials_diffuse_transmission's color factor): white, the leaf's own color alone.
  Vec3 translucency_color = Vec3::one();
  ClearcoatDesc clearcoat;
  SpecularDesc specular;
  WaterDesc water;
};

// How many images a material may show: one for each of its texture slots.
inline constexpr std::size_t kMaterialImages = 12;
// Every image index a material holds (kNoIndex for an empty slot), to renumber them all at once.
std::array<int*, kMaterialImages> material_images(MaterialDesc& material);

// Whether a slot of a material reads the second UV set (TEXCOORD_1).
bool reads_second_uv_set(const MaterialDesc& material);

// A shape key (glTF morph target) of a primitive: how far each of its vertices moves, and how its
// normal and tangent turn, when the key is applied whole (weight 1).
struct MorphTarget {
  std::vector<float> positions;  // xyz per vertex, as many as the primitive's positions
  std::vector<float> normals;    // xyz per vertex; empty when the key leaves the normals as they are
  std::vector<float> tangents;   // xyz per vertex; empty when the key leaves the tangents as they are
};

struct PrimitiveDesc {
  std::vector<float> positions;  // xyz
  std::vector<float> normals;    // xyz, same count as positions
  // xyzw per vertex (glTF's TANGENT: the direction a normal map's +U runs, and its handedness in
  // w); empty when the file gives none, and a normal map's frame then comes from screen-space
  // derivatives instead (shaders/lit_fragment.hpp).
  std::vector<float> tangents;
  std::vector<float> texcoords;  // uv, empty when absent
  // uv of the second set (TEXCOORD_1); empty when absent, or when no slot of its material reads it.
  std::vector<float> texcoords1;
  std::vector<std::uint8_t> colors;    // rgba, empty when absent
  std::vector<std::uint32_t> indices;  // triangle list
  // Skinning (both empty on rigid meshes): for each vertex, up to 4 joints of the node's skin and
  // how much each one moves it.
  std::vector<std::uint16_t> joints;  // 4 per vertex, indices into SkinDesc::joints
  std::vector<float> weights;         // 4 per vertex
  // Shape keys, as many as the mesh has (MeshDesc::target_names), in its order.
  std::vector<MorphTarget> targets;
  int material = kNoIndex;
  // Its triangles ordered by where they are (mesh_welding::order_by_place): cut into pieces, each
  // is a compact part of it, worth drawing only where a view sees it (render/piece_culling.hpp).
  bool ordered_by_place = false;
};

// Whether any material shows the scene's image `image` in one of its texture slots.
bool picture_shown(const std::vector<MaterialDesc>& materials, int image);

// How a scene's image is read: as a color when a material's color slot shows it.
PictureUse picture_use(const std::vector<MaterialDesc>& materials, int image);
// The same for each of `images` images.
std::vector<PictureUse> picture_uses(const std::vector<MaterialDesc>& materials, std::size_t images);

// Whether a shape key moves each of a primitive's vertices (and turns each normal and tangent, or none).
bool fits_primitive(const MorphTarget& target, const PrimitiveDesc& primitive);

// Makes every joint of a primitive's vertices one of a skeleton of `joints` joints: one past its
// last becomes its first, whose bone is there (a file may name joints its skeleton does not have).
void keep_joints_within(PrimitiveDesc& primitive, std::size_t joints);

// What keeps a primitive from being drawn or collided with: no vertices, normals that are not one
// per vertex, or indices that do not make whole triangles of the vertices it has. Empty when
// nothing does. Everything that walks a primitive's indices relies on this having been checked.
std::string primitive_shape_problem(const PrimitiveDesc& primitive);

struct Bounds {
  Vec3 min = Vec3::zero();
  Vec3 max = Vec3::zero();
  bool valid = false;

  Vec3 center() const { return (min + max) * kHalf; }
  Vec3 half_extents() const { return (max - min) * kHalf; }
  void include(Vec3 point);
};

struct MeshDesc {
  std::string name;
  std::vector<PrimitiveDesc> primitives;
  Bounds bounds;  // in the mesh's local space, as modeled (render_math::drawn_bounds adds the shape keys)
  // Its shape keys (every primitive has them all, in this order): their names ("Key 3" for one
  // the file does not name) and how much of each an object of the mesh starts with.
  std::vector<std::string> target_names;
  std::vector<float> target_weights;
  // Grass blades the graphics card shapes from its vertices (Grass.field), or none.
  BladeLook blades{};
};

struct CameraDesc {
  float fov_y_radians = 0.0f;
  float near_plane = 0.0f;
  float far_plane = 0.0f;
  // The view model's field of view (Camera.view_model_fov), apart from the world's; 0 leaves it
  // to the engine.
  float view_model_fov_y_radians = 0.0f;
  // The view model's fill light from the eye (Camera.view_model_fill): its color times how bright
  // it is, linear; black is none.
  Vec3 view_model_fill = Vec3::one() * config::kDefaultViewModelFill;
};

enum class LightType { Directional, Point, Spot };

// A spot light's widest cone unless its file says (glTF KHR_lights_punctual: a quarter of a half
// turn), in radians from its axis.
inline constexpr float kDefaultSpotOuterCone = 0.7853981634f;
inline constexpr float kSpotConeAxis = 0.0f;
inline constexpr double kMinSpotConeGapDegrees = 0.1;
inline constexpr float kMaxSpotConeDegrees = kDegreesPerHalfTurn * kHalf;
inline constexpr double kSpotRadiansPerDegree = static_cast<double>(kPi) / kDegreesPerHalfTurn;
inline constexpr float kMinSpotConeGap = static_cast<float>(kMinSpotConeGapDegrees * kSpotRadiansPerDegree);
inline constexpr float kMaxSpotOuterCone = 1.5707963f;  // largest float below pi / 2

struct LightDesc {
  LightType type = LightType::Directional;
  Color color;
  float intensity = 0.0f;
  float range = 0.0f;  // meters; 0 = not given (the renderer then uses its default range)
  // Spot lights only, radians from the axis: full strength inside `inner_cone`, dimming smoothly
  // to nothing at `outer_cone` (glTF innerConeAngle and outerConeAngle).
  float inner_cone = 0.0f;
  float outer_cone = kDefaultSpotOuterCone;
};

inline bool is_spot_light(const LightDesc& light) { return light.type == LightType::Spot; }

float maximum_spot_inner_cone(float outer);
float minimum_spot_outer_cone(float inner);
void sanitize_spot_cones(LightDesc& light);
// Changes both angles together. Invalid values or a different light type leave the light untouched.
bool set_spot_cone_degrees(LightDesc& light, double inner, double outer);
struct SpotConeDegrees {
  double inner;
  double outer;
};
SpotConeDegrees spot_cone_degrees(const LightDesc& light);

// A skeleton: the nodes that deform a skinned mesh.
struct SkinDesc {
  std::vector<int> joints;  // node indices (kNoIndex for a joint whose node was deleted)
  // Per joint, the matrix that brings a vertex from the mesh's bind pose into the joint's space
  // (column-major, as in glTF).
  std::vector<std::array<float, kFloatsPerMatrix>> inverse_bind;
};

// What a channel animates: where a node is, how it is turned, its scale, or the weights of the
// shape keys of its mesh.
enum class AnimationPath { Translation, Rotation, Scale, Weights };

// The keyframes of one property of one node.
struct AnimationChannel {
  int node = kNoIndex;
  AnimationPath path = AnimationPath::Translation;
  std::vector<float> times;  // seconds, increasing
  // 3 floats per key (4 for rotations: x y z w; for weights, one per shape key of the node's mesh).
  std::vector<float> values;
  // Cubic-spline keys only (glTF's CUBICSPLINE): each key's in- and out-tangents, as many floats a
  // tangent as a value holds, so twice `values` in all. Empty: the keys are joined by straight
  // lines. With them, a pose between two keys is on the Hermite curve they shape.
  std::vector<float> spline_tangents;
};

// A named moment of a clip authored with it (a footstep, a hit frame), read from the glTF.
struct AnimationMarker {
  std::string name;
  float at = 0.0f;  // normalized: 0 is the clip's start, 1 its end
};

struct AnimationDesc {
  std::string name;
  float duration = 0.0f;  // seconds
  std::vector<AnimationChannel> channels;
  std::vector<AnimationMarker> markers;  // in no particular order
};

struct NodeDesc {
  std::string name;
  int parent = kNoIndex;
  std::vector<int> children;
  Transform local;
  int mesh = kNoIndex;
  int skin = kNoIndex;  // the skeleton deforming this node's mesh
  // The weights its mesh's shape keys start at on this node (glTF's node `weights`); empty: the mesh's own.
  std::vector<float> morph_weights;
  std::optional<CameraDesc> camera;
  std::optional<LightDesc> light;
  PropertyMap props;
  // Indices into the source glTF arrays, so an edited scene can be written back.
  int source_node = kNoIndex;
  int source_camera = kNoIndex;
  int source_light = kNoIndex;
  std::string stable_id{};  // persisted scene identity, independent of hierarchy/file positions
};

struct SceneDesc {
  std::vector<NodeDesc> nodes;  // parents always come before their children
  std::vector<MeshDesc> meshes;
  std::vector<MaterialDesc> materials;
  std::vector<ImageData> images;
  // Per image, when the scene was read in the background for a game that draws it: decoding there
  // spares the frames of the loading screen. Empty otherwise, and once the pictures are on the
  // graphics card.
  std::vector<DecodedPicture> decoded_images;
  std::vector<SkinDesc> skins;
  std::vector<AnimationDesc> animations;
  // The ground layers of the objects that name a layers file (props::kTerrainLayers), read from the
  // game's folder when the scene is loaded for a game, the editor or the tools: not in the scene file.
  std::vector<TerrainLayers> terrains;

  int find_node(const std::string& name) const;
};

}  // namespace redgem
