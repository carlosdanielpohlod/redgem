// The camera's scattered copies that lie hidden behind what is drawn before them, culled by the
// graphics card on the compute tier (render/occlusion_culling.hpp): their depth and their light are
// drawn only where they can be seen. On the basic tier every copy is drawn, as before.

#include "render/renderer_impl.hpp"

#include <rlgl.h>

#include <raymath.h>

#include "core/config.hpp"
#include "render/gpu_tier.hpp"

namespace redgem {
namespace {

// The lists the card keeps (see OcclusionCulling).
constexpr int kSeenBefore = 0;
constexpr int kSeenNow = 1;
constexpr int kSeenNewly = 2;

// How far a vertex of a swaying copy can move, per meter of the wind's reach (lit_vertex.hpp: its
// sway, gusts included, across and up), rounded up.
constexpr float kSwayPerReach = 2.0f;
constexpr float kWindReach = 0.12f;  // WIND_REACH: meters of sway at full height and wind 1

std::uint32_t drawn_count(const Mesh& mesh) {
  const int count = mesh.indices != nullptr ? mesh.triangleCount * config::kVerticesPerTriangle : mesh.vertexCount;
  return static_cast<std::uint32_t>(count);
}

}  // namespace

void Renderer::Impl::load_occlusion() {
  if (render_detail::gpu_tier() == render_detail::GpuTier::Compute && occlusion.load()) {
    occlusion.forget_seen(scattered_records);
  }
}

bool Renderer::Impl::culls_hidden(bool cut_first) const {
  const bool compute = render_detail::gpu_tier() == render_detail::GpuTier::Compute;
  const bool camera = cut_first && scene_samples.framebuffer != 0;
  return camera && compute && occlusion.knows(scattered_records) && scattered_records > 0;
}

std::vector<render_math::CulledMesh> Renderer::Impl::culled_meshes() const {
  std::vector<render_math::CulledMesh> culled(meshes.size());
  for (std::size_t mesh = 0; mesh < meshes.size(); ++mesh) {
    culled[mesh].bounds = mesh_bounds[mesh];
    for (const GpuPrimitive& part : meshes[mesh]) culled[mesh].part_counts.push_back(drawn_count(part.mesh));
  }
  return culled;
}

// The depth of the cut-outs and of the copies seen before; the light of what is not culled (the
// opaque surfaces write their depth as they are lit); then the pyramid of that depth, and the depth
// and light of the copies seen in it.
void Renderer::Impl::draw_culled(std::size_t first, ObjectPass& pass) {
  start_culling(first, pass);
  draw_stage(render_math::DepthStage::DepthOnly, first, pass, kSeenBefore, Culled::Both);
  draw_stage(render_math::DepthStage::OnDrawnDepth, first, pass, kSeenNow, Culled::None);
  test_culling(pass);
  render_detail::set_on_drawn_depth(false);  // (the stage before may have left it drawing on its own depth)
  draw_stage(render_math::DepthStage::DepthOnly, first, pass, kSeenNewly, Culled::Only);
  draw_stage(render_math::DepthStage::OnDrawnDepth, first, pass, kSeenNow, Culled::Only);
  enter_depth_stage(render_math::DepthStage::Whole);
  occlusion.finish_pass();
}

// Every material is sent again at a stage: how each is drawn changes with it.
void Renderer::Impl::draw_stage(render_math::DepthStage stage, std::size_t first, ObjectPass& pass, int list,
                                Culled which) {
  enter_depth_stage(stage);
  pass.last_material = render_detail::kNoMaterialYet;
  pass.last_terrain = render_detail::kNoTerrainYet;
  draw_listed(first, pass, list, which);
}

void Renderer::Impl::start_culling(std::size_t first, const ObjectPass& pass) {
  cull_plan = render_math::plan_culling(batches, scattered_records, culled_meshes());
  culled_last_frame = true;
  const Matrix view_projection = MatrixMultiply(rlGetMatrixModelview(), rlGetMatrixProjection());
  occlusion.start(cull_plan, {slots.id, first, render_detail::kFrameTexelSlot, view_projection, wind * kWindReach * kSwayPerReach});
  rlEnableShader(pass.meshes.shader.id);  // (the card's culling ran a program of its own)
}

void Renderer::Impl::test_culling(const ObjectPass& pass) {
  render_detail::copy_depth(scene_samples, hdr.id);
  occlusion.test(hdr.depth.id, hdr.depth.width, hdr.depth.height);
  rlEnableShader(pass.meshes.shader.id);
}

void Renderer::Impl::draw_listed(std::size_t first, ObjectPass& pass, int list, Culled which) {
  const std::vector<render_math::InstanceBatch>& gathered = batches.batches();
  for (std::size_t batch = 0; batch < gathered.size(); ++batch) {
    const bool culled = cull_plan.culls(batch);
    if (culled && which != Culled::None) draw_kept(batch, list, pass);
    if (!culled && which != Culled::Only) draw_batch(gathered[batch], first, pass);
  }
}

// A culled batch's copies in `list`: as many as the card counted, part by part.
void Renderer::Impl::draw_kept(std::size_t batch, int list, ObjectPass& pass) {
  const render_math::InstanceBatch& gathered = batches.batches()[batch];
  face_by_winding(gathered.mirrored, pass);
  const std::vector<GpuPrimitive>& parts = meshes[static_cast<std::size_t>(gathered.mesh)];
  for (std::size_t part = 0; part < parts.size(); ++part) {
    const render_detail::InstanceRun run{0, cull_plan.kept_first(batch, list), gathered.count,
                                         cull_plan.command_of(batch, part, list)};
    draw_primitive(parts[part], run, pass);
  }
}

}  // namespace redgem
