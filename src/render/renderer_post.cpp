// From the lit picture to the one on screen: the frames before mixed in (temporal anti-aliasing),
// ambient occlusion, bloom, auto exposure, tone mapping and anti-aliasing (or sharpening), each a
// full-screen pass.

#include "render/renderer_impl.hpp"

#include <raymath.h>

#include <cmath>
#include <utility>

#include "render/shaders/temporal.hpp"
#include "render/shaders/uniforms.hpp"
#include "render/terrain_textures.hpp"

namespace redgem {
namespace {

using namespace render_detail;
using render_math::kOff;
using render_math::kOn;

// Bloom: what is brighter than the threshold (in linear light, as exposed) glows: what shows more
// than kBloomStartEv over middle grey, nearly white on every tone curve. The sky glows only from
// kSkyBloomStartEv: a bright overcast, white on screen, does not spread a pale glow over the
// leaves in front of it; the sun's disc, far brighter, still glows.
constexpr float kBloomStartEv = 3.0f;
constexpr float kSkyBloomStartEv = 6.0f;
float bloom_threshold(float start_ev) { return std::exp2(render_math::kMiddleGreyLog2 + start_ev); }
constexpr int kBloomBlurPasses = 3;
constexpr float kSharpness = 0.25f;  // how much a picture smoothed with the frames before is sharpened

Vector2 size_of(const RenderTexture2D& target) {
  return {static_cast<float>(target.texture.width), static_cast<float>(target.texture.height)};
}

// Draws `source` through a full-screen shader into `target`.
void apply_effect(const RenderTexture2D& target, const Shader& effect, const RenderTexture2D& source) {
  BeginTextureMode(target);
  BeginShaderMode(effect);
  draw_full(source, target.texture.width, target.texture.height);
  EndShaderMode();
  EndTextureMode();
}

// apply_effect with a second texture, `extra`, bound to the effect's sampler at `location` (after
// the shader is on: starting a drawing lets go of the textures queued before).
void apply_effect_with(const RenderTexture2D& target, const Shader& effect, const RenderTexture2D& source, int location,
                       const Texture2D& extra) {
  BeginTextureMode(target);
  BeginShaderMode(effect);
  SetShaderValueTexture(effect, location, extra);
  draw_full(source, target.texture.width, target.texture.height);
  EndShaderMode();
  EndTextureMode();
}

}  // namespace

void render_detail::draw_full(const RenderTexture2D& source, int width, int height) {
  const Rectangle from{0.0f, 0.0f, static_cast<float>(source.texture.width),
                       -static_cast<float>(source.texture.height)};
  const Rectangle to{0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height)};
  DrawTexturePro(source.texture, from, to, Vector2{0.0f, 0.0f}, 0.0f, kWhite);
}

void Renderer::Impl::post_process(const Environment& env, const RenderTexture2D* output) {
  rlDrawRenderBatchActive();
  rlDisableColorBlend();  // these passes replace pixels (alpha carries data, not transparency)
  gpu_timers.begin(GpuPass::Temporal);
  if (temporal.on) resolve_temporal();
  gpu_timers.begin(GpuPass::Occlusion);
  screen_shade_amount = 0.0f;
  if (env.ambient_occlusion > 0.0f) draw_occlusion(env.ambient_occlusion);
  gpu_timers.begin(GpuPass::Post);
  adapt_exposure(env.auto_exposure);
  draw_bloom(env);
  tone_map(env);
  antialias(output);
  rlEnableColorBlend();
}

// Ambient occlusion and contact shadows from the depth the scene left behind, then a blur to hide
// their sampling noise. The next frame's lit pass reads them (see begin_screen_shade).
void Renderer::Impl::draw_occlusion(float amount) {
  RenderTexture2D depth_view{};
  depth_view.texture = hdr.depth;
  send(occlusion_shader, shaders::kTargetSize, size_of(occlusion_a));
  send(occlusion_shader, shaders::kTanHalfFov, view_tan_half_fov);
  send(occlusion_shader, shaders::kAspect, view_aspect);
  send(occlusion_shader, shaders::kNearPlane, static_cast<float>(rlGetCullDistanceNear()));
  send(occlusion_shader, shaders::kFarPlane, static_cast<float>(rlGetCullDistanceFar()));
  send(occlusion_shader, shaders::kToSunView, render_math::direction_in(camera_view, Vector3Negate(sun_travel)));
  send_view_model_depths(occlusion_shader);
  send(occlusion_shader, shaders::kViewModelTanHalfFov, std::tan(view_model_fov * DEG2RAD * kHalf));
  send_sky_views();
  apply_effect(occlusion_a, occlusion_shader, depth_view);
  blur_occlusion();
  note_screen_shade(amount);
}

// What the next frame's lit pass reads of the occlusion just drawn: how dark it gets, and the scene
// and the camera it was drawn of.
void Renderer::Impl::note_screen_shade(float amount) {
  screen_shade_amount = amount;
  screen_shade_scene = scene_uploads;
  screen_shade_view = camera_clip;
}

