#include "render/gl_extras.hpp"

#include <rlgl.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>

#if defined(GRAPHICS_API_OPENGL_ES3)
#include <GLES3/gl3.h>
#else
#include "external/glad.h"  // raylib's loader: its functions are loaded once raylib opens a window
#endif

#include "core/log.hpp"

namespace redgem::render_detail {
namespace {

#if defined(GRAPHICS_API_OPENGL_ES3)
constexpr bool kMobileContext = true;
#else
constexpr bool kMobileContext = false;
#endif
// GL_TEXTURE_LOD_BIAS, desktop OpenGL's alone (no OpenGL ES header names it).
constexpr GLenum kLevelBias = 0x8501;
// GL_MAX_TEXTURE_MAX_ANISOTROPY (EXT_texture_filter_anisotropic, core in OpenGL 4.6).
constexpr GLenum kLargestAnisotropy = 0x84FF;
constexpr GLenum kDepthFormat = GL_DEPTH_COMPONENT24;  // of every depth the scene's pictures share
// The longest a frame is waited for: past it the card is taken to be stuck, and drawing goes on.
constexpr int kLongestFenceWaitSeconds = 10;
constexpr GLuint64 kNanosecondsPerSecond = 1000000000;
// How much nearer a polygon offset draws: by its slope, and by the depth buffer's least steps.
constexpr float kNearerBySlope = -1.0f;
constexpr float kNearerByUnits = -1.0f;

// What drivers that tell of the card's memory answer to (NVX_gpu_memory_info, ATI_meminfo).
constexpr GLenum kNvxTotalKilobytes = 0x9048;
constexpr GLenum kNvxAvailableKilobytes = 0x9049;
constexpr GLenum kAtiTextureFreeKilobytes = 0x87FC;
constexpr std::size_t kAtiMeminfoValues = 4;  // free, largest free block, and the same for shared memory

// Makes a picture's depth and its second color (where each pixel moved from) textures of its samples.
void attach_motion_samples(Multisampled& target);

// Whether the card has said it ran out of memory: remembered from the first time, for good.
bool& out_of_memory_seen() {
  static bool seen = false;
  return seen;
}

// The next error the card left, remembering an out-of-memory one: one that nobody checks for is
// let go of here (an error a caller checks for, and copes with, is not remembered).
GLenum next_error() {
  const GLenum error = glGetError();
  if (error == GL_OUT_OF_MEMORY) out_of_memory_seen() = true;
  return error;
}

// Which query the driver answers of the card's memory: found out the first time, as the others
// leave an error every time they are asked.
enum class MemoryQuery { Unknown, Nvidia, Amd, None };

MemoryQuery& memory_query() {
  static MemoryQuery query = MemoryQuery::Unknown;
  return query;
}

CardMemoryKilobytes nvidia_memory() {
  GLint total = 0;
  GLint available = 0;
  glGetIntegerv(kNvxTotalKilobytes, &total);
  glGetIntegerv(kNvxAvailableKilobytes, &available);
  return {total, available};
}

CardMemoryKilobytes amd_memory() {
  std::array<GLint, kAtiMeminfoValues> free{};
  glGetIntegerv(kAtiTextureFreeKilobytes, free.data());
  return {0, free[0]};
}

// Asks the driver the first time: the query it answers is kept, and its answer.
CardMemoryKilobytes first_memory_query() {
  forget_errors();
  const CardMemoryKilobytes nvidia = nvidia_memory();
  if (glGetError() == GL_NO_ERROR && nvidia.total > 0) {
    memory_query() = MemoryQuery::Nvidia;
    return nvidia;
  }
  forget_errors();
  const CardMemoryKilobytes amd = amd_memory();
  memory_query() = glGetError() == GL_NO_ERROR ? MemoryQuery::Amd : MemoryQuery::None;
  return memory_query() == MemoryQuery::Amd ? amd : CardMemoryKilobytes{};
}

unsigned int render_buffer(int width, int height, int samples, GLenum format) {
  unsigned int buffer = 0;
  glGenRenderbuffers(1, &buffer);
  glBindRenderbuffer(GL_RENDERBUFFER, buffer);
  glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, format, width, height);
  glBindRenderbuffer(GL_RENDERBUFFER, 0);
  return buffer;
}

}  // namespace

CardFence insert_card_fence() { return glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0); }

void wait_card_fence(CardFence fence) {
  if (fence == nullptr) return;
  const auto sync = static_cast<GLsync>(fence);
  // (Flushed first: a mark the driver still holds back would never be passed.)
  if (glClientWaitSync(sync, GL_SYNC_FLUSH_COMMANDS_BIT, kLongestFenceWaitSeconds * kNanosecondsPerSecond) ==
      GL_TIMEOUT_EXPIRED)
    log::warning("the graphics card has not finished a frame in " + std::to_string(kLongestFenceWaitSeconds) +
                 " seconds: going on without it");
}

