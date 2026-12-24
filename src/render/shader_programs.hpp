#pragma once

// The engine's shaders on the graphics card: compiling them, finding where their uniforms are and
// sending values there.

#include <raylib.h>

namespace redgem::render_detail {

inline constexpr int kNoLocation = -1;  // a uniform the shader does not have

struct WaterRippleUniforms {
  int count = kNoLocation;
  int waves = kNoLocation;
  int radii = kNoLocation;
};

struct WaterUniforms {
  int enabled = kNoLocation;
  int waves = kNoLocation;
  int clock = kNoLocation;
  WaterRippleUniforms ripples;
  WaterRippleUniforms previous_ripples;
};
WaterUniforms find_water_uniforms(const Shader& program);

// Shared sun-shadow lookups for surfaces and illuminated particles.
struct ShadowUniforms {
  int map = kNoLocation;
  int matrices = kNoLocation;
  int strength = kNoLocation;
  int texel = kNoLocation;
  int tiles = kNoLocation;
  int scales = kNoLocation;
  int cascades = kNoLocation;
  int first = kNoLocation;
  int sun_size = kNoLocation;
  int depth_range = kNoLocation;
  int anchor = kNoLocation;
};
ShadowUniforms find_shadow_uniforms(const Shader& program);

// Where a shader that draws objects takes a blade mesh's look (shaders/grass_blades.hpp).
struct BladeUniforms {
  int count = kNoLocation;
  int segments = kNoLocation;
  int shape = kNoLocation;
  int bend = kNoLocation;
  int levels = kNoLocation;
  int tufts = kNoLocation;
  int stems = kNoLocation;
  int tones = kNoLocation;
  int heads = kNoLocation;
  int head_tint = kNoLocation;
  int dry_tint = kNoLocation;
  int columns = kNoLocation;
  int column_count = kNoLocation;
  int cards = kNoLocation;
  int card_looks = kNoLocation;
};
BladeUniforms find_blade_uniforms(const Shader& program);

// Where a shader that draws objects takes an impostor's atlas and sphere (shaders/impostor.hpp).
struct ImpostorUniforms {
  int shape = kNoLocation;
  int center = kNoLocation;
  int surface = kNoLocation;  // the sampler of the pictures' normals and depths
};
ImpostorUniforms find_impostor_uniforms(const Shader& program);

// Where a shader that draws objects takes how it chooses levels of detail (render/level_span.hpp):
// the pass's level scale, and the distances of a level drawn from another's records.
struct LevelUniforms {
  int scale = kNoLocation;
  int range = kNoLocation;
  int size_angle = kNoLocation;   // the smallest a copy is drawn at (copies fade out before it)
  int mesh_sphere = kNoLocation;  // the sphere around the drawn mesh (middle, radius)
};
LevelUniforms find_level_uniforms(const Shader& program);

// Where the ambient occlusion pass takes the sky's views (shaders/lit_sky_occlusion.hpp).
struct SkyViewUniforms {
  int map = kNoLocation;
  int views = kNoLocation;
  int on = kNoLocation;
  int bias = kNoLocation;
  int view_to_world = kNoLocation;
};
SkyViewUniforms find_sky_view_uniforms(const Shader& program);

// Where the lit shader takes its values.
struct LitUniforms {
  ShadowUniforms shadows;
  LevelUniforms levels;
  BladeUniforms blades;
  ImpostorUniforms impostor;
  // Per object and per material.
  int has_normal_map = kNoLocation;
  int normal_scale = kNoLocation;
  int has_surface_map = kNoLocation;
  int occlusion_strength = kNoLocation;
  int base_color_set = kNoLocation;
  int uv_turn = kNoLocation;
  int uv_offset = kNoLocation;
  int uv_sets = kNoLocation;
  int water_ready = kNoLocation;
  int water_absorption = kNoLocation;
  int water_surface = kNoLocation;
  int water_flow = kNoLocation;
  int water_ropes = kNoLocation;
  int water_planes = kNoLocation;
  int water_background = kNoLocation;
  int water_depth = kNoLocation;
  int water_front = kNoLocation;  // the depth of the water's surface (see draw_under_water)
  int below_water = kNoLocation;
  int water_field = kNoLocation;
  int water_field_frame = kNoLocation;
  int wet_zones = kNoLocation;  // per frame: where spray wets the scene (render/wet_zones.hpp)
  int wet_zone_count = kNoLocation;
  int coat_factor = kNoLocation;
  int coat_roughness = kNoLocation;
  int has_coat_factor_map = kNoLocation;
  int has_coat_roughness_map = kNoLocation;
  int has_coat_normal_map = kNoLocation;
  int coat_normal_scale = kNoLocation;
  int specular_f0 = kNoLocation;
  int specular_weight = kNoLocation;
  int has_specular_map = kNoLocation;
  int has_specular_color_map = kNoLocation;
  int metallic = kNoLocation;
  int roughness = kNoLocation;
  int emissive = kNoLocation;
  int has_emissive_map = kNoLocation;
  int alpha_cutoff = kNoLocation;
  int alpha_to_coverage = kNoLocation;
  int alpha_ceiling = kNoLocation;
  int alpha_dithered = kNoLocation;
  int alpha_mixed = kNoLocation;
  int depth_only = kNoLocation;
  int noise_shift = kNoLocation;
  int skinned = kNoLocation;
  int morph_first = kNoLocation;
  int morph_vertices = kNoLocation;
  int wind = kNoLocation;
  int foliage_translucency = kNoLocation;
  int has_translucency_map = kNoLocation;  // on: a channel of the material's mask says where leaves let it through
  int translucency_channel = kNoLocation;  // which (one of its four set to 1)
  int translucency_color = kNoLocation;    // the tint light through a leaf takes
  int foliage_occlusion = kNoLocation;
  int crown_middle = kNoLocation;  // the box round the drawn mesh's leaves (render/crown_shade.hpp)
  int crown_reach = kNoLocation;
  int screen_shade = kNoLocation;
  int screen_shade_amount = kNoLocation;
  int screen_shade_texel = kNoLocation;
  int screen_shade_view = kNoLocation;
  int skin = kNoLocation;
  int skin_scatter = kNoLocation;
  int skin_scatter_color = kNoLocation;
  int has_skin_mask = kNoLocation;
  // Once per frame: whether the ambient occlusion says how much of the sky each surface sees
  // (render/sky_occlusion.hpp).
  int sky_occlusion_on = kNoLocation;
  // While the view model is drawn: its own sun shadow (render/view_model_shadow.hpp).
  int view_model_shadow_map = kNoLocation;
  int view_model_light = kNoLocation;
  int view_model_shadow_on = kNoLocation;
  int view_model_shadow_texel = kNoLocation;
  int view_model_depth_range = kNoLocation;
  // Once per frame: the frame's matrices, lights, shadows, reflections and the sky.
  int frame_texels = kNoLocation;
  int morph_texels = kNoLocation;
  int reflection_map = kNoLocation;
  int reflection_strength = kNoLocation;
  int sun_direction = kNoLocation;
  int sun_color = kNoLocation;
  int ambient = kNoLocation;
  int point_count = kNoLocation;
  int point_positions = kNoLocation;
  int point_colors = kNoLocation;
  int point_ranges = kNoLocation;
  int point_spots = kNoLocation;
  int local_shadow_map = kNoLocation;
  int local_shadow_count = kNoLocation;
  int local_shadows = kNoLocation;
  int fog_color = kNoLocation;
  int fog_density = kNoLocation;
  int fog_height = kNoLocation;
  int fog_falloff = kNoLocation;
  int fog_sun_scatter = kNoLocation;
  int haze_density = kNoLocation;
  int fog_start = kNoLocation;
  int fog_ramp = kNoLocation;
  int time = kNoLocation;
  int sky_top = kNoLocation;
  int sky_horizon = kNoLocation;
  int ground = kNoLocation;
  int sky_irradiance = kNoLocation;
  int sky_reflections = kNoLocation;
  int sky_reflectance = kNoLocation;
};

// Where the lit shader takes what it is told of a terrain's ground layers (see shaders/lit_terrain.hpp).
struct TerrainUniforms {
  int layers = kNoLocation;
  int area = kNoLocation;
  int tiling = kNoLocation;
  int sharpness = kNoLocation;
  int variation = kNoLocation;
  int stochastic = kNoLocation;
  int triplanar = kNoLocation;
  int variation_scale = kNoLocation;
  int colors = kNoLocation;
  int surfaces = kNoLocation;
  int splat = kNoLocation;
  int cover = kNoLocation;
  int cover_range = kNoLocation;
};

// Where the shadow map's depth shader takes its values.
struct DepthUniforms {
  LevelUniforms levels;
  BladeUniforms blades;
  ImpostorUniforms impostor;
  int alpha_cutoff = kNoLocation;
  int base_color_set = kNoLocation;
  int uv_turn = kNoLocation;
  int uv_offset = kNoLocation;
  int view_position = kNoLocation;
  int wind = kNoLocation;
  int time = kNoLocation;
  int skinned = kNoLocation;
  int morph_first = kNoLocation;
  int morph_vertices = kNoLocation;
  int frame_texels = kNoLocation;
  int morph_texels = kNoLocation;
};

// Where the motion pass's shader takes its values (see shaders/motion.hpp): per material, and
// once per frame.
struct MotionUniforms {
  LevelUniforms levels;
  BladeUniforms blades;
  ImpostorUniforms impostor;
  int alpha_cutoff = kNoLocation;
  int alpha_ceiling = kNoLocation;
  int base_color_set = kNoLocation;
  int uv_turn = kNoLocation;
  int uv_offset = kNoLocation;
  int covering = kNoLocation;
  int alpha_dithered = kNoLocation;
  int wind = kNoLocation;
  int skinned = kNoLocation;
  int morph_first = kNoLocation;
  int morph_vertices = kNoLocation;
  int morph_texels = kNoLocation;
  int noise_shift = kNoLocation;
  int view_position = kNoLocation;
  int view_model_depths = kNoLocation;
  int depth_projection = kNoLocation;
  int time = kNoLocation;
  int previous_time = kNoLocation;
  int frame_texels = kNoLocation;
  int previous_texels = kNoLocation;
  int view_projection = kNoLocation;
  int previous_view_projection = kNoLocation;
  int previous_view_position = kNoLocation;
  int still_texels = kNoLocation;
};

// Where the pass that mixes a frame with the ones before takes its values (see shaders/temporal.hpp).
struct TemporalUniforms {
  int history = kNoLocation;
  int motion = kNoLocation;
  int motion_depth = kNoLocation;
  int reprojection = kNoLocation;
  int texel_size = kNoLocation;
  int history_valid = kNoLocation;
  int depth_projection = kNoLocation;
  int current_jitter = kNoLocation;
  int previous_jitter = kNoLocation;
  int input_texel = kNoLocation;
  int upscaling = kNoLocation;
};

// Where the particle shader takes its values: per batch, and once per frame (what soft ones fade
// into, and the light lit ones take).
struct ParticleUniforms {
  ShadowUniforms shadows;
  int sun_direction = kNoLocation;
  int boost = kNoLocation;
  int textured = kNoLocation;
  int additive = kNoLocation;
  int scene_depth = kNoLocation;
  int water_front = kNoLocation;  // the water's surface while what is under it is drawn
  int below_water = kNoLocation;
  int near_plane = kNoLocation;
  int far_plane = kNoLocation;
  int sun_color = kNoLocation;
  int ambient = kNoLocation;
  int sky_top = kNoLocation;
  int sky_horizon = kNoLocation;
  int ground = kNoLocation;
  int point_count = kNoLocation;
  int point_positions = kNoLocation;
  int point_colors = kNoLocation;
  int point_ranges = kNoLocation;
  int point_spots = kNoLocation;
  int local_shadow_map = kNoLocation;  // the shadows of point and spot lights (local_shadows.hpp)
  int local_shadow_count = kNoLocation;
  int local_shadows = kNoLocation;
  int look = kNoLocation;  // the vertex attribute of how soft and how lit a particle is
};

// A shader written for desktop OpenGL, compiled for this graphics card. `vertex` is null for a
// full-screen pass: raylib's default vertex shader does. Throws std::runtime_error, saying
// `name`, when it does not compile.
// Its tables (shaders/shader_tables.hpp) are set before it is handed back.
Shader compile_shader(const char* vertex, const char* fragment, const char* name);
// Sets the tables a program declares as uniforms (desktop OpenGL) to their numbers; one that holds
// none, or holds them as constants (OpenGL ES), is left as it is. For a program compiled by hand.
void send_shader_tables(const Shader& program);

// The lit one also tells raylib where the uniforms it sets by itself are (its texture maps).
LitUniforms find_lit_uniforms(Shader& lit);
TerrainUniforms find_terrain_uniforms(const Shader& lit);
DepthUniforms find_depth_uniforms(const Shader& depth);
MotionUniforms find_motion_uniforms(const Shader& motion);
TemporalUniforms find_temporal_uniforms(const Shader& temporal);
ParticleUniforms find_particle_uniforms(const Shader& particles);
// Where a shader takes the number of each copy's record (see instance_records.hpp).
int find_instance_slot(const Shader& program);

// Whether a shader has the uniform raylib keeps at `place` (one of its SHADER_LOC_ names).
inline bool takes(const Shader& shader, int place) { return shader.locs[place] != kNoLocation; }

// Sets one uniform of a shader, by location. (A shader without that uniform is left alone.)
inline void send(const Shader& shader, int location, float value) {
  SetShaderValue(shader, location, &value, SHADER_UNIFORM_FLOAT);
}
inline void send(const Shader& shader, int location, int value) {
  SetShaderValue(shader, location, &value, SHADER_UNIFORM_INT);
}
inline void send(const Shader& shader, int location, Vector2 value) {
  SetShaderValue(shader, location, &value, SHADER_UNIFORM_VEC2);
}
inline void send(const Shader& shader, int location, Vector3 value) {
  SetShaderValue(shader, location, &value, SHADER_UNIFORM_VEC3);
}
inline void send(const Shader& shader, int location, Vector4 value) {
  SetShaderValue(shader, location, &value, SHADER_UNIFORM_VEC4);
}
// The same, by name: for uniforms set too seldom to be worth remembering their location.
template <typename Value>
void send(const Shader& shader, const char* name, Value value) {
  send(shader, GetShaderLocation(shader, name), value);
}

}  // namespace redgem::render_detail
