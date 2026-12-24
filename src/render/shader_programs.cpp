#include "render/shader_programs.hpp"

#include <stdexcept>
#include <string>
#include <utility>

#include "render/frame_hitches.hpp"
#include "render/shader_source.hpp"
#include "render/mesh_pass.hpp"
#include "render/shaders/motion.hpp"
#include "render/shaders/particle.hpp"
#include "render/shaders/shader_tables.hpp"
#include "render/shaders/impostor.hpp"
#include "render/shaders/lit_crown.hpp"
#include "render/shaders/lit_terrain.hpp"
#include "render/shaders/temporal.hpp"
#include "render/shaders/uniforms.hpp"

namespace redgem::render_detail {
namespace {

// The uniforms raylib has a place for, under the lit shader's own names for them.
constexpr std::pair<int, const char*> kKnownUniforms[] = {
    {SHADER_LOC_VECTOR_VIEW, shaders::kViewPosition},
    {SHADER_LOC_MAP_EMISSION, shaders::kEmissiveMap},
    {SHADER_LOC_MAP_NORMAL, shaders::kNormalMap},
    {SHADER_LOC_MAP_ROUGHNESS, shaders::kSurfaceMap},
    {SHADER_LOC_MAP_OCCLUSION, shaders::kOcclusionMap},
    {SHADER_LOC_MAP_DIFFUSE + kCoatFactorMap, shaders::kCoatFactorMap},
    {SHADER_LOC_MAP_DIFFUSE + kCoatRoughnessMap, shaders::kCoatRoughnessMap},
    {SHADER_LOC_MAP_DIFFUSE + kCoatNormalMap, shaders::kCoatNormalMap},
    {SHADER_LOC_MAP_DIFFUSE + kSpecularMap, shaders::kSpecularMap},
    {SHADER_LOC_MAP_DIFFUSE + kSpecularColorMap, shaders::kSpecularColorMap},
    {SHADER_LOC_MAP_DIFFUSE + kMaskMap, shaders::kMaterialMask},
};

constexpr std::pair<int TerrainUniforms::*, const char*> kTerrainUniforms[] = {
    {&TerrainUniforms::layers, shaders::kTerrainLayers},
    {&TerrainUniforms::area, shaders::kTerrainArea},
    {&TerrainUniforms::tiling, shaders::kTerrainTiling},
    {&TerrainUniforms::sharpness, shaders::kTerrainSharpness},
    {&TerrainUniforms::variation, shaders::kTerrainVariation},
    {&TerrainUniforms::stochastic, shaders::kTerrainStochastic},
    {&TerrainUniforms::triplanar, shaders::kTerrainTriplanar},
    {&TerrainUniforms::variation_scale, shaders::kTerrainVariationScale},
    {&TerrainUniforms::colors, shaders::kTerrainColors},
    {&TerrainUniforms::surfaces, shaders::kTerrainSurfaces},
    {&TerrainUniforms::splat, shaders::kTerrainSplat},
    {&TerrainUniforms::cover, shaders::kTerrainCover},
    {&TerrainUniforms::cover_range, shaders::kTerrainCoverRange},
};

constexpr std::pair<int ShadowUniforms::*, const char*> kShadowUniforms[] = {
    {&ShadowUniforms::map, shaders::kShadowMap},           {&ShadowUniforms::matrices, shaders::kLightViewProjection},
    {&ShadowUniforms::strength, shaders::kShadowStrength}, {&ShadowUniforms::texel, shaders::kShadowTexel},
    {&ShadowUniforms::tiles, shaders::kShadowTiles},       {&ShadowUniforms::scales, shaders::kShadowScales},
    {&ShadowUniforms::cascades, shaders::kShadowCascades}, {&ShadowUniforms::first, shaders::kFirstShadowCascade},
    {&ShadowUniforms::sun_size, shaders::kSunSize},        {&ShadowUniforms::depth_range, shaders::kShadowDepthRange},
    {&ShadowUniforms::anchor, shaders::kShadowAnchor},
};

// A uniform of the lit shader, and where its location is kept.
struct LitUniform {
  int LitUniforms::* location;
  const char* name;
};

constexpr LitUniform kLitUniforms[] = {
    // Per object and per material.
    {&LitUniforms::water_ready, shaders::kWaterReady},
    {&LitUniforms::water_absorption, shaders::kWaterAbsorption},
    {&LitUniforms::water_surface, shaders::kWaterSurface},
    {&LitUniforms::water_flow, shaders::kWaterFlow},
    {&LitUniforms::water_ropes, shaders::kWaterRopes},
    {&LitUniforms::water_planes, shaders::kWaterPlanes},
    {&LitUniforms::water_background, shaders::kWaterBackground},
    {&LitUniforms::water_depth, shaders::kWaterDepth},
    {&LitUniforms::water_front, shaders::kWaterFront},
    {&LitUniforms::below_water, shaders::kBelowWater},
    {&LitUniforms::water_field, shaders::kWaterField},
    {&LitUniforms::water_field_frame, shaders::kWaterFieldFrame},
    {&LitUniforms::wet_zones, shaders::kWetZones},
    {&LitUniforms::wet_zone_count, shaders::kWetZoneCount},
    {&LitUniforms::coat_factor, shaders::kCoatFactor},
    {&LitUniforms::coat_roughness, shaders::kCoatRoughness},
    {&LitUniforms::has_coat_factor_map, shaders::kHasCoatFactorMap},
    {&LitUniforms::has_coat_roughness_map, shaders::kHasCoatRoughnessMap},
    {&LitUniforms::has_coat_normal_map, shaders::kHasCoatNormalMap},
    {&LitUniforms::coat_normal_scale, shaders::kCoatNormalScale},
    {&LitUniforms::specular_f0, shaders::kSpecularF0},
    {&LitUniforms::specular_weight, shaders::kSpecularWeight},
    {&LitUniforms::has_specular_map, shaders::kHasSpecularMap},
    {&LitUniforms::has_specular_color_map, shaders::kHasSpecularColorMap},
    {&LitUniforms::has_normal_map, shaders::kHasNormalMap},
    {&LitUniforms::normal_scale, shaders::kNormalScale},
    {&LitUniforms::has_surface_map, shaders::kHasSurfaceMap},
    {&LitUniforms::occlusion_strength, shaders::kOcclusionStrength},
    {&LitUniforms::base_color_set, shaders::kBaseColorSet},
    {&LitUniforms::uv_turn, shaders::kUvTurn},
    {&LitUniforms::uv_offset, shaders::kUvOffset},
    {&LitUniforms::uv_sets, shaders::kUvSets},
    {&LitUniforms::metallic, shaders::kMetallic},
    {&LitUniforms::roughness, shaders::kRoughness},
    {&LitUniforms::emissive, shaders::kEmissive},
    {&LitUniforms::has_emissive_map, shaders::kHasEmissiveMap},
    {&LitUniforms::alpha_cutoff, shaders::kAlphaCutoff},
    {&LitUniforms::alpha_to_coverage, shaders::kAlphaToCoverage},
    {&LitUniforms::alpha_ceiling, shaders::kAlphaCeiling},
    {&LitUniforms::alpha_dithered, shaders::kAlphaDithered},
    {&LitUniforms::noise_shift, shaders::kNoiseShift},
    {&LitUniforms::alpha_mixed, shaders::kAlphaMixed},
    {&LitUniforms::depth_only, shaders::kDepthOnly},
    {&LitUniforms::skinned, shaders::kSkinned},
    {&LitUniforms::morph_first, shaders::kMorphFirst},
    {&LitUniforms::morph_vertices, shaders::kMorphVertices},
    {&LitUniforms::morph_texels, shaders::kMorphTexels},
    {&LitUniforms::wind, shaders::kWindAmount},
    {&LitUniforms::foliage_translucency, shaders::kFoliageTranslucency},
    {&LitUniforms::has_translucency_map, shaders::kHasTranslucencyMap},
    {&LitUniforms::translucency_channel, shaders::kTranslucencyChannel},
    {&LitUniforms::translucency_color, shaders::kTranslucencyColor},
    {&LitUniforms::foliage_occlusion, shaders::kFoliageOcclusion},
    {&LitUniforms::crown_middle, shaders::kCrownMiddle},
    {&LitUniforms::crown_reach, shaders::kCrownReach},
    {&LitUniforms::screen_shade, shaders::kScreenShade},
    {&LitUniforms::screen_shade_amount, shaders::kScreenShadeAmount},
    {&LitUniforms::screen_shade_texel, shaders::kScreenShadeTexel},
    {&LitUniforms::screen_shade_view, shaders::kScreenShadeView},
    {&LitUniforms::skin, shaders::kSkin},
    {&LitUniforms::skin_scatter, shaders::kSkinScatter},
    {&LitUniforms::skin_scatter_color, shaders::kSkinScatterColor},
    {&LitUniforms::has_skin_mask, shaders::kHasSkinMask},
    {&LitUniforms::sky_occlusion_on, shaders::kSkyOcclusionOn},
    {&LitUniforms::view_model_shadow_map, shaders::kViewModelShadowMap},
    {&LitUniforms::view_model_light, shaders::kViewModelLight},
    {&LitUniforms::view_model_shadow_on, shaders::kViewModelShadowOn},
    {&LitUniforms::view_model_shadow_texel, shaders::kViewModelShadowTexel},
    {&LitUniforms::view_model_depth_range, shaders::kViewModelDepthRange},
    // Once per frame: the frame's matrices, lights, shadows, reflections and the sky.
    {&LitUniforms::frame_texels, shaders::kFrameTexels},
    {&LitUniforms::reflection_map, shaders::kReflectionMap},
    {&LitUniforms::reflection_strength, shaders::kReflectionStrength},
    {&LitUniforms::sun_direction, shaders::kSunDirection},
    {&LitUniforms::sun_color, shaders::kSunColor},
    {&LitUniforms::ambient, shaders::kAmbientStrength},
    {&LitUniforms::point_count, shaders::kPointLightCount},
    {&LitUniforms::point_positions, shaders::kPointLightPositions},
    {&LitUniforms::point_colors, shaders::kPointLightColors},
    {&LitUniforms::point_ranges, shaders::kPointLightRanges},
    {&LitUniforms::point_spots, shaders::kPointLightSpots},
    {&LitUniforms::local_shadow_map, shaders::kLocalShadowMap},
    {&LitUniforms::local_shadow_count, shaders::kLocalShadowCount},
    {&LitUniforms::local_shadows, shaders::kLocalShadows},
    {&LitUniforms::fog_color, shaders::kFogColor},
    {&LitUniforms::fog_density, shaders::kFogDensity},
    {&LitUniforms::fog_height, shaders::kFogHeight},
    {&LitUniforms::fog_falloff, shaders::kFogFalloff},
    {&LitUniforms::fog_sun_scatter, shaders::kFogSunScatter},
    {&LitUniforms::haze_density, shaders::kHazeDensity},
    {&LitUniforms::fog_start, shaders::kFogStart},
    {&LitUniforms::fog_ramp, shaders::kFogRamp},
    {&LitUniforms::time, shaders::kTime},
    {&LitUniforms::sky_top, shaders::kSkyTop},
    {&LitUniforms::sky_horizon, shaders::kSkyHorizon},
    {&LitUniforms::ground, shaders::kGroundColor},
    {&LitUniforms::sky_irradiance, shaders::kSkyIrradiance},
    {&LitUniforms::sky_reflections, shaders::kSkyReflections},
    {&LitUniforms::sky_reflectance, shaders::kSkyReflectance},
};

// A uniform of the particle shader, and where its location is kept.
struct ParticleUniform {
  int ParticleUniforms::* location;
  const char* name;
};

constexpr ParticleUniform kParticleUniforms[] = {
    {&ParticleUniforms::sun_direction, shaders::kSunDirection},
    {&ParticleUniforms::boost, shaders::kParticleBoost},
    {&ParticleUniforms::textured, shaders::kParticleTextured},
    {&ParticleUniforms::additive, shaders::kParticleAdditive},
    {&ParticleUniforms::scene_depth, shaders::kSceneDepth},
    {&ParticleUniforms::water_front, shaders::kWaterFront},
    {&ParticleUniforms::below_water, shaders::kBelowWater},
    {&ParticleUniforms::near_plane, shaders::kNearPlane},
    {&ParticleUniforms::far_plane, shaders::kFarPlane},
    {&ParticleUniforms::sun_color, shaders::kSunColor},
    {&ParticleUniforms::ambient, shaders::kAmbientStrength},
    {&ParticleUniforms::sky_top, shaders::kSkyTop},
    {&ParticleUniforms::sky_horizon, shaders::kSkyHorizon},
    {&ParticleUniforms::ground, shaders::kGroundColor},
    {&ParticleUniforms::point_count, shaders::kPointLightCount},
    {&ParticleUniforms::point_positions, shaders::kPointLightPositions},
    {&ParticleUniforms::point_colors, shaders::kPointLightColors},
    {&ParticleUniforms::point_ranges, shaders::kPointLightRanges},
    {&ParticleUniforms::point_spots, shaders::kPointLightSpots},
    {&ParticleUniforms::local_shadow_map, shaders::kLocalShadowMap},
    {&ParticleUniforms::local_shadow_count, shaders::kLocalShadowCount},
    {&ParticleUniforms::local_shadows, shaders::kLocalShadows},
};

// The motion pass's uniforms, and where each one's location is kept.
constexpr std::pair<int DepthUniforms::*, const char*> kDepthUniforms[] = {
    {&DepthUniforms::alpha_cutoff, shaders::kAlphaCutoff},
    {&DepthUniforms::base_color_set, shaders::kBaseColorSet},
    {&DepthUniforms::uv_turn, shaders::kUvTurn},
    {&DepthUniforms::uv_offset, shaders::kUvOffset},
    {&DepthUniforms::view_position, shaders::kViewPosition},
    {&DepthUniforms::wind, shaders::kWindAmount},
    {&DepthUniforms::time, shaders::kTime},
    {&DepthUniforms::skinned, shaders::kSkinned},
    {&DepthUniforms::frame_texels, shaders::kFrameTexels},
    {&DepthUniforms::morph_first, shaders::kMorphFirst},
    {&DepthUniforms::morph_vertices, shaders::kMorphVertices},
    {&DepthUniforms::morph_texels, shaders::kMorphTexels},
};

constexpr std::pair<int MotionUniforms::*, const char*> kMotionUniforms[] = {
    {&MotionUniforms::alpha_cutoff, shaders::kAlphaCutoff},
    {&MotionUniforms::alpha_ceiling, shaders::kAlphaCeiling},
    {&MotionUniforms::base_color_set, shaders::kBaseColorSet},
    {&MotionUniforms::uv_turn, shaders::kUvTurn},
    {&MotionUniforms::uv_offset, shaders::kUvOffset},
    {&MotionUniforms::covering, shaders::kCovering},
    {&MotionUniforms::alpha_dithered, shaders::kAlphaDithered},
    {&MotionUniforms::wind, shaders::kWindAmount},
    {&MotionUniforms::skinned, shaders::kSkinned},
    {&MotionUniforms::morph_first, shaders::kMorphFirst},
    {&MotionUniforms::morph_vertices, shaders::kMorphVertices},
    {&MotionUniforms::morph_texels, shaders::kMorphTexels},
    {&MotionUniforms::noise_shift, shaders::kNoiseShift},
    {&MotionUniforms::view_position, shaders::kViewPosition},
    {&MotionUniforms::view_model_depths, shaders::kViewModelDepths},
    {&MotionUniforms::depth_projection, shaders::kMotionDepthProjection},
    {&MotionUniforms::time, shaders::kTime},
    {&MotionUniforms::previous_time, shaders::kPreviousTime},
    {&MotionUniforms::frame_texels, shaders::kFrameTexels},
    {&MotionUniforms::previous_texels, shaders::kPreviousTexels},
    {&MotionUniforms::view_projection, shaders::kViewProjection},
    {&MotionUniforms::previous_view_projection, shaders::kPreviousViewProjection},
    {&MotionUniforms::previous_view_position, shaders::kPreviousViewPosition},
    {&MotionUniforms::still_texels, shaders::kStillTexels},
};

// raylib's name for a table's entries' type.
int uniform_type(const shaders::ShaderTable& table) {
  if (table.components == shaders::kVec4) return SHADER_UNIFORM_VEC4;
  if (table.components == shaders::kVec3) return SHADER_UNIFORM_VEC3;
  return table.components == shaders::kVec2 ? SHADER_UNIFORM_VEC2 : SHADER_UNIFORM_FLOAT;
}

}  // namespace

Shader compile_shader(const char* vertex, const char* fragment, const char* name) {
  const std::string vertex_text = vertex != nullptr ? shaders::for_this_gpu(vertex) : std::string();
  const std::string fragment_text = shaders::for_this_gpu(fragment);
  count_frame_event(FrameEvent::ShaderCompile);
  const Shader compiled =
      LoadShaderFromMemory(vertex != nullptr ? vertex_text.c_str() : nullptr, fragment_text.c_str());
  if (!IsShaderValid(compiled)) throw std::runtime_error(std::string("failed to compile the ") + name + " shader");
  send_shader_tables(compiled);
  return compiled;
}

void send_shader_tables(const Shader& program) {
  for (const shaders::ShaderTable& table : shaders::kShaderTables) {
    const int location = GetShaderLocation(program, table.name);
    if (location != kNoLocation) SetShaderValueV(program, location, table.values, uniform_type(table), table.count);
  }
}

ShadowUniforms find_shadow_uniforms(const Shader& program) {
  ShadowUniforms found;
  for (const auto& [member, name] : kShadowUniforms) found.*member = GetShaderLocation(program, name);
  return found;
}

LitUniforms find_lit_uniforms(Shader& lit) {
  for (const auto& [place, name] : kKnownUniforms) lit.locs[place] = GetShaderLocation(lit, name);
  LitUniforms found;
  found.shadows = find_shadow_uniforms(lit);
  found.levels = find_level_uniforms(lit);
  found.blades = find_blade_uniforms(lit);
  found.impostor = find_impostor_uniforms(lit);
  for (const LitUniform& uniform : kLitUniforms) found.*uniform.location = GetShaderLocation(lit, uniform.name);
  return found;
}

SkyViewUniforms find_sky_view_uniforms(const Shader& program) {
  return {GetShaderLocation(program, shaders::kSkyOcclusionMap), GetShaderLocation(program, shaders::kSkyViews),
          GetShaderLocation(program, shaders::kSkyOcclusionOn), GetShaderLocation(program, shaders::kSkyOcclusionBias),
          GetShaderLocation(program, shaders::kViewToWorld)};
}

TerrainUniforms find_terrain_uniforms(const Shader& lit) {
  TerrainUniforms found;
  for (const auto& [member, name] : kTerrainUniforms) found.*member = GetShaderLocation(lit, name);
  return found;
}

WaterUniforms find_water_uniforms(const Shader& program) {
  WaterUniforms found;
  found.enabled = GetShaderLocation(program, shaders::kWaterEnabled);
  found.waves = GetShaderLocation(program, shaders::kWaterWaveParameters);
  found.clock = GetShaderLocation(program, shaders::kWaterClock);
  found.ripples = {GetShaderLocation(program, shaders::kWaterRippleCount),
                   GetShaderLocation(program, shaders::kWaterRipples),
                   GetShaderLocation(program, shaders::kWaterRadii)};
  found.previous_ripples = {GetShaderLocation(program, shaders::kPreviousWaterRippleCount),
                            GetShaderLocation(program, shaders::kPreviousWaterRipples),
                            GetShaderLocation(program, shaders::kPreviousWaterRadii)};
  return found;
}

namespace {

// Where a blade program takes its blades' tufts, seed stems, heads and tones, and its cards.
void find_blade_kinds(const Shader& program, BladeUniforms& found) {
  found.tufts = GetShaderLocation(program, shaders::kBladeTufts);
  found.stems = GetShaderLocation(program, shaders::kBladeStems);
  found.tones = GetShaderLocation(program, shaders::kBladeTones);
  found.heads = GetShaderLocation(program, shaders::kBladeHeads);
  found.head_tint = GetShaderLocation(program, shaders::kBladeHeadTint);
  found.dry_tint = GetShaderLocation(program, shaders::kBladeDryTint);
  found.cards = GetShaderLocation(program, shaders::kBladeCards);
  found.card_looks = GetShaderLocation(program, shaders::kBladeCardLooks);
}

}  // namespace

BladeUniforms find_blade_uniforms(const Shader& program) {
  BladeUniforms found;
  found.count = GetShaderLocation(program, shaders::kBladeCount);
  found.segments = GetShaderLocation(program, shaders::kBladeSegments);
  found.shape = GetShaderLocation(program, shaders::kBladeShape);
  found.bend = GetShaderLocation(program, shaders::kBladeBend);
  found.levels = GetShaderLocation(program, shaders::kBladeLevels);
  found.columns = GetShaderLocation(program, shaders::kBladeColumns);
  found.column_count = GetShaderLocation(program, shaders::kBladeColumnCount);
  find_blade_kinds(program, found);
  return found;
}

ImpostorUniforms find_impostor_uniforms(const Shader& program) {
  return {GetShaderLocation(program, shaders::kImpostorShape), GetShaderLocation(program, shaders::kImpostorCenter),
          GetShaderLocation(program, shaders::kImpostorSurface)};
}

LevelUniforms find_level_uniforms(const Shader& program) {
  return {GetShaderLocation(program, shaders::kLevelScale), GetShaderLocation(program, shaders::kLevelRange),
          GetShaderLocation(program, shaders::kSizeAngle), GetShaderLocation(program, shaders::kMeshSphere)};
}

DepthUniforms find_depth_uniforms(const Shader& depth) {
  DepthUniforms found;
  found.levels = find_level_uniforms(depth);
  found.blades = find_blade_uniforms(depth);
  found.impostor = find_impostor_uniforms(depth);
  for (const auto& [location, name] : kDepthUniforms) found.*location = GetShaderLocation(depth, name);
  return found;
}

MotionUniforms find_motion_uniforms(const Shader& motion) {
  MotionUniforms found;
  found.levels = find_level_uniforms(motion);
  found.blades = find_blade_uniforms(motion);
  found.impostor = find_impostor_uniforms(motion);
  for (const auto& [location, name] : kMotionUniforms) found.*location = GetShaderLocation(motion, name);
  return found;
}

TemporalUniforms find_temporal_uniforms(const Shader& temporal) {
  TemporalUniforms found;
  found.history = GetShaderLocation(temporal, shaders::kHistoryTexture);
  found.motion = GetShaderLocation(temporal, shaders::kMotionTexture);
  found.motion_depth = GetShaderLocation(temporal, shaders::kMotionDepth);
  found.reprojection = GetShaderLocation(temporal, shaders::kReprojection);
  found.texel_size = GetShaderLocation(temporal, shaders::kTexelSize);
  found.history_valid = GetShaderLocation(temporal, shaders::kHistoryValid);
  found.depth_projection = GetShaderLocation(temporal, shaders::kDepthProjection);
  found.current_jitter = GetShaderLocation(temporal, shaders::kCurrentJitter);
  found.previous_jitter = GetShaderLocation(temporal, shaders::kPreviousJitter);
  found.input_texel = GetShaderLocation(temporal, shaders::kInputTexel);
  found.upscaling = GetShaderLocation(temporal, shaders::kUpscaling);
  return found;
}

int find_instance_slot(const Shader& program) { return GetShaderLocationAttrib(program, shaders::kInstanceSlot); }

ParticleUniforms find_particle_uniforms(const Shader& particles) {
  ParticleUniforms found;
  found.shadows = find_shadow_uniforms(particles);
  for (const ParticleUniform& uniform : kParticleUniforms) {
    found.*uniform.location = GetShaderLocation(particles, uniform.name);
  }
  found.look = GetShaderLocationAttrib(particles, shaders::kParticleLook);
  return found;
}

}  // namespace redgem::render_detail
