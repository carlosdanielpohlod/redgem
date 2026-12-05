#include "render/occlusion_culling.hpp"

#include <raymath.h>
#include <rlgl.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <cstdio>
#include <cstdlib>

#include "core/log.hpp"
#include "render/shaders/occlusion.hpp"

#if !defined(GRAPHICS_API_OPENGL_ES3)
#include "external/glad.h"
#endif

namespace redgem::render_detail {

#if defined(GRAPHICS_API_OPENGL_ES3)

// (OpenGL ES 3.0 has no compute shaders: every copy is drawn as before.)
bool OcclusionCulling::load() { return false; }
void OcclusionCulling::release() {}
void OcclusionCulling::forget_seen(std::size_t) {}
void OcclusionCulling::start(const render_math::CullPlan&, const CullInputs&) {}
void OcclusionCulling::test(unsigned int, int, int) {}
void OcclusionCulling::draw(const Mesh&, int, std::size_t, std::size_t) const {}
std::size_t OcclusionCulling::shaded() const { return 0; }
std::size_t OcclusionCulling::shaded() const {
  if (!loaded()) return 0;
  glBindBuffer(GL_SHADER_STORAGE_BUFFER, commands_);
  std::size_t seen = 0;
  for (const std::size_t command : seen_commands_) {
    render_math::DrawCommand counted;
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, static_cast<GLintptr>(command * sizeof(counted)), sizeof(counted),
                       &counted);
    seen += counted.instance_count;
  }
  glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
  return seen;
}

void OcclusionCulling::finish_pass() const {}

#else

namespace {

// Where the shaders find what they read.
constexpr GLuint kSlotsBinding = 0;
constexpr GLuint kBatchesBinding = 1;
constexpr GLuint kCommandsBinding = 2;
constexpr GLuint kSeenBinding = 3;
constexpr GLuint kKeptBinding = 4;
constexpr GLuint kLevelImage = 0;
constexpr GLuint kBeforeImage = 1;
// Texture units past every one the lit shaders use (see renderer_impl.hpp): desktop OpenGL 4.3 has
// at least 48.
constexpr int kPyramidUnit = 30;
constexpr int kBelowUnit = 31;
constexpr int kFirstPhase = 1;
constexpr int kSecondPhase = 2;
constexpr int kSeenList = 1;  // what is shaded
constexpr int kOnePart = 1;
constexpr GLsizei kLogLength = 1024;
constexpr int kHalf = 2;

int groups_of(std::size_t items, int group) {
  return static_cast<int>((items + static_cast<std::size_t>(group) - 1) / static_cast<std::size_t>(group));
}

// OpenGL's own sizes of a texture's levels: half, rounded down (the pyramid's shader has a last row
// or column that is odd take in three).
int halved(int size) { return std::max(1, size / kHalf); }

// The levels from `width` x `height` down to a single texel.
int levels_of(int width, int height) {
  int levels = 1;
  for (int side = std::max(width, height); side > 1; side = halved(side)) ++levels;
  return levels;
}

GLuint compile_compute(const char* code) {
  const GLuint shader = glCreateShader(GL_COMPUTE_SHADER);
  glShaderSource(shader, 1, &code, nullptr);
  glCompileShader(shader);
  GLint compiled = GL_FALSE;
  glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
  if (compiled == GL_TRUE) return shader;
  std::string said(kLogLength, '\0');
  glGetShaderInfoLog(shader, kLogLength, nullptr, said.data());
  log::warning("the graphics card cannot compile occlusion culling: " + said);
  glDeleteShader(shader);
  return 0;
}

GLuint link_compute(const char* code) {
  const GLuint shader = compile_compute(code);
  if (shader == 0) return 0;
  const GLuint program = glCreateProgram();
  glAttachShader(program, shader);
  glLinkProgram(program);
  glDeleteShader(shader);
  GLint linked = GL_FALSE;
  glGetProgramiv(program, GL_LINK_STATUS, &linked);
  if (linked == GL_TRUE) return program;
  glDeleteProgram(program);
  return 0;
}

GLint at(GLuint program, const char* name) { return glGetUniformLocation(program, name); }

void bind_texture(int unit, GLuint texture) {
  glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(unit));
  glBindTexture(GL_TEXTURE_2D, texture);
  glActiveTexture(GL_TEXTURE0);
}

