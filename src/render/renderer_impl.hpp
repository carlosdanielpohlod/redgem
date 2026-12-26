#pragma once

// The renderer's insides: what it keeps on the graphics card and the steps of a frame. One
// struct, implemented part by part; only those parts include this:
//   renderer.cpp              the public interface
//   renderer_pipeline.cpp     what lives as long as the window: loading and releasing it
//   renderer_targets.cpp      what it draws into
//   renderer_assets.cpp       a scene's meshes, materials and textures
//   renderer_pictures.cpp     the font and the pictures games ask for by name
//   renderer_frame.cpp        a frame: its camera, what is prepared, the lit picture
//   renderer_frame_texels.cpp what the vertex shader reads of a frame: its matrices, its bones
//   renderer_environment.cpp  lights, atmosphere and the sky
//   renderer_sky.cpp          the sky as a picture, and its light
//   renderer_atmosphere.cpp   the air: its sky, its haze and the light of its sky
//   renderer_objects.cpp      the scene's objects
//   renderer_see_through.cpp  their see-through parts, after the opaque ones
//   renderer_scatter.cpp      copies scattered in great numbers
//   renderer_particles.cpp    particles
//   renderer_particle_glow.cpp glowing particles held to the environment's limit
//   renderer_temporal.cpp     edges smoothed with the frames before (temporal anti-aliasing)
//   renderer_shadows.cpp      the sun's shadow map
//   renderer_local_shadows.cpp the shadows of point and spot lights
//   renderer_reflections.cpp  the surroundings, for reflections
//   renderer_post.cpp         from the lit picture to the one on screen
//   renderer_overlay.cpp      what games draw over the picture
// This header stays long because it lists every step of those parts: they all work on the one
// renderer's state, which is declared once, here.

#include <raylib.h>
#include <rlgl.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <future>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "render/atmosphere.hpp"
#include "render/blade_columns.hpp"
#include "render/game_fonts.hpp"
#include "render/capture_views.hpp"
#include "render/environment.hpp"
#include "render/gl_extras.hpp"
#include "render/gpu_timers.hpp"
#include "render/ground_cover.hpp"
#include "render/sky_fog.hpp"
#include "render/impostor_atlas.hpp"
#include "render/impostor_bake.hpp"
#include "render/instance_batches.hpp"
#include "render/underwater.hpp"
#include "render/wet_zones.hpp"
#include "render/piece_culling.hpp"
#include "render/water_ripple_packet.hpp"
#include "render/instance_records.hpp"
#include "render/level_span.hpp"
#include "render/local_shadows.hpp"
#include "render/sky_occlusion.hpp"
#include "render/material_alpha.hpp"
#include "render/mesh_pass.hpp"
#include "render/particle_buffer.hpp"
#include "render/particle_layout.hpp"
#include "render/render_math.hpp"
#include "render/renderer.hpp"
#include "render/scatter_chunks.hpp"
#include "render/scatter_details.hpp"
#include "render/scene_lights.hpp"
#include "render/screen_levels.hpp"
#include "render/shader_programs.hpp"
#include "render/shaders/lit_fragment.hpp"
#include "render/shadow_cascades.hpp"
#include "render/still_casters.hpp"
#include "render/view_model_shadow.hpp"
#include "render/sky_cache.hpp"
#include "render/sky_harmonics.hpp"
#include "render/sky_light.hpp"
#include "render/temporal.hpp"
#include "render/terrain_look.hpp"
#include "render/terrain_textures.hpp"
#include "render/texel_rows.hpp"
#include "render/visibility.hpp"
#include "scene/scene_config.hpp"

namespace redgem {
namespace render_detail {

inline constexpr float kUsualDetail = 0.0f;    // the smallest angle a pass draws: smallest_angle_drawn's own
inline constexpr float kNoSizeFade = 0.0f;     // a size angle that fades no copy (send_size_angle)
inline constexpr int kNoLevelRangeYet = -2;    // no level range sent yet (kOwnRange is one: the records')
inline constexpr long long kNoHeldFrame = -1;  // held_picture keeps no frame's picture
inline constexpr int kNoMaterialYet = -2;      // no material index (kNoIndex is the fallback material)
inline constexpr ::Color kWhite{config::kMaxColorByte, config::kMaxColorByte, config::kMaxColorByte,
                                config::kMaxColorByte};  // also the tint that leaves a drawn texture unchanged
inline constexpr ::Color kBlack{0, 0, 0, config::kMaxColorByte};
// What a material's leaves let through on average by their translucency map (Impl::leaf_through),
// and the textures it was worked out from (0: none), so that it is worked out again only when they
// change: none for a material that cannot be foliage.
struct LeafThrough {
  unsigned int map = 0;
  unsigned int color = 0;
  int channel = 0;
  float mean = 1.0f;
};

// Texture slots no material uses: bound once per frame.
inline constexpr int kLocalShadowTextureSlot = 8;  // the atlas of point and spot lights' shadows
inline constexpr int kReflectionTextureSlot = 9;
inline constexpr int kShadowTextureSlot = 10;
inline constexpr int kFrameTexelSlot = 11;
inline constexpr int kSkyReflectionSlot = 12;
inline constexpr int kSkyReflectanceSlot = 13;
inline constexpr int kSceneDepthSlot = 14;     // what soft particles fade into
inline constexpr int kMorphTexelSlot = 16;     // every mesh part's shape-key deltas (morph_shapes.hpp)
inline constexpr int kPreviousTexelSlot = 15;  // the last frame's records and bones (temporal anti-aliasing)
// These slots belong to the motion and particle programs in other passes; lit has them free. The
// depth slot holds the water's surface while what is under it is drawn (see draw_under_water).
inline constexpr int kWaterDepthSlot = 14;
inline constexpr int kWaterBackgroundSlot = 15;
// A terrain's three texture arrays (colors, surfaces, weights) take this slot and the two after it.
inline constexpr int kTerrainTextureSlot = 17;
inline constexpr int kTerrainSurfaceSlot = kTerrainTextureSlot + 1;
inline constexpr int kTerrainSplatSlot = kTerrainTextureSlot + 2;
inline constexpr int kNoTerrainYet = -2;  // a pass that told the lit shader of no terrain (kNoIndex is none)
// The air's tables and the clouds' noise (see shaders/atmosphere.hpp), read by the sky and the lit
// shader all frame long.
inline constexpr int kAerialSlot = 20;
inline constexpr int kCloudNoiseSlot = 21;
inline constexpr int kSkyViewSlot = 22;
inline constexpr int kTransmittanceSlot = 23;
inline constexpr int kMultipleSlot = 24;
inline constexpr int kHighestAirSlot = kMultipleSlot;  // the card needs one texture unit more
// The camera's ambient occlusion and contact shadows, read by its lit pass (shaders/lit_screen_shade.hpp).
inline constexpr int kScreenShadeSlot = 25;
// The view model's own sun shadow, read while it is drawn (render/view_model_shadow.hpp).
inline constexpr int kViewModelShadowSlot = 26;
// An impostor's normals and depths (shaders/impostor.hpp), bound while one is drawn; past the
// specular maps' units.
inline constexpr int kImpostorSurfaceSlot = 29;
// The depth of the scene seen from over the sky (render/sky_occlusion.hpp), read by the ambient
// occlusion pass beside the scene's depth (its slot 0).
inline constexpr int kSkyOcclusionSlot = 1;
// The share of the depth buffer, at its near end, the view model's depths are squeezed into (see
// renderer_view_model.cpp). The world's are behind it but for what is closer to the eye than a
// twentieth of the near distance past the near plane (and is clipped about there anyway). A share
// this wide keeps the view model's depths a tenth of a millimeter apart: fine enough for the
// camera's ambient occlusion to work its surfaces out from them.
inline constexpr float kViewModelDepths = 0.05f;
// Where the motion resolve reads the lit pass's motion and depth of several samples a pixel (no
// other texture is read then).
inline constexpr int kMotionSamplesSlot = 0;
inline constexpr int kDepthSamplesSlot = 1;

// Leaves blade fields out of what is drawn while it lives.
class WithoutBlades {
 public:
  explicit WithoutBlades(bool& drawn) : drawn_(drawn) { drawn_ = false; }
  ~WithoutBlades() { drawn_ = true; }
  WithoutBlades(const WithoutBlades&) = delete;
  WithoutBlades& operator=(const WithoutBlades&) = delete;
  WithoutBlades(WithoutBlades&&) = delete;
  WithoutBlades& operator=(WithoutBlades&&) = delete;