void release_card_fence(CardFence fence) {
  if (fence != nullptr) glDeleteSync(static_cast<GLsync>(fence));
}

void forget_errors() {
  while (next_error() != GL_NO_ERROR) {
  }
}

bool no_new_error() { return glGetError() == GL_NO_ERROR; }

bool card_ran_out_of_memory() {
  forget_errors();
  return out_of_memory_seen();
}

CardMemoryKilobytes card_memory_kilobytes() {
  switch (memory_query()) {
    case MemoryQuery::Nvidia:
      return nvidia_memory();
    case MemoryQuery::Amd:
      return amd_memory();
    case MemoryQuery::None:
      return {};
    case MemoryQuery::Unknown:
      break;
  }
  return first_memory_query();
}

namespace {

std::vector<std::string> extension_names() {
  GLint count = 0;
  glGetIntegerv(GL_NUM_EXTENSIONS, &count);
  std::vector<std::string> names;
  for (GLint i = 0; i < count; ++i) {
    const auto* name = reinterpret_cast<const char*>(glGetStringi(GL_EXTENSIONS, static_cast<GLuint>(i)));
    if (name != nullptr) names.emplace_back(name);
  }
  return names;
}

}  // namespace

DeviceDescription device_description() {
  DeviceDescription device;
  const auto* renderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
  if (renderer != nullptr) device.renderer = renderer;
  GLint major = 0;
  GLint minor = 0;
  glGetIntegerv(GL_MAJOR_VERSION, &major);
  glGetIntegerv(GL_MINOR_VERSION, &minor);
  forget_errors();  // (a driver that does not know the names leaves an error, and 0s)
  device.major = major;
  device.minor = minor;
  device.mobile = kMobileContext;
  device.extensions = extension_names();
  return device;
}

float largest_anisotropy() {
  GLfloat largest = 0.0f;
  glGetFloatv(kLargestAnisotropy, &largest);
  while (glGetError() != GL_NO_ERROR) {
  }  // a card without it refuses the question
  return largest;
}

PictureSides drawn_sides() {
  constexpr std::size_t kViewportValues = 4;  // x, y, width, height
  constexpr std::size_t kWidthAt = 2;
  constexpr std::size_t kHeightAt = 3;
  std::array<GLint, kViewportValues> viewport{};
  glGetIntegerv(GL_VIEWPORT, viewport.data());
  return {viewport[kWidthAt], viewport[kHeightAt]};
}

int largest_target_side() {
  GLint texture = 0;
  GLint buffer = 0;
  glGetIntegerv(GL_MAX_TEXTURE_SIZE, &texture);
  glGetIntegerv(GL_MAX_RENDERBUFFER_SIZE, &buffer);
  return std::min(texture, buffer);
}

namespace {

// The target, with textures of its motion and depth samples or a depth buffer; framebuffer 0 when
// the card cannot draw it.
Multisampled build_multisampled(int width, int height, int samples, bool motion_textures) {
  Multisampled target{rlLoadFramebuffer(), 0, 0, width, height, samples, 0, false};
  target.color = render_buffer(width, height, samples, GL_RGBA16F);
  rlFramebufferAttach(target.framebuffer, target.color, RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_RENDERBUFFER, 0);
  if (motion_textures) {
    attach_motion_samples(target);
  } else {
    target.depth = render_buffer(width, height, samples, kDepthFormat);
    rlFramebufferAttach(target.framebuffer, target.depth, RL_ATTACHMENT_DEPTH, RL_ATTACHMENT_RENDERBUFFER, 0);
  }
  if (rlFramebufferComplete(target.framebuffer)) return target;
  release(target);
  return Multisampled{0, 0, 0, width, height, samples, 0, false};
}

}  // namespace

// A card that cannot keep as many samples in textures as in buffers keeps them without the motion
// (the motion pass draws it instead).
Multisampled load_multisampled(int width, int height, int samples, bool with_motion) {
  const bool motion_textures = with_motion && has_multisample_textures();
  Multisampled target = build_multisampled(width, height, samples, motion_textures);
  if (target.framebuffer == 0 && motion_textures) target = build_multisampled(width, height, samples, false);
  target.motion_asked = with_motion;  // what was asked, so that it is not asked again
  return target;
}