template <typename T>
void send_buffer(GLuint buffer, const std::vector<T>& items) {
  glBindBuffer(GL_SHADER_STORAGE_BUFFER, buffer);
  glBufferData(GL_SHADER_STORAGE_BUFFER, static_cast<GLsizeiptr>(std::max<std::size_t>(1, items.size()) * sizeof(T)),
               items.empty() ? nullptr : items.data(), GL_STREAM_DRAW);
}

// A buffer of `bytes`, its contents undefined.
void size_buffer(GLuint buffer, std::size_t bytes) {
  glBindBuffer(GL_SHADER_STORAGE_BUFFER, buffer);
  glBufferData(GL_SHADER_STORAGE_BUFFER, static_cast<GLsizeiptr>(bytes), nullptr, GL_DYNAMIC_DRAW);
}

}  // namespace

bool OcclusionCulling::load() {
  cull_program_ = link_compute(shaders::kCullCompute);
  pyramid_program_ = link_compute(shaders::kPyramidCompute);
  if (cull_program_ == 0 || pyramid_program_ == 0) {
    release();
    return false;
  }
  GLuint buffers[4] = {};
  glGenBuffers(4, buffers);
  batches_ = buffers[0];
  commands_ = buffers[1];
  seen_ = buffers[2];
  kept_ = buffers[3];
  return true;
}

void OcclusionCulling::release() {
  if (cull_program_ != 0) glDeleteProgram(cull_program_);
  if (pyramid_program_ != 0) glDeleteProgram(pyramid_program_);
  const GLuint buffers[4] = {batches_, commands_, seen_, kept_};
  if (batches_ != 0) glDeleteBuffers(4, buffers);
  if (pyramid_ != 0) glDeleteTextures(1, &pyramid_);
  *this = OcclusionCulling{};
}

void OcclusionCulling::forget_seen(std::size_t records) {
  if (!loaded()) return;
  const std::vector<std::uint32_t> none(std::max<std::size_t>(1, records), 0);
  send_buffer(seen_, none);
  seen_records_ = records;
}

void OcclusionCulling::start(const render_math::CullPlan& plan, const CullInputs& inputs) {
  inputs_ = inputs;
  batch_count_ = plan.batches.size();
  commands_per_list_ = plan.commands_per_list;
  slot_count_ = plan.slot_count;
  seen_commands_.clear();
  for (std::size_t batch = 0; batch < plan.batches.size(); ++batch) {
    if (plan.culls(batch)) seen_commands_.push_back(plan.command_of(batch, 0, kSeenList));
  }
  send_buffer(batches_, plan.batches);
  send_buffer(commands_, plan.commands);
  const std::size_t kept = plan.slot_count * static_cast<std::size_t>(render_math::kCullLists);
  if (kept > kept_capacity_) {
    size_buffer(kept_, kept * sizeof(float));
    kept_capacity_ = kept;
  }
  if (std::getenv("REDGEM_OCC_DEBUG") != nullptr) std::fprintf(stderr, "OCCDBG before phase1 %x\n", glGetError());
  dispatch(kFirstPhase);
  if (std::getenv("REDGEM_OCC_DEBUG") != nullptr) std::fprintf(stderr, "OCCDBG phase1 %x\n", glGetError());
}

void OcclusionCulling::test(unsigned int depth, int width, int height) {
  const bool dbg = std::getenv("REDGEM_OCC_DEBUG") != nullptr;  // DEBUG
  if (dbg) std::fprintf(stderr, "OCCDBG before test %x\n", glGetError());
  size_pyramid(width, height);
  if (dbg) std::fprintf(stderr, "OCCDBG sized %x\n", glGetError());
  build_pyramid(depth);
  if (dbg) {
    std::fprintf(stderr, "OCCDBG pyramid %x levels %d size %dx%d\n", glGetError(), pyramid_levels_, pyramid_width_, pyramid_height_);
    glBindTexture(GL_TEXTURE_2D, pyramid_);
    for (int l = 0; l < pyramid_levels_; l += 2) {
      int w = 0, h = 0;
      glGetTexLevelParameteriv(GL_TEXTURE_2D, l, GL_TEXTURE_WIDTH, &w);
      glGetTexLevelParameteriv(GL_TEXTURE_2D, l, GL_TEXTURE_HEIGHT, &h);
      std::vector<float> v(static_cast<size_t>(w) * h);
      glGetTexImage(GL_TEXTURE_2D, l, GL_RED, GL_FLOAT, v.data());
      float mn = 2, mx = -1; for (float f : v) { mn = std::min(mn, f); mx = std::max(mx, f); }
      std::fprintf(stderr, "OCCDBG level %d %dx%d min %g max %g mid %g\n", l, w, h, mn, mx, v[v.size()/2]);
    }
    std::vector<float> d(static_cast<size_t>(width) * height);
    glBindTexture(GL_TEXTURE_2D, depth);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT, GL_FLOAT, d.data());
    float mn = 2, mx = -1; for (float f : d) { mn = std::min(mn, f); mx = std::max(mx, f); }
    std::fprintf(stderr, "OCCDBG depth min %g max %g err %x\n", mn, mx, glGetError());
    glBindTexture(GL_TEXTURE_2D, 0);
  }
  dispatch(kSecondPhase);
  if (dbg) std::fprintf(stderr, "OCCDBG phase2 %x\n", glGetError());
}

