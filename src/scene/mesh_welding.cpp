#include "scene/mesh_welding.hpp"

#include <meshoptimizer.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "core/math.hpp"
#include "scene/scene_config.hpp"

namespace redgem::mesh_welding {
namespace {

using Remap = std::vector<unsigned int>;  // for each vertex, the one it becomes
using Streams = std::vector<meshopt_Stream>;

constexpr std::size_t kFloatsPerNormal = config::kFloatsPerNormal;
constexpr std::size_t kFloatsPerWeight = config::kJointsPerVertex;
constexpr float kUnitLength = 1.0f;

std::size_t vertex_count_of(const PrimitiveDesc& primitive) {
  return primitive.positions.size() / config::kFloatsPerPosition;
}

// Whether an attribute has `per` values for each of `vertices` vertices, or none.
template <typename T>
bool whole_or_absent(const std::vector<T>& values, std::size_t per, std::size_t vertices) {
  return values.empty() || values.size() == per * vertices;
}

bool targets_fit(const PrimitiveDesc& primitive) {
  return std::all_of(primitive.targets.begin(), primitive.targets.end(),
                     [&primitive](const MorphTarget& target) { return fits_primitive(target, primitive); });
}

// Whether every attribute has a value for each vertex: only then can its vertices be welded.
bool weldable(const PrimitiveDesc& primitive) {
  const std::size_t vertices = vertex_count_of(primitive);
  return !primitive.indices.empty() && primitive_shape_problem(primitive).empty() && targets_fit(primitive) &&
         whole_or_absent(primitive.texcoords, config::kFloatsPerTexcoord, vertices) &&
         whole_or_absent(primitive.texcoords1, config::kFloatsPerTexcoord, vertices) &&
         whole_or_absent(primitive.colors, config::kChannelsPerColor, vertices) &&
         whole_or_absent(primitive.joints, config::kJointsPerVertex, vertices) &&
         whole_or_absent(primitive.weights, kFloatsPerWeight, vertices);
}

template <typename T>
void add_stream(Streams& streams, const std::vector<T>& values, std::size_t per) {
  if (!values.empty()) streams.push_back({values.data(), sizeof(T) * per, sizeof(T) * per});
}

// Everything a welded vertex keeps of each of its vertices but the normal: these must be the same.
Streams same_streams(const PrimitiveDesc& primitive) {
  Streams streams;
  add_stream(streams, primitive.positions, config::kFloatsPerPosition);
  add_stream(streams, primitive.texcoords, config::kFloatsPerTexcoord);
  add_stream(streams, primitive.texcoords1, config::kFloatsPerTexcoord);
  add_stream(streams, primitive.colors, config::kChannelsPerColor);
  add_stream(streams, primitive.joints, config::kJointsPerVertex);
  add_stream(streams, primitive.weights, kFloatsPerWeight);
  for (const MorphTarget& target : primitive.targets) {
    add_stream(streams, target.positions, config::kFloatsPerPosition);
    add_stream(streams, target.normals, kFloatsPerNormal);
  }
  return streams;
}

// Which vertices are alike in all but their normals: for each, the first of its kind.
Remap kinds_of(const PrimitiveDesc& primitive) {
  const std::size_t vertices = vertex_count_of(primitive);
  const Streams streams = same_streams(primitive);
  Remap kinds(vertices);
  meshopt_generateVertexRemapMulti(kinds.data(), nullptr, vertices, vertices, streams.data(), streams.size());
  return kinds;
}

// How many welded vertices of one kind a vertex is compared with: past them it stays apart (so a
// point many differently facing corners share costs no more than this a corner).
constexpr std::size_t kMostOfAKind = 16;

// The vertices welded so far: the sum of each one's normals, and for each kind of vertex the
// welded ones of its kind.
struct Welding {
  Remap to;
  std::vector<float> normal_sums;
  std::vector<float> first_normals;  // of the first vertex of each welded one
  std::vector<std::vector<std::uint32_t>> of_kind;