void release(Multisampled& target) {
  glDeleteRenderbuffers(1, &target.color);
  if (target.motion != 0) glDeleteTextures(1, &target.motion);
  // (rlgl lets the depth buffer go with its framebuffer.)
  if (target.framebuffer != 0) rlUnloadFramebuffer(target.framebuffer);
  target = Multisampled{};
}

bool resolve(const Multisampled& target, unsigned int framebuffer) {
  forget_errors();
  rlBindFramebuffer(RL_READ_FRAMEBUFFER, target.framebuffer);
  rlBindFramebuffer(RL_DRAW_FRAMEBUFFER, framebuffer);
  rlBlitFramebuffer(0, 0, target.width, target.height, 0, 0, target.width, target.height,
                    GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  rlDisableFramebuffer();
  return no_new_error();
}

namespace {

constexpr std::size_t kColorChannels = 4;  // red, green, blue, alpha

void set_capability(GLenum capability, bool on) {
  if (on) {
    glEnable(capability);
  } else {
    glDisable(capability);
  }
}

}  // namespace

DrawState current_draw_state() {
  DrawState state;
  glGetIntegerv(GL_FRAMEBUFFER_BINDING, &state.framebuffer);
  glGetIntegerv(GL_VIEWPORT, state.viewport.data());
  state.depth_test = glIsEnabled(GL_DEPTH_TEST) == GL_TRUE;
  GLboolean depth_write = GL_TRUE;
  glGetBooleanv(GL_DEPTH_WRITEMASK, &depth_write);
  state.depth_write = depth_write == GL_TRUE;
  std::array<GLboolean, kColorChannels> channels{};
  glGetBooleanv(GL_COLOR_WRITEMASK, channels.data());
  state.color_write = channels[0] == GL_TRUE;
  state.blend = glIsEnabled(GL_BLEND) == GL_TRUE;
  state.cull = glIsEnabled(GL_CULL_FACE) == GL_TRUE;
  return state;
}

void restore_draw_state(const DrawState& state) {
  glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(state.framebuffer));
  const auto [x, y, width, height] = state.viewport;
  glViewport(x, y, width, height);
  set_capability(GL_DEPTH_TEST, state.depth_test);
  set_capability(GL_BLEND, state.blend);
  set_capability(GL_CULL_FACE, state.cull);
  glDepthMask(state.depth_write ? GL_TRUE : GL_FALSE);
  const GLboolean color = state.color_write ? GL_TRUE : GL_FALSE;
  glColorMask(color, color, color, color);
}

void write_everything() {
  glDepthMask(GL_TRUE);
  glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
}

void finish_card_work() { glFinish(); }

