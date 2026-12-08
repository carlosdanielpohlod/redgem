#include "render/impostor_bake.hpp"

#include <rlgl.h>

#include <array>
#include <cstdint>
#include <cstring>

#include "render/gl_extras.hpp"
#include "render/shader_programs.hpp"
#include "render/shaders/impostor.hpp"
#include "scene/scene_config.hpp"

namespace redgem::render_detail {
namespace {

constexpr int kOneLevel = 1;
constexpr int kPictureSlot = 0;
// What the second target holds where nothing is drawn: no normal, and a depth at the sphere's middle.
constexpr float kMiddle = 0.5f;
constexpr float kNoSurface[] = {kMiddle, kMiddle, kMiddle, kMiddle};

// The two textures the pictures are drawn into, and the framebuffer they are drawn through.
struct BakeTarget {
  unsigned int framebuffer = 0;
  unsigned int color = 0;
  unsigned int surface = 0;
};

unsigned int byte_texture(int side) {
  return rlLoadTexture(nullptr, side, side, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8, kOneLevel);
}

BakeTarget make_target(int side) {
  const BakeTarget target{rlLoadFramebuffer(), byte_texture(side), byte_texture(side)};
  rlFramebufferAttach(target.framebuffer, target.color, RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_TEXTURE2D, 0);
  rlFramebufferAttach(target.framebuffer, target.surface, RL_ATTACHMENT_COLOR_CHANNEL1, RL_ATTACHMENT_TEXTURE2D, 0);
  const unsigned int depth = rlLoadTextureDepth(side, side, true);
  rlFramebufferAttach(target.framebuffer, depth, RL_ATTACHMENT_DEPTH, RL_ATTACHMENT_RENDERBUFFER, 0);
  return target;
}

// A texture's texels, as bytes (RGBA), rows bottom first.
std::vector<std::uint8_t> texels_of(unsigned int texture, int side) {
  void* read = rlReadTexturePixels(texture, side, side, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
  std::vector<std::uint8_t> bytes(static_cast<std::size_t>(side) * static_cast<std::size_t>(side) *
                                  render_math::kImpostorChannels);
  if (read != nullptr) std::memcpy(bytes.data(), read, bytes.size());
  MemFree(read);
  return bytes;
}

// Readies the target to draw into: both colors, empty, and the state the pictures are drawn with.
void begin_target(const BakeTarget& target) {
  rlEnableFramebuffer(target.framebuffer);
  write_everything();
  draw_colors(kWithMotion);
  rlClearColor(0, 0, 0, 0);
  rlClearScreenBuffers();
  clear_second_color(kNoSurface);
  rlEnableDepthTest();
  rlDisableColorBlend();
  rlDisableBackfaceCulling();  // (leaves are drawn from both sides)
}

void draw_part(const BakeProgram& program, const BakePart& part) {
  rlActiveTextureSlot(kPictureSlot);
  rlEnableTexture(part.picture);
  rlSetUniform(program.shader.locs[SHADER_LOC_COLOR_DIFFUSE], part.color.data(), SHADER_UNIFORM_VEC4, 1);
  rlSetUniform(program.cutoff, &part.cutoff, SHADER_UNIFORM_FLOAT, 1);
  rlSetUniform(program.base_color_set, &part.base_color_set, SHADER_UNIFORM_FLOAT, 1);
  rlEnableVertexArray(part.mesh->vaoId);
  if (part.mesh->indices != nullptr) {
    rlDrawVertexArrayElements(0, part.mesh->triangleCount * config::kVerticesPerTriangle, nullptr);
  } else {
    rlDrawVertexArray(0, part.mesh->vertexCount);
  }
}

// One picture: the parts seen from the direction of its cell, into its square of the atlas.
void draw_frame(const BakeProgram& program, const std::vector<BakePart>& parts,
                const render_math::ImpostorSphere& sphere, const render_math::ImpostorAtlas& atlas, int column,
                int row) {
  const Vec3 toward = render_math::frame_direction(atlas, column, row);
  rlSetUniformMatrix(program.view, render_math::bake_view(sphere, render_math::view_basis(toward)));
  rlSetUniform(program.toward, &toward.x, SHADER_UNIFORM_VEC3, 1);
  const render_math::CellView view = render_math::frame_view(atlas, column, row);
  rlViewport(view.x, view.y, view.side, view.side);
  for (const BakePart& part : parts) draw_part(program, part);
}

// Every picture, through the bake's shader.
void draw_frames(const BakeProgram& program, const std::vector<BakePart>& parts,
                 const render_math::ImpostorSphere& sphere, const render_math::ImpostorAtlas& atlas) {
  rlEnableShader(program.shader.id);
  const float sphere_floats[] = {sphere.center.x, sphere.center.y, sphere.center.z, sphere.radius};
  rlSetUniform(program.sphere, sphere_floats, SHADER_UNIFORM_VEC4, 1);
  for (int row = 0; row < atlas.frames; ++row) {
    for (int column = 0; column < atlas.frames; ++column) draw_frame(program, parts, sphere, atlas, column, row);
  }
  rlDisableVertexArray();
  rlDisableShader();
}

}  // namespace

BakeProgram load_bake_program() {
  BakeProgram program;
  program.shader =
      compile_shader(shaders::kImpostorBakeVertex, shaders::impostor_bake_fragment().c_str(), "impostor bake");
  program.shader.locs[SHADER_LOC_COLOR_DIFFUSE] = GetShaderLocation(program.shader, "colDiffuse");
  program.view = GetShaderLocation(program.shader, "bakeView");
  program.sphere = GetShaderLocation(program.shader, "bakeSphere");
  program.toward = GetShaderLocation(program.shader, "bakeToward");
  program.cutoff = GetShaderLocation(program.shader, "alphaCutoff");
  program.base_color_set = GetShaderLocation(program.shader, "baseColorSet");
  return program;
}

void release(BakeProgram& program) {
  if (program.shader.id != 0) UnloadShader(program.shader);
  program = BakeProgram{};
}

render_math::ImpostorPixels bake_impostor(const BakeProgram& program, const std::vector<BakePart>& parts,
                                          const render_math::ImpostorSphere& sphere,
                                          const render_math::ImpostorAtlas& atlas) {
  rlDrawRenderBatchActive();  // (whatever raylib still had queued goes to where it was meant for)
  const DrawState before = current_draw_state();
  const BakeTarget target = make_target(atlas.side);
  begin_target(target);
  draw_frames(program, parts, sphere, atlas);
  render_math::ImpostorPixels pixels{texels_of(target.color, atlas.side), texels_of(target.surface, atlas.side)};
  rlUnloadFramebuffer(target.framebuffer);
  rlUnloadTexture(target.color);
  rlUnloadTexture(target.surface);
  restore_draw_state(before);
  return pixels;
}

}  // namespace redgem::render_detail
