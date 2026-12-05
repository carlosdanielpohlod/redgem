// EXPERIMENT ONLY (not for commit): how much of the surfaces pass a two-phase Hi-Z would cull.
#include "render/renderer_impl.hpp"

#include <rlgl.h>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <cmath>
#include "external/glad.h"

namespace redgem {

static std::vector<std::vector<float>> build_pyramid(std::vector<float> base, int w, int h, std::vector<std::pair<int,int>>& sizes) {
  std::vector<std::vector<float>> levels{std::move(base)};
  sizes = {{w, h}};
  while (w > 1 || h > 1) {
    const int nw = std::max(1, (w + 1) / 2), nh = std::max(1, (h + 1) / 2);
    std::vector<float> next(static_cast<size_t>(nw) * nh);
    const auto& prev = levels.back();
    for (int y = 0; y < nh; ++y) for (int x = 0; x < nw; ++x) {
      float m = 0;
      for (int dy = 0; dy < 2; ++dy) for (int dx = 0; dx < 2; ++dx) {
        const int sx = std::min(w - 1, 2 * x + dx), sy = std::min(h - 1, 2 * y + dy);
        m = std::max(m, prev[static_cast<size_t>(sy) * w + sx]);
      }
      next[static_cast<size_t>(y) * nw + x] = m;
    }
    levels.push_back(std::move(next)); w = nw; h = nh; sizes.push_back({w, h});
  }
  return levels;
}

void Renderer::Impl::occlusion_experiment() {
  static int frame = 0;
  if (std::getenv("REDGEM_OCC_EXP") == nullptr || (++frame % 20) != 0) return;
  const int w = hdr.texture.width, h = hdr.texture.height;
  std::vector<float> depth(static_cast<size_t>(w) * h);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, hdr.id);
  glReadPixels(0, 0, w, h, GL_DEPTH_COMPONENT, GL_FLOAT, depth.data());
  glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
  std::vector<std::pair<int,int>> sizes;
  const auto pyr = build_pyramid(std::move(depth), w, h, sizes);
  const Matrix& vp = exp_view_projection;
  double tri_all[2] = {0, 0}, tri_hidden[2] = {0, 0}, tri_exact[2] = {0, 0};
  long copies[2] = {0, 0}, hidden[2] = {0, 0};
  const auto& slots = exp_batches.slots();
  for (const auto& batch : exp_batches.batches()) {
    const auto mesh = static_cast<size_t>(batch.mesh);
    double tris = 0;
    for (const auto& p : meshes[mesh]) tris += p.mesh.triangleCount;
    const Bounds& b = mesh_bounds[mesh];
    const Vec3 c0 = b.center(); const Vec3 he = b.half_extents();
    const float r0 = std::sqrt(he.x * he.x + he.y * he.y + he.z * he.z);
    for (size_t i = batch.first; i < batch.first + batch.count; ++i) {
      const auto record = static_cast<size_t>(slots[i]);
      const int kind = record < scattered_records ? 0 : 1;
      const size_t texel = record * 9;
      const float* m = texels.row(static_cast<int>(texel / 2048)) + (texel % 2048) * 4;
      // columns m[0..3], m[4..7], m[8..11], m[12..15]
      const float cx = m[0]*c0.x + m[4]*c0.y + m[8]*c0.z + m[12];
      const float cy = m[1]*c0.x + m[5]*c0.y + m[9]*c0.z + m[13];
      const float cz = m[2]*c0.x + m[6]*c0.y + m[10]*c0.z + m[14];
      const float s = std::max({std::hypot(m[0],m[1],m[2]), std::hypot(m[4],m[5],m[6]), std::hypot(m[8],m[9],m[10])});
      const float r = r0 * s + 0.25f;
      copies[kind]++; tri_all[kind] += tris;
      float minx = 1e9, miny = 1e9, maxx = -1e9, maxy = -1e9, minz = 1e9; bool behind = false;
      for (int k = 0; k < 8; ++k) {
        const float x = cx + ((k & 1) ? r : -r), y = cy + ((k & 2) ? r : -r), z = cz + ((k & 4) ? r : -r);
        const float X = vp.m0*x + vp.m4*y + vp.m8*z + vp.m12;
        const float Y = vp.m1*x + vp.m5*y + vp.m9*z + vp.m13;
        const float Z = vp.m2*x + vp.m6*y + vp.m10*z + vp.m14;
        const float W = vp.m3*x + vp.m7*y + vp.m11*z + vp.m15;
        if (W <= 0.01f) { behind = true; break; }
        minx = std::min(minx, X/W); maxx = std::max(maxx, X/W); miny = std::min(miny, Y/W); maxy = std::max(maxy, Y/W);
        minz = std::min(minz, Z/W);
      }
      if (behind) continue;
      const float d = minz * 0.5f + 0.5f;
      const float x0 = std::clamp((minx*0.5f+0.5f)*w, 0.f, w-1.f), x1 = std::clamp((maxx*0.5f+0.5f)*w, 0.f, w-1.f);
      const float y0 = std::clamp((miny*0.5f+0.5f)*h, 0.f, h-1.f), y1 = std::clamp((maxy*0.5f+0.5f)*h, 0.f, h-1.f);
      // Hi-Z: the level where the rect spans at most 2 texels, 2x2 samples (as the GPU will do)
      const float span = std::max(x1 - x0, y1 - y0);
      int level = std::max(0, static_cast<int>(std::ceil(std::log2(std::max(span, 1.0f)))));
      level = std::min(level, static_cast<int>(pyr.size()) - 1);
      const auto [lw, lh] = sizes[static_cast<size_t>(level)];
      const float scale = 1.0f / static_cast<float>(1 << level);
      float far = 0;
      for (int yy = static_cast<int>(y0*scale); yy <= std::min(lh-1, static_cast<int>(y1*scale)); ++yy)
        for (int xx = static_cast<int>(x0*scale); xx <= std::min(lw-1, static_cast<int>(x1*scale)); ++xx)
          far = std::max(far, pyr[static_cast<size_t>(level)][static_cast<size_t>(yy)*lw + xx]);
      if (d > far) { hidden[kind]++; tri_hidden[kind] += tris; }
      // exact (full res)
      float fe = 0;
      for (int yy = (int)y0; yy <= (int)y1; yy += 1) for (int xx = (int)x0; xx <= (int)x1; xx += 1) fe = std::max(fe, pyr[0][(size_t)yy*w+xx]);
      if (d > fe) tri_exact[kind] += tris;
    }
  }
  std::fprintf(stderr, "OCC scatter copies %ld hidden %ld | tris %.1fM hidden(hiz) %.1fM exact %.1fM || objects copies %ld hidden %ld tris %.1fM hidden %.1fM exact %.1fM\n",
               copies[0], hidden[0], tri_all[0]/1e6, tri_hidden[0]/1e6, tri_exact[0]/1e6, copies[1], hidden[1], tri_all[1]/1e6, tri_hidden[1]/1e6, tri_exact[1]/1e6);
}

}  // namespace redgem