 private:
  bool& drawn_;
};

// raylib numbers what is on the graphics card; zero is what was never loaded (or is released).
// Whether a frame has particles: a system without any lays nothing out (what is laid out then is
// an earlier frame's).
bool has_particles(const ParticleSystem* system);
inline bool loaded(const Texture2D& texture) { return texture.id != 0; }
inline bool loaded(const RenderTexture2D& target) { return target.id != 0; }
inline bool loaded(const Shader& shader) { return shader.id != 0; }

// One part of a mesh on the graphics card, and the material it is drawn with.
struct GpuPrimitive {
  Mesh mesh{};
  int material = kNoIndex;
  // Which of the mesh's pieces it is (see mesh_pieces): a piece that cannot be drawn has no part.
  std::size_t piece = 0;
  bool skinned = false;       // has joints: a skeleton deforms it
  std::size_t primitive = 0;  // original MeshDesc primitive, shared by its GPU pieces
  // Where its shape keys' deltas start in the morph texels (render_math::kNoMorphs: it has none).
  float morph_first = render_math::kNoMorphs;
  int terrain = kNoIndex;   // the terrain with ground layers it is a part of (Impl::terrains)
  int blades = kNoIndex;    // the look of the blades it draws (Impl::blade_looks), or none
  int impostor = kNoIndex;  // the impostor whose quad it is (Impl::impostors), or none
  // One of several pieces of a rigid primitive, judged by a view on its own (piece_culling.hpp):
  // the sphere round it in its mesh's own space.
  bool judged_alone = false;
  render_math::BoundingSphere sphere{};
};

// An impostor on the graphics card (render/impostor_atlas.hpp): the quad it is drawn with, its
// pictures, and the sphere and grid they were taken of. Made once for a mesh and an atlas size,
// the first time a set or an object asks for one, and kept until the scene's meshes go.
struct GpuImpostor {
  int mesh = kNoIndex;  // the scene's mesh it shows
  std::vector<GpuPrimitive> parts;
  Texture2D color{};    // the pictures' colors and cut-outs
  Texture2D surface{};  // their normals and depths
  Material material{};  // its base color is `color`
  MaterialDesc factors;
  render_math::ImpostorSphere sphere;
  render_math::ImpostorAtlas atlas;
};

// Where a pass's shader takes what it needs of a mesh part: its shape keys, its blades, and the
// impostor it is.
struct MorphLocations {
  int first = kNoLocation;     // morphFirst
  int vertices = kNoLocation;  // morphVertices
  BladeUniforms blades{};
  ImpostorUniforms impostor{};
};

// A blade mesh's look as its shaders take it (shaders/grass_blades.hpp): the look, and where the
// blades of its material's picture run (render_math::column_floats).
struct GpuBlades {
  BladeLook look;
  std::vector<float> columns;
};

// The next of a kept far cascade, drawn aside a part a frame: the cascades and the nearer ones'
// leaving out as they stood when it began, and how far along it is.
struct CascadeBuild {
  render_math::KeptCascade target;
  render_math::NearerCascades nearer{};
  int nearer_count = 0;
  Vec3 viewer{};             // who judges the casters' distances and sizes, for every part alike
  float time = 0.0f;         // when foliage sways as drawn, for every part alike
  float level_scale = 1.0f;  // how much farther its casters' levels are judged (cascade_level_scale)
  int part = 0;
  int parts = 0;
  bool on = false;
};

// What a frame knows of an object before any pass: whether it is drawn at all (its record is in
// the frame's texels), and what a pass judges it by (kept together, so that a pass over tens of
// thousands of objects reads them one after the other).
struct ObjectSight {
  bool drawn = false;
  render_math::Sight sight;
  int mesh = kNoIndex;
  render_math::LevelSpan span;  // the distances its level of detail is drawn at, from its origin
  float apart = 0.0f;           // how far its sphere's center is from its origin, when it fades
  bool cast_shadow = true;
  bool mirrored = false;    // its placement mirrors it (see `mirrors` in scene/transform.hpp)
  bool view_model = false;  // drawn in the view model's pass alone (see renderer_view_model.cpp)
  bool moving = false;      // drawn over the kept shadow cascades, not held in them (see still_casters.hpp)
};

// An object drawn as an impostor this frame: its slot, the impostor's mesh (render_math::
// impostor_mesh), and the distances it is drawn over (as Impl::level_ranges' `range` and as a span).
struct ImpostorSight {
  std::size_t slot = 0;
  int mesh = kNoIndex;
  int range = render_math::kOwnRange;
  render_math::LevelSpan span;
};

// The distances a pass with level scale `level_scale` judges an object's sphere by: its shader
// fades it by where its origin is, the pass by its sphere's center.
inline render_math::LevelSpan judged_span(const ObjectSight& sight, render_math::LevelSpan span, float level_scale) {
  return render_math::widened(render_math::scaled(span, level_scale), sight.apart);
}
inline render_math::LevelSpan judged_span(const ObjectSight& sight, float level_scale) {
  return judged_span(sight, sight.span, level_scale);
}

// The sun and the sky's light a frame is lit with, as the lit shader takes them: what the view
// model is lit with too.
struct FrameSun {
  Vector3 direction{};
  Vector3 color{};
  float ambient = 0.0f;
};

// Whether what casts a shadow or not (`cast_shadow`) is drawn in a pass: the shadow map's pass
// (`depth_pass`) leaves out what casts none.
inline bool casts_into(bool cast_shadow, bool depth_pass) { return cast_shadow || !depth_pass; }

// What an object's record was last written from: most of a scene stands still, and a record
// written from the same is not worked out again.
struct RecordSource {
  Transform world;
  Vec3 tint;
  float first_bone = 0.0f;
  float first_morph = 0.0f;
  float sway = 0.0f;
  float glow = 0.0f;
  float record = 0.0f;            // its number
  render_math::DrawnRange range;  // where it fades
};

// Where a skeleton is this frame: its first bone (what a skinned mesh is judged by) and how many.
struct SkeletonPose {
  Matrix first{};
  std::size_t bones = 0;
};

// One of the shadow map's programs, where it takes its values, and its copies' record numbers.
inline constexpr std::size_t kDepthPrograms = 2;  // most casters', and the impostors'
struct DepthProgram {
  Shader shader{};
  DepthUniforms uniforms;
  WaterUniforms water;
  int instance_slot = kNoLocation;
};

// One pass over the scene's objects: what it is drawn with, what it can see, and the material
// the previous part left set (consecutive parts often share one).
struct ObjectPass {
  // cppcheck-suppress uninitMemberVarNoCtor ; it holds a reference: whoever makes one has to give it
  MeshPass meshes;
  int skinned_location = kNoLocation;
  MorphLocations morph;
  render_math::AlphaPass alpha = render_math::AlphaPass::Opaque;  // Shadow: only depth is written
  render_math::View view;
  int last_material = kNoMaterialYet;
  bool last_two_sided = false;
  bool mirrored = false;  // the winding the pass is drawing with: clockwise front faces when true
  int last_terrain = kNoTerrainYet;
  int level_range = kNoLevelRangeYet;  // the distances its shader was last given (InstanceBatch::range)
};

// A terrain with ground layers on the graphics card: which object and mesh it is, and its look.
struct GpuTerrain {
  std::string name;
  int node = kNoIndex;
  int mesh = kNoIndex;
  TerrainTextures textures;
  render_math::TerrainLook look;
};

// What of the scattered copies a quality draws (see QualityCaps): a share of them, so far, and
// how far the levels of detail made for them hold (LevelDetail::made_reach).
struct ScatterQuality {
  float density = 1.0f;
  float reach = 1.0f;
  float made_reach = 1.0f;
  int view_height = 0;  // pixels: impostors start where they are sharp on a picture this high
};

// A sky picture on the graphics card, and its light (see sky_light.hpp). What it was loaded as
// is its SkyCacheKey, kept beside it; no picture at all is a name that meant no readable file.
struct SkyTextures {
  Texture2D picture{};
  unsigned int reflections = 0;  // a cube map, a roughness a level
  render_math::SkyHarmonics irradiance{};
};

// The air on the graphics card (see shaders/atmosphere.hpp), and the sky's light worked out from it.
struct AirState {
  bool on = false;   // this frame's environment has the air
  bool sky = false;  // ... and the air draws the sky (it names no sky picture)
  render_math::Atmosphere model;
  Vec3 ground{};             // the ground's color the first two tables were made for
  bool tables_made = false;  // transmittance and multiple, for `model` and `ground`
  RenderTexture2D transmittance{};
  RenderTexture2D multiple{};
  RenderTexture2D sky_view{};
  RenderTexture2D aerial{};
  RenderTexture2D picture{};  // the air's sky as a picture, read back to work its light out
  Texture2D cloud_noise{};
  Vec3 sun_color{};  // the scene's sun before the air
  Vec3 to_sun{};
  float eye_height = 0.0f;  // km above the ground
  // The sky's light: its cube of reflections and its harmonics once worked out, what for, the next
  // one being worked out on another thread, and the sky's colors for what takes a gradient.
  unsigned int reflections = 0;
  render_math::SkyHarmonics irradiance{};
  bool light_made = false;
  render_math::SkyLightKey made;
  render_detail::FloatReadback readback;  // the picture on its way back from the card
  std::future<render_math::SkyLight> next;
  render_math::SkyLightKey next_key;
  render_math::SkyGradient gradient;
  render_math::SkyGradient next_gradient;  // of the light being worked out
};

inline constexpr std::size_t kHistories = 2;  // the mixed frames: this one's, and the last one's
// Auto exposure's adapted brightness: this frame's and the last one's, a texel each.
inline constexpr std::size_t kExposures = 2;
inline constexpr int kExposureSide = 1;

// Temporal anti-aliasing's state from frame to frame (see temporal.hpp).
struct TemporalState {
  bool on = false;             // this frame is mixed with the ones before
  bool history_valid = false;  // ... and they can be used
  bool seen_before = false;    // `view` is the last frame's: it was mixed too
  std::uint64_t frame = 0;     // frames mixed so far: the jitter's phase
  std::size_t latest = 0;      // which of the histories holds the newest mix
  render_math::TemporalView view;
  std::uint64_t viewer = 0;    // the serial of the camera object this frame is seen through
  Vector2 depth_projection{};  // unjittered projection z coefficients
  Vector2 current_jitter{};    // projection shift in texture coordinates
  Vector2 previous_jitter{};
  Matrix view_projection{};           // this frame's camera, without the jitter
  Matrix previous_view_projection{};  // the last frame's
  Vec3 previous_position;             // the camera's, the last frame (this frame's, with no history)
  // The view model's (the camera with its own field of view), without the jitter, the last frame
  // it was drawn; none until then.
  std::optional<Matrix> previous_view_model;
  float time = 0.0f;  // the wind's clock, this frame and the last
  float previous_time = 0.0f;
  float water_time = 0.0f;  // the water's clock, likewise
  float previous_water_time = 0.0f;
};

// The last frame's records and bones, kept on the graphics card for the motion pass, and the
// framebuffers they are copied through.
struct PreviousTexels {
  unsigned int texture = 0;
  int rows = 0;
  unsigned int from = 0;  // a framebuffer of the frame's texels
  unsigned int to = 0;    // one of `texture`
};

// Points the air's samplers of a shader (those it has) at the slots their tables are bound to.
void assign_air_slots(const Shader& program);

// One texel of a texture `pixels` wide, in texture coordinates.
inline float texel_of(int pixels) { return 1.0f / static_cast<float>(pixels); }
// Draws `source` over the whole current target (render textures are stored upside down).
void draw_full(const RenderTexture2D& source, int width, int height);
// Covered (see the motion target): a surface's alpha added to what is covered already, on the
// alpha channel alone.
void blend_cover();

}  // namespace render_detail

struct Renderer::Impl {
  using GpuPrimitive = render_detail::GpuPrimitive;
  using ObjectPass = render_detail::ObjectPass;
  using ObjectSight = render_detail::ObjectSight;
  using MorphLocations = render_detail::MorphLocations;
  using GpuBlades = render_detail::GpuBlades;
  using BladeUniforms = render_detail::BladeUniforms;