void draw_colors(int count) {
  constexpr std::array<GLenum, kWithMotion> kColors{GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
  glDrawBuffers(count, kColors.data());
}

void clear_second_color(const float* rgba) {
  constexpr GLint kSecondColor = 1;
  glClearBufferfv(GL_COLOR, kSecondColor, rgba);
}

void attach_second_color(unsigned int framebuffer, unsigned int texture) {
  glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, texture, 0);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void draw_over_whole_target() {
  constexpr GLsizei kTriangleCorners = 3;
  GLuint no_vertices = 0;  // a vertex array is needed to draw, even of no vertices
  glGenVertexArrays(1, &no_vertices);
  glEnable(GL_DEPTH_TEST);
  glDepthFunc(GL_ALWAYS);
  glDepthMask(GL_TRUE);
  glBindVertexArray(no_vertices);
  glDrawArrays(GL_TRIANGLES, 0, kTriangleCorners);
  glBindVertexArray(0);
  glDeleteVertexArrays(1, &no_vertices);
  glDepthFunc(GL_LEQUAL);  // (rlgl's)
}

unsigned int depth_texture(int width, int height) {
  unsigned int texture = 0;
  glGenTextures(1, &texture);
  glBindTexture(GL_TEXTURE_2D, texture);
  glTexImage2D(GL_TEXTURE_2D, 0, kDepthFormat, width, height, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glBindTexture(GL_TEXTURE_2D, 0);
  return texture;
}

void compare_on_read(unsigned int depth) {
  glBindTexture(GL_TEXTURE_2D, depth);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glBindTexture(GL_TEXTURE_2D, 0);
}

void copy_buffer(unsigned int from, unsigned int to, int width, int height, Buffer which) {
  rlBindFramebuffer(RL_READ_FRAMEBUFFER, from);
  rlBindFramebuffer(RL_DRAW_FRAMEBUFFER, to);
  const int mask = which == Buffer::Color ? GL_COLOR_BUFFER_BIT : GL_DEPTH_BUFFER_BIT;
  rlBlitFramebuffer(0, 0, width, height, 0, 0, width, height, mask);
}

void stretch_depth(unsigned int from, unsigned int to, PictureSides from_sides, PictureSides to_sides) {
  rlBindFramebuffer(RL_READ_FRAMEBUFFER, from);
  rlBindFramebuffer(RL_DRAW_FRAMEBUFFER, to);
  glBlitFramebuffer(0, 0, from_sides.width, from_sides.height, 0, 0, to_sides.width, to_sides.height,
                    GL_DEPTH_BUFFER_BIT, GL_NEAREST);
}

namespace {
void bias_levels(GLenum target, unsigned int texture, float levels) {
  if (kMobileContext || texture == 0) return;
  glBindTexture(target, texture);
  glTexParameterf(target, kLevelBias, levels);
  glBindTexture(target, 0);
}
}  // namespace

void bias_texture_levels(unsigned int texture, float levels) { bias_levels(GL_TEXTURE_2D, texture, levels); }

void limit_texture_levels(unsigned int texture, int deepest) {
  if (texture == 0) return;
  glBindTexture(GL_TEXTURE_2D, texture);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, deepest);
  glBindTexture(GL_TEXTURE_2D, 0);
}

void bias_array_levels(unsigned int texture, float levels) { bias_levels(GL_TEXTURE_2D_ARRAY, texture, levels); }

void copy_depth_square(const DepthSquare& from, const DepthSquare& to, int size) {
  rlBindFramebuffer(RL_READ_FRAMEBUFFER, from.framebuffer);
  rlBindFramebuffer(RL_DRAW_FRAMEBUFFER, to.framebuffer);
  // (raylib hands the card corners: the far one is the near one plus the size)
  rlBlitFramebuffer(from.x, from.y, from.x + size, from.y + size, to.x, to.y, to.x + size, to.y + size,
                    GL_DEPTH_BUFFER_BIT);
}

void set_alpha_to_coverage(bool on) {
  if (on) {
    glEnable(GL_SAMPLE_ALPHA_TO_COVERAGE);
  } else {
    glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
  }
}

void set_color_writes(bool on) {
  const GLboolean write = on ? GL_TRUE : GL_FALSE;
  glColorMask(write, write, write, write);
}

void set_on_drawn_depth(bool on) {
  glDepthFunc(on ? GL_EQUAL : GL_LEQUAL);
  glDepthMask(on ? GL_FALSE : GL_TRUE);
}

void set_clockwise_front_faces(bool clockwise) { glFrontFace(clockwise ? GL_CW : GL_CCW); }

void set_polygon_offset(bool on) {
  if (!on) {
    glDisable(GL_POLYGON_OFFSET_FILL);
    return;
  }
  glEnable(GL_POLYGON_OFFSET_FILL);
  glPolygonOffset(kNearerBySlope, kNearerByUnits);
}

void set_depth_range(float nearest, float farthest) {
#if defined(GRAPHICS_API_OPENGL_ES3)
  glDepthRangef(nearest, farthest);
#else
  glDepthRange(nearest, farthest);
#endif
}

std::vector<float> read_float_pixels(unsigned int framebuffer, int width, int height) {
  constexpr std::size_t kFloatsPerTexel = 4;
  std::vector<float> texels(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * kFloatsPerTexel);
  rlBindFramebuffer(RL_READ_FRAMEBUFFER, framebuffer);
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  glReadPixels(0, 0, width, height, GL_RGBA, GL_FLOAT, texels.data());
  rlBindFramebuffer(RL_READ_FRAMEBUFFER, 0);
  return texels;
}

namespace {

std::size_t float_count(int width, int height) {
  constexpr std::size_t kFloatsPerTexel = 4;
  return static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * kFloatsPerTexel;
}

}  // namespace

FloatReadback start_float_readback(unsigned int framebuffer, int width, int height) {
  FloatReadback readback{0, nullptr, width, height};
  glGenBuffers(1, &readback.buffer);
  glBindBuffer(GL_PIXEL_PACK_BUFFER, readback.buffer);
  const auto bytes = static_cast<GLsizeiptr>(float_count(width, height) * sizeof(float));
  glBufferData(GL_PIXEL_PACK_BUFFER, bytes, nullptr, GL_STREAM_READ);
  rlBindFramebuffer(RL_READ_FRAMEBUFFER, framebuffer);
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  glReadPixels(0, 0, width, height, GL_RGBA, GL_FLOAT, nullptr);  // into the buffer
  rlBindFramebuffer(RL_READ_FRAMEBUFFER, 0);
  glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
  readback.fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
  return readback;
}

bool readback_done(const FloatReadback& readback) {
  if (readback.fence == nullptr) return false;
  const GLenum state = glClientWaitSync(static_cast<GLsync>(readback.fence), 0, 0);
  return state == GL_ALREADY_SIGNALED || state == GL_CONDITION_SATISFIED;
}

std::vector<float> finish_float_readback(FloatReadback& readback) {
  std::vector<float> texels(float_count(readback.width, readback.height));
  const auto bytes = static_cast<GLsizeiptr>(texels.size() * sizeof(float));
  glBindBuffer(GL_PIXEL_PACK_BUFFER, readback.buffer);
  const void* mapped = glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0, bytes, GL_MAP_READ_BIT);
  if (mapped != nullptr) std::copy_n(static_cast<const float*>(mapped), texels.size(), texels.begin());
  if (mapped != nullptr) glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
  if (mapped == nullptr) texels.clear();
  glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
  release(readback);
  return texels;
}

