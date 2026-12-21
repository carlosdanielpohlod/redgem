// What the renderer draws into: the shadow map and the reflection targets, made once, and the
// post-processing targets, which follow the size of the output.

#include "render/renderer_impl.hpp"

#include <stdexcept>
#include <string>

#include "core/log.hpp"

namespace redgem {
namespace {

using namespace render_detail;
using render_math::downscaled;

// Bloom is blurred at a fraction of the resolution, which is both cheaper and wider.
constexpr int kBloomDownscale = 4;
constexpr int kOcclusionDownscale = 2;  // ambient occlusion is computed at half resolution
constexpr int kDepthFormat24 = 19;      // raylib's internal id of a 24-bit depth texture
constexpr int kOneMipLevel = 1;         // a texture with no smaller copies of itself
// Reflections: one cube face at a time, gathered into a panorama.
constexpr int kReflectionFaceSize = 256;  // pixels along each side
constexpr int kPanoramaWidth = 1024;      // pixels
constexpr int kPanoramaHeight = 512;
constexpr int kHdrFormat = PIXELFORMAT_UNCOMPRESSED_R16G16B16A16;  // linear light, brighter than white allowed
// The adapted exposure, in full floats: in half floats a frame's small step toward the target is
// rounded away and the exposure stops short of it.
constexpr int kExposureFormat = PIXELFORMAT_UNCOMPRESSED_R32G32B32A32;
constexpr int kScreenFormat = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;  // what ends up on screen

// A depth texture (not a render buffer: the ambient occlusion pass and the lit shader read
// depth), attached to the framebuffer being set up.
Texture2D load_depth_texture(unsigned int framebuffer, int width, int height) {
  Texture2D depth{};
  depth.id = render_detail::depth_texture(width, height);  // (the format a picture of several samples has)
  depth.width = width;
  depth.height = height;
  depth.format = kDepthFormat24;
  depth.mipmaps = kOneMipLevel;
  rlFramebufferAttach(framebuffer, depth.id, RL_ATTACHMENT_DEPTH, RL_ATTACHMENT_TEXTURE2D, 0);
  return depth;
}

// An empty color texture, attached to the framebuffer being set up.
Texture2D load_color_texture(unsigned int framebuffer, int width, int height, int format) {
  Texture2D color{};
  color.id = rlLoadTexture(nullptr, width, height, format, kOneMipLevel);
  color.width = width;
  color.height = height;
  color.format = format;
  color.mipmaps = kOneMipLevel;
  rlFramebufferAttach(framebuffer, color.id, RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_TEXTURE2D, 0);
  return color;
}

RenderTexture2D load_target(int width, int height, int format, bool with_depth) {
  RenderTexture2D target{};
  target.id = rlLoadFramebuffer();
  rlEnableFramebuffer(target.id);
  target.texture = load_color_texture(target.id, width, height, format);
  if (with_depth) target.depth = load_depth_texture(target.id, width, height);
  const bool complete = rlFramebufferComplete(target.id);
  rlDisableFramebuffer();
  if (!complete) {
    UnloadRenderTexture(target);
    throw std::runtime_error("cannot create a render target (no float framebuffer support?)");
  }
  SetTextureFilter(target.texture, TEXTURE_FILTER_BILINEAR);
  SetTextureWrap(target.texture, TEXTURE_WRAP_CLAMP);
  return target;
}

void unload_depth_target(RenderTexture2D& target) {
  if (!loaded(target)) return;
  rlUnloadTexture(target.depth.id);
  rlUnloadFramebuffer(target.id);
  target = RenderTexture2D{};
}

// A framebuffer with only a depth texture, which shaders sample (the sun's shadow map, what soft
// particles fade into).
RenderTexture2D load_depth_target(int width, int height) {
  RenderTexture2D target{};
  target.id = rlLoadFramebuffer();
  target.texture.width = width;
  target.texture.height = height;
  rlEnableFramebuffer(target.id);
  target.depth = load_depth_texture(target.id, width, height);
  const bool complete = rlFramebufferComplete(target.id);
  rlDisableFramebuffer();
  if (complete) return target;
  unload_depth_target(target);  // (a card that refuses it keeps nothing of it)
  throw std::runtime_error("cannot create a depth target");
}

// A target that draws on another's depth (which stays that other's when it is unloaded).
RenderTexture2D load_target_on(const Texture2D& depth, int format) {
  RenderTexture2D target{};
  target.id = rlLoadFramebuffer();
  rlEnableFramebuffer(target.id);
  target.texture = load_color_texture(target.id, depth.width, depth.height, format);
  rlFramebufferAttach(target.id, depth.id, RL_ATTACHMENT_DEPTH, RL_ATTACHMENT_TEXTURE2D, 0);
  const bool complete = rlFramebufferComplete(target.id);
  rlDisableFramebuffer();
  if (!complete) throw std::runtime_error("cannot create a render target on another's depth");
  return target;
}

// (raylib deletes whatever depth a framebuffer has when it unloads it: the other's is let go first.)
void unload_target_on(RenderTexture2D& target) {
  if (!loaded(target)) return;
  rlFramebufferAttach(target.id, 0, RL_ATTACHMENT_DEPTH, RL_ATTACHMENT_TEXTURE2D, 0);
  rlDisableFramebuffer();
  UnloadRenderTexture(target);
  target = RenderTexture2D{};
}

void unload(RenderTexture2D& target) {
  if (loaded(target)) UnloadRenderTexture(target);
  target = RenderTexture2D{};
}

// What a new target holds is undefined: it is cleared before anything reads it.
void clear(const RenderTexture2D& target) {
  BeginTextureMode(target);
  ClearBackground(::Color{0, 0, 0, 0});
  EndTextureMode();
}

// Whether a target is there and `width` x `height` pixels.
bool fits(const RenderTexture2D& target, int width, int height) {
  return loaded(target) && target.texture.width == width && target.texture.height == height;
}

bool fits(const RenderTexture2D& target, const PictureSides& sides) { return fits(target, sides.width, sides.height); }

bool same_sides(const RenderTexture2D& target, const RenderTexture2D& other) {
  return fits(target, other.texture.width, other.texture.height);
}

// Whether the scene's targets (`scene_target`) are `scene` pixels and the output's
// (`output_target`) `output`.
bool sized_for(const RenderTexture2D& scene_target, const RenderTexture2D& output_target, const PictureSides& scene,
               const PictureSides& output) {
  return fits(scene_target, scene) && fits(output_target, output);
}

// Whether the picture of several samples was already asked for at this size (made or not), with
// its motion or without.
bool asked_before(const Multisampled& target, int width, int height, int samples, bool motion) {
  return target.samples == samples && target.width == width && target.height == height && target.motion_asked == motion;
}

// Whether several samples a pixel were asked for and the graphics card could not make them.
bool refused(const Multisampled& target) { return target.samples > 0 && target.framebuffer == 0; }

}  // namespace

void Renderer::Impl::load_fixed_targets() {
  shadow = load_depth_target(render_math::kShadowMapSize, render_math::kShadowMapSize);
  forget_kept_cascades();  // (a new map holds none of them)
  reflection_face = load_target(kReflectionFaceSize, kReflectionFaceSize, kHdrFormat, true);
  panorama = load_target(kPanoramaWidth, kPanoramaHeight, kHdrFormat, false);
  // Around the horizon the panorama wraps; at the poles it must not (up would blend with down).
  rlTextureParameters(panorama.texture.id, RL_TEXTURE_WRAP_S, RL_TEXTURE_WRAP_REPEAT);
  rlTextureParameters(panorama.texture.id, RL_TEXTURE_WRAP_T, RL_TEXTURE_WRAP_CLAMP);
  luminance = load_target(render_math::kLuminanceSide, render_math::kLuminanceSide, kHdrFormat, false);
  for (RenderTexture2D& exposure : exposures) {
    exposure = load_target(kExposureSide, kExposureSide, kExposureFormat, false);
    SetTextureFilter(exposure.texture, TEXTURE_FILTER_POINT);  // one texel; OpenGL ES may not filter full floats
  }
}

void Renderer::Impl::ensure_targets(const PictureSides& output, const PictureSides& scene, int asked, bool motion) {
  if (!sized_for(hdr, ldr, scene, output)) make_targets(output, scene);
  const int width = scene.width;
  const int height = scene.height;
  const int samples = asked;  // (the environment's, which the card's abilities already held it to)
  if (asked_before(scene_samples, width, height, samples, motion)) return;
  render_detail::release(scene_samples);
  scene_samples = samples > 0 ? load_multisampled(width, height, samples, motion)
                              : Multisampled{0, 0, 0, width, height, 0, 0, motion};
  if (refused(scene_samples)) {
    log::warning("the graphics card cannot draw " + std::to_string(samples) + " samples a pixel: drawing one");
  }
}

// (A view whose frames are not mixed though its quality mixes them, the editor's or a level's that
// turns temporal anti-aliasing off, is drawn at full size: nothing would rebuild it.)
bool Renderer::Impl::draws_smaller(const Environment& env) const {
  return temporal_wanted(env) || !quality.temporal_antialias;
}

void Renderer::Impl::ensure_frame_targets(const PictureSides& output, const Environment& env) {
  const float wanted = draws_smaller(env) ? quality.scene_resolution : render_math::kFullSceneResolution;
  scene_resolution = render_math::held_scene_resolution(wanted);
  const PictureSides scene{render_math::scene_side(output.width, scene_resolution),
                           render_math::scene_side(output.height, scene_resolution)};
  ensure_targets(output, scene, env.msaa, temporal_wanted(env));
  bias_scene_textures(temporal_wanted(env));
}

// (Unmixed, a picture drawn smaller reads its textures as its own pixels pick them: sharper ones
// would shimmer, with nothing to smooth them.)
void Renderer::Impl::bias_scene_textures(bool mixed) {
  std::size_t terrain_textures = 0;
  for (const GpuTerrain& terrain : terrains) terrain_textures += terrain.textures.colors + terrain.textures.surfaces;
  const float levels = mixed ? render_math::texture_level_bias(scene_resolution) : 0.0f;
  const TextureBias wanted{levels, textures.size(), terrain_textures, scene_uploads};
  if (wanted.same_as(texture_bias)) return;
  for (const Texture2D& texture : textures) bias_texture_levels(texture.id, wanted.levels);
  for (const GpuTerrain& terrain : terrains) {
    bias_array_levels(terrain.textures.colors, wanted.levels);
    bias_array_levels(terrain.textures.surfaces, wanted.levels);
  }
  texture_bias = wanted;
}

void Renderer::Impl::resolve_samples() {
  if (resolve(scene_samples, hdr.id)) return;
  log::warning("the graphics card cannot copy the picture of several samples a pixel: drawing one");
  gpu.multisampling = false;
  render_detail::release(scene_samples);
}

// The scene's targets at its size; the tone mapped picture (and the frames before, see
// ensure_temporal_targets) at the output's.
void Renderer::Impl::make_targets(const PictureSides& output, const PictureSides& scene) {
  release_targets();
  screen_shade_amount = 0.0f;  // the new occlusion target holds none yet
  const int bloom_width = downscaled(scene.width, kBloomDownscale);
  const int bloom_height = downscaled(scene.height, kBloomDownscale);
  hdr = load_target(scene.width, scene.height, kHdrFormat, true);
  bloom_a = load_target(bloom_width, bloom_height, kHdrFormat, false);
  bloom_b = load_target(bloom_width, bloom_height, kHdrFormat, false);
  ldr = load_target(output.width, output.height, kScreenFormat, false);
  const int occlusion_width = downscaled(scene.width, kOcclusionDownscale);
  const int occlusion_height = downscaled(scene.height, kOcclusionDownscale);
  occlusion_a = load_target(occlusion_width, occlusion_height, kScreenFormat, false);
  occlusion_b = load_target(occlusion_width, occlusion_height, kScreenFormat, false);
}

void Renderer::Impl::ensure_water_target() {
  if (loaded(water_background)) return;
  water_background = load_target(hdr.texture.width, hdr.texture.height, kHdrFormat, true);
  // Continuous floors need continuous depth between pixels for the refracted ray to converge.
  SetTextureFilter(water_background.depth, TEXTURE_FILTER_BILINEAR);
}

void Renderer::Impl::ensure_water_front_target() {
  if (!loaded(water_front)) water_front = load_depth_target(hdr.texture.width, hdr.texture.height);
}

void Renderer::Impl::ensure_glow_target() {
  if (!loaded(glow)) glow = load_target_on(hdr.depth, kHdrFormat);
}

bool Renderer::Impl::ensure_local_shadow_atlas() {
  if (loaded(local_shadow)) return true;
  if (!gpu.local_shadows) return false;
  try {
    local_shadow = load_depth_target(render_math::kLocalShadowAtlasSize, render_math::kLocalShadowAtlasSize);
  } catch (const std::runtime_error&) {
    gpu.local_shadows = false;
    log::warning("the graphics card cannot hold the shadows of point and spot lights: they are left out");
  }
  return loaded(local_shadow);
}

bool Renderer::Impl::ensure_sky_atlas() {
  if (loaded(sky_atlas)) return true;
  if (sky_atlas_refused) return false;
  try {
    sky_atlas = load_depth_target(render_math::kSkyAtlasSize, render_math::kSkyAtlasSize);
    compare_on_read(sky_atlas.depth.id);
  } catch (const std::runtime_error&) {
    sky_atlas_refused = true;
    log::warning("the graphics card cannot hold the sky's views: covered places take the whole sky's light");
  }
  return loaded(sky_atlas);
}

bool Renderer::Impl::ensure_view_model_shadow() {
  if (loaded(view_model_shadow)) return true;
  if (view_model_shadow_refused) return false;
  try {
    view_model_shadow = load_depth_target(render_math::kViewModelShadowSize, render_math::kViewModelShadowSize);
  } catch (const std::runtime_error&) {
    view_model_shadow_refused = true;
    log::warning("the graphics card cannot hold the view model's own shadow: it is left out");
  }
  return loaded(view_model_shadow);
}

bool Renderer::Impl::holds_far_cascades(int cascades) const {
  const int tile = render_math::cascade_texels(cascades);
  const int width = (cascades - render_math::kSoftShadowCascades) * tile;
  return fits(held_shadow, width, tile) && fits(build_shadow, width, tile);
}

bool Renderer::Impl::ensure_held_shadow(int cascades) {
  if (holds_far_cascades(cascades)) return true;
  if (!gpu.kept_shadows) return false;
  const int tile = render_math::cascade_texels(cascades);
  const int width = (cascades - render_math::kSoftShadowCascades) * tile;
  release_far_targets();
  try {
    held_shadow = load_depth_target(width, tile);
    build_shadow = load_depth_target(width, tile);
  } catch (const std::runtime_error&) {
    release_far_targets();
    gpu.kept_shadows = false;
    log::warning("the graphics card cannot keep the far shadows: they are drawn every frame");
  }
  return holds_far_cascades(cascades);
}

void Renderer::Impl::release_far_targets() {
  unload_depth_target(held_shadow);
  unload_depth_target(build_shadow);
  forget_kept_cascades();  // (what they held is gone)
}

void Renderer::Impl::forget_kept_cascades() {
  kept_cascades = {};
  cascade_builds = {};
}

void Renderer::Impl::ensure_scene_depth_target() {
  if (!loaded(scene_depth)) scene_depth = load_depth_target(hdr.texture.width, hdr.texture.height);
}

// The motion at the scene's size, the frames before at the output's.
void Renderer::Impl::ensure_temporal_targets() {
  const int width = hdr.texture.width;
  const int height = hdr.texture.height;
  if (same_sides(motion, hdr) && same_sides(histories[0], ldr)) return;
  release_temporal_targets();
  motion = load_target(width, height, kHdrFormat, true);
  SetTextureFilter(motion.texture, TEXTURE_FILTER_POINT);  // depth and motion identify one surface
  SetTextureWrap(motion.depth, TEXTURE_WRAP_CLAMP);        // read around each pixel, at the edges too
  for (RenderTexture2D& history : histories)
    history = load_target(ldr.texture.width, ldr.texture.height, kHdrFormat, false);
  for (const RenderTexture2D* target : {&motion, &histories[0], &histories[1]}) clear(*target);
  temporal.seen_before = false;                    // (they hold nothing yet, whatever size the last frame was)
  attach_second_color(hdr.id, motion.texture.id);  // (where the lit pass writes its motion without samples)
}

void Renderer::Impl::release_temporal_targets() {
  if (loaded(hdr) && loaded(motion)) attach_second_color(hdr.id, 0);
  for (RenderTexture2D* target : {&motion, &histories[0], &histories[1]}) unload(*target);
}

void Renderer::Impl::release_targets() {
  unload_target_on(glow);  // before the lit picture, whose depth it draws on
  for (RenderTexture2D* target : {&hdr, &bloom_a, &bloom_b, &ldr, &occlusion_a, &occlusion_b, &water_background})
    unload(*target);
  release_temporal_targets();
  render_detail::release(scene_samples);
  unload_depth_target(scene_depth);
  unload_depth_target(water_front);
}

void Renderer::Impl::release_fixed_targets() {
  unload_depth_target(shadow);
  release_far_targets();
  unload_depth_target(local_shadow);
  unload_depth_target(view_model_shadow);
  unload_depth_target(sky_atlas);
  forget_sky_views();  // (what they held is gone)
  for (RenderTexture2D* target : {&reflection_face, &panorama, &debug_output, &luminance}) unload(*target);
  for (RenderTexture2D& exposure : exposures) unload(exposure);
}

}  // namespace redgem