  // Shaders, and where the ones drawn with all frame long take their values.
  Shader shader{};
  render_detail::LitUniforms lit_uniforms;
  shaders::LitFeatures lit_features;  // what the lit shader was compiled with
  render_detail::WaterUniforms lit_water;
  render_detail::WaterUniforms motion_water;
  render_detail::TerrainUniforms terrain_uniforms;
  std::vector<render_detail::GpuTerrain> terrains;  // per SceneDesc terrain
  // The far meadows the scattered sets ask for (Scatter.place's cover_from:), a terrain each,
  // worked out from the sets laid out (cover_sources) and their meshes' mean colors, measured once
  // until the meshes or materials change (none: nothing of the mesh is seen).
  std::vector<render_math::GroundCover> ground_covers;
  std::vector<render_math::CoverSource> cover_sources;
  std::unordered_map<int, std::optional<Vec3>> mesh_colors;
  bool covers_stale = false;
  Shader mean_shader{};
  BladeUniforms mean_blades{};
  RenderTexture2D mean_target{};
  WaterRippleSnapshot water_ripples;
  WaterRippleSnapshot previous_water_ripples;
  std::unordered_map<ObjectId, ObjectHandle> water_handles;
  bool water_ripple_uniforms_dirty = false;
  std::size_t see_through_slots_first = 0;
  RenderTexture2D water_background{};  // immutable opaque color and depth for the water pass
  RenderTexture2D water_front{};       // the depth of the water's surface alone (see draw_water_front)
  bool drawing_under_water = false;    // see-through things under the water are drawn, not the water
  // The camera's particles this frame, and the camera (those under the water are drawn before it).
  struct FrameParticles {
    const ParticleSystem* system = nullptr;
    Camera3D camera{};
  } frame_particles;
  // Rivers' fields (scene/river_field.hpp) on the card, made as a river is first drawn; each kept
  // alive here so no other field comes to have its address.
  std::unordered_map<const FlowField*, unsigned int> water_fields;
  std::vector<std::shared_ptr<const FlowField>> water_field_owners;
  // The shadow map's two programs (shaders::CasterDepth): most casters', which keeps early depth
  // tests, and the impostors', drawn after them; and whether the impostors' is drawing.
  render_detail::DepthProgram drawn_depth;
  render_detail::DepthProgram picture_depth;
  bool casting_pictures = false;
  bool pictures_apart = false;  // the depth pass being drawn leaves its impostors to the impostors' program (the sun's)
  int lit_instance_slot = render_detail::kNoLocation;  // the vertex attribute each copy's record number goes to
  Shader sky_shader{};
  // The air's tables, and its sky as a picture (renderer_atmosphere.cpp).
  Shader transmittance_shader{};
  Shader multiple_shader{};
  Shader sky_view_shader{};
  Shader aerial_shader{};
  Shader sky_picture_shader{};
  render_detail::AirState air;
  Shader particle_shader{};
  render_detail::ParticleUniforms particle_uniforms;
  Shader glow_limit_shader{};
  Shader panorama_shader{};
  Shader occlusion_shader{};
  render_detail::SkyViewUniforms occlusion_sky;
  Shader occlusion_blur_shader{};  // keeps to one surface (see shaders::kOcclusionBlurFragment)
  Shader bright_shader{};
  Shader blur_shader{};
  Shader composite_shader{};
  Shader antialias_shader{};
  Shader motion_shader{};  // temporal anti-aliasing: where things were, mixing the frames, sharpening
  render_detail::MotionUniforms motion_uniforms;
  // The lit pass writes its own motion where it can (see motion_in_lit): where it takes the last
  // frame's view, records and time, and whether it writes it.
  render_detail::MotionUniforms lit_motion;
  int lit_writes_motion = render_detail::kNoLocation;
  // Takes the lit pass's motion and depth of several samples a pixel into the motion target.
  Shader motion_resolve_shader{};
  int motion_resolve_samples = render_detail::kNoLocation;
  bool writing_motion = false;  // the lit pass is writing motion: its blending stays off
  int motion_instance_slot = render_detail::kNoLocation;
  Shader temporal_shader{};
  render_detail::TemporalUniforms temporal_uniforms;
  Shader sharpen_shader{};
  Shader luminance_shader{};  // auto exposure: the picture's brightness measured, then adapted to
  Shader adapt_shader{};
  // Targets whose size does not follow the window.
  RenderTexture2D shadow{};  // depth of the scene seen from the sun (no color)
  // Depth seen from the point and spot lights that cast shadows, in tiles (see local_shadows.hpp):
  // made when a frame first draws one.
  RenderTexture2D local_shadow{};
  // Depth seen from over the sky, in tiles (see sky_occlusion.hpp): made when a frame first wants it.
  RenderTexture2D sky_atlas{};
  bool sky_atlas_refused = false;  // the card could not make it: the sky is open everywhere
  render_math::SkyViews sky_views;
  std::array<Matrix, render_math::kSkyViews> sky_view_matrices{};
  RenderTexture2D reflection_face{};  // one 90-degree view of the surroundings
  RenderTexture2D panorama{};         // all of them, as longitude x latitude, with mips
  // Auto exposure: the lit picture's mean log2 luminance, cell by cell, and the brightness the
  // exposure is adapted to (a single texel), this frame's and the last one's in turn.
  RenderTexture2D luminance{};
  std::array<RenderTexture2D, render_detail::kExposures> exposures{};
  std::size_t latest_exposure = 0;  // which of them holds the newest
  render_math::ExposureHistory exposure_history;
  // Post-processing targets, sized like the output.
  RenderTexture2D debug_output{};  // opt-in native-window overlay target; follows its own size
  std::pair<int, int> refused_debug_size{};
  RenderTexture2D* debug_surface(int width, int height);
  RenderTexture2D hdr{};      // the lit scene, linear HDR, with depth
  RenderTexture2D bloom_a{};  // bright parts, blurred (ping-pong with bloom_b)
  RenderTexture2D bloom_b{};
  RenderTexture2D ldr{};          // tone mapped, luma in alpha, before anti-aliasing
  RenderTexture2D occlusion_a{};  // ambient occlusion (ping-pong with occlusion_b for the blur)
  RenderTexture2D occlusion_b{};
  render_detail::Multisampled scene_samples;  // the lit scene of several samples a pixel (msaa), resolved into hdr
  bool covering = false;                      // the pass being drawn smooths cut-out edges with those samples
  // The camera's opaque pass, with several samples a pixel, draws the depth of what it draws first
  // (see render_math::depth_drawn_first), and the stage it is at.
  bool depth_first = false;
  render_math::DepthStage depth_stage = render_math::DepthStage::Whole;
  // The depth of the scene's surfaces, copied for soft particles (no color): made when first needed.
  RenderTexture2D scene_depth{};
  // Glowing particles gathered apart, to be added within the environment's limit: made when first
  // needed, on the lit picture's own depth.
  RenderTexture2D glow{};
  // Temporal anti-aliasing's, made when a scene first asks for it: where each pixel was the frame
  // before (with the depth of the surfaces it was drawn for), and the mixed frames, this one's and
  // the last one's in turn.
  RenderTexture2D motion{};
  std::array<RenderTexture2D, render_detail::kHistories> histories{};
  // The scene's assets.
  std::vector<Texture2D> textures;
  std::vector<Texture2D> retired_scene_textures;
  bool scene_textures_in_use = false;
  std::vector<Material> materials;
  std::vector<MaterialDesc> material_factors;  // per material, read at draw time
  std::vector<MaterialDesc> loaded_factors;    // the same, as the scene's file has them
  EmissionOverrides emission_overrides;        // what scripts change of their glow, by name
  std::vector<int> planted_meshes;             // the meshes scattered copies may be drawn with
  std::vector<bool> skinned_materials;         // per material: a part a skeleton moves is drawn with it
  // Per material: how much light its leaves let through on average by its translucency map
  // (render/leaf_through.hpp), all over its impostors, drawn without the map.
  std::vector<render_detail::LeafThrough> leaf_through;
  const MaterialDesc fallback_factors;  // of parts without a material: white dielectric
  Material fallback_material{};
  std::vector<std::vector<GpuPrimitive>> meshes;  // per MeshDesc
  std::vector<Bounds> mesh_bounds;                // per MeshDesc, in the mesh's own space
  // Per MeshDesc: how far its shape keys reach (render_math::shape_key_reach).
  std::vector<float> mesh_shape_reach;
  std::vector<Bounds> mesh_crowns;  // per MeshDesc, in its own space: round its leaves (render_math::crown_box)
  std::vector<Bounds> mesh_spray;  // per MeshDesc, in its own space: round its falls and pools (render_math::spray_box)
  float size_angle_drawn = 0.0f;   // the smallest the last lit pass drew a copy at (send_size_angle)
  std::vector<GpuBlades> blade_looks;  // of the blade meshes' parts (GpuPrimitive::blades)
  std::vector<int> blade_meshes;       // which meshes are of blades
  // Impostors, by number (render_math::impostor_mesh names one as a mesh), and the bake's shader.
  std::vector<render_detail::GpuImpostor> impostors;
  render_detail::BakeProgram bake_program;
  std::map<int, std::vector<float>> blade_columns;  // per material, where its picture's blades run
  std::vector<SkinDesc> skins;                      // skeletons of the uploaded scene
  std::vector<float> morph_deltas;                  // every part's shape-key deltas, as morph_texture holds them
  unsigned int morph_texture = 0;
  std::size_t morph_texture_floats = 0;  // of morph_deltas when the texture was last made
  // What Renderer::stage readied of the scene to be shown next, the first ones of its images and
  // meshes, while this one's are still drawn; the next upload takes them.
  struct StagedAssets {
    std::vector<Texture2D> textures;
    std::vector<std::vector<GpuPrimitive>> meshes;
    std::vector<float> morph_deltas;       // of the staged meshes' parts
    int scene = Renderer::kNoStagedScene;  // what Renderer::stage was told the scene is
  };
  StagedAssets staged;
  Mesh sky_mesh{};
  Material sky_material{};
  Texture2D sky_default_texture{};  // what the sky material had: drawn with when there is no picture
  render_detail::SkyTextures sky;   // the sky picture being drawn, if any
  // What `sky` was loaded as (nothing: no sky asked for yet), and the skies put away when
  // another took their place, kept on the card for a swap back (see sky_cache.hpp).
  std::optional<render_detail::SkyCacheKey> sky_key;
  render_detail::SkyCache<render_detail::SkyTextures> sky_cache{render_detail::kSkyCacheByteBudget,
                                                                render_detail::kSkyCacheMostEntries};
  unsigned int sky_reflectance = 0;  // the split sum's table: made once, kept for every picture
  // How long the card takes over each pass, while the statistics overlay shows it.
  GpuTimers gpu_timers;
  // Texts and pictures.
  GameFonts ui_fonts;
  std::filesystem::path images_dir;
  std::unordered_map<std::string, Texture2D> ui_images;  // by name; missing files keep a cached checkerboard
  // What the game asked for.
  bool show_prefabs = false;
  // Whether view model objects are drawn apart, over the world (Renderer::draw_view_models_apart):
  // in a game, not in the editor, where they are where they stand.
  bool view_models_apart = true;
  std::uint64_t scene_uploads = 0;           // scenes uploaded so far: what a frame was drawn of
  float motion_blur = 0.0f;                  // 0..1 (Camera.motion_blur)
  float backdrop_blur = 0.0f;                // 0..1 (Camera.backdrop_blur)
  AutoExposureOverrides exposure_overrides;  // what the game's camera changes of auto exposure
  UnderwaterView underwater;                 // where the camera is against the water (Renderer::set_underwater)
  std::optional<double> clock;               // seconds (Renderer::set_clock); nothing: the real time
  double seconds() const { return clock ? *clock : GetTime(); }
  float now() const { return static_cast<float>(seconds()); }
  std::optional<double> water_clock;  // seconds (Renderer::set_water_clock); nothing: the clock above
  float water_now() const { return water_clock ? static_cast<float>(*water_clock) : now(); }
  // The frame being drawn.
  std::vector<Transform> worlds;                            // every object's world transform (see prepare_frame)
  std::vector<std::uint8_t> shown;                          // whether each object is shown (Scene::shown), likewise
  std::vector<ObjectSight> sights;                          // by object, for every pass of the frame
  std::vector<render_detail::RecordSource> record_sources;  // by object
  render_math::TexelRows texels;  // what the vertex shader reads of the frame, and its texture
  std::vector<render_math::RowRun> changed_rows;
  unsigned int texel_texture = 0;
  int texel_texture_rows = 0;
  render_detail::PreviousTexels previous_texels;
  // Records and bones that were another object's (or nobody's) the frame before: the last frame's
  // copy of them is this frame's, so that they show no motion they did not make. By texel ranges.
  std::vector<std::pair<std::size_t, std::size_t>> fresh_texels;
  std::vector<ObjectHandle> record_owners;  // by object slot: whose record it held last frame
  bool temporal_allowed = true;             // Renderer::allow_temporal_antialias
  bool motion_apart = false;                // Renderer::draw_motion_apart
  // What the card turned out not to do (several samples a pixel copied into hdr, the frame's float
  // texels copied): dropped from every environment from then on (see within_quality).
  GpuAbilities gpu;
  QualityCaps quality;  // Renderer::set_quality
  // The share of the output's sides this frame's scene is drawn at (see QualityCaps::scene_resolution).
  float scene_resolution = render_math::kFullSceneResolution;
  // What the scene's textures were last read sharper by (see bias_scene_textures).
  struct TextureBias {
    float levels = 0.0f;
    std::size_t textures = 0;
    std::size_t terrain_textures = 0;  // the terrains' texture names, added up: a new one changes it
    std::uint64_t uploads = 0;
    bool same_as(const TextureBias& other) const {
      return levels == other.levels && textures == other.textures && terrain_textures == other.terrain_textures &&
             uploads == other.uploads;
    }
  };
  TextureBias texture_bias;
  render_detail::TemporalState temporal;
  render_math::InstanceBatches batches;   // what the pass being drawn sees, in runs of a mesh
  render_detail::SlotBuffer slots;        // the record numbers of what the frame's passes see
  render_detail::SlotBuffer piece_slots;  // and of the copies whose piece of a mesh a pass sees (piece_culling.hpp)
  std::vector<float> seen_pieces;         // (room for them, kept from pass to pass)
  render_math::View objects_view;         // the view the last objects' pass gathered its copies by
  render_math::View camera_objects_view;  // and the camera's: the motion pass draws the same pieces
  static constexpr std::uint64_t kNeverLaidOut = std::numeric_limits<std::uint64_t>::max();
  std::uint64_t scatter_version = 0;                        // of the scattered copies laid out (see Scattered)
  render_detail::ScatterQuality scatter_quality;            // what of them they were laid out with
  std::vector<render_math::ScatterLayout> scatter_layouts;  // whose records come first
  // The distances of the levels drawn from other levels' records, as the shaders take them (from,
  // to, faded over, on), by InstanceBatch::range.
  std::vector<Vector4> level_ranges;
  std::size_t scatter_ranges = 0;  // the scattered sets' (the frame's objects' impostors' come after)
  // The objects drawn as impostors this frame (past their own impostor_from).
  std::vector<render_detail::ImpostorSight> impostor_sights;
  // The tangent of half the field of view the scattered copies' made levels were placed for.
  float laid_out_tan = 0.0f;
  // Each uploaded mesh's triangles, as the scattered copies were last laid out (weak levels).
  std::vector<std::size_t> mesh_triangles;
  std::size_t scattered_records = 0;  // theirs come first in the frame's texels, the objects' after
  float wind = 0.0f;                  // of the environment
  float glow_limit = 0.0f;            // of the environment (0: glowing particles are not gathered apart)
  float foliage_translucency = 0.0f;  // of the environment
  float foliage_occlusion = 0.0f;     // of the environment
  bool glow_gathered = false;         // this frame's glowing particles wait in `glow`
  Vector3 sun_travel{};               // direction the sun's light travels
  Matrix camera_view{};               // the frame's camera: world to its space
  Matrix camera_clip{};               // and world to its picture, not jittered
  // How dark the ambient occlusion drawn after the last frame gets (0: none was, or it cannot be read).
  float screen_shade_amount = 0.0f;
  std::uint64_t screen_shade_scene = 0;  // the scene (scene_uploads) it was drawn of
  Matrix screen_shade_view{};            // the camera it was drawn for (its camera_clip)
  bool camera_see_through = false;       // the camera's own see-through pass is drawing (its layers of
                                         // water read its ambient occlusion: see draw_water_surface)
  render_detail::FrameSun frame_sun;     // the frame's sun and sky light
  float view_model_fov = 0.0f;           // degrees: the view model's field of view this frame
  Vec3 view_model_fill;                  // its fill light from the eye this frame (black: none)
  bool view_model_in_frame = false;      // the frame drew a view model (its depths are in the picture's)
  float sun_shadow_strength = 0.0f;      // how dark the sun's shadows are this frame (0: none drawn)
  // The view model's own sun shadow: its depth as the sun sees it, made when a frame first draws
  // one, the matrix into that view, and whether this frame drew it.
  RenderTexture2D view_model_shadow{};
  Matrix view_model_light{};
  bool view_model_shadowed = false;
  bool view_model_shadow_refused = false;  // the card could not make its target: none is drawn
  std::array<Matrix, render_math::kMaxShadowCascades> light_matrices{};  // into each cascade's view
  // What the shadow map holds of each cascade, for the far ones to be kept (see
  // render_math::keeps_cascade), and the count of the frames drawn.
  std::array<render_math::KeptCascade, render_math::kMaxShadowCascades> kept_cascades{};
  std::uint64_t shadow_frame = 0;
  // The far cascades' tiles as drawn with what stands still, side by side: what moves is drawn over
  // a copy of them every frame. And the next of each, drawn aside a part a frame (build_shadow,
  // cascade_builds), to take its place when whole.
  RenderTexture2D held_shadow{};
  RenderTexture2D build_shadow{};
  std::array<render_detail::CascadeBuild, render_math::kMaxShadowCascades> cascade_builds{};
  // Where each cascade was fitted the frame before, and how far it moved since (meters).
  std::array<Vector3, render_math::kMaxShadowCascades> fitted_before{};
  std::array<float, render_math::kMaxShadowCascades> cascade_steps{};
  // How much farther each cascade judges its casters' levels of detail (cascade_level_scale).
  std::array<float, render_math::kMaxShadowCascades> cascade_level_scales{};
  // Which objects stand still, by slot, where a held one changed this frame (see still_casters.hpp),
  // and whether any moves.
  std::vector<render_math::CasterState> caster_states;
  std::vector<render_math::BoundingSphere> caster_changes;
  bool moving_casters = false;
  // While a cascade is drawn, the nearer ones whose shadows it may leave out (see
  // render_math::shadowed_nearer) and which of its casters it draws; none and all in every other pass.
  render_math::NearerCascades shadow_nearer{};
  int shadow_nearer_count = 0;
  render_math::Casters shadow_casters = render_math::Casters::All;
  render_math::CasterShare shadow_share{};
  // Where, across the sun's view, the frame's camera sees (its margin unset), and while a cascade
  // looked up only for that is drawn, where its casters are; off in every other pass.
  render_math::ShadowReach view_reach{};
  render_math::ShadowReach shadow_reach{};
  float shadow_sun_size = 0.0f;  // the tangent of the sun's radius this frame
  int whole_cascade = 0;         // this frame's first cascade with all its casters (a reflection's first)
  // The frame's point and spot lights as the lit shader takes them (those casting shadows first),
  // and the shadows they cast.
  std::vector<PointLight> frame_lights;
  std::vector<render_math::LocalShadow> local_shadows;
  float view_tan_half_fov = 0.0f;  // of the camera, for rebuilding positions from depth
  float view_aspect = 0.0f;
  // The frame's particles: their pictures (by Particle::look.image), the distinct ones among those
  // (a batch each) and each picture's batch, how they are laid out, and that on the graphics card.
  std::vector<const Texture2D*> particle_pictures;
  std::vector<const Texture2D*> particle_batches;
  std::vector<std::size_t> particle_batch_of;
  render_math::ParticleLayout particle_layout;
  render_math::ParticleLayout particle_shadow_layout;
  std::vector<Particle> particle_casters;
  std::vector<Particle> lamp_particle_casters;  // those the lamp whose shadow is being drawn reaches
  Shader particle_shadow_shader{};
  int particle_shadow_textured = -1;
  render_detail::ParticleBuffer particle_buffer;
  // The marks on the scene's surfaces, while draw_world draws (Renderer::set_decals), and the
  // frame's: each with its corners where its surfaces are now.
  const DecalSystem* decals = nullptr;
  struct FrameDecal {
    const Texture2D* picture = nullptr;
    redgem::Color color;
    bool paint = false;
    std::vector<DecalCorner> corners;
  };
  std::vector<FrameDecal> frame_decals;
  Shader decal_shader{};
  int decal_paint = -1;                                  // its paint switch (shaders::kDecalPaint)
  int decal_air_glow = -1;                               // its air-glow switch (shaders::kDecalAirGlow)
  Texture2D decal_spot{};                                // what a decal without a picture shows: a soft round spot
  std::vector<render_math::SeeThroughDraw> see_through;  // the frame's, in the order they are drawn
  std::vector<bool> see_through_meshes;                  // by mesh: whether a part of it is drawn see-through
  bool any_see_through = false;                          // of any mesh: when none is, nothing is gathered
  std::vector<bool> opaque_water_meshes;  // by mesh: whether it is a lake's or river's water (opaque_water_mesh)
  int next_face = 0;                      // the cube face captured this frame
  int faces_captured = 0;                 // reflections switch on once all six exist
  int frames_since_face = 0;              // frames since a face was captured
  Vector3 face_eye{};                     // where the last face was captured from
  float face_time = 0.0f;                 // and when (seconds, the renderer's clock)
  bool blades_drawn = true;               // whether passes draw blade fields (reflections do not)

