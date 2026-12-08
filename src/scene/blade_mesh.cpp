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

// A card's vertices: a left and a right one at the start of each segment, and at its tip.
void add_card_vertices(PrimitiveDesc& part, int card, int segments) {
  for (int row = 0; row <= segments; ++row) {
    const float along = static_cast<float>(row) / static_cast<float>(segments);
    add_vertex(part, card, along, kLeft);
    add_vertex(part, card, along, kRight);
  }
}

// A card's triangles, its first vertex at `first`: a quad a segment.
void add_card_triangles(PrimitiveDesc& part, std::uint32_t first, int segments) {
  for (std::uint32_t quad = 0; quad < static_cast<std::uint32_t>(segments); ++quad) {
    const std::uint32_t at = first + quad * kSidesPerSegment;
    part.indices.insert(part.indices.end(), {at, at + 1, at + kNextRight, at, at + kNextRight, at + kNextLeft});
  }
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

// How much longer a card grows as its level thins toward the next (the shader's `widened`): all its
// kept cards grow to cover what the left out ones did.
float thinning_growth(const BladeLook& look) { return look.kept > 0.0f ? 1.0f / std::sqrt(look.kept) : 1.0f; }

// Every card reaches no farther than its roots' circle, its length and half its width beyond (both
// grown as a lighter level's are), nor higher than its length, nor lower (curled into the ground).
Bounds card_bounds(const BladeLook& look) {
  const float longest = look.longest * look.widen * thinning_growth(look);
  const float reach = look.radius + longest * (1.0f + kHalf * look.cards.aspect);
  Bounds bounds;
  bounds.min = {-reach, -longest, -reach};
  bounds.max = {reach, longest, reach};
  bounds.valid = true;
  return bounds;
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

PrimitiveDesc blade_part(int blades, int segments, int material, bool cards) {
  PrimitiveDesc part;
  part.material = material;
  for (int blade = 0; blade < blades; ++blade) {
    const auto first = static_cast<std::uint32_t>(part.positions.size() / kPerPosition);
    if (cards) {
      add_card_vertices(part, blade, segments);
      add_card_triangles(part, first, segments);
    } else {
      add_blade_vertices(part, blade, segments);
      add_blade_triangles(part, first, segments);
    }
  }
  return part;
}

}  // namespace

std::size_t blade_vertices(int segments) { return static_cast<std::size_t>(segments) * kSidesPerSegment + 1; }

std::size_t blade_triangles(int segments) { return static_cast<std::size_t>(segments - 1) * kTrianglesPerQuad + 1; }

std::size_t card_vertices(int segments) { return static_cast<std::size_t>(segments + 1) * kSidesPerSegment; }

std::size_t card_triangles(int segments) { return static_cast<std::size_t>(segments) * kTrianglesPerQuad; }

MeshDesc blade_mesh(const std::string& name, const BladeLook& look, int material) {
  const int segments = segments_of(look);
  const int blades = std::clamp(look.blades, 0, kMostBlades);
  MeshDesc mesh;
  mesh.name = name;
  mesh.primitives.push_back(blade_part(blades, segments, material, look.draws_cards()));
  mesh.bounds = look.draws_cards() ? card_bounds(look) : blade_bounds(look);
  mesh.blades = look;
  mesh.blades.segments = segments;
  mesh.blades.blades = blades;
  return mesh;
}

BladeVertex blade_vertex(const PrimitiveDesc& part, std::size_t vertex) {
  const float* at = &part.positions[vertex * kPerPosition];
  return {static_cast<int>(std::lround(at[0])), at[kAlong], at[kSide]};
}

namespace {

bool draws_mesh(const ScatterSet& set, int mesh) {
  return set.mesh == mesh ||
         std::any_of(set.lods.begin(), set.lods.end(), [mesh](const ScatterLod& lod) { return lod.mesh == mesh; });
}

bool drawn_by_any(const std::vector<ScatterSet>& sets, int mesh) {
  return std::any_of(sets.begin(), sets.end(), [mesh](const ScatterSet& set) { return draws_mesh(set, mesh); });
}

// Whether `mesh` is a blade mesh of `desc` that no set of `sets` draws any more.
bool unused_blades(const SceneDesc& desc, const std::vector<ScatterSet>& sets, int mesh) {
  return is_index_of(mesh, desc.meshes.size()) && desc.meshes[static_cast<std::size_t>(mesh)].blades.any() &&
         !drawn_by_any(sets, mesh);
}

void empty_if_unused(SceneDesc& desc, const std::vector<ScatterSet>& sets, int mesh) {
  if (!unused_blades(desc, sets, mesh)) return;
  MeshDesc& emptied = desc.meshes[static_cast<std::size_t>(mesh)];
  emptied.primitives.clear();
  emptied.primitives.shrink_to_fit();
  emptied.blades = BladeLook{};
}

}  // namespace

void empty_unused_blade_meshes(SceneDesc& desc, const std::vector<ScatterSet>& sets, const ScatterSet& gone) {
  empty_if_unused(desc, sets, gone.mesh);
  for (const ScatterLod& lod : gone.lods) empty_if_unused(desc, sets, lod.mesh);
}

}  // namespace redgem
