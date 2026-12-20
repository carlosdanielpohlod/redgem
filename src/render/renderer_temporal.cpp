// Edges smoothed with the frames before (temporal anti-aliasing, see temporal.hpp): the lit pass's
// view moved by less than a pixel each frame, where its opaque surfaces moved from, where its
// particles cover it, and the frame mixed with the ones before.

#include "render/renderer_impl.hpp"

#include <raymath.h>

#include <array>

#include "core/log.hpp"
#include "render/instance_records.hpp"
#include "render/shaders/motion.hpp"
#include "render/shaders/uniforms.hpp"

namespace redgem {
namespace {

using namespace render_detail;
using render_math::to_vec3;

using render_math::kTexelFormat;
using render_math::kTexelLevels;
constexpr ::Color kNoMotion{0, 0, 0, 0};  // nothing drawn, nothing covered

Matrix inverse_then(const Matrix& undone, const Matrix& then) { return MatrixMultiply(MatrixInvert(undone), then); }

void send_matrix(const Shader& program, int location, const Matrix& matrix) {
  SetShaderValueMatrix(program, location, matrix);
}

// Whether a frame is smoothed with the ones before: the environment asks, the view allows it (not
// the editor's) and the graphics card can.
// (The environment is held to what the card can do; the card may have turned out not to during
// this very frame.)
// Whether an object's bones or shape keys went elsewhere in the frame's texels since its record
// was last written.
bool moved_in_texels(const RecordSource& last, const render_math::InstanceLook& look) {
  return last.first_bone != look.first_bone || last.first_morph != look.first_morph;
}

bool shows_morphs(const render_math::InstanceLook& look) { return look.first_morph >= 0.0f; }

bool same_size(const RenderTexture2D& a, const RenderTexture2D& b) {
  return a.texture.width == b.texture.width && a.texture.height == b.texture.height;
}

}  // namespace

void render_detail::blend_cover() {
  rlColorMask(false, false, false, true);
  rlSetBlendFactorsSeparate(RL_ZERO, RL_ONE, RL_ONE, RL_ONE_MINUS_SRC_ALPHA, RL_FUNC_ADD, RL_FUNC_ADD);
  rlSetBlendMode(RL_BLEND_CUSTOM_SEPARATE);
}

void Renderer::Impl::begin_temporal(const Environment& env, const Camera3D& camera) {
  temporal.on = temporal_wanted(env);
  send(shader, lit_uniforms.noise_shift, temporal.on ? render_math::noise_shift(temporal.frame) : 0.0f);
  if (!temporal.on) {
    temporal.seen_before = false;  // turned on again, it starts over
    release_temporal_targets();
    release_previous_texels();
    return;
  }
  ensure_temporal_targets();
  const render_math::TemporalView view = temporal_view(camera);
  temporal.history_valid = temporal.seen_before && render_math::keeps_history(temporal.view, view);
  move_view(view);
  temporal.seen_before = true;
  stamp_clocks();
}

// This frame's moment on the clocks what moves with time follows (Renderer::set_clock, set_water_clock).
void Renderer::Impl::stamp_clocks() {
  temporal.time = now();
  temporal.water_time = water_now();
}

// The camera's view this frame, the last one's position kept (this one's, when there is no history).
void Renderer::Impl::move_view(const render_math::TemporalView& view) {
  temporal.previous_position = temporal.history_valid ? temporal.view.position : view.position;
  temporal.view = view;
}

render_math::TemporalView Renderer::Impl::temporal_view(const Camera3D& camera) const {
  const Vec3 position = to_vec3(camera.position);
  return {hdr.texture.width, hdr.texture.height, position,       normalize(to_vec3(camera.target) - position),
          camera.fovy,       scene_uploads,      temporal.viewer};
}

void Renderer::Impl::jitter_view() {
  const Matrix projection = rlGetMatrixProjection();
  temporal.view_projection = MatrixMultiply(rlGetMatrixModelview(), projection);
  temporal.depth_projection = {projection.m10, projection.m14};
  const Vector2 offset = frame_jitter();
  temporal.current_jitter = {offset.x / static_cast<float>(hdr.texture.width),
                             offset.y / static_cast<float>(hdr.texture.height)};
  if (!temporal.history_valid) {
    temporal.previous_view_projection = temporal.view_projection;
    temporal.previous_jitter = temporal.current_jitter;
    temporal.previous_time = temporal.time;
    temporal.previous_water_time = temporal.water_time;
  }
  rlSetMatrixProjection(render_math::jittered(projection, offset, hdr.texture.width, hdr.texture.height));
}

// --- Where things moved from --------------------------------------------------------------------

// (The camera's copies, by the camera's view: a piece its lit pass left out is left out here too.)
void Renderer::Impl::draw_motion(std::size_t first, Vec3 viewer) {
  rlEnableFramebuffer(motion.id);
  ClearBackground(kNoMotion);
  rlDisableColorBlend();  // motion is written as it is
  ObjectPass objects{begin_mesh_pass(motion_shader, motion_instance_slot), motion_uniforms.skinned,
                     motion_morph_locations(), render_math::AlphaPass::Motion, camera_objects_view};
  send_motion_frame(viewer);
  send_size_angle(motion_shader, size_angle_drawn);
  draw_batches(first, objects);
  send_size_angle(motion_shader, kNoSizeFade);
  face_forward(objects);
  end_mesh_pass();
  rlEnableColorBlend();
  rlEnableFramebuffer(drawing_framebuffer());
}

void Renderer::Impl::send_motion_frame(Vec3 viewer) {
  send(motion_shader, motion_uniforms.view_position, render_math::to_raylib(viewer));
  send_level_scale(motion_shader, motion_uniforms.levels, render_math::kNoLevelBias);
  send(motion_shader, motion_uniforms.time, temporal.time);
  send(motion_shader, motion_uniforms.noise_shift, render_math::noise_shift(temporal.frame));
  bind_for_the_frame(motion_shader, motion_uniforms.frame_texels, kFrameTexelSlot, texel_texture);
  send_motion_view(motion_shader, motion_uniforms);
}

void Renderer::Impl::send_motion_view(const Shader& program, const MotionUniforms& at) {
  send(program, at.previous_time, temporal.previous_time);
  // (Scattered copies' records come first, written once: see renderer_scatter.cpp.)
  send(program, at.still_texels, static_cast<float>(render_math::record_texel(scattered_records)));
  send_matrix(program, at.view_projection, temporal.view_projection);
  send_matrix(program, at.previous_view_projection, temporal.previous_view_projection);
  send(program, at.previous_view_position, render_math::to_raylib(temporal.previous_position));
  bind_for_the_frame(program, at.previous_texels, kPreviousTexelSlot, previous_texels.texture);
}

bool Renderer::Impl::temporal_wanted(const Environment& env) const {
  return env.temporal_antialias && temporal_allowed && gpu.temporal;
}

// --- The lit pass's own motion --------------------------------------------------------------------

bool Renderer::Impl::motion_in_lit() const {
  if (!temporal.on) return false;
  if (motion_apart) return false;
  return scene_samples.framebuffer == 0 || scene_samples.motion != 0;
}

// (Blending stays off: an opaque surface's alpha is 1, or says how many samples it covers with
// blending off; blended, the motion's alpha would not be written as it is.)
void Renderer::Impl::begin_lit_motion() {
  rlDrawRenderBatchActive();  // (what was batched before is drawn with one color)
  draw_colors(kWithMotion);
  const std::array<float, render_math::kFloatsPerTexel> nothing{};
  clear_second_color(nothing.data());
  send(shader, lit_writes_motion, render_math::kOn);
  send_motion_view(shader, lit_motion);
  rlDisableColorBlend();
  writing_motion = true;
}

void Renderer::Impl::end_lit_motion() {
  rlDrawRenderBatchActive();
  writing_motion = false;
  rlEnableColorBlend();
  send(shader, lit_writes_motion, render_math::kOff);
  draw_colors(kOneColor);
}

void Renderer::Impl::resolve_lit_motion() {
  rlDrawRenderBatchActive();
  if (scene_samples.framebuffer == 0) {
    copy_buffer(hdr.id, motion.id, hdr.texture.width, hdr.texture.height, Buffer::Depth);
  } else {
    resolve_motion_samples();
  }
  rlEnableFramebuffer(drawing_framebuffer());
}

// Each pixel takes the motion and the depth of its nearest sample (kMotionResolveFragment).
void Renderer::Impl::resolve_motion_samples() {
  rlEnableFramebuffer(motion.id);
  send(motion_resolve_shader, motion_resolve_samples, scene_samples.samples);
  rlEnableShader(motion_resolve_shader.id);
  bind_samples(kMotionSamplesSlot, scene_samples.motion);
  bind_samples(kDepthSamplesSlot, scene_samples.depth);
  rlDisableColorBlend();  // the motion replaces what the target held (its alpha is no transparency)
  draw_over_whole_target();
  rlEnableColorBlend();
  bind_samples(kMotionSamplesSlot, 0);
  bind_samples(kDepthSamplesSlot, 0);
  rlDisableShader();
}

// Particles write no motion: where they cover the picture the frames before count for less.
void Renderer::Impl::mark_particle_cover() {
  rlDrawRenderBatchActive();
  rlEnableFramebuffer(motion.id);  // (its depth hides the particles behind surfaces)
  begin_particles();
  blend_cover();
  for (const render_math::ParticleRun& run : particle_layout.runs) draw_particle_picture(run);
  rlColorMask(true, true, true, true);
  end_particles();
  rlEnableFramebuffer(drawing_framebuffer());
}

void Renderer::Impl::mark_see_through_cover(Vec3 viewer) {
  rlEnableFramebuffer(motion.id);
  ObjectPass pass{begin_mesh_pass(motion_shader, motion_instance_slot), motion_uniforms.skinned,
                  motion_morph_locations(), render_math::AlphaPass::Cover, render_math::View{}};
  blend_cover();
  rlDisableDepthMask();
  send_motion_frame(viewer);
  draw_sorted_see_through(pass);
  face_forward(pass);
  end_mesh_pass();
  rlEnableDepthMask();
  rlColorMask(true, true, true, true);
  rlSetBlendMode(BLEND_ALPHA);
  rlEnableFramebuffer(drawing_framebuffer());
}

// --- The last frame's records and bones ---------------------------------------------------------

// The frame's texels are copied before they change (or, when their texture was made again
// bigger, after: that frame's motion is then only the camera's).
void Renderer::Impl::keep_previous_texels() {
  if (previous_texels.rows != texel_texture_rows) remake_previous_texels();
  if (!gpu.temporal) return;
  copy_buffer(previous_texels.from, previous_texels.to, render_math::kTexelsPerRow, texel_texture_rows, Buffer::Color);
  rlDisableFramebuffer();
}

void Renderer::Impl::remake_previous_texels() {
  release_previous_texels();
  previous_texels.texture =
      rlLoadTexture(nullptr, render_math::kTexelsPerRow, texel_texture_rows, kTexelFormat, kTexelLevels);
  previous_texels.rows = texel_texture_rows;
  previous_texels.from = rlLoadFramebuffer();
  rlFramebufferAttach(previous_texels.from, texel_texture, RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_TEXTURE2D, 0);
  previous_texels.to = rlLoadFramebuffer();
  rlFramebufferAttach(previous_texels.to, previous_texels.texture, RL_ATTACHMENT_COLOR_CHANNEL0,
                      RL_ATTACHMENT_TEXTURE2D, 0);
  const bool copyable = rlFramebufferComplete(previous_texels.from) && rlFramebufferComplete(previous_texels.to);
  rlDisableFramebuffer();
  if (!copyable) give_up_temporal();
}

// A card that cannot draw into float textures (OpenGL ES without EXT_color_buffer_float) cannot
// copy the frame's texels: frames are drawn without the ones before from then on.
void Renderer::Impl::give_up_temporal() {
  log::warning("the graphics card cannot copy float textures: drawing without temporal anti-aliasing");
  gpu.temporal = false;
  temporal.on = false;
  temporal.history_valid = false;
  release_previous_texels();
}

void Renderer::Impl::note_fresh_record(const Scene& scene, const GameObject& object,
                                       const render_math::InstanceLook& look, std::size_t bones) {
  const auto slot = static_cast<std::size_t>(object.id);
  const ObjectHandle owner = scene.handle(object.id);
  const bool fresh = record_owners[slot] != owner || moved_in_texels(record_sources[slot], look);
  record_owners[slot] = owner;
  if (!fresh) return;
  fresh_texels.emplace_back(render_math::record_texel(scattered_records + slot), render_math::kTexelsPerInstance);
  if (bones > 0)
    fresh_texels.emplace_back(static_cast<std::size_t>(look.first_bone), bones * render_math::kTexelsPerMatrix);
  if (shows_morphs(look))
    fresh_texels.emplace_back(static_cast<std::size_t>(look.first_morph), render_math::kMorphTexels);
}

// Fresh records and bones go into the last frame's copy as they are now.
void Renderer::Impl::carry_fresh_texels() {
  if (previous_texels.texture == 0) fresh_texels.clear();  // (no copy to carry them into)
  for (const auto& [first, count] : fresh_texels) {
    for (const render_math::TexelSpan& span : render_math::texel_spans(first, count)) {
      const float* values = texels.row(span.first.y) + span.first.x * render_math::kFloatsPerTexel;
      rlUpdateTexture(previous_texels.texture, span.first.x, span.first.y, span.count, 1, kTexelFormat, values);
    }
  }
  fresh_texels.clear();
}

// (A framebuffer is let go with its depth alone: their colors are the textures'.)
void Renderer::Impl::release_previous_texels() {
  for (const unsigned int framebuffer : {previous_texels.from, previous_texels.to}) {
    if (framebuffer != 0) rlUnloadFramebuffer(framebuffer);
  }
  if (previous_texels.texture != 0) rlUnloadTexture(previous_texels.texture);
  previous_texels = PreviousTexels{};
}

// --- Mixing the frames ------------------------------------------------------------------------

Vector2 Renderer::Impl::frame_jitter() const {
  return render_math::jitter_of(temporal.frame, render_math::jitter_phases(scene_resolution));
}

// (Into the output's size: drawn smaller, the lit picture is rebuilt there.)
void Renderer::Impl::resolve_temporal() {
  const std::size_t written = 1 - temporal.latest;
  const RenderTexture2D& before = histories[temporal.latest];
  BeginTextureMode(histories[written]);
  BeginShaderMode(temporal_shader);
  send_temporal_inputs(before);
  draw_full(hdr, before.texture.width, before.texture.height);
  EndShaderMode();
  EndTextureMode();
  temporal.latest = written;
}

void Renderer::Impl::send_temporal_inputs(const RenderTexture2D& before) {
  SetShaderValueTexture(temporal_shader, temporal_uniforms.history, before.texture);
  SetShaderValueTexture(temporal_shader, temporal_uniforms.motion, motion.texture);
  SetShaderValueTexture(temporal_shader, temporal_uniforms.motion_depth, motion.depth);
  send_temporal_view();
  const Vector2 texel{texel_of(before.texture.width), texel_of(before.texture.height)};
  send(temporal_shader, temporal_uniforms.texel_size, texel);
  send(temporal_shader, temporal_uniforms.input_texel,
       Vector2{texel_of(hdr.texture.width), texel_of(hdr.texture.height)});
  send(temporal_shader, temporal_uniforms.upscaling, upscaling() ? render_math::kOn : render_math::kOff);
  send(temporal_shader, temporal_uniforms.history_valid, motion_needed() ? render_math::kOn : render_math::kOff);
}

void Renderer::Impl::send_temporal_view() {
  send_matrix(temporal_shader, temporal_uniforms.reprojection,
              inverse_then(temporal.view_projection, temporal.previous_view_projection));
  send(temporal_shader, temporal_uniforms.depth_projection, temporal.depth_projection);
  send(temporal_shader, temporal_uniforms.current_jitter, temporal.current_jitter);
  send(temporal_shader, temporal_uniforms.previous_jitter, temporal.previous_jitter);
}

void Renderer::Impl::end_temporal() {
  if (!temporal.on) return;
  temporal.previous_view_projection = temporal.view_projection;
  temporal.previous_time = temporal.time;
  temporal.previous_water_time = temporal.water_time;
  temporal.previous_jitter = temporal.current_jitter;
  ++temporal.frame;
}

bool Renderer::Impl::upscaling() const { return !same_size(hdr, ldr); }

const RenderTexture2D& Renderer::Impl::lit_picture() const { return temporal.on ? histories[temporal.latest] : hdr; }

}  // namespace redgem