  // --- What lives as long as the window (renderer_pipeline.cpp) ----------------------------------

  // Shaders, their uniforms, the shadow map, the reflection targets and the sky.
  void load_pipeline();
  void compile_shaders();
  // Where the shadow and motion shaders take their values (and the impostors' normals and depths).
  void find_pass_uniforms();
  void find_depth_program(render_detail::DepthProgram& program);
  void compile_depth_shaders();
  void compile_scene_shaders();
  void compile_decal_shader();
  void compile_post_shaders();
  // The lit shader with these features (compiled again only when they change: the sky picture or
  // soft shadows switched on or off).
  void compile_lit(const shaders::LitFeatures& features);
  void load_motion_resolve();
  void use_lit_features(const shaders::LitFeatures& features);
  void load_sky();
  void release();
  // The buffers each frame fills: its texels, its slots of what the passes see, its particles.
  void release_frame_buffers();
  void release_sky();
  void release_shaders();

  // --- Targets (renderer_targets.cpp) -----------------------------------------------------------

  void load_fixed_targets();
  // The post-processing targets, made again when the output changes size, and the scene's picture
  // of `samples` a pixel (none for 0).
  // `motion`: the lit pass may write its motion (temporal anti-aliasing is asked for).
  void ensure_targets(const render_detail::PictureSides& output, const render_detail::PictureSides& scene, int samples,
                      bool motion);
  void make_targets(const render_detail::PictureSides& output, const render_detail::PictureSides& scene);
  // The frame's targets for an output `output` pixels: the scene's at the quality's share of it.
  void ensure_frame_targets(const render_detail::PictureSides& output, const Environment& env);
  // The scene's textures read as sharp as at the output's size, the scene drawn smaller or not
  // (texture_level_bias): set again when the share or the textures change.
  void bias_scene_textures(bool mixed);
  // Whether the scene is drawn at the quality's share of the output: where the frames are mixed
  // (they rebuild it), or where the quality itself draws without them (low: stretched).
  bool draws_smaller(const Environment& env) const;
  // Copies the picture of several samples a pixel into hdr; when the card cannot, says so once and
  // draws one sample a pixel from then on.
  void resolve_samples();
  void ensure_water_target();
  void ensure_water_front_target();
  void capture_water_background();
  void send_water(const WaterDesc& water, render_math::AlphaPass pass);
  void send_water_field(const std::shared_ptr<const FlowField>& field);
  unsigned int water_field_texture(const std::shared_ptr<const FlowField>& field);
  void release_water_fields();
  void reset_water_ripples();
  bool active_water_ripples() const;
  void clear_water_ripple_uniforms();
  void register_water_handles(const Scene& scene, const WaterRippleSnapshot& snapshot);
  ObjectHandle water_owner(std::size_t record) const;
  void prepare_water_ripples(const Scene& scene, const WaterRippleSnapshot* snapshot);
  bool send_water_ripples(const GpuPrimitive& primitive, std::size_t record, render_math::AlphaPass pass);
  void draw_water_copy(const GpuPrimitive& primitive, const render_detail::InstanceRun& run, std::size_t record,
                       ObjectPass& pass);
  void draw_water_copies(const GpuPrimitive& primitive, const render_detail::InstanceRun& run, ObjectPass& pass);
  void draw_water_surface(const GpuPrimitive& primitive, const render_detail::InstanceRun& run, ObjectPass& pass);
  float mesh_wave_height(int mesh) const;
  // How far round a mesh its water's spray wets (WaterDesc::wet; 0: none of it wets).
  float mesh_wet_reach(int mesh) const;
  // Where the frame's spray wets the scene (render/wet_zones.hpp), the zones nearest `eye` sent to
  // the lit shader. After the frame's sights: from where each object is now.
  void send_wet_zones(Vec3 eye);
  // A mesh's bounds, and the box its spray rises from, of the scene's mesh `mesh`.
  void note_mesh_bounds(const SceneDesc& desc, std::size_t mesh);
  // A mesh's boxes, in its own space: round it, its spray and its leaves (`mesh` already has a place).
  void refresh_mesh_boxes(const MeshDesc& source, const std::vector<MaterialDesc>& materials, std::size_t mesh);
  void refresh_all_mesh_boxes(const SceneDesc& desc);
  void forget_mesh_boxes();
  void keep_surface_settings(const Environment& env);
  std::vector<render_math::WetZone> wet_zones_of_frame() const;
  void ensure_glow_target();
  // The atlas of point and spot lights' shadows; false when the card cannot make it (it is not
  // asked again: see GpuAbilities::local_shadows).
  bool ensure_local_shadow_atlas();
  void ensure_scene_depth_target();
  void ensure_temporal_targets();
  void release_targets();
  void release_fixed_targets();

