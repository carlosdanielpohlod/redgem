// Water draws after opaque surfaces, sampling a separate copy of their linear light and depth.
#include "render/renderer_impl.hpp"

#include <algorithm>
#include <cstdint>
#include <vector>

#include "render/half_float.hpp"
#include "scene/flowing_water.hpp"
#include "scene/river_field.hpp"
#include "scene/water_geometry.hpp"
#include "scene/water_waves.hpp"

namespace redgem {
namespace {
using namespace render_detail;
// These slots belong to the motion and particle programs in other passes; lit has them free.
constexpr int kWaterDepthSlot = 14;
constexpr int kWaterBackgroundSlot = 15;
// A river's field (scene/river_field.hpp): past every slot the frame and materials take.
constexpr int kWaterFieldSlot = 30;
constexpr int kWaterFieldUnits = kWaterFieldSlot + 1;
constexpr int kFieldFormat = PIXELFORMAT_UNCOMPRESSED_R16G16B16A16;  // half floats: filtered everywhere
constexpr int kFieldLevels = 1;
// A field's velocities go to the card from -kMostFlowSpeed to kMostFlowSpeed as 0 to 1 (half floats
// hold nothing below 0).
constexpr float kFieldVelocitySpan = 2.0f * kMostFlowSpeed;

bool motion_pass(render_math::AlphaPass pass) {
  return pass == render_math::AlphaPass::Motion || pass == render_math::AlphaPass::Cover;
}

// Flowing water does not heave: its waves are only its ripples' normals (see flow_of).
Vector3 heave_of(const WaterDesc& water) { return Vector3{water_heave_limit(water), water.wavelength, water.speed}; }

// What the lit shader's water reads of how it flows: its kind (WaterFlow's order), its ripples'
// height and length, and a falling sheet's aeration.
Vector4 flow_of(const WaterDesc& water) {
  return Vector4{static_cast<float>(water.flow), water.wave_height, water.wavelength, water.aeration};
}

// A falling sheet's ropes as the lit shader takes them: how many times as many of them a meter across
// and along as usual, and how irregular they are.
Vector3 ropes_of(const WaterDesc& water) {
  const SheetRopes& ropes = water.ropes;
  const float spacing = std::max(ropes.spacing, kLeastRopeSpacing);
  const float length = std::max(ropes.length, kLeastRopeLength);
  return Vector3{kSheetRopeSpacing / spacing, kSheetRopeLength / length, ropes.irregularity};
}

// A zone as the lit shader takes it: its box's middle and its reach, then its half size.
void pack_wet_zone(const render_math::WetZone& zone, Vector4* out) {
  const Vec3 middle = zone.box.center();
  const Vec3 half = zone.box.half_extents();
  out[0] = Vector4{middle.x, middle.y, middle.z, zone.reach};
  out[1] = Vector4{half.x, half.y, half.z, 0.0f};
}

// A field's texels as the card takes them: velocities as 0 to 1, foam, churn.
std::vector<std::uint16_t> field_halfs(const FlowField& field) {
  std::vector<std::uint16_t> halfs;
  halfs.reserve(field.texels.size() * render_math::kHalfsPerTexel);
  for (const FlowFieldTexel& texel : field.texels) {
    halfs.insert(halfs.end(), {render_math::to_half(texel.across / kFieldVelocitySpan + kHalf),
                               render_math::to_half(texel.along / kFieldVelocitySpan + kHalf),
                               render_math::to_half(texel.foam), render_math::to_half(texel.churn)});
  }
  return halfs;
}

// Where a field lies in its river's meters, as the lit shader takes it: the first texel's corner
// (across, along) and the field's size (meters across and along) over 1; all 0 for none.
Vector4 field_frame(const FlowField* field) {
  if (field == nullptr || field->texels.empty()) return Vector4{0.0f, 0.0f, 0.0f, 0.0f};
  const float wide = field->texel * static_cast<float>(field->columns);
  const float long_ = field->step * static_cast<float>(field->rows);
  return Vector4{field->across_start, -field->step * kHalf, 1.0f / wide, 1.0f / long_};
}

template <typename T>
T for_pass(render_math::AlphaPass pass, const T& lit, const T& motion, const T& depth) {
  if (pass == render_math::AlphaPass::Shadow) return depth;
  return motion_pass(pass) ? motion : lit;
}
}  // namespace

void Renderer::Impl::capture_water_background() {
  rlDrawRenderBatchActive();
  const int width = hdr.texture.width;
  const int height = hdr.texture.height;
  copy_buffer(drawing_framebuffer(), water_background.id, width, height, Buffer::Color);
  copy_buffer(drawing_framebuffer(), water_background.id, width, height, Buffer::Depth);
  rlEnableFramebuffer(drawing_framebuffer());
  bind_for_the_frame(shader, lit_uniforms.water_depth, kWaterDepthSlot, water_background.depth.id);
  bind_for_the_frame(shader, lit_uniforms.water_background, kWaterBackgroundSlot, water_background.texture.id);
  send(shader, lit_uniforms.water_ready, render_math::kOn);
  send(shader, lit_uniforms.water_planes,
       Vector2{static_cast<float>(rlGetCullDistanceNear()), static_cast<float>(rlGetCullDistanceFar())});
}

void Renderer::Impl::send_water(const WaterDesc& water, render_math::AlphaPass pass) {
  const Shader& program = for_pass(pass, shader, motion_shader, caster().shader);
  const WaterUniforms& uniforms = for_pass(pass, lit_water, motion_water, caster().water);
  send(program, uniforms.enabled, water.enabled ? render_math::kOn : render_math::kOff);
  send(program, uniforms.waves, heave_of(water));
  send(program, uniforms.clock, Vector2{water_now(), temporal.previous_water_time});
  if (program.id != shader.id) return;
  send(shader, lit_uniforms.water_flow, flow_of(water));
  send(shader, lit_uniforms.water_ropes, ropes_of(water));
  send(shader, lit_uniforms.water_absorption, render_math::to_raylib(water.absorption));
  send(shader, lit_uniforms.water_surface, Vector2{water.foam_width, water.refraction});
  send_water_field(water.field);
}

unsigned int Renderer::Impl::water_field_texture(const std::shared_ptr<const FlowField>& field) {
  const auto known = water_fields.find(field.get());
  if (known != water_fields.end()) return known->second;
  const std::vector<std::uint16_t> halfs = field_halfs(*field);
  const unsigned int id = rlLoadTexture(halfs.data(), field->columns, field->rows, kFieldFormat, kFieldLevels);
  water_fields.emplace(field.get(), id);
  water_field_owners.push_back(field);  // (so no other field comes to have its address)
  if (id == 0) return id;               // (the card took none: the river runs evenly along, as with no field)
  rlTextureParameters(id, RL_TEXTURE_MIN_FILTER, RL_TEXTURE_FILTER_LINEAR);
  rlTextureParameters(id, RL_TEXTURE_MAG_FILTER, RL_TEXTURE_FILTER_LINEAR);
  rlTextureParameters(id, RL_TEXTURE_WRAP_S, RL_TEXTURE_WRAP_CLAMP);
  rlTextureParameters(id, RL_TEXTURE_WRAP_T, RL_TEXTURE_WRAP_CLAMP);
  return id;
}

// A river's field to the lit shader, or none (water with no field, or a card short of texture units).
// (A field the card would not take as a texture is none too.)
void Renderer::Impl::send_water_field(const std::shared_ptr<const FlowField>& field) {
  const bool usable = field != nullptr && !field->texels.empty() && render_detail::has_texture_units(kWaterFieldUnits);
  const unsigned int texture = usable ? water_field_texture(field) : 0;
  send(shader, lit_uniforms.water_field_frame, field_frame(texture != 0 ? field.get() : nullptr));
  if (texture != 0) bind_for_the_frame(shader, lit_uniforms.water_field, kWaterFieldSlot, texture);
}

void Renderer::Impl::release_water_fields() {
  for (const auto& [field, id] : water_fields) rlUnloadTexture(id);
  water_fields.clear();
  water_field_owners.clear();
}

float Renderer::Impl::mesh_wave_height(int mesh) const {
  if (!lit_features.water) return 0.0f;
  float height = 0.0f;
  for (const GpuPrimitive& part : meshes[static_cast<std::size_t>(mesh)]) {
    const WaterDesc& water = factors_of(part.material).water;
    if (water.enabled) height = std::max(height, water.wave_height);
  }
  return height;
}

float Renderer::Impl::mesh_wet_reach(int mesh) const {
  float reach = 0.0f;
  for (const GpuPrimitive& part : meshes[static_cast<std::size_t>(mesh)]) {
    const WaterDesc& water = factors_of(part.material).water;
    if (water.enabled) reach = std::max(reach, water.wet);
  }
  return reach;
}

std::vector<render_math::WetZone> Renderer::Impl::wet_zones_of_frame() const {
  std::vector<render_math::WetZone> zones;
  for (std::size_t slot = 0; slot < sights.size(); ++slot) {
    const int mesh = sights[slot].mesh;
    if (mesh == kNoIndex || !mesh_spray[static_cast<std::size_t>(mesh)].valid) continue;  // (most: quickly)
    const float reach = mesh_wet_reach(mesh);
    if (reach > 0.0f)
      zones.push_back({water_world_bounds(mesh_spray[static_cast<std::size_t>(mesh)], worlds[slot]), reach});
  }
  return zones;
}

void Renderer::Impl::send_wet_zones(Vec3 eye) {
  if (!lit_features.water) return;
  const std::vector<render_math::WetZone> zones = render_math::nearest_wet_zones(wet_zones_of_frame(), eye);
  std::array<Vector4, render_math::kMaxWetZones * render_math::kWetZoneVectors> packed{};
  for (std::size_t i = 0; i < zones.size(); ++i) pack_wet_zone(zones[i], &packed[i * render_math::kWetZoneVectors]);
  SetShaderValueV(shader, lit_uniforms.wet_zones, packed.data(), SHADER_UNIFORM_VEC4, static_cast<int>(packed.size()));
  send(shader, lit_uniforms.wet_zone_count, static_cast<int>(zones.size()));
}
}  // namespace redgem
