// Drawing the scene's objects: what the view can see of them, every copy of a mesh in one call per
// part, and their materials. (Where each one is, its look and its bones were worked out for the
// frame: see renderer_frame_texels.)

#include "render/renderer_impl.hpp"
#include "scene/blade_levels.hpp"

#include <raymath.h>

#include <algorithm>
#include <array>

#include "render/culling.hpp"
#include "render/material_specular.hpp"
#include "render/terrain_textures.hpp"

namespace redgem {
namespace {

using namespace render_detail;
using render_math::kOff;

// A projection whose last element is above this keeps sizes: the sun's (shaders/impostor.hpp's ORTHOGRAPHIC).
constexpr float kOrthographicCorner = 0.5f;
using render_math::kOn;
using render_math::to_raylib;

constexpr std::size_t kVec4 = 4;
constexpr std::size_t kVec2 = 2;

// A switch of the lit shader: on for a material that has that texture.
float on_with(int image) { return image != kNoIndex ? kOn : kOff; }
// On for a specular map the material has, when the card has the high units they are bound to.
float specular_map_on(int image) {
  return has_texture_units(render_detail::kSpecularColorUnit + 1) ? on_with(image) : kOff;
}
// Whether the card has the unit a material's mask is bound to.
bool has_mask_unit() { return has_texture_units(render_detail::kMaskUnit + 1); }
// On for a skin mask the material has, when the card has the unit it is bound to.
float skin_mask_on(int image) { return has_mask_unit() ? on_with(image) : kOff; }
// On for a foliage material's translucency map, when the card has the unit it is bound to.
float translucency_map_on(const MaterialDesc& factors) {
  return has_mask_unit() && render_math::translucency_mapped(factors) ? kOn : kOff;
}
// The channel of the mask a translucency map says it in: that one of the four at 1.
Vector4 translucency_channel(int channel) {
  Vector4 picked{kOff, kOff, kOff, kOff};
  const std::array<float*, kVec4> channels{&picked.x, &picked.y, &picked.z, &picked.w};
  *channels[static_cast<std::size_t>(std::clamp(channel, 0, static_cast<int>(kVec4) - 1))] = kOn;
  return picked;
}

// Whether a view of the world draws an object over `drawn` (its own span, or its impostor's): one
// the frame has a record of, not the view model's (drawn apart), that casts a shadow when the pass
// is the shadow map's (and is among the casters a kept cascade's pass draws), in the view, big
// enough in it, and at the distance its level of detail is for.
bool seen_over(const ObjectSight& sight, const render_math::LevelSpan& drawn, const render_math::View& view,
               bool depth_pass) {
  const bool in_pass = sight.drawn && !sight.view_model && casts_into(sight.cast_shadow, depth_pass) &&
                       render_math::draws_caster(view, sight.moving);
  const render_math::LevelSpan span = judged_span(sight, drawn, view.level_scale);
  return in_pass && render_math::sighted(view, sight.sight, span.from, span.to);
}
bool seen(const ObjectSight& sight, const render_math::View& view, bool depth_pass) {
  return seen_over(sight, sight.span, view, depth_pass);
}

// Whether a view draws the object in `slot` (see `seen`, and in its share of the casters) and its
// winding is the one asked for.
bool seen_wound(const ObjectSight& sight, std::size_t slot, const render_math::View& view, bool depth_pass,
                bool mirrored) {
  return sight.mirrored == mirrored && render_math::in_share(view, slot) && seen(sight, view, depth_pass);
}

// Whether the picture's samples smooth a material's cut-out edges (alpha to coverage): one cut out
// by a cutoff, not a dithered one or one mixed with what is behind it.
bool smooths_edges(const render_math::AlphaTest& test) {
  return test.cutoff > render_math::kNoCutoff && !test.dithered && !test.mixed;
}

// Whether a pass draws for temporal anti-aliasing: into the motion target, with the motion shader.
bool omits_water(const MaterialDesc& material, render_math::AlphaPass pass) {
  return material.water.enabled && pass != render_math::AlphaPass::SeeThrough && pass != render_math::AlphaPass::Cover;
}

bool for_temporal(render_math::AlphaPass pass) {
  return pass == render_math::AlphaPass::Motion || pass == render_math::AlphaPass::Cover;
}

}  // namespace

// --- Materials --------------------------------------------------------------------------------

const MaterialDesc& Renderer::Impl::factors_of(int material) const {
  const bool known = is_index_of(material, material_factors.size());
  return known ? material_factors[static_cast<std::size_t>(material)] : fallback_factors;
}

bool Renderer::Impl::apply_material(int index, render_math::AlphaPass pass) {
  return apply_factors(factors_of(index), pass);
}

bool Renderer::Impl::apply_factors(const MaterialDesc& factors, render_math::AlphaPass pass) {
  send_water(factors.water, pass);
  send_uv_sets(factors, pass);
  const render_math::AlphaTest test = render_math::alpha_test(factors, wind, pass);
  if (pass == render_math::AlphaPass::Shadow) {
    send(caster().shader, caster().uniforms.alpha_cutoff, test.cutoff);
    send(caster().shader, caster().uniforms.wind, test.sway);
  } else if (for_temporal(pass)) {
    send_motion_alpha(test, pass == render_math::AlphaPass::Cover);
  } else {
    send_lit_material(factors, test);
  }
  return test.two_sided;
}

void Renderer::Impl::send_lit_material(const MaterialDesc& factors, const render_math::AlphaTest& test) {
  send_surface(factors);
  cover_edges(smooths_edges(test));
  send_alpha(test);
  follow_drawn_depth(factors, test);
}

// What of a material is drawn in the lit pass, and how it sways.
void Renderer::Impl::send_alpha(const render_math::AlphaTest& test) {
  send(shader, lit_uniforms.alpha_cutoff, test.cutoff);
  send(shader, lit_uniforms.alpha_ceiling, test.ceiling);
  send(shader, lit_uniforms.alpha_dithered, test.dithered ? kOn : kOff);
  send(shader, lit_uniforms.alpha_mixed, test.mixed ? kOn : kOff);
  send(shader, lit_uniforms.wind, test.sway);
}

// Which UV set each texture slot reads: the base color's in every pass (it cuts the alpha), the
// others' in the lit one.
void Renderer::Impl::send_uv_sets(const MaterialDesc& factors, render_math::AlphaPass pass) {
  const auto base = static_cast<float>(factors.uv_sets.base_color);
  if (pass == render_math::AlphaPass::Shadow) {
    const DepthUniforms& uniforms = caster().uniforms;
    send_base_uv(caster().shader, {uniforms.base_color_set, uniforms.uv_turn, uniforms.uv_offset}, base,
                 factors.uv_transform);
  } else if (for_temporal(pass)) {
    send_base_uv(motion_shader, {motion_uniforms.base_color_set, motion_uniforms.uv_turn, motion_uniforms.uv_offset},
                 base, factors.uv_transform);
  } else {
    send_base_uv(shader, {lit_uniforms.base_color_set, lit_uniforms.uv_turn, lit_uniforms.uv_offset}, base,
                 factors.uv_transform);
    send(shader, lit_uniforms.uv_sets, render_math::uv_sets_vector(factors.uv_sets));
  }
}

// The UV set the base color reads, and how the material moves it.
void Renderer::Impl::send_base_uv(const Shader& program, const BaseUvUniforms& at, float base,
                                  const UvTransform& transform) const {
  send(program, at.set, base);
  send(program, at.turn, render_math::uv_turn_vector(transform));
  send(program, at.offset, Vector2{transform.offset_u, transform.offset_v});
}

// What of a material the motion pass leaves out, and how it sways: as the lit pass.
void Renderer::Impl::send_motion_alpha(const render_math::AlphaTest& test, bool covering) {
  send(motion_shader, motion_uniforms.covering, covering ? kOn : kOff);
  send(motion_shader, motion_uniforms.alpha_ceiling, test.ceiling);
  send(motion_shader, motion_uniforms.alpha_cutoff, test.cutoff);
  send(motion_shader, motion_uniforms.alpha_dithered, test.dithered ? kOn : kOff);
  send(motion_shader, motion_uniforms.wind, test.sway);
}

// How a material's surface answers light.
void Renderer::Impl::send_surface(const MaterialDesc& factors) {
  send_clearcoat(factors.clearcoat);
  const bool has_occlusion_map = factors.occlusion_image != kNoIndex;
  send(shader, lit_uniforms.has_normal_map, on_with(factors.normal_image));
  send(shader, lit_uniforms.normal_scale, factors.normal_scale);
  send(shader, lit_uniforms.has_surface_map, on_with(factors.metallic_roughness_image));
  send(shader, lit_uniforms.occlusion_strength, has_occlusion_map ? factors.occlusion_strength : kOff);
  send(shader, lit_uniforms.metallic, factors.metallic);
  send(shader, lit_uniforms.roughness, factors.roughness);
  send(shader, lit_uniforms.emissive, to_raylib(factors.emissive));
  send(shader, lit_uniforms.has_emissive_map, on_with(factors.emissive_image));
  send_foliage(factors);
  send_skin(factors);
  send_specular(factors.specular);
}

// How much light its leaves let through, and where, and how much their crown darkens them (lit_foliage.hpp).
void Renderer::Impl::send_foliage(const MaterialDesc& factors) {
  send(shader, lit_uniforms.foliage_translucency, render_math::translucency_of(factors, foliage_translucency));
  send(shader, lit_uniforms.has_translucency_map, translucency_map_on(factors));
  send(shader, lit_uniforms.translucency_channel, translucency_channel(factors.translucency_channel));
  send(shader, lit_uniforms.translucency_color, to_raylib(factors.translucency_color));
  send(shader, lit_uniforms.foliage_occlusion, render_math::crown_strength_of(factors, foliage_occlusion));
}

// Whether, where and how it is lit as skin (lit_skin.hpp).
void Renderer::Impl::send_skin(const MaterialDesc& factors) {
  send(shader, lit_uniforms.skin, factors.skin ? kOn : kOff);
  send(shader, lit_uniforms.skin_scatter, factors.scatter);
  send(shader, lit_uniforms.skin_scatter_color, to_raylib(factors.scatter_color));
  send(shader, lit_uniforms.has_skin_mask, skin_mask_on(factors.skin_mask_image));
}

// How strongly, and in what color, its dielectric part reflects (render/material_specular.hpp).
void Renderer::Impl::send_specular(const SpecularDesc& specular) {
  send(shader, lit_uniforms.specular_f0, to_raylib(render_math::dielectric_f0(specular)));
  send(shader, lit_uniforms.specular_weight, render_math::specular_weight(specular));
  send(shader, lit_uniforms.has_specular_map, specular_map_on(specular.factor_image));
  send(shader, lit_uniforms.has_specular_color_map, specular_map_on(specular.color_image));
}

void Renderer::Impl::send_clearcoat(const ClearcoatDesc& coat) {
  send(shader, lit_uniforms.coat_factor, coat.factor);
  send(shader, lit_uniforms.coat_roughness, coat.roughness);
  send(shader, lit_uniforms.has_coat_factor_map, on_with(coat.factor_image));
  send(shader, lit_uniforms.has_coat_roughness_map, on_with(coat.roughness_image));
  send(shader, lit_uniforms.has_coat_normal_map, on_with(coat.normal_image));
  send(shader, lit_uniforms.coat_normal_scale, coat.normal_scale);
}

// With several samples a pixel, a cut-out material's edges are smoothed by them (alpha to
// coverage): its alpha then says how much of a pixel it covers, and does not blend.
void Renderer::Impl::cover_edges(bool cut_out) {
  const bool on = covering && cut_out;
  send(shader, lit_uniforms.alpha_to_coverage, on ? kOn : kOff);
  if (!covering) return;
  // (On their drawn depth, its samples are the ones its alpha covered.)
  set_alpha_to_coverage(on && depth_stage != render_math::DepthStage::OnDrawnDepth);
  if (on || writing_motion) {
    rlDisableColorBlend();
  } else {
    rlEnableColorBlend();
  }
}

// Consecutive parts often share a material: its textures and uniforms are then already set.
void Renderer::Impl::use_material(int material, ObjectPass& pass) {
  if (material == pass.last_material) return;
  pass.last_two_sided = apply_material(material, pass.alpha);
  bind_material(pass.meshes, material == kNoIndex ? fallback_material : materials[static_cast<std::size_t>(material)]);
  pass.last_material = material;
}

// --- Objects ----------------------------------------------------------------------------------

render_math::View Renderer::Impl::objects_view_of(bool depth_pass, Vec3 viewer, float detail_angle, float level_bias,
                                                  float copy_angle) const {
  render_math::View view = view_of(depth_pass, viewer, detail_angle);
  view.copy_min_angle = copy_angle;
  view.level_scale = level_bias;
  view.blades = blades_drawn;
  view.sway = render_math::kSwayPerWind * wind;
  if (depth_pass) view.reach = shadow_reach;
  return view;
}

std::size_t Renderer::Impl::draw_objects(bool depth_pass, Vec3 viewer, float detail_angle, float level_bias,
                                         float copy_angle) {
  const render_math::View view = objects_view_of(depth_pass, viewer, detail_angle, level_bias, copy_angle);
  send_level_scale(depth_pass, level_bias);
  gather_copies(view, depth_pass);
  objects_view = view;
  const std::size_t first = append_slots(slots, batches.slots());
  pictures_apart = depth_pass && sun_view();
  ObjectPass objects = object_pass(depth_pass, view);
  draw_sized(first, objects, depth_pass);
  finish_lit_pass(objects);
  if (covering) cover_edges(false);
  end_mesh_pass();
  if (pictures_apart) cast_pictures(first, view);
  return first;
}

// A lit pass fades the copies that shrink toward the smallest it draws (see send_size_angle); the
// shadows' do not.
void Renderer::Impl::draw_sized(std::size_t first, ObjectPass& objects, bool depth_pass) {
  if (depth_pass) return draw_staged(first, objects, false);
  size_angle_drawn = objects.view.min_angle;
  send_size_angle(shader, size_angle_drawn);
  draw_staged(first, objects, depth_first);
  send_size_angle(shader, kNoSizeFade);
}

render_math::View Renderer::Impl::view_of(bool depth_pass, Vec3 viewer, float detail_angle) const {
  const Matrix view_projection = MatrixMultiply(rlGetMatrixModelview(), rlGetMatrixProjection());
  return {frustum_from_matrix(MatrixToFloatV(view_projection).v),
          viewer,
          render_math::smallest_angle_drawn(detail_angle, depth_pass),
          shadow_nearer,
          depth_pass ? shadow_nearer_count : 0,
          depth_pass ? shadow_casters : render_math::Casters::All,
          depth_pass ? shadow_share : render_math::CasterShare{}};
}

void Renderer::Impl::draw_batches(std::size_t first, ObjectPass& pass) {
  for (const render_math::InstanceBatch& batch : batches.batches()) {
    if (!cast_by_other_program(batch, pass)) draw_batch(batch, first, pass);
  }
  use_level_range(render_math::kOwnRange, pass);  // (what draws after the pass reads its records')
}

bool Renderer::Impl::cast_by_other_program(const render_math::InstanceBatch& batch, const ObjectPass& pass) const {
  if (pass.alpha != render_math::AlphaPass::Shadow || !pictures_apart) return false;
  return render_math::is_impostor_mesh(batch.mesh) != casting_pictures;
}

bool Renderer::Impl::sun_view() const { return rlGetMatrixProjection().m15 > kOrthographicCorner; }

void Renderer::Impl::cast_pictures(std::size_t first, const render_math::View& view) {
  const auto& drawn = batches.batches();
  const bool any = std::any_of(drawn.begin(), drawn.end(), [](const render_math::InstanceBatch& batch) {
    return render_math::is_impostor_mesh(batch.mesh);
  });
  if (any) {
    casting_pictures = true;
    ObjectPass pictures = object_pass(true, view);
    draw_batches(first, pictures);
    face_forward(pictures);
    end_mesh_pass();
    casting_pictures = false;
  }
  pictures_apart = false;
}

void Renderer::Impl::draw_staged(std::size_t first, ObjectPass& pass, bool depth_stages) {
  if (depth_stages) draw_depth_first(first, pass);
  draw_batches(first, pass);
  if (depth_stages) enter_depth_stage(render_math::DepthStage::Whole);
}

void Renderer::Impl::draw_depth_first(std::size_t first, ObjectPass& pass) {
  enter_depth_stage(render_math::DepthStage::DepthOnly);
  draw_batches(first, pass);
  enter_depth_stage(render_math::DepthStage::OnDrawnDepth);
  pass.last_material = kNoMaterialYet;  // sent again, for how the next stage draws each
  pass.last_terrain = kNoTerrainYet;
}

void Renderer::Impl::enter_depth_stage(render_math::DepthStage stage) {
  depth_stage = stage;
  const bool depth_only = stage == render_math::DepthStage::DepthOnly;
  set_color_writes(!depth_only);
  // Where things moved from is written with their colors, not before.
  if (writing_motion) send(shader, lit_writes_motion, depth_only ? kOff : kOn);
  send(shader, lit_uniforms.depth_only, depth_only ? kOn : kOff);
  if (stage == render_math::DepthStage::Whole) set_on_drawn_depth(false);
}

void Renderer::Impl::follow_drawn_depth(const MaterialDesc& factors, const render_math::AlphaTest& test) {
  if (depth_stage != render_math::DepthStage::OnDrawnDepth) return;
  set_on_drawn_depth(render_math::depth_drawn_first(factors, test));
}

bool Renderer::Impl::waits_for_shading(const MaterialDesc& factors, const ObjectPass& pass) const {
  if (depth_stage != render_math::DepthStage::DepthOnly) return false;
  return !render_math::depth_drawn_first(factors, render_math::alpha_test(factors, wind, pass.alpha));
}

Renderer::Impl::ObjectPass Renderer::Impl::object_pass(bool depth_pass, const render_math::View& view) {
  return ObjectPass{
      begin_mesh_pass(depth_pass ? caster().shader : shader, depth_pass ? caster().instance_slot : lit_instance_slot),
      depth_pass ? caster().uniforms.skinned : lit_uniforms.skinned,
      depth_pass ? depth_morph_locations() : lit_morph_locations(),
      depth_pass ? render_math::AlphaPass::Shadow : render_math::AlphaPass::Opaque, view};
}

void Renderer::Impl::gather_copies(const render_math::View& view, bool depth_pass) {
  batches.start();
  // The unmirrored objects first, then the mirrored ones (each in the order they come): copies of
  // a mesh mirrored every other one still make two batches, and the winding turns once a pass.
  gather_wound(view, depth_pass, false);
  gather_wound(view, depth_pass, true);
  gather_impostors(view, depth_pass);
  gather_scattered(view, depth_pass);
}

// (Over the distances of their impostors, and in their share of the casters, as their meshes are.)
void Renderer::Impl::gather_impostors(const render_math::View& view, bool depth_pass) {
  for (const ImpostorSight& far : impostor_sights) {
    const bool drawn = render_math::in_share(view, far.slot) && seen_over(sights[far.slot], far.span, view, depth_pass);
    if (drawn) batches.add_scattered(far.mesh, scattered_records + far.slot, far.range);
  }
}

void Renderer::Impl::gather_wound(const render_math::View& view, bool depth_pass, bool mirrored) {
  for (std::size_t slot = 0; slot < sights.size(); ++slot) {
    const ObjectSight& sight = sights[slot];
    if (seen_wound(sight, slot, view, depth_pass, mirrored))
      batches.add(sight.mesh, scattered_records + slot, mirrored);
  }
}

void Renderer::Impl::draw_batch(const render_math::InstanceBatch& batch, std::size_t first, ObjectPass& pass) {
  const InstanceRun run{slots.id, first + batch.first, batch.count};
  face_by_winding(batch.mirrored, pass);
  use_level_range(batch.range, pass);
  use_mesh_shape(batch.mesh, pass);
  for (const GpuPrimitive& primitive : parts_of(batch.mesh)) {
    const MaterialDesc& factors = part_factors(primitive);
    if (omits_water(factors, pass.alpha) || waits_for_shading(factors, pass)) continue;  // (before judging its pieces)
    const InstanceRun seen = piece_run(primitive, batch, run, pass);
    if (seen.count > 0) draw_primitive(primitive, seen, pass);
  }
}

InstanceRun Renderer::Impl::piece_run(const GpuPrimitive& part, const render_math::InstanceBatch& batch,
                                      const InstanceRun& run, const ObjectPass& pass) {
  if (!part.judged_alone || part.blades != kNoIndex) return run;  // (a blade field lays its own vertices)
  render_math::copies_seeing_piece(texels, {&batches.slots(), batch.first, batch.count}, part.sphere, pass.view,
                                   seen_pieces);
  if (seen_pieces.size() == batch.count) return run;
  if (seen_pieces.empty()) return InstanceRun{run.buffer, run.first, 0};
  // (Drawn at once: a piece's copies after another's in the buffer, which may move as it grows,
  // so its id is read once they are in.)
  const std::size_t first = append_slots(piece_slots, seen_pieces);
  return InstanceRun{piece_slots.id, first, seen_pieces.size()};
}

void Renderer::Impl::face_by_winding(bool mirrored, ObjectPass& pass) {
  if (pass.mirrored == mirrored) return;
  set_clockwise_front_faces(mirrored);
  pass.mirrored = mirrored;
}

void Renderer::Impl::draw_primitive(const GpuPrimitive& primitive, const InstanceRun& run, ObjectPass& pass) {
  const MaterialDesc& factors = part_factors(primitive);
  if (omits_water(factors, pass.alpha) || waits_for_shading(factors, pass)) return;
  if (primitive.impostor != kNoIndex) return draw_impostor_part(primitive, run, pass);
  use_material(primitive.material, pass);
  use_terrain(primitive.terrain, pass);
  const bool two_sided = pass.last_two_sided;
  if (two_sided) rlDisableBackfaceCulling();
  send_part(primitive, pass);
  draw_instances(pass.meshes, primitive.mesh, run);
  if (two_sided) rlEnableBackfaceCulling();
}

void Renderer::Impl::send_part(const GpuPrimitive& primitive, const ObjectPass& pass) const {
  // Per part: a skinned object may still have parts without bone weights, which stay rigid. (So
  // does a copy whose skeleton could not be posed: it has no first bone.)
  const float skinning = primitive.skinned ? kOn : kOff;
  rlSetUniform(pass.skinned_location, &skinning, SHADER_UNIFORM_FLOAT, 1);
  // A part's shape keys: where their deltas start, and how many vertices each key moves.
  const auto vertices = static_cast<float>(primitive.mesh.vertexCount);
  rlSetUniform(pass.morph.first, &primitive.morph_first, SHADER_UNIFORM_FLOAT, 1);
  rlSetUniform(pass.morph.vertices, &vertices, SHADER_UNIFORM_FLOAT, 1);
  send_blades(primitive, pass.morph.blades);
}

// A blade mesh's shape, bend and levels (see shaders/grass_blades.hpp).
void Renderer::Impl::send_blade_look(const BladeLook& look, const BladeUniforms& uniforms, float reach) {
  const auto segments = static_cast<float>(look.segments);
  const std::array<float, kVec4> shape{look.radius, look.shortest, look.longest, look.width};
  const std::array<float, kVec4> bend{look.tilt, look.curl, look.root_shade, look.widen};
  const ThinSpan span = thin_span(look, reach);
  const float to = look.thins_to_switch ? -span.to : span.to;  // (negative: a switch, as passes judge them)
  const std::array<float, kVec4> levels{span.from, to, look.kept, static_cast<float>(look.next_segments)};
  rlSetUniform(uniforms.segments, &segments, SHADER_UNIFORM_FLOAT, 1);
  rlSetUniform(uniforms.shape, shape.data(), SHADER_UNIFORM_VEC4, 1);
  rlSetUniform(uniforms.bend, bend.data(), SHADER_UNIFORM_VEC4, 1);
  rlSetUniform(uniforms.levels, levels.data(), SHADER_UNIFORM_VEC4, 1);
  send_blade_kinds(look, uniforms);
  send_blade_cards(look.cards, uniforms);
}

// A blade mesh's tufts, seed stems, their heads and tones (see shaders/grass_blades.hpp).
void Renderer::Impl::send_blade_kinds(const BladeLook& look, const BladeUniforms& uniforms) {
  const std::array<float, kVec4> tufts{static_cast<float>(look.tufts), look.tuft_radius, look.fan, look.tuft_heights};
  const std::array<float, kVec4> stems{look.stems, look.head, look.head_width, look.stem_length};
  const std::array<float, kVec4> tones{look.dry, look.heart, look.brightness, look.dry_tips};
  rlSetUniform(uniforms.tufts, tufts.data(), SHADER_UNIFORM_VEC4, 1);
  rlSetUniform(uniforms.stems, stems.data(), SHADER_UNIFORM_VEC4, 1);
  rlSetUniform(uniforms.tones, tones.data(), SHADER_UNIFORM_VEC4, 1);
  const std::array<float, kVec4> heads{static_cast<float>(look.spikelets), look.spikelet_length, look.spread, 0.0f};
  rlSetUniform(uniforms.heads, heads.data(), SHADER_UNIFORM_VEC4, 1);
  rlSetUniform(uniforms.head_tint, &look.head_tint.x, SHADER_UNIFORM_VEC3, 1);
  rlSetUniform(uniforms.dry_tint, &look.dry_tint.x, SHADER_UNIFORM_VEC3, 1);
}

// A card mesh's atlas, or that its mesh draws blades (no columns; see shaders/grass_blades.hpp):
// then whether its cards stand crossed and its cells have looks of their own (sent as its columns).
void Renderer::Impl::send_blade_cards(const CardAtlas& atlas, const BladeUniforms& uniforms) {
  const std::array<float, kVec4> cards{static_cast<float>(atlas.columns), static_cast<float>(atlas.rows), atlas.aspect,
                                       atlas.least_tilt};
  rlSetUniform(uniforms.cards, cards.data(), SHADER_UNIFORM_VEC4, 1);
  const std::array<float, kVec2> looks{atlas.crossed ? kOn : kOff, atlas.cells.empty() ? kOff : kOn};
  rlSetUniform(uniforms.card_looks, looks.data(), SHADER_UNIFORM_VEC2, 1);
}

// A blade mesh's look, or that the part draws no blades.
void Renderer::Impl::send_blades(const GpuPrimitive& primitive, const BladeUniforms& uniforms) const {
  const bool blades = is_index_of(primitive.blades, blade_looks.size());
  const float count =
      blades ? static_cast<float>(blade_looks[static_cast<std::size_t>(primitive.blades)].look.blades) : kOff;
  rlSetUniform(uniforms.count, &count, SHADER_UNIFORM_FLOAT, 1);
  if (!blades) return;
  const GpuBlades& gpu = blade_looks[static_cast<std::size_t>(primitive.blades)];
  send_blade_look(gpu.look, uniforms, std::clamp(scatter_quality.reach, 0.0f, 1.0f));
  const auto columns = static_cast<int>(gpu.columns.size() / render_math::kFloatsPerBladeColumn);
  const auto column_count = static_cast<float>(columns);
  rlSetUniform(uniforms.columns, gpu.columns.data(), SHADER_UNIFORM_VEC3, columns);
  rlSetUniform(uniforms.column_count, &column_count, SHADER_UNIFORM_FLOAT, 1);
}

}  // namespace redgem