  std::size_t count() const { return normal_sums.size() / kFloatsPerNormal; }
};

const float* normal_of(const PrimitiveDesc& primitive, std::size_t vertex) {
  return &primitive.normals[vertex * kFloatsPerNormal];
}

// Whether a normal faces close to both the mean and the first normal of a welded vertex (so that
// the mean cannot drift, vertex by vertex, across a harder edge).
bool close_to(const Welding& welding, std::uint32_t welded, const float* normal) {
  const std::size_t at = welded * kFloatsPerNormal;
  return same_normal(&welding.normal_sums[at], normal) && same_normal(&welding.first_normals[at], normal);
}

unsigned int new_welded(Welding& welding, const float* normal, unsigned int kind) {
  const auto welded = static_cast<std::uint32_t>(welding.count());
  welding.normal_sums.insert(welding.normal_sums.end(), normal, normal + kFloatsPerNormal);
  welding.first_normals.insert(welding.first_normals.end(), normal, normal + kFloatsPerNormal);
  welding.of_kind[kind].push_back(welded);
  return welded;
}

// The welded vertex a vertex of kind `kind` joins: one of its kind whose mean normal is close
// (the vertex's normal is added to it), or a new one.
unsigned int join(Welding& welding, const float* normal, unsigned int kind) {
  const std::vector<std::uint32_t>& alike = welding.of_kind[kind];
  for (std::size_t at = 0; at < std::min(alike.size(), kMostOfAKind); ++at) {
    float* sum = &welding.normal_sums[alike[at] * kFloatsPerNormal];
    if (!close_to(welding, alike[at], normal)) continue;
    for (std::size_t axis = 0; axis < kFloatsPerNormal; ++axis) sum[axis] += normal[axis];
    return alike[at];
  }
  return new_welded(welding, normal, kind);
}

Welding welding_of(const PrimitiveDesc& primitive) {
  const Remap kinds = kinds_of(primitive);
  Welding welding{Remap(kinds.size()), {}, {}, std::vector<std::vector<std::uint32_t>>(kinds.size())};
  for (std::uint32_t vertex = 0; vertex < kinds.size(); ++vertex) {
    welding.to[vertex] = join(welding, normal_of(primitive, vertex), kinds[vertex]);
  }
  return welding;
}

template <typename T>
void remap_values(std::vector<T>& values, std::size_t per, const Remap& remap, std::size_t count) {
  if (values.empty()) return;
  std::vector<T> moved(count * per);
  meshopt_remapVertexBuffer(moved.data(), values.data(), remap.size(), sizeof(T) * per, remap.data());
  values = std::move(moved);
}

// Moves every vertex where `remap` says (several onto one keep one's values), and the triangles' corners with them.
void remap_vertices(PrimitiveDesc& primitive, const Remap& remap, std::size_t count) {
  remap_values(primitive.positions, config::kFloatsPerPosition, remap, count);
  remap_values(primitive.normals, kFloatsPerNormal, remap, count);
  remap_values(primitive.texcoords, config::kFloatsPerTexcoord, remap, count);
  remap_values(primitive.texcoords1, config::kFloatsPerTexcoord, remap, count);
  remap_values(primitive.colors, config::kChannelsPerColor, remap, count);
  remap_values(primitive.joints, config::kJointsPerVertex, remap, count);
  remap_values(primitive.weights, kFloatsPerWeight, remap, count);
  for (MorphTarget& target : primitive.targets) {
    remap_values(target.positions, config::kFloatsPerPosition, remap, count);
    remap_values(target.normals, kFloatsPerNormal, remap, count);
  }
  meshopt_remapIndexBuffer(primitive.indices.data(), primitive.indices.data(), primitive.indices.size(), remap.data());
}

float dot(const float* a, const float* b) {
  float sum = 0.0f;
  for (std::size_t axis = 0; axis < kFloatsPerNormal; ++axis) sum += a[axis] * b[axis];
  return sum;
}

float length_of(const float* vector) { return std::sqrt(dot(vector, vector)); }

void normalize(float* normal) {
  const float length = length_of(normal);
  if (length <= 0.0f) return;
  for (std::size_t axis = 0; axis < kFloatsPerNormal; ++axis) normal[axis] *= kUnitLength / length;
}

// Welds the vertices alike; false (and the primitive left as it is) when none are.
bool weld_alike(PrimitiveDesc& primitive) {
  Welding welding = welding_of(primitive);
  if (welding.count() == welding.to.size()) return false;
  for (std::size_t at = 0; at < welding.normal_sums.size(); at += kFloatsPerNormal) normalize(&welding.normal_sums[at]);
  remap_vertices(primitive, welding.to, welding.count());
  primitive.normals = std::move(welding.normal_sums);
  return true;
}

// Whether a primitive is drawn over what is behind it (blended, or water), its triangles in the
// file's order.
bool see_through(const SceneDesc& scene, const PrimitiveDesc& primitive) {
  const bool has_material =
      primitive.material >= 0 && static_cast<std::size_t>(primitive.material) < scene.materials.size();
  if (!has_material) return false;
  const MaterialDesc& material = scene.materials[primitive.material];
  return material.alpha_mode == AlphaMode::Blend || material.water.enabled;
}

}  // namespace

void keep_used_vertices(PrimitiveDesc& primitive) {
  Remap remap(vertex_count_of(primitive));
  const std::size_t count =
      meshopt_optimizeVertexFetchRemap(remap.data(), primitive.indices.data(), primitive.indices.size(), remap.size());
  remap_vertices(primitive, remap, count);
}

bool same_normal(const float* a, const float* b) {
  static const float kLeastCosine = std::cos(degrees_to_radians(kSameNormalDegrees));
  const float lengths = length_of(a) * length_of(b);
  return lengths > 0.0f && dot(a, b) >= kLeastCosine * lengths;
}

Welded weld(PrimitiveDesc& primitive, bool keep_triangle_order) {
  const std::size_t before = vertex_count_of(primitive);
  if (!weldable(primitive) || !weld_alike(primitive)) return {before, before};
  std::vector<std::uint32_t>& indices = primitive.indices;
  if (!keep_triangle_order) {
    meshopt_optimizeVertexCache(indices.data(), indices.data(), indices.size(), vertex_count_of(primitive));
  }
  keep_used_vertices(primitive);
  return {before, vertex_count_of(primitive)};
}

Welded weld_meshes(SceneDesc& scene) {
  Welded total;
  for (MeshDesc& mesh : scene.meshes) {
    for (PrimitiveDesc& primitive : mesh.primitives) {
      const Welded welded = weld(primitive, see_through(scene, primitive));
      total.before += welded.before;
      total.after += welded.after;
    }
  }
  return total;
}

}  // namespace redgem::mesh_welding
