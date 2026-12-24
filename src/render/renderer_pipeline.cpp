// What lives as long as the window: loading it when the renderer is made, releasing it at the end.

#include "render/renderer_impl.hpp"

#include "render/shaders/ambient_occlusion.hpp"
#include "render/shaders/antialias.hpp"
#include "render/shaders/bloom.hpp"
#include "render/shaders/decal.hpp"
#include "render/shaders/exposure.hpp"
#include "render/shaders/lit_fragment.hpp"
#include "render/shaders/lit_vertex.hpp"
#include "render/shaders/motion.hpp"
#include "render/shaders/panorama.hpp"
#include "render/shaders/particle.hpp"
#include "render/shaders/particle_glow.hpp"
#include "render/shaders/shadow_depth.hpp"
#include "render/shaders/sky.hpp"
#include "render/shaders/temporal.hpp"
#include "render/terrain_textures.hpp"
#include "render/shaders/tone_mapping.hpp"

namespace redgem {
namespace {

using namespace render_detail;

// The sky dome.
constexpr int kSkyRings = 16;
constexpr int kSkySlices = 32;

void release_shader(Shader& program) {
  if (loaded(program)) UnloadShader(program);
  program = Shader{};
}

// Tells a shader's sampler which texture slot it reads.
void assign_slot(const Shader& program, int sampler_location, int slot) {
  rlEnableShader(program.id);
  rlSetUniform(sampler_location, &slot, SHADER_UNIFORM_INT, 1);
  rlDisableShader();
}

// An impostor's normals and depths have a slot of their own, where the card has it (else no
// impostor is drawn: see Renderer::Impl::impostor_of).
void assign_impostor_slot(const Shader& program, const ImpostorUniforms& uniforms) {
  if (has_texture_units(kImpostorSurfaceSlot + 1)) assign_slot(program, uniforms.surface, kImpostorSurfaceSlot);
}

// A material made by LoadMaterialDefault owns only its array of maps.
void free_maps(Material& material) {
  if (material.maps != nullptr) MemFree(material.maps);
  material = Material{};
}

}  // namespace

void Renderer::Impl::load_pipeline() {
  compile_shaders();
  compile_lit(shaders::LitFeatures{});
  find_pass_uniforms();
  particle_uniforms = find_particle_uniforms(particle_shader);
  temporal_uniforms = find_temporal_uniforms(temporal_shader);
  load_motion_resolve();
  filter_cube_maps_across_seams();
  particle_buffer = load_particle_buffer(particle_uniforms.look);
  load_fixed_targets();
  fallback_material = make_material(redgem::Color{});
  load_sky();
}

void Renderer::Impl::find_pass_uniforms() {
  find_depth_program(drawn_depth);
  find_depth_program(picture_depth);
  motion_uniforms = find_motion_uniforms(motion_shader);
  motion_instance_slot = find_instance_slot(motion_shader);
  assign_impostor_slot(motion_shader, motion_uniforms.impostor);
}

void Renderer::Impl::find_depth_program(DepthProgram& program) {
  program.uniforms = find_depth_uniforms(program.shader);
  program.instance_slot = find_instance_slot(program.shader);
  program.water = find_water_uniforms(program.shader);
  assign_impostor_slot(program.shader, program.uniforms.impostor);
}

void Renderer::Impl::compile_depth_shaders() {
  drawn_depth.shader = compile_shader(shaders::lit_vertex().c_str(), shaders::depth_fragment().c_str(), "shadow depth");
  picture_depth.shader =
      compile_shader(shaders::lit_vertex().c_str(), shaders::depth_fragment(shaders::CasterDepth::FromPictures).c_str(),
                     "impostor shadow depth");
}

void Renderer::Impl::compile_shaders() {
  compile_depth_shaders();
  compile_scene_shaders();
  compile_post_shaders();
  compile_air_shaders();
}

// The scene's own passes: motion, the sky, particles and decals, and the sky's occlusion.
void Renderer::Impl::compile_scene_shaders() {
  motion_shader = compile_shader(shaders::motion_vertex().c_str(), shaders::motion_fragment().c_str(), "motion");
  temporal_shader = compile_shader(nullptr, shaders::kTemporalFragment, "temporal anti-aliasing");
  sharpen_shader = compile_shader(nullptr, shaders::kSharpenFragment, "sharpening");
  sky_shader = compile_shader(shaders::kSkyVertex, shaders::sky_fragment().c_str(), "sky");
  particle_shader =
      compile_shader(shaders::particle_vertex().c_str(), shaders::particle_fragment().c_str(), "particles");
  compile_decal_shader();
  antialias_shader = compile_shader(nullptr, shaders::kAntialiasFragment, "anti-aliasing");
  panorama_shader = compile_shader(nullptr, shaders::kPanoramaFragment, "reflection panorama");
  occlusion_shader = compile_shader(nullptr, shaders::ambient_occlusion_fragment().c_str(), "ambient occlusion");
  occlusion_sky = find_sky_view_uniforms(occlusion_shader);
  assign_slot(occlusion_shader, occlusion_sky.map, kSkyOcclusionSlot);
  occlusion_blur_shader = compile_shader(nullptr, shaders::kOcclusionBlurFragment, "occlusion blur");
}

void Renderer::Impl::compile_decal_shader() {
  decal_shader = compile_shader(shaders::kDecalVertex, shaders::decal_fragment().c_str(), "decals");
  decal_paint = GetShaderLocation(decal_shader, shaders::kDecalPaint);
  decal_air_glow = GetShaderLocation(decal_shader, shaders::kDecalAirGlow);
}

// The passes that work on the lit picture: bloom, tone mapping and the exposure.
void Renderer::Impl::compile_post_shaders() {
  glow_limit_shader = compile_shader(nullptr, shaders::kGlowLimitFragment, "glow limit");
  bright_shader =
      compile_shader(nullptr, shaders::with_adapted_scale(shaders::kBrightFragment).c_str(), "bloom threshold");
  blur_shader = compile_shader(nullptr, shaders::kBlurFragment, "blur");
  composite_shader = compile_shader(nullptr, shaders::composite_fragment().c_str(), "tone mapping");
  luminance_shader = compile_shader(nullptr, shaders::kLuminanceFragment, "brightness measure");
  adapt_shader = compile_shader(nullptr, shaders::kAdaptFragment, "exposure adaptation");
}

// Only where the card has textures of several samples a pixel (see Renderer::Impl::motion_in_lit).
void Renderer::Impl::load_motion_resolve() {
  if (!has_multisample_textures()) return;
  motion_resolve_shader =
      compile_shader(shaders::kMotionResolveVertex, shaders::kMotionResolveFragment, "motion resolve");
  assign_slot(motion_resolve_shader, GetShaderLocation(motion_resolve_shader, shaders::kMotionSamples),
              kMotionSamplesSlot);
  assign_slot(motion_resolve_shader, GetShaderLocation(motion_resolve_shader, shaders::kDepthSamples),
              kDepthSamplesSlot);
  motion_resolve_samples = GetShaderLocation(motion_resolve_shader, shaders::kSampleCount);
}

void Renderer::Impl::compile_lit(const shaders::LitFeatures& features) {
  if (loaded(shader)) UnloadShader(shader);
  shader = compile_shader(shaders::lit_vertex().c_str(), shaders::lit_fragment(features).c_str(), "lit");
  lit_uniforms = find_lit_uniforms(shader);
  lit_water = find_water_uniforms(shader);
  motion_water = find_water_uniforms(motion_shader);
  lit_instance_slot = find_instance_slot(shader);
  lit_motion = find_motion_uniforms(shader);
  lit_writes_motion = GetShaderLocation(shader, shaders::kWritesMotion);
  assign_lit_slots(features);
  for (Material& material : materials) material.shader = shader;
  fallback_material.shader = shader;
  lit_features = features;
}

// A cube map's sampler must never share a slot with a picture's, even unused: given its own.
void Renderer::Impl::assign_lit_slots(const shaders::LitFeatures& features) {
  assign_slot(shader, lit_uniforms.sky_reflections, kSkyReflectionSlot);
  assign_slot(shader, lit_uniforms.sky_reflectance, kSkyReflectanceSlot);
  assign_slot(shader, lit_uniforms.screen_shade, kScreenShadeSlot);
  assign_impostor_slot(shader, lit_uniforms.impostor);
  if (has_texture_units(kViewModelShadowSlot + 1))
    assign_slot(shader, lit_uniforms.view_model_shadow_map, kViewModelShadowSlot);
  assign_terrain_slots(features);
  if (features.atmosphere) assign_air_slots(shader);
}

// A terrain's arrays are never sampled through a slot a 2D picture is bound to: given their own.
void Renderer::Impl::assign_terrain_slots(const shaders::LitFeatures& features) {
  terrain_uniforms = features.terrain ? find_terrain_uniforms(shader) : render_detail::TerrainUniforms{};
  if (!features.terrain) return;
  assign_slot(shader, terrain_uniforms.colors, kTerrainTextureSlot);
  assign_slot(shader, terrain_uniforms.surfaces, kTerrainSurfaceSlot);
  assign_slot(shader, terrain_uniforms.splat, kTerrainSplatSlot);
}

void Renderer::Impl::use_lit_features(const shaders::LitFeatures& features) {
  if (features != lit_features) compile_lit(features);
}

void Renderer::Impl::load_sky() {
  sky_mesh = GenMeshSphere(render_math::kSkyRadius, kSkyRings, kSkySlices);
  sky_material = LoadMaterialDefault();
  sky_material.shader = sky_shader;
  sky_default_texture = sky_material.maps[MATERIAL_MAP_ALBEDO].texture;
}

void Renderer::Impl::release() {
  gpu_timers.release();
  release_frame_buffers();
  release_assets();
  release_targets();
  free_maps(fallback_material);
  release_sky();
  release_ui_images();
  release_decals();
  ui_fonts.clear();
  release_fixed_targets();
  release_shaders();
  release_mean_pass();
}

void Renderer::Impl::release_frame_buffers() {
  if (texel_texture != 0) rlUnloadTexture(texel_texture);
  texel_texture = 0;
  release_slots(slots);
  release_slots(piece_slots);
  release_previous_texels();
  release_particle_buffer(particle_buffer);
}

void Renderer::Impl::release_sky() {
  release_air();
  release_sky_light();
  free_maps(sky_material);
  if (sky_mesh.vaoId != 0) UnloadMesh(sky_mesh);
  sky_mesh = Mesh{};
}

void Renderer::Impl::release_shaders() {
  for (Shader* program : {&shader, &drawn_depth.shader, &panorama_shader, &occlusion_shader, &sky_shader,
                          &particle_shader, &glow_limit_shader, &bright_shader, &blur_shader, &composite_shader,
                          &antialias_shader, &motion_shader, &temporal_shader, &sharpen_shader, &particle_shadow_shader,
                          &luminance_shader, &adapt_shader, &decal_shader, &motion_resolve_shader}) {
    release_shader(*program);
  }
  release_shader(picture_depth.shader);
  release_shader(occlusion_blur_shader);
  render_detail::release(bake_program);
}

}  // namespace redgem