  // --- The scene's assets (renderer_assets.cpp) -------------------------------------------------

  // Assets are only ever appended to a scene: these upload whatever is new.
  void upload_new_textures(const SceneDesc& desc);
  // Whether `desc` has pictures, materials or meshes not on the card yet.
  bool lacks_some_of(const SceneDesc& desc) const;
  void upload_new_materials(const SceneDesc& desc);
  void upload_new_meshes(const SceneDesc& desc);
  // The morph texture made again when parts with shape keys were added.
  void remake_morph_texture();
  // Points the passes' shaders at it (once a frame).
  void send_morph_texels();
  // Every material's values as they are now (cheap: nothing goes to the graphics card).
  void refresh_material_values(const SceneDesc& desc);
  // Works leaf_through out again for the materials whose map or color picture changed.
  void note_leaf_through(const SceneDesc& desc);
  render_detail::LeafThrough leaf_key(const MaterialDesc& material) const;
  float leaf_through_of(const SceneDesc& desc, std::size_t material) const;
  float leaf_through_at(int material) const;  // (1 for none)
  Material make_material(redgem::Color base_color) const;
  Material load_material(const MaterialDesc& source) const;
  void bind_textures(Material& material, const MaterialDesc& source) const;
  void release_assets();
  void release_meshes();
  // Textures the scene still draws with are retired (retired_scene_textures), the others unloaded.
  void release_textures();
  void release_morphs();

  // --- Terrains with ground layers (renderer_terrain.cpp) ----------------------------------------

  // Uploads the scene's terrains when they changed, or only their weights when those did.
  void sync_terrains(const SceneDesc& desc);
  void follow_terrain_weights(const SceneDesc& desc);
  void assign_lit_slots(const shaders::LitFeatures& features);
  void assign_terrain_slots(const shaders::LitFeatures& features);
  void upload_terrains(const SceneDesc& desc);
  void sync_terrain(render_detail::GpuTerrain& terrain, const TerrainLayers& layers, const SceneDesc& desc);
  void mark_terrain_parts(const SceneDesc& desc);
  void release_terrains();
  bool has_terrains() const;
  // Tells the lit shader of the terrain a part belongs to (kNoIndex: none) before it is drawn.
  void use_terrain(int terrain, ObjectPass& pass);
  void end_terrains(ObjectPass& pass);
  void send_terrain_layers(int layers) const;
  void send_terrain_look(const render_math::TerrainLook& look) const;
  void send_ground_cover(int node) const;
  // The far meadows of the sets laid out (see ground_covers).
  void lay_out_ground_covers();
  void add_cover_source(const ScatterSet& set);
  std::optional<render_math::CoverShare> measured_share(const render_math::CoverSource& source);
  bool draws_ground_covers() const;
  // Measured again the next time the covers are laid out: the meshes or materials changed.
  void forget_mesh_colors();
  // A mesh's mean linear color as a meadow of it shows from afar (cached).
  std::optional<Vec3> mean_color(int mesh);
  std::optional<Vec3> measure_mesh_color(int mesh);
  void draw_mesh_mean(int mesh, int side);
  void draw_part_mean(const GpuPrimitive& part);
  void load_mean_pass();
  void release_mean_pass();
  // A scene image as a texture: from its decoded pixels when it has them.
  static Texture2D scene_picture(const SceneDesc& desc, std::size_t image);
  // Stages the next image or mesh of `desc` (see staged); returns roughly how many bytes it sent.
  std::size_t stage_next(const SceneDesc& desc);
  bool staged_all(const SceneDesc& desc) const;
  bool staged_fits(const SceneDesc& desc) const;  // none of them is past what `desc` has
  // Makes the staged assets this scene's own (after release_assets).
  void adopt_staged(const SceneDesc& desc);
  void release_staged();

  // --- Texts and pictures (renderer_pictures.cpp) -----------------------------------------------

  // The font of the game's texts: the interface font, rasterized large and scaled down smoothly.
  void load_ui_font();
  // The picture UI.image or a particle asks for, cached on first use. Missing files use a
  // checkerboard and are reported once; null means the GPU could not allocate a texture.
  const Texture2D* ui_image(const std::string& name);
  // A frame's picture kept for the frames after (HudItem::Kind::Hold): what a dissolve fades out
  // of, and a wipe takes away from the left.
  RenderTexture2D held_picture{};
  long long held_frame = render_detail::kNoHeldFrame;  // the frame whose picture held_picture keeps
  void release_ui_images();

  // --- A frame (renderer_frame.cpp) -------------------------------------------------------------

  Camera3D camera_for(const Scene& scene) const;
  // Makes the views drawn from here on reach as far as the scene's main camera sees.
  static void use_far_plane(const Scene& scene);
  // What every pass of a frame needs before the picture is drawn: where things are, the lights,
  // the air, the sun's shadow map and one more face of the reflections. `aspect`: width over height.
  void prepare_frame(const Scene& scene, const Camera3D& camera, const Environment& env, float aspect,
                     const ParticleSystem* particles);
  // The sun's shadow map and this frame's face of the reflections, each timed as its own pass.
  void draw_frame_maps(const Camera3D& camera, const Environment& env, const ParticleSystem* particles);
  // The frame's per-object data (texels and decals) and its lights, seen from `eye`.
  void prepare_scene_data(const Scene& scene, const Environment& env, Vec3 eye, SceneLights lights);
  // The frame's passes, each timed by gpu_timers: prepare_frame, draw_lit_scene, post_process.
  void draw_timed_passes(const Scene& scene, const Camera3D& camera, const Environment& env, float aspect,
                         const ParticleSystem* particles, const RenderTexture2D* output);
  // The scene as the camera sees it, into the HDR target.
  void draw_lit_scene(const Camera3D& camera, const ParticleSystem* particles);
  // What the environment asks of the frame's shaders: the sky picture, the lit shader's features,
  // smoothing with the frames before.
  void use_environment(const Environment& env, const Camera3D& camera);
  // The opaque surfaces (with several samples a pixel when `sampled`), where they moved from, and
  // the see-through ones.
  // The camera's surfaces, then its particles.
  void draw_world(const Camera3D& camera, const ParticleSystem* particles, bool sampled);
  void draw_surfaces(Vec3 viewer, bool sampled);
  std::size_t draw_opaque(Vec3 viewer, bool sampled, bool own_motion);
  void begin_camera_view(const Camera3D& camera);
  void finish_motion(std::size_t first, Vec3 viewer, bool own_motion);
  void draw_scene_particles(const ParticleSystem* particles, const Camera3D& camera);
  // Binds a texture `program` reads all frame long to a slot of its own.
  void bind_for_the_frame(const Shader& program, int sampler_location, int slot, unsigned int texture);
  void bind_cube_for_the_frame(const Shader& program, int sampler_location, int slot, unsigned int texture);

  // --- What the vertex shader reads of a frame (renderer_frame_texels.cpp) ----------------------

  // Every object's record, sight and bones, for all the passes of the frame.
  void write_frame_texels(const Scene& scene);
  // One object's record and sight, and its bones and shape keys from texel `next_bone` on.
  // Returns where the next object's go.
  std::size_t sight_object(const Scene& scene, const GameObject& object, std::size_t next_bone);
  // Which objects stand still, for the kept shadow cascades (renderer_still_casters.cpp): the frame
  // starts with `count` slots, a slot draws nothing, an object was sighted (`animated`: posed by
  // bones or shape keys).
  void start_caster_notes(std::size_t count);
  // The frame's slots for `count` objects, before any is sighted.
  void start_slots(std::size_t count);
  void leave_slot(std::size_t slot);
  void note_caster(const Scene& scene, const GameObject& object, bool animated);
  // Where the object is seen to reach: its mesh's bounds placed by it (or by its skeleton's pose),
  // with room for the waves and ripples that move its vertices.
  render_math::Sight reach_of(const Scene& scene, const GameObject& object,
                              const std::optional<render_detail::SkeletonPose>& pose) const;
  // Writes the shape keys an object shows at texel `first` (see morph_shapes.hpp), and says where
  // in `look`. Returns where the next object's texels go.
  std::size_t write_morphs(const GameObject& object, std::size_t first, render_math::InstanceLook& look);
  // The distances an object is drawn at this frame (its level of detail's among them).
  render_math::DrawnRange drawn_range_of(const GameObject& object) const;
  // ... split where its impostor takes over, when it has one that can be drawn.
  render_math::ImpostorSplit split_of(const GameObject& object);
  // Its mesh's distances, its impostor's noted for the frame's passes.
  render_math::DrawnRange mesh_range_of(const GameObject& object);
  // The impostor of the object in `slot` drawn this frame over `far`.
  void note_impostor(std::size_t slot, int mesh, const render_math::DrawnRange& far);
  // Gathers into `batches` the objects' impostors the view sees.
  void gather_impostors(const render_math::View& view, bool depth_pass);
  // Writes the record of the object in `slot`, unless it was written from the same last frame.
  bool write_record(std::size_t slot, const render_math::InstanceLook& look, const render_math::DrawnRange& range);
  // Writes an object's bones from texel `first` on: where each of its joints is now, times the
  // skin's inverse bind matrix. Nothing when the object has no (usable) skeleton.
  std::optional<render_detail::SkeletonPose> pose_skeleton(const Scene& scene, const GameObject& object,
                                                           std::size_t first);
  // The first `bones` bones of a skeleton, from texel `first` on; returns the first one's matrix.
  std::optional<Matrix> write_bones(const Scene& scene, const GameObject& object, const SkinDesc& skin,
                                    std::size_t first, std::size_t bones);
  std::optional<Matrix> write_bone(const Scene& scene, ObjectHandle joint,
                                   const std::array<float, kFloatsPerMatrix>& inverse_bind, std::size_t texel);
  // Hands what changed to the graphics card, and the texture to the shaders that read it.
  void send_frame_texels();
  void refresh_texel_texture(bool kept_before);
  void bind_frame_texels();
  void remake_texel_texture();
  // What the shader needs of a part being drawn: whether bones move it, and its shape keys.
  void send_part(const GpuPrimitive& primitive, const ObjectPass& pass) const;
  void send_blades(const GpuPrimitive& primitive, const BladeUniforms& uniforms) const;
  static void send_blade_look(const BladeLook& look, const BladeUniforms& uniforms, float reach);
  static void send_blade_kinds(const BladeLook& look, const BladeUniforms& uniforms);
  static void send_blade_cards(const CardAtlas& atlas, const BladeUniforms& uniforms);
  MorphLocations motion_morph_locations() const {
    return MorphLocations{motion_uniforms.morph_first, motion_uniforms.morph_vertices, motion_uniforms.blades,
                          motion_uniforms.impostor};
  }
  MorphLocations lit_morph_locations() const {
    return MorphLocations{lit_uniforms.morph_first, lit_uniforms.morph_vertices, lit_uniforms.blades,
                          lit_uniforms.impostor};
  }
  MorphLocations depth_morph_locations() const {
    const render_detail::DepthUniforms& uniforms = caster().uniforms;
    return MorphLocations{uniforms.morph_first, uniforms.morph_vertices, uniforms.blades, uniforms.impostor};
  }
  // The shadow map's program drawing now, and both (what every pass sends them both).
  const render_detail::DepthProgram& caster() const { return casting_pictures ? picture_depth : drawn_depth; }
  std::array<const render_detail::DepthProgram*, render_detail::kDepthPrograms> depth_programs() const {
    return {&drawn_depth, &picture_depth};
  }
  // The blades of the scene's blade meshes after `first`, their looks and their pictures' blades.
  void note_blade_meshes(const SceneDesc& desc, std::size_t first);
  const std::vector<float>& columns_of(const SceneDesc& desc, int material);
  std::vector<float> columns_for(const SceneDesc& desc, const BladeLook& look, int material);
  // Lets go of the buffers of the blade meshes a removed field emptied (scene/blade_mesh.hpp).
  void release_emptied_blade_meshes(const SceneDesc& desc);
  void upload_changed_rows();