void release(FloatReadback& readback) {
  if (readback.fence != nullptr) glDeleteSync(static_cast<GLsync>(readback.fence));
  if (readback.buffer != 0) glDeleteBuffers(1, &readback.buffer);
  readback = {};
}

void filter_cube_maps_across_seams() {
#if !defined(GRAPHICS_API_OPENGL_ES3)
  glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
#endif
}

#if defined(GRAPHICS_API_OPENGL_ES3)

bool has_multisample_textures() { return false; }
void bind_samples(int, unsigned int) {}
namespace {
void attach_motion_samples(Multisampled&) {}
}  // namespace

#else

bool has_multisample_textures() { return true; }

void bind_samples(int slot, unsigned int texture) {
  glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + slot));
  glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, texture);
  glActiveTexture(GL_TEXTURE0);
}

namespace {

unsigned int sample_texture(const Multisampled& target, GLenum format) {
  unsigned int texture = 0;
  glGenTextures(1, &texture);
  glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, texture);
  glTexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, target.samples, format, target.width, target.height, GL_TRUE);
  glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, 0);
  return texture;
}

// (rlgl lets the depth texture go with the framebuffer, as it does a depth render buffer.)
void attach_motion_samples(Multisampled& target) {
  target.motion = sample_texture(target, GL_RGBA16F);
  target.depth = sample_texture(target, kDepthFormat);
  glBindFramebuffer(GL_FRAMEBUFFER, target.framebuffer);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D_MULTISAMPLE, target.motion, 0);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D_MULTISAMPLE, target.depth, 0);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

}  // namespace

#endif

#if defined(GRAPHICS_API_OPENGL_ES3)

bool has_timer_queries() { return false; }
unsigned int make_timer_query() { return 0; }
void release_timer_query(unsigned int) {}
void begin_timer(unsigned int) {}
void end_timer() {}
bool timer_ready(unsigned int) { return false; }
std::uint64_t timer_nanoseconds(unsigned int) { return 0; }

#else

// (Loaded by raylib with the rest of OpenGL: a driver without them leaves them null.)
bool has_timer_queries() {
  const bool queries = glad_glGenQueries != nullptr && glad_glBeginQuery != nullptr && glad_glEndQuery != nullptr;
  return queries && glad_glGetQueryObjectiv != nullptr && glad_glGetQueryObjectui64v != nullptr;
}

unsigned int make_timer_query() {
  unsigned int query = 0;
  glGenQueries(1, &query);
  return query;
}

void release_timer_query(unsigned int query) {
  if (query != 0) glDeleteQueries(1, &query);
}

void begin_timer(unsigned int query) { glBeginQuery(GL_TIME_ELAPSED, query); }

void end_timer() { glEndQuery(GL_TIME_ELAPSED); }

bool timer_ready(unsigned int query) {
  GLint available = GL_FALSE;
  glGetQueryObjectiv(query, GL_QUERY_RESULT_AVAILABLE, &available);
  return available != GL_FALSE;
}

std::uint64_t timer_nanoseconds(unsigned int query) {
  GLuint64 elapsed = 0;
  glGetQueryObjectui64v(query, GL_QUERY_RESULT, &elapsed);
  return elapsed;
}

#endif

std::vector<float> uniform_floats(unsigned int program, const std::string& name, int count, int components) {
  std::vector<float> floats(static_cast<std::size_t>(count) * static_cast<std::size_t>(components), 0.0f);
  for (int i = 0; i < count; ++i) {
    const std::string entry = name + "[" + std::to_string(i) + "]";
    const GLint location = glGetUniformLocation(program, entry.c_str());
    if (location >= 0)
      glGetUniformfv(program, location, &floats[static_cast<std::size_t>(i) * static_cast<std::size_t>(components)]);
  }
  return floats;
}

}  // namespace redgem::render_detail