// Where the view model's depths are in the picture's, for a pass that reads them (none: no view model).
void Renderer::Impl::send_view_model_depths(const Shader& program) const {
  send(program, shaders::kViewModelDepths, view_model_in_frame ? kViewModelDepths : 0.0f);
}

// Across, then down, each reading the depth.
void Renderer::Impl::blur_occlusion() {
  const Shader& blur = occlusion_blur_shader;
  send(blur, shaders::kNearPlane, static_cast<float>(rlGetCullDistanceNear()));
  send(blur, shaders::kFarPlane, static_cast<float>(rlGetCullDistanceFar()));
  send_view_model_depths(blur);
  const int step = GetShaderLocation(blur, shaders::kBlurStep);
  const int depth = GetShaderLocation(blur, shaders::kDepthTexture);
  send(blur, step, Vector2{texel_of(occlusion_a.texture.width), 0.0f});
  apply_effect_with(occlusion_b, blur, occlusion_a, depth, hdr.depth);
  send(blur, step, Vector2{0.0f, texel_of(occlusion_a.texture.height)});
  apply_effect_with(occlusion_a, blur, occlusion_b, depth, hdr.depth);
}

// Only the camera's own opaque surfaces: what is seen through, reflected or held in hand has
// other depths than the ones the occlusion was drawn from.
void Renderer::Impl::begin_screen_shade(const Matrix& seen_from) {
  if (!screen_shade_readable()) return;
  bind_for_the_frame(shader, lit_uniforms.screen_shade, kScreenShadeSlot, occlusion_a.texture.id);
  send(shader, lit_uniforms.screen_shade_amount, screen_shade_amount);
  send(shader, lit_uniforms.screen_shade_texel, Vector2{texel_of(hdr.texture.width), texel_of(hdr.texture.height)});
  SetShaderValueMatrix(shader, lit_uniforms.screen_shade_view, seen_from);
}

void Renderer::Impl::end_screen_shade() {
  rlDrawRenderBatchActive();
  send(shader, lit_uniforms.screen_shade_amount, 0.0f);
}

// Read where each surface was the last frame: of the same scene, not past a cut (where the frames
// before are not either), nor on a card without the texture unit.
bool Renderer::Impl::screen_shade_readable() const {
  const bool view_kept = screen_shade_scene == scene_uploads && (!temporal.on || temporal.history_valid);
  return screen_shade_amount > 0.0f && view_kept && has_texture_units(kScreenShadeSlot + 1);
}

// The bright parts of the picture as it will be exposed, at a fraction of its size, blurred until
// they glow.
void Renderer::Impl::draw_bloom(const Environment& env) {
  send(bright_shader, shaders::kThreshold, bloom_threshold(kBloomStartEv));
  send(bright_shader, shaders::kSkyThreshold, bloom_threshold(kSkyBloomStartEv));
  send(bright_shader, shaders::kExposure, env.exposure);
  send(bright_shader, shaders::kTargetSize, size_of(bloom_a));
  send_exposure(bright_shader, env.auto_exposure);
  const int depth = GetShaderLocation(bright_shader, shaders::kDepthTexture);
  apply_effect_with(bloom_a, bright_shader, lit_picture(), depth, hdr.depth);
  for (int i = 0; i < kBloomBlurPasses; ++i) blur(bloom_a, bloom_b);
}

void Renderer::Impl::blur(const RenderTexture2D& picture, const RenderTexture2D& scratch) {
  const int step_loc = GetShaderLocation(blur_shader, shaders::kBlurStep);
  send(blur_shader, step_loc, Vector2{texel_of(picture.texture.width), 0.0f});
  apply_effect(scratch, blur_shader, picture);
  send(blur_shader, step_loc, Vector2{0.0f, texel_of(picture.texture.height)});
  apply_effect(picture, blur_shader, scratch);
}

void Renderer::Impl::adapt_exposure(const AutoExposure& settings) {
  if (!settings.enabled) {
    exposure_history.adapted = false;
    return;
  }
  measure_luminance();
  const std::size_t next = (latest_exposure + 1) % kExposures;
  BeginTextureMode(exposures[next]);
  BeginShaderMode(adapt_shader);
  send_adaptation(settings);
  draw_full(exposures[latest_exposure], kExposureSide, kExposureSide);
  EndShaderMode();
  EndTextureMode();
  latest_exposure = next;
  exposure_history = {true, temporal.viewer, scene_uploads, seconds()};
}

// The mean log2 luminance of each cell of the lit picture, into `luminance`.
void Renderer::Impl::measure_luminance() {
  const float cell = texel_of(render_math::kLuminanceSide);
  send(luminance_shader, shaders::kCellSize, Vector2{cell, cell});
  apply_effect(luminance, luminance_shader, lit_picture());
}