  // --- Lights, atmosphere and the sky (renderer_environment.cpp) --------------------------------

  // Sends the sun, the point lights nearest to the viewer and the environment to the shaders.
  void apply_lights(SceneLights lights, const Environment& env, Vec3 viewer);
  void pick_frame_lights(std::vector<PointLight> points, const Environment& env, Vec3 viewer);
  void send_lights(Vector3 sun_direction, Vector3 sun_color, float ambient,
                   const render_math::PointLightUniforms& points);
  void send_atmosphere(const Environment& env);
  void send_air_layers(const Shader& program, const Environment& env, Vector3 sun_color) const;
  void send_particle_air(const Environment& env, Vector3 sun_color, Vec3 viewer);
  void send_decal_air(const Environment& env, Vector3 sun_direction, Vector3 sun_color, Vec3 viewer);
  render_math::SkyAround sky_around(const Environment& env) const;
  void send_sky_dome(const Environment& env, Vector3 sun_direction, Vector3 sun_color);
  // A dome around the camera, behind everything (no depth written).
  void draw_sky(const Camera3D& camera);
  // The sky's colors for what takes a gradient: the environment's, or the air's sky's once its
  // light is worked out.
  render_math::SkyGradient sky_gradient(const Environment& env) const;

  // --- The air (renderer_atmosphere.cpp) --------------------------------------------------------

  void compile_air_shaders();
  // The air's part of a frame, before anything is drawn with it: its tables, the light of its sky,
  // and the sun as it comes through it (into `lights`).
  void prepare_air(const Environment& env, const Camera3D& camera, SceneLights& lights);
  void draw_air(const Environment& env);
  void load_air_targets();
  // The transmittance and multiple scattering tables, made again when the air changed.
  void make_air_tables(const Environment& env);
  bool air_tables_current(const render_math::Atmosphere& model, Vec3 ground) const;
  void draw_multiple_table();
  // The sky around the eye and the aerial table: every frame (the sun and the eye move).
  void draw_air_views();
  // Draws one table through its pass, every texel replaced.
  void draw_air_table(const Shader& pass, const RenderTexture2D& table);
  void bind_air_tables();
  // The air's numbers, for a shader that reads them.
  void send_air_model(const Shader& program) const;
  // What reads the air's sky and haze takes besides: the sun above it, the aerial reach and the
  // clouds.
  void send_air_reading(const Shader& program, const Environment& env) const;
  // The light of the air's sky, worked out again when the sun or the air changed enough: the first
  // time at once, after that on another thread while the frames go on.
  void refresh_air_light(const Environment& env);
  render_math::SkyLightKey air_light_key(const Environment& env) const;
  void draw_air_picture(const Environment& env);
  void make_air_light_now();
  void take_air_picture();
  void collect_air_light();
  void upload_air_light(const render_math::SkyLight& light);
  // Whether the lit shader takes its light from the sky all around from a worked-out picture: a
  // sky picture, or the air's sky.
  bool sky_light_ready() const;
  void send_air_light();
  void release_air();
  void unload_air_shaders();

  // --- The sky as a picture (renderer_sky.cpp) --------------------------------------------------

  // Draws with the picture the environment names: kept from before when it was drawn before and
  // its file is unchanged, loaded (and its light worked out) otherwise. The sky it replaces is
  // put away in the cache, not let go, unless the cache has no room for it.
  void use_sky_picture(const Environment& env);
  void upload_sky_picture(const FloatImage& picture);
  // The split sum's table both a sky picture's light and the air's take: made once.
  void ensure_reflectance_table();
  // Lets go of every sky put away (the game's folder changed: see Renderer::set_images_dir).
  void drop_cached_skies();
  // Tells the lit and sky shaders whether the sky is a picture, how it is turned and its light.
  void send_sky_light(const Environment& env);
  void send_picture_light();
  void release_sky_light();

  // --- Objects (renderer_objects.cpp) -----------------------------------------------------------

  const MaterialDesc& factors_of(int material) const;
  // Sets a material's uniforms for a pass (only cut-out and wind for the shadow map's). Returns
  // true when it must be drawn without backface culling.
  bool apply_material(int index, render_math::AlphaPass pass);
  bool apply_factors(const MaterialDesc& factors, render_math::AlphaPass pass);
  void send_surface(const MaterialDesc& factors);
  void send_uv_sets(const MaterialDesc& factors, render_math::AlphaPass pass);
  struct BaseUvUniforms {
    int set;
    int turn;
    int offset;
  };
  void send_base_uv(const Shader& program, const BaseUvUniforms& at, float base, const UvTransform& transform) const;
  void send_clearcoat(const ClearcoatDesc& coat);
  void send_foliage(const MaterialDesc& factors);
  void send_skin(const MaterialDesc& factors);
  void send_specular(const SpecularDesc& specular);
  void cover_edges(bool cut_out);
  void send_alpha(const render_math::AlphaTest& test);
  // A material's uniforms for the lit pass: its surface, its alpha test and its depth stage.
  void send_lit_material(const MaterialDesc& factors, const render_math::AlphaTest& test);
  void send_motion_alpha(const render_math::AlphaTest& test, bool covering);
  // Draws what the current 3D view can see, copies of a mesh that come together in one call per
  // part. `viewer` is the game camera in both passes: detail is judged by how big things look to
  // the player, not to the sun. Returns where the pass's record numbers start in `slots`.
  // `level_bias` makes it take coarser levels of detail than the view does (level_span.hpp);
  // `copy_angle`: the smallest a scattered copy is drawn at, when more than `detail_angle`.
  std::size_t draw_objects(bool depth_pass, Vec3 viewer, float detail_angle = render_detail::kUsualDetail,
                           float level_bias = render_math::kNoLevelBias, float copy_angle = 0.0f);
  // What the pass being set up sees (in the shadow map's, the nearer cascades and which casters).
  render_math::View view_of(bool depth_pass, Vec3 viewer, float detail_angle) const;
  // view_of's, with draw_objects' settings, the wind's sway and (in the shadow map's) its reach.
  render_math::View objects_view_of(bool depth_pass, Vec3 viewer, float detail_angle, float level_bias,
                                    float copy_angle) const;
  void draw_batches(std::size_t first, ObjectPass& pass);
  // Whether a batch is drawn by the shadow map's other program (the impostors' are drawn apart).
  bool cast_by_other_program(const render_math::InstanceBatch& batch, const ObjectPass& pass) const;
  // The shadow pass's impostors, after its other casters, with the program that writes their depth.
  void cast_pictures(std::size_t first, const render_math::View& view);
  // Whether the pass being set up looks from the sun (keeps sizes): where impostors cast from their pictures.
  bool sun_view() const;
  // The pass's batches; when `depth_stages`, in the camera's opaque stages (see depth_first).
  void draw_staged(std::size_t first, ObjectPass& pass, bool depth_stages);
  // The depth stage of the camera's opaque pass (see depth_first), leaving it at the next stage.
  void draw_depth_first(std::size_t first, ObjectPass& pass);
  void enter_depth_stage(render_math::DepthStage stage);
  // At the stage that shades on the drawn depth: how a material is drawn, on its own depth or whole.
  void follow_drawn_depth(const MaterialDesc& factors, const render_math::AlphaTest& test);
  // Whether a material waits for the stage after the depth one (it was not drawn first).
  bool waits_for_shading(const MaterialDesc& factors, const ObjectPass& pass) const;
  // The pass draw_objects draws with: the lit shader's, or the depth shader's for a shadow map.
  ObjectPass object_pass(bool depth_pass, const render_math::View& view);
  // Gathers into `batches` what the view sees (in the shadow map's pass, what casts a shadow).
  void gather_copies(const render_math::View& view, bool depth_pass);
  // The objects of one winding (mirrored or not) the view sees, into `batches`.
  void gather_wound(const render_math::View& view, bool depth_pass, bool mirrored);
  // `first`: where the pass's record numbers start in `slots`.
  void draw_batch(const render_math::InstanceBatch& batch, std::size_t first, ObjectPass& pass);
  // Turns the pass's winding for mirrored copies (or back), only when it changes.
  static void face_by_winding(bool mirrored, ObjectPass& pass);
  // The copies of a batch (`run`) a pass draws a part for: all, unless the part is a piece judged
  // on its own (piece_culling.hpp), then those whose piece it sees.
  render_detail::InstanceRun piece_run(const GpuPrimitive& part, const render_math::InstanceBatch& batch,
                                       const render_detail::InstanceRun& run, const ObjectPass& pass);
  // Every pass ends with front faces counter-clockwise, as the rest of the frame draws them.
  static void face_forward(ObjectPass& pass) { face_by_winding(false, pass); }
  // What a lit pass leaves set for whatever draws after it: front faces wound as usual, no terrain.
  void finish_lit_pass(ObjectPass& pass) {
    face_forward(pass);
    end_terrains(pass);
  }
  void use_material(int material, ObjectPass& pass);
  void draw_primitive(const GpuPrimitive& primitive, const render_detail::InstanceRun& run, ObjectPass& pass);

  // --- See-through surfaces (renderer_see_through.cpp) -------------------------------------------

  // After the opaque surfaces of the view whose records start at `first` in `slots`: the
  // see-through parts of what it saw, the farthest first, mixed with what is behind them.
  void draw_see_through(std::size_t first, Vec3 viewer);
  void gather_see_through(std::size_t first, Vec3 viewer);
  void add_see_through(const render_math::InstanceBatch& batch, std::size_t first, Vec3 viewer);
  bool has_see_through(int mesh) const;
  // Which meshes have see-through parts, worked out whenever meshes or materials are uploaded.
  void note_see_through_meshes();
  // The gathered see-through draws, in the order they were sorted in.
  void draw_sorted_see_through(ObjectPass& pass);
  // How far a see-through draw is, to sort them back to front (water layers go last).
  void draw_see_through_copies(const render_math::SeeThroughDraw& draw, ObjectPass& pass);
  // One pass of the lit program over see-through things, mixing them in and writing no depth.
  void draw_see_through_pass(void (Impl::*draw)(ObjectPass&));
  // Before the camera's water is drawn: what is under it, and the copy of the picture it reads.
  void see_under_water();
  bool sees_under_water() const;
  void draw_under_water(ObjectPass& pass);
  void draw_water_front(ObjectPass& pass);
  void draw_water_front_copies(const render_math::SeeThroughDraw& draw, ObjectPass& pass);
  void draw_particles_under_water();