void OcclusionCulling::size_pyramid(int width, int height) {
  if (width == depth_width_ && height == depth_height_) return;
  if (pyramid_ != 0) glDeleteTextures(1, &pyramid_);
  depth_width_ = width;
  depth_height_ = height;
  pyramid_width_ = halved(width);
  pyramid_height_ = halved(height);
  pyramid_levels_ = levels_of(pyramid_width_, pyramid_height_);
  glGenTextures(1, &pyramid_);
  glBindTexture(GL_TEXTURE_2D, pyramid_);
  glTexStorage2D(GL_TEXTURE_2D, pyramid_levels_, GL_R32F, pyramid_width_, pyramid_height_);
  glBindTexture(GL_TEXTURE_2D, 0);
}

// Level by level, each from the one before: the first from the depth picture.
void OcclusionCulling::build_pyramid(unsigned int depth) {
  glUseProgram(pyramid_program_);
  glUniform1i(at(pyramid_program_, "depth"), kBelowUnit);
  bind_texture(kBelowUnit, depth);
  int below_width = depth_width_;
  int below_height = depth_height_;
  int width = pyramid_width_;
  int height = pyramid_height_;
  for (int level = 0; level < pyramid_levels_; ++level) {
    glUniform1i(at(pyramid_program_, "fromDepth"), level == 0 ? 1 : 0);
    glBindImageTexture(kLevelImage, pyramid_, level, GL_FALSE, 0, GL_WRITE_ONLY, GL_R32F);
    glBindImageTexture(kBeforeImage, pyramid_, std::max(0, level - 1), GL_FALSE, 0, GL_READ_ONLY, GL_R32F);
    glUniform2i(at(pyramid_program_, "belowSize"), below_width, below_height);
    glUniform2i(at(pyramid_program_, "levelSize"), width, height);
    glDispatchCompute(static_cast<GLuint>(groups_of(static_cast<std::size_t>(width), shaders::kPyramidGroup)),
                      static_cast<GLuint>(groups_of(static_cast<std::size_t>(height), shaders::kPyramidGroup)), 1);
    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
    below_width = width;
    below_height = height;
    width = halved(width);
    height = halved(height);
  }
  bind_texture(kBelowUnit, 0);
}