void Renderer::Impl::send_adaptation(const AutoExposure& settings) {
  SetShaderValueTexture(adapt_shader, GetShaderLocation(adapt_shader, shaders::kLuminanceTexture), luminance.texture);
  send(adapt_shader, shaders::kLuminanceSide, render_math::kLuminanceSide);
  const bool anew = render_math::starts_anew(exposure_history, temporal.viewer, scene_uploads);
  const float elapsed = render_math::adapt_seconds(exposure_history, seconds());
  const std::pair<const char*, float> values[] = {
      {shaders::kMinEv, settings.min_ev},     {shaders::kMaxEv, settings.max_ev},
      {shaders::kSpeedUp, settings.speed_up}, {shaders::kSpeedDown, settings.speed_down},
      {shaders::kAdaptSeconds, elapsed},      {shaders::kStartAnew, anew ? kOn : kOff}};
  for (const auto& [name, value] : values) send(adapt_shader, name, value);
}

void Renderer::Impl::send_exposure(const Shader& pass, const AutoExposure& settings) {
  SetShaderValueTexture(pass, GetShaderLocation(pass, shaders::kExposureTexture), exposures[latest_exposure].texture);
  send(pass, shaders::kAutoExposure, settings.enabled ? kOn : kOff);
  send(pass, shaders::kExposureCompensation, settings.compensation);
}

// Linear HDR + bloom -> the graded picture, with its luma in alpha.
void Renderer::Impl::tone_map(const Environment& env) {
  BeginTextureMode(ldr);
  BeginShaderMode(composite_shader);
  send_grade(env);
  send_exposure(composite_shader, env.auto_exposure);
  SetShaderValueTexture(composite_shader, GetShaderLocation(composite_shader, shaders::kBloomTexture), bloom_a.texture);
  send_underwater();
  draw_full(lit_picture(), ldr.texture.width, ldr.texture.height);
  EndShaderMode();
  EndTextureMode();
}

void Renderer::Impl::send_grade(const Environment& env) {
  const std::pair<const char*, float> grade[] = {
      {shaders::kBloomStrength, env.bloom},    {shaders::kExposure, env.exposure},
      {shaders::kVignette, env.vignette},      {shaders::kContrast, env.contrast},
      {shaders::kSaturation, env.saturation},  {shaders::kGrain, env.grain},
      {shaders::kAberration, env.aberration},  {shaders::kMotionBlur, motion_blur},
      {shaders::kBackdropBlur, backdrop_blur}, {shaders::kGradeTime, now()}};
  for (const auto& [name, value] : grade) send(composite_shader, name, value);
  const int curve = static_cast<int>(env.tone_curve);
  SetShaderValue(composite_shader, GetShaderLocation(composite_shader, shaders::kToneCurve), &curve,
                 SHADER_UNIFORM_INT);
}

// The underwater look's values: none of it above the water.
void Renderer::Impl::send_underwater() {
  const float amount = underwater_amount(underwater);
  send(composite_shader, shaders::kUnderwater, amount);
  if (amount <= 0.0f) return;
  send(composite_shader, shaders::kUnderwaterAbsorption, render_math::to_raylib(underwater.absorption));
  send(composite_shader, shaders::kNearPlane, static_cast<float>(rlGetCullDistanceNear()));
  send(composite_shader, shaders::kFarPlane, static_cast<float>(rlGetCullDistanceFar()));
  SetShaderValueTexture(composite_shader, GetShaderLocation(composite_shader, shaders::kDepthTexture), hdr.depth);
}

// Smooths the edges of the tone mapped picture into `output` (the screen when null); smoothed with
// the frames before, it is sharpened a little instead.
void Renderer::Impl::antialias(const RenderTexture2D* output) {
  const int width = ldr.texture.width;
  const int height = ldr.texture.height;
  if (output != nullptr) BeginTextureMode(*output);
  begin_finish(width, height);
  draw_full(ldr, width, height);
  EndShaderMode();
  if (output == nullptr) {
    rlDrawRenderBatchActive();
    return;
  }
  EndTextureMode();
  copy_depth_to(*output);
}

const Shader& Renderer::Impl::begin_finish(int width, int height) {
  const Shader& finish = temporal.on ? sharpen_shader : antialias_shader;
  BeginShaderMode(finish);
  send(finish, shaders::kTexelSize, Vector2{texel_of(width), texel_of(height)});
  send(finish, shaders::kSharpness, kSharpness);
  return finish;
}

// The scene's depth goes along, so overlays drawn into `output` afterwards are occluded by it
// (stretched to the output's size when the scene was drawn smaller).
void Renderer::Impl::copy_depth_to(const RenderTexture2D& output) {
  const PictureSides from{hdr.texture.width, hdr.texture.height};
  stretch_depth(hdr.id, output.id, from, {output.texture.width, output.texture.height});
  rlDisableFramebuffer();
}

}  // namespace redgem