  // --- Scattered copies (renderer_scatter.cpp) -------------------------------------------------

  // Writes the records of the scene's scattered copies, cell by cell, when they changed.
  void lay_out_scattered(const Scattered& scattered);
  // One set's, from record `first` on. Returns the record after its last.
  void lay_out_sets(const Scattered& scattered, const render_detail::ScatterQuality& wanted);
  std::size_t lay_out_set(const ScatterSet& authored, std::size_t first);
  // Forgets what was laid out of the sets before, and what was drawn by it.
  void forget_layouts();
  // Notes the materials of a mesh scattered copies are drawn with (see render_math::with_found_foliage).
  void plant_set(const ScatterSet& set);
  std::vector<bool> planted_materials() const;
  // The materials as drawn: as loaded, with what scripts changed of their glow and the plants found.
  void refresh_material_factors();
  std::vector<std::size_t> triangle_counts() const;
  bool blade_mesh(int mesh) const;

  // --- Impostors (renderer_impostors.cpp) -------------------------------------------------------

  // The impostor mesh (render_math::impostor_mesh) a mesh is drawn with far away, with the atlas
  // and grid `asked` says: baked the first time it is asked for. kNoIndex where none can be (a mesh
  // that is not the scene's, of blades or skinned, or a card without the texture unit).
  int impostor_of(int mesh, const ImpostorDesc& asked);
  bool impostor_possible(int mesh, const ImpostorDesc& asked) const;
  // `asked`, starting no nearer than where `impostor` (an impostor mesh, or none) is sharp on the
  // picture drawn, for a copy `scale` times its mesh's size (render_math::sharp_impostor_from);
  // as asked when that leaves it no room to fade in before `end` (a blurred impostor costs less
  // than meshes drawn to the end).
  ImpostorDesc sharp_impostor(ImpostorDesc asked, int impostor, float scale, const render_math::LevelEnd& end) const;
  // Whether impostors are drawn dithered in `pass`, for the temporal smoothing to soften: with
  // several samples a pixel too, where alpha to coverage would share each pixel out by the same
  // pattern every frame (a stipple the smoothing cannot average away); not without the smoothing
  // (cut out instead), nor into the shadow map (which dithers its own).
  bool dithers_impostors(render_math::AlphaPass pass) const;
  render_detail::GpuImpostor bake(int mesh, const render_math::ImpostorAtlas& atlas);
  std::vector<render_detail::BakePart> bake_parts(int mesh) const;
  render_math::ImpostorSphere sphere_of(int mesh) const;
  void upload_pictures(render_detail::GpuImpostor& impostor, render_math::ImpostorPixels pixels) const;
  void release_impostors();
  // The material an impostor of `mesh` is lit as: its leaves' (foliage or cut out), else its first part's.
  int lit_like(int mesh) const;
  // Its impostors' material values, after the materials' (their foliage found) changed.
  void refresh_impostor_factors();
  // Bakes the impostors of `mesh` again (its vertices or materials changed).
  void rebake_impostors(int mesh);
  // The parts a mesh is drawn with: a scene's mesh's, or an impostor's quad.
  const std::vector<GpuPrimitive>& parts_of(int mesh) const;
  // Whether a level of detail can be drawn: a scene's mesh, or an impostor.
  bool drawable(int mesh) const;
  // The values of a part's material: its own, or its impostor's.
  const MaterialDesc& part_factors(const GpuPrimitive& part) const;
  // Draws an impostor's part: its pictures, sphere and grid sent for the call alone.
  void draw_impostor_part(const GpuPrimitive& part, const render_detail::InstanceRun& run, ObjectPass& pass);
  void send_impostor(const render_detail::GpuImpostor& impostor, const render_detail::ImpostorUniforms& uniforms) const;
  // Whether the scattered copies are laid out already as they are now, with that quality.
  bool laid_out_as(std::uint64_t version, const render_detail::ScatterQuality& wanted) const;
  // A level of a set: its own records (from `first` on) for one of the set's own levels, else
  // those of the own level it was made for (`own`: the layout of each, by source). Returns the
  // record after its last.
  std::size_t lay_out_level(const ScatterSet& set, const render_math::DrawnLevel& level, std::size_t first,
                            std::vector<int>& own);
  std::size_t lay_out_records(const ScatterSet& set, const render_math::DrawnLevel& level, std::size_t first);
  // The records of a set's copies in `order`, from `first` on, each with its own tint on `look`.
  std::size_t write_copies(const ScatterSet& set, render_math::InstanceLook look, std::size_t first,
                           const std::vector<std::size_t>& order);
  void lay_out_made(const render_math::DrawnLevel& level, int source, float fade);
  // Where the shader of a pass takes the distances of a level drawn from another's records.
  int level_range_location(const Shader& program) const;
  const render_detail::LevelUniforms& levels_of(const Shader& program) const;
  // The sphere round a mesh and, for the lit pass, the box round its leaves (render/crown_shade.hpp).
  void use_mesh_shape(int mesh, const ObjectPass& pass);
  void use_mesh_sphere(int mesh, const ObjectPass& pass);
  void use_crown_box(int mesh, const ObjectPass& pass);
  Bounds crown_of(int mesh) const;
  Vector4 fading_sphere(int mesh) const;
  void send_size_angle(const Shader& program, float angle);
  void draw_sized(std::size_t first, ObjectPass& objects, bool depth_pass);
  // Sends a pass's level scale, its `bias` (level_span.hpp), to `levels`' shader.
  void send_level_scale(const Shader& program, const render_detail::LevelUniforms& levels, float bias);
  // To the lit program, or to both of the shadow map's.
  void send_level_scale(bool depth_pass, float bias);
  // One value to both of the shadow map's programs.
  template <typename Value>
  void send_depth(int render_detail::DepthUniforms::* location, Value value) const {
    for (const render_detail::DepthProgram* program : depth_programs())
      render_detail::send(program->shader, program->uniforms.*location, value);
  }
  // Hands the pass's shader the distances of `range` (InstanceBatch::range), when it changes.
  void use_level_range(int range, ObjectPass& pass);
  // Adds to `batches` the cells the view sees.
  void gather_scattered(const render_math::View& view, bool depth_pass);

  // --- Decals (renderer_decals.cpp) ------------------------------------------------------------

  // Where the frame's decals are: on the objects they were placed on that are still there, drawn, and
  // shown at the viewer's distance from them.
  void gather_decals(const Scene& scene, Vec3 viewer);
  void gather_decal(const Scene& scene, const Decal& decal, Vec3 viewer);
  const Texture2D* decal_picture(const std::string& image);
  // Darkens what the scene's opaque surfaces drew under each decal; nothing is written to depth.
  void draw_decals();
  void draw_decal_run(std::size_t first, std::size_t past);
  void begin_decals();
  void end_decals();
  void release_decals();

  // --- Particles (renderer_particles.cpp) -------------------------------------------------------

  // Particles are hidden behind objects but do not hide each other (no depth written). Ordinary
  // ones cover what is behind them; glowing ones add their light to it.
  void draw_particles(const ParticleSystem& system, const Camera3D& camera);
  // The pictures a particle system uses and their batches. A picture the game's images folder does
  // not have is null: those particles are drawn as dots.
  void batch_particle_pictures(const ParticleSystem& system);
  // Lays the particles out, sends them to the graphics card, and copies what soft ones fade into.
  void prepare_particles(const ParticleSystem& system, const Camera3D& camera);
  // What every run of particles is drawn with: the shader, its view, and what soft ones fade into.
  void begin_particles();
  // Sun-facing caster quads are uploaded once and reused by all cascades before color quads.
  void gather_particle_casters(const ParticleSystem* system);
  void lay_out_particle_shadows(const Camera3D& view);
  void lay_out_lamp_particle_shadows(const PointLight& light);
  void draw_lamp_particle_shadows();
  void draw_particle_shadows(const Matrix& light_matrix);
  void load_particle_shadow_shader();
  void draw_particle_shadow_run(const render_math::ParticleRun& run);
  void draw_particle_runs(bool glowing);
  void draw_particle_run(const render_math::ParticleRun& run);
  // A run's picture and look, drawn as the blending set says.
  void draw_particle_picture(const render_math::ParticleRun& run);
  void end_particles();
  // Glowing particles, when the environment limits them, are gathered apart (into `glow`) and added
  // to the picture within that limit once every particle is drawn.
  bool gathers_glow() const { return glow_limit > 0.0f && particle_layout.any_glow; }
  void begin_gathering_glow();
  void add_gathered_glow();
  // The framebuffer the lit scene is being drawn into: of several samples a pixel, or the lit picture.
  unsigned int drawing_framebuffer() const;
  // The depth of what was drawn so far where particles read it: in the lit picture's own (which
  // glow gathered apart is hidden by), and copied for soft particles to fade into.
  void share_scene_depth();
  // The depth soft particles fade into, copied from the lit picture's.
  void copy_soft_particle_depth();
  // The light lit particles take: the sun, the sky and the nearest point lights.
  void send_particle_lights(Vector3 sun_direction, Vector3 sun_color, const Environment& env,
                            const render_math::PointLightUniforms& points);

  // --- The view model (renderer_view_model.cpp) ---------------------------------------------------

  // A first-person weapon or hands: drawn after the world, its depths in front of all of it (it
  // never goes into a wall), with a field of view of its own, in the world's shadow at the eye and
  // its own shadow, the camera's ambient occlusion, and a fill light of its own.
  void draw_view_model(const Camera3D& camera);
  // Its own sun shadow (render/view_model_shadow.hpp), drawn with the frame's other shadows.
  void draw_view_model_shadow(Vec3 viewer);
  bool view_model_shadow_wanted();
  bool ensure_view_model_shadow();
  // Its casters' depth into view_model_shadow, as the sun sees them from `sun`.
  void draw_view_model_depth(const render_math::ViewModelSunView& sun, Vec3 viewer);
  void draw_view_model_casters(Vec3 viewer);
  // Tells the lit shader whether the view model's shadow is read, and where it is.
  void send_view_model_shadow(bool on);
  // Whether an object is drawn as the view model this frame: it or an object it is under says so,
  // and the view draws view models apart.
  bool drawn_apart(const Scene& scene, const GameObject& object) const;
  // The projection it is drawn with: its field of view, jittered as the world's is.
  Matrix view_model_projection() const;
  void light_view_model(Vec3 viewer);
  // Its objects and their see-through parts; returns where their record numbers start in `slots`.
  std::size_t draw_view_model_objects(Vec3 viewer);
  // Its objects of one winding into `batches` (in a depth pass, those that cast a shadow).
  void gather_view_model(bool mirrored, Vec3 viewer, bool depth_pass);
  // Where it covers the picture, into the motion target's alpha: the frames before count for less
  // there (its motion is not the world's).
  void draw_view_model_motion(std::size_t first, Vec3 viewer);
  // Whether the frame has a view model (view_model_in_frame); one gone forgets its last view.
  bool note_view_model_in_frame();
  // The view model's lens this frame, without the jitter.
  Matrix view_model_lens() const;
  // Where the motion pass sees the view model from, this frame and the last it was drawn.
  void send_view_model_motion_view();

