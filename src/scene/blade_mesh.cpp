#include "scene/blade_mesh.hpp"

#include <algorithm>
#include <cmath>

#include "scene/scene_config.hpp"

namespace redgem {
namespace {

constexpr std::size_t kPerPosition = config::kFloatsPerPosition;
constexpr float kLeft = -1.0f;
constexpr float kRight = 1.0f;
constexpr float kTip = 0.0f;
constexpr int kSidesPerSegment = 2;
constexpr std::uint32_t kNextLeft = kSidesPerSegment;  // the next segment's vertices, after a segment's first
constexpr std::uint32_t kNextRight = kSidesPerSegment + 1;
constexpr float kHalf = 0.5f;
constexpr int kTrianglesPerQuad = 2;
constexpr std::size_t kAlong = 1;  // where in a vertex's position its share along the blade is
constexpr std::size_t kSide = 2;

void add_vertex(PrimitiveDesc& part, int blade, float along, float side) {
  part.positions.insert(part.positions.end(), {static_cast<float>(blade), along, side});
  part.normals.insert(part.normals.end(), {0.0f, 1.0f, 0.0f});
}

// A blade's vertices: a left and a right one at the start of each segment, then the tip.
void add_blade_vertices(PrimitiveDesc& part, int blade, int segments) {
  for (int segment = 0; segment < segments; ++segment) {
    const float along = static_cast<float>(segment) / static_cast<float>(segments);
    add_vertex(part, blade, along, kLeft);
    add_vertex(part, blade, along, kRight);
  }
  add_vertex(part, blade, 1.0f, kTip);
}

// A blade's triangles, its first vertex at `first`: a quad a segment, the last a triangle to the tip.
void add_blade_triangles(PrimitiveDesc& part, std::uint32_t first, int segments) {
  const auto quads = static_cast<std::uint32_t>(segments - 1);
  for (std::uint32_t quad = 0; quad < quads; ++quad) {
    const std::uint32_t at = first + quad * kSidesPerSegment;
    part.indices.insert(part.indices.end(), {at, at + 1, at + kNextRight, at, at + kNextRight, at + kNextLeft});
  }
  const std::uint32_t last = first + quads * kSidesPerSegment;
  part.indices.insert(part.indices.end(), {last, last + 1, last + kNextLeft});
}

int segments_of(const BladeLook& look) { return std::clamp(look.segments, 1, kMostBladeSegments); }

// How long the longest blade may be: a seed stem's, when it has them.
float longest_of(const BladeLook& look) {
  return look.stems > 0.0f ? look.longest * std::max(1.0f, look.stem_length) : look.longest;
}

// How long a stem's spikelets may be: none without stems.
float spikelet_of(const BladeLook& look) {
  return look.stems > 0.0f && look.spikelets > 0 ? longest_of(look) * look.spikelet_length : 0.0f;
}

// Every blade reaches no farther than its roots' circle (and its tuft's), its length (and a
// spikelet's) and half its width (or its head's) beyond, nor higher than its length (and a spikelet's).
Bounds blade_bounds(const BladeLook& look) {
  const float longest = longest_of(look) + spikelet_of(look);
  const float roots = look.radius + (look.tufts > 0 ? look.tuft_radius : 0.0f);
  const float reach = roots + longest + kHalf * std::max(look.width, look.head_width) * look.widen;
  Bounds bounds;
  bounds.min = {-reach, 0.0f, -reach};
  bounds.max = {reach, longest, reach};
  bounds.valid = true;
  return bounds;
}

PrimitiveDesc blade_part(int blades, int segments, int material) {
  PrimitiveDesc part;
  part.material = material;
  for (int blade = 0; blade < blades; ++blade) {
    const auto first = static_cast<std::uint32_t>(part.positions.size() / kPerPosition);
    add_blade_vertices(part, blade, segments);
    add_blade_triangles(part, first, segments);
  }
  return part;
}

}  // namespace

std::size_t blade_vertices(int segments) { return static_cast<std::size_t>(segments) * kSidesPerSegment + 1; }

std::size_t blade_triangles(int segments) { return static_cast<std::size_t>(segments - 1) * kTrianglesPerQuad + 1; }

MeshDesc blade_mesh(const std::string& name, const BladeLook& look, int material) {
  const int segments = segments_of(look);
  const int blades = std::clamp(look.blades, 0, kMostBlades);
  MeshDesc mesh;
  mesh.name = name;
  mesh.primitives.push_back(blade_part(blades, segments, material));
  mesh.bounds = blade_bounds(look);
  mesh.blades = look;
  mesh.blades.segments = segments;
  mesh.blades.blades = blades;
  return mesh;
}

BladeVertex blade_vertex(const PrimitiveDesc& part, std::size_t vertex) {
  const float* at = &part.positions[vertex * kPerPosition];
  return {static_cast<int>(std::lround(at[0])), at[kAlong], at[kSide]};
}

}  // namespace redgem