void OcclusionCulling::dispatch(int phase) const {
  if (slot_count_ == 0) return;
  glUseProgram(cull_program_);
  glBindBufferBase(GL_SHADER_STORAGE_BUFFER, kSlotsBinding, inputs_.slots);
  glBindBufferBase(GL_SHADER_STORAGE_BUFFER, kBatchesBinding, batches_);
  glBindBufferBase(GL_SHADER_STORAGE_BUFFER, kCommandsBinding, commands_);
  glBindBufferBase(GL_SHADER_STORAGE_BUFFER, kSeenBinding, seen_);
  glBindBufferBase(GL_SHADER_STORAGE_BUFFER, kKeptBinding, kept_);
  bind_texture(kPyramidUnit, pyramid_);
  glUniform1i(at(cull_program_, "frameTexels"), inputs_.frame_texels_slot);
  glUniform1i(at(cull_program_, "pyramid"), kPyramidUnit);
  glUniform1i(at(cull_program_, "passFirst"), static_cast<GLint>(inputs_.pass_first));
  glUniform1i(at(cull_program_, "slotCount"), static_cast<GLint>(slot_count_));
  glUniform1i(at(cull_program_, "batchCount"), static_cast<GLint>(batch_count_));
  glUniform1i(at(cull_program_, "commandsPerList"), static_cast<GLint>(commands_per_list_));
  glUniform1i(at(cull_program_, "phase"), phase);
  glUniformMatrix4fv(at(cull_program_, "viewProjection"), 1, GL_FALSE, MatrixToFloatV(inputs_.view_projection).v);
  glUniform2f(at(cull_program_, "pyramidSize"), static_cast<float>(pyramid_width_), static_cast<float>(pyramid_height_));
  glUniform1i(at(cull_program_, "pyramidLevels"), pyramid_levels_);
  glUniform1f(at(cull_program_, "swayReach"), inputs_.sway_reach);
  glUniform1f(at(cull_program_, "radiusScale"), std::getenv("REDGEM_OCC_RADIUS") != nullptr ? std::atof(std::getenv("REDGEM_OCC_RADIUS")) : 1.0f);  // DEBUG
  glUniform1i(at(cull_program_, "testOff"), std::getenv("REDGEM_OCC_NOTEST") != nullptr ? std::atoi(std::getenv("REDGEM_OCC_NOTEST")) : 0);  // DEBUG
  glDispatchCompute(static_cast<GLuint>(groups_of(slot_count_, shaders::kOcclusionGroup)), 1, 1);
  glMemoryBarrier(GL_COMMAND_BARRIER_BIT | GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT | GL_SHADER_STORAGE_BARRIER_BIT);
  bind_texture(kPyramidUnit, 0);
}

void OcclusionCulling::draw(const Mesh& mesh, int attribute, std::size_t kept_first, std::size_t command) const {
  const auto location = static_cast<GLuint>(attribute);
  glBindVertexArray(mesh.vaoId);
  glBindBuffer(GL_ARRAY_BUFFER, kept_);
  glVertexAttribPointer(location, kOnePart, GL_FLOAT, GL_FALSE, 0,
                        reinterpret_cast<const void*>(kept_first * sizeof(float)));
  glVertexAttribDivisor(location, 1);
  glEnableVertexAttribArray(location);
  glBindBuffer(GL_DRAW_INDIRECT_BUFFER, commands_);
  const auto offset = reinterpret_cast<const void*>(command * sizeof(render_math::DrawCommand));
  if (mesh.indices != nullptr) {
    glDrawElementsIndirect(GL_TRIANGLES, GL_UNSIGNED_SHORT, offset);
  } else {
    glDrawArraysIndirect(GL_TRIANGLES, offset);
  }
  glDisableVertexAttribArray(location);
  if (std::getenv("REDGEM_OCC_DEBUG") != nullptr) {  // DEBUG
    static int said = 0;
    const GLenum error = glGetError();
    if (command >= commands_per_list_ && said++ < 8) {
      render_math::DrawCommand c;
      glBindBuffer(GL_COPY_READ_BUFFER, commands_);
      glGetBufferSubData(GL_COPY_READ_BUFFER, static_cast<GLintptr>(command * sizeof(c)), sizeof(c), &c);
      float k[4] = {};
      glBindBuffer(GL_COPY_READ_BUFFER, kept_);
      glGetBufferSubData(GL_COPY_READ_BUFFER, static_cast<GLintptr>(kept_first * sizeof(float)), sizeof(k), k);
      std::fprintf(stderr, "OCCDBG err %x cmd %zu count %u inst %u kept_first %zu kept %g %g %g %g indexed %d vao %u loc %d\n", error,
                   command, c.count, c.instance_count, kept_first, k[0], k[1], k[2], k[3], mesh.indices != nullptr, mesh.vaoId, attribute);
    }
  }
}

std::size_t OcclusionCulling::shaded() const {
  if (!loaded()) return 0;
  glBindBuffer(GL_SHADER_STORAGE_BUFFER, commands_);
  std::size_t seen = 0;
  for (const std::size_t command : seen_commands_) {
    render_math::DrawCommand counted;
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, static_cast<GLintptr>(command * sizeof(counted)), sizeof(counted),
                       &counted);
    seen += counted.instance_count;
  }
  glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
  return seen;
}

void OcclusionCulling::finish_pass() const {
  glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
  glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
  glBindBuffer(GL_ARRAY_BUFFER, 0);
}

#endif

}  // namespace redgem::render_detail