  // --- Temporal anti-aliasing (renderer_temporal.cpp) -------------------------------------------

  // Whether the environment asks for it, and whether the frames before can be used (see
  // temporal.hpp); the shift of this frame's fine patterns.
  void begin_temporal(const Environment& env, const Camera3D& camera);
  void stamp_clocks();
  void move_view(const render_math::TemporalView& view);
  render_math::TemporalView temporal_view(const Camera3D& camera) const;
  // Moves the view of the lit pass (between BeginMode3D and EndMode3D) by this frame's jitter,
  // keeping the view without it.
  void jitter_view();
  bool motion_needed() const { return temporal.on && temporal.history_valid; }
  // Where the opaque surfaces of the lit pass (their record numbers from `first` in `slots`) moved
  // from, into `motion`; drawing goes on where it was.
  void draw_motion(std::size_t first, Vec3 viewer);
  void send_motion_frame(Vec3 viewer);
  // The last frame's view, records and time, to a pass that works out where things moved from.
  void send_motion_view(const Shader& program, const render_detail::MotionUniforms& at);
  // Whether the lit pass writes where its opaque surfaces moved from, in place of the motion pass:
  // into the picture's second color (several samples a pixel only where the card has textures of
  // them; elsewhere, or when it is drawn apart, the motion pass draws it).
  bool motion_in_lit() const;
  void begin_lit_motion();
  void end_lit_motion();
  // The lit pass's motion and depth into the motion target, one sample a pixel; drawing goes on
  // where it was.
  void resolve_lit_motion();
  void resolve_motion_samples();
  // Whether the frame is smoothed with the frames before: the scene asks, the game allows it and
  // the card can.
  bool temporal_wanted(const Environment& env) const;
  // Where this frame's particles and see-through surfaces (which write no motion: what is behind
  // them shows through) cover the picture, into the motion target's alpha.
  void mark_particle_cover();
  void mark_see_through_cover(Vec3 viewer);
  // The frame's texels as they were, before this frame's go to the graphics card.
  void keep_previous_texels();
  // Notes when an object's record (and bones) were not its own the frame before.
  void note_fresh_record(const Scene& scene, const GameObject& object, const render_math::InstanceLook& look,
                         std::size_t bones);
  void carry_fresh_texels();
  void give_up_temporal();
  void release_temporal_targets();
  void remake_previous_texels();
  void release_previous_texels();
  // The lit picture mixed with the frames before, into the newer history.
  void resolve_temporal();
  // This frame's jitter (see temporal.hpp), in the scene's pixels: more phases the smaller it is drawn.
  Vector2 frame_jitter() const;
  // Whether the scene is drawn smaller than the output and rebuilt to its size (temporal upscaling).
  bool upscaling() const;
  void send_temporal_inputs(const RenderTexture2D& before);
  void send_temporal_view();
  void end_temporal();
  // What post-processing starts from: the mixed picture, or the lit one.
  const RenderTexture2D& lit_picture() const;

  // --- Sun shadows (renderer_shadows.cpp) -------------------------------------------------------

  // Renders the scene's depth from the sun and hands the result to the lit shader.
  void draw_shadow_map(const Camera3D& camera, const Environment& env, const ParticleSystem* particles);
  // held_shadow and build_shadow made as wide as `cascades` needs (none for one alone or near ones
  // only): false when the card cannot make them, and the far cascades are drawn every frame.
  bool ensure_held_shadow(int cascades);
  bool holds_far_cascades(int cascades) const;  // whether they are as wide as `cascades` needs
  void forget_kept_cascades();                  // none kept, none being drawn aside
  void release_far_targets();
  void prepare_held_shadow(const render_math::Cascades& cascades);
  void draw_sun_depth(const Camera3D& camera, Vec3 to_sun, const Environment& env);
  // Each cascade into its tile of the map, its matrix into light_matrices; a far one kept as it was
  // drawn instead when it may be (`cascades` then holds it as it was drawn), what moves drawn over it.
  void draw_cascades(render_math::Cascades& cascades, Vec3 viewer, Vec3 to_sun);
  void note_view_reach(const Camera3D& camera, Vec3 to_sun, float sun_size);
  render_math::ShadowReach reach_of(const render_math::Cascades& cascades, int cascade) const;
  void draw_or_keep_cascade(render_math::Cascades& cascades, int cascade, Vec3 viewer, Vec3 to_sun);
  bool may_keep(const render_math::Cascades& cascades, int cascade) const;
  bool stays_kept(const render_math::Cascades& cascades, int cascade, Vec3 to_sun) const;
  void draw_kept_cascade(const render_math::Cascades& cascades, int cascade, Vec3 viewer, Vec3 to_sun);
  void keep_cascade(render_math::Cascades& cascades, int cascade, Vec3 viewer, Vec3 to_sun);
  void use_kept(render_math::Cascades& cascades, int cascade);
  void draw_over_kept(const render_math::Cascades& cascades, int cascade, Vec3 viewer);
  // The next of a kept cascade drawn aside a part this frame, when due (see
  // render_math::wants_rebuild): true when it is whole and has taken the kept one's place.
  bool build_part(const render_math::Cascades& cascades, int cascade, Vec3 viewer, Vec3 to_sun);
  bool building(const render_math::Cascades& cascades, int cascade, Vec3 viewer, Vec3 to_sun);
  void start_build(const render_math::Cascades& cascades, int cascade, Vec3 viewer, Vec3 to_sun);
  void draw_build_part(int cascade);
  void aim_at_build_square(int cascade);  // build_shadow bound, drawn into the cascade's square
  void note_cascade_steps(const render_math::Cascades& cascades);
  bool finish_build(int cascade);
  // A far cascade's square in held_shadow or build_shadow.
  render_detail::DepthSquare far_square(const RenderTexture2D& target, int cascade) const;
  bool draws_over() const;
  // Cascade `cascade` into its tile: cleared first when all or what is held of it is drawn.
  void draw_cascade(const render_math::Cascades& cascades, int cascade, Vec3 viewer, render_math::Casters casters);
  void aim_at_tile(const render_math::Cascade& cascade);
  void note_nearer_cascades(const render_math::Cascades& cascades, int cascade);
  // A far cascade's tile copied into its place in held_shadow (`to_held`) or back.
  void copy_held_tile(const render_math::Cascade& cascade, int index, bool to_held);
  // Draws the depth from the sun's point of view into the viewport set (particles too, unless only
  // what is held is drawn). Returns the matrix that leads into that view.
  Matrix draw_depth_from(const Camera3D& sun_view, Vec3 viewer, float level_scale);
  void send_cascades(const render_math::Cascades& cascades, float sun_size);

  // --- Point and spot lights' shadows (renderer_local_shadows.cpp) ------------------------------

  // Draws the depth seen from each light of `local_shadows` into its tiles of the atlas and hands
  // them to the lit shader (none when the frame has none, or the card cannot hold the atlas).
  // `viewer`: the game camera, which judges detail as in the sun's pass.
  void draw_local_shadows(Vec3 viewer);
  bool local_shadows_wanted();
  void draw_light_shadow(const render_math::LocalShadow& shadow, Vec3 viewer);
  void draw_shadow_tile(const Camera3D& view, int tile, Vec3 viewer);
  void send_local_shadows();
  void send_no_local_shadows();

  // --- How much of the sky each surface sees (renderer_sky_occlusion.cpp) -------------------------

  // Whether what covers the sky darkens the light from it: the scene darkens creases, and the card
  // can make the atlas.
  bool sky_occlusion_wanted(const Environment& env);
  bool ensure_sky_atlas();
  // Draws the views of the sky this frame is due (render_math::sky_view_due), if any, and tells the
  // lit shader whether they are read.
  void draw_sky_occlusion(const Environment& env, Vec3 eye);
  void draw_sky_view(int view, Vec3 eye);
  void draw_still_objects(Vec3 eye);
  bool sky_views_ready() const;
  // The views to the ambient occlusion pass, which looks its pixels up in them.
  void send_sky_views();
  void bind_sky_atlas() const;
  // The views drawn round another scene are forgotten (drawn afresh as the frames go by).
  void forget_sky_views();

  // --- Reflections (renderer_reflections.cpp) ---------------------------------------------------

  // Captures one more face of the camera's surroundings into the panorama the lit shader reflects.
  // Six frames make a full turn, so reflections follow the camera with a short delay.
  void capture_reflection_face(const Camera3D& camera);
  void capture_face(Vector3 eye);
  void draw_surroundings(const render_math::CubeFace& face, Vector3 eye);
  std::size_t draw_reflected_objects(Vector3 eye);
  void copy_face_to_panorama(const render_math::CubeFace& face);
  void blur_panorama_levels();

  // --- Post-processing (renderer_post.cpp) ------------------------------------------------------

  // hdr -> the frames before mixed in -> bloom -> tone mapping -> anti-aliasing -> `output` (the
  // screen when null).
  void post_process(const Environment& env, const RenderTexture2D* output);
  void draw_occlusion(float amount);
  void blur_occlusion();
  void note_screen_shade(float amount);
  void send_view_model_depths(const Shader& program) const;
  // Whether the camera's lit pass reads the occlusion drawn after the last frame (see screen_shade_amount).
  bool screen_shade_readable() const;
  // Read where each fragment's place is seen through `seen_from` (world to a picture): the camera
  // the occlusion was drawn for (screen_shade_view), or the view model's own camera now.
  void begin_screen_shade(const Matrix& seen_from);
  void end_screen_shade();
  void draw_bloom(const Environment& env);
  // Blurs `picture` across, then down. `scratch` (the same size) holds the half-way result.
  void blur(const RenderTexture2D& picture, const RenderTexture2D& scratch);
  // Auto exposure, before bloom (whose threshold is of the exposed picture): measures the lit
  // picture's brightness and adapts the exposure to it (when the settings have it on; off, the
  // next time it is on starts anew).
  void adapt_exposure(const AutoExposure& settings);
  void measure_luminance();
  void send_adaptation(const AutoExposure& settings);
  // What a pass that exposes the picture (the bloom threshold, tone mapping) takes of auto exposure,
  // while it is being drawn with.
  void send_exposure(const Shader& pass, const AutoExposure& settings);
  void tone_map(const Environment& env);
  void send_grade(const Environment& env);
  void send_underwater();
  void antialias(const RenderTexture2D* output);
  // The last pass's shader, its values set: smoothing, or after the frames are mixed, sharpening.
  const Shader& begin_finish(int width, int height);
  void copy_depth_to(const RenderTexture2D& output);

  // --- Over the picture (renderer_overlay.cpp) --------------------------------------------------

  void draw_hud_text(const HudItem& item);
  // How wide a text is drawn, in whole pixels, with a font chain ("" for the built-in face).
  int laid_text_width(const std::string& text, int size, const std::string& font);
  void draw_hud_image(const HudItem& item);
  // Keeps what the target drawn into shows now in held_picture (HudItem::Kind::Hold).
  void hold_picture(const HudItem& item);
  void draw_held_picture(const HudItem& item);
  bool keeps_picture_of(long long frame) const;  // whether held_picture holds what that frame kept
  // Keeps the picture, or draws what was kept (a dissolve's or a wipe's): false for any other item.
  bool draw_kept(const HudItem& item);
  // Draws a text, a rectangle or an image, or starts or ends a clip; returns whether what follows
  // is clipped (`clipped`: whether it was before).
  bool draw_hud_item(const HudItem& item, bool clipped);
  void draw_hud_picture(const HudItem& item);  // a text, a rectangle or an image
};

}  // namespace redgem
