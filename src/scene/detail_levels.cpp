#include "scene/detail_levels.hpp"

#include <meshoptimizer.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <string>

#include "scene/mesh_welding.hpp"
#include "scene/scene_config.hpp"

namespace redgem::detail_levels {
namespace {

// (Changing how levels are made below needs detail_level_cache.cpp's kFormat raised, or the
// levels kept in users' caches stay as they were.)
constexpr std::size_t kPerTriangle = config::kVerticesPerTriangle;
constexpr std::size_t kPerPosition = config::kFloatsPerPosition;
constexpr std::size_t kPerNormal = config::kFloatsPerNormal;
constexpr std::size_t kPerTexcoord = config::kFloatsPerTexcoord;
// What simplifyWithAttributes weighs besides the positions: the normals, then the texture
// coordinates. A texture coordinate's change is weighed as the meters the picture slides across
// the surface (a leaf card's picture sliding off its leaves is as plain as the card moving).
constexpr std::size_t kAttributes = kPerNormal + kPerTexcoord;
constexpr float kNormalWeight = 0.5f;
// Meters a unit of texture coordinates spans on a part whose pictures are not laid out (or that
// has none), and the most it is taken to span.
constexpr float kUnlaidTexcoordWeight = 1.0f;
constexpr float kMostTexcoordWeight = 1000.0f;
using Weights = std::array<float, kAttributes>;
// A level must have at most this share of the triangles of the one before, or it is not made.
constexpr float kLeastGain = 0.9f;
constexpr unsigned char kStays = meshopt_SimplifyVertex_Lock;
constexpr const char* kLevelMark = " LOD ";
constexpr int kSeveralParts = -1;
constexpr std::size_t kX = 0;
constexpr std::size_t kY = 1;
constexpr std::size_t kZ = 2;
constexpr std::size_t kFirstCorner = 0;
constexpr std::size_t kSecondCorner = 1;
constexpr std::size_t kThirdCorner = 2;

using Indices = std::vector<std::uint32_t>;
using Locks = std::vector<unsigned char>;
using Position = std::array<float, kPerPosition>;

std::size_t vertex_count(const PrimitiveDesc& part) { return part.positions.size() / kPerPosition; }

std::size_t target_of(std::size_t indices, float share) {
  const std::size_t triangles = indices / kPerTriangle;
  const auto wanted = static_cast<std::size_t>(std::lround(static_cast<float>(triangles) * share));
  return std::max<std::size_t>(1, wanted) * kPerTriangle;
}

float extent_of(const MeshDesc& mesh) {
  const Vec3 size = mesh.bounds.max - mesh.bounds.min;
  return std::max({size.x, size.y, size.z});
}

// Each vertex's normal then texture coordinates (zero where the part has none).
std::vector<float> attributes_of(const PrimitiveDesc& part) {
  const bool textured = part.texcoords.size() == vertex_count(part) * kPerTexcoord;
  std::vector<float> values(vertex_count(part) * kAttributes, 0.0f);
  for (std::size_t vertex = 0; vertex < vertex_count(part); ++vertex) {
    float* out = &values[vertex * kAttributes];
    std::copy_n(&part.normals[vertex * kPerNormal], kPerNormal, out);
    if (textured) std::copy_n(&part.texcoords[vertex * kPerTexcoord], kPerTexcoord, out + kPerNormal);
  }
  return values;
}

float triangle_area(const PrimitiveDesc& part, const std::uint32_t* corners) {
  const auto at = [&part](std::uint32_t vertex) {
    const float* p = &part.positions[vertex * kPerPosition];
    return Vec3{p[kX], p[kY], p[kZ]};
  };
  const Vec3 first = at(corners[kFirstCorner]);
  return length(cross(at(corners[kSecondCorner]) - first, at(corners[kThirdCorner]) - first)) * kHalf;
}

float uv_area(const PrimitiveDesc& part, const std::uint32_t* corners) {
  const auto at = [&part](std::uint32_t vertex) {
    const float* uv = &part.texcoords[vertex * kPerTexcoord];
    return Vec3{uv[kX], uv[kY], 0.0f};
  };
  const Vec3 first = at(corners[kFirstCorner]);
  return length(cross(at(corners[kSecondCorner]) - first, at(corners[kThirdCorner]) - first)) * kHalf;
}

// The meters a unit of the part's texture coordinates spans on its surface, on the whole.
float meters_per_texcoord(const PrimitiveDesc& part) {
  if (part.texcoords.size() != vertex_count(part) * kPerTexcoord) return kUnlaidTexcoordWeight;
  float surface = 0.0f;
  float picture = 0.0f;
  for (std::size_t at = 0; at + kPerTriangle <= part.indices.size(); at += kPerTriangle) {
    surface += triangle_area(part, &part.indices[at]);
    picture += uv_area(part, &part.indices[at]);
  }
  if (picture <= 0.0f) return kUnlaidTexcoordWeight;
  return std::min(std::sqrt(surface / picture), kMostTexcoordWeight);
}

Weights weights_of(const PrimitiveDesc& part) {
  const float texcoord = meters_per_texcoord(part);
  return {kNormalWeight, kNormalWeight, kNormalWeight, texcoord, texcoord};
}

Position position_of(const PrimitiveDesc& part, std::size_t vertex) {
  Position position{};
  std::copy_n(&part.positions[vertex * kPerPosition], kPerPosition, position.begin());
  return position;
}

// For each position of the mesh, the part it is in (kSeveralParts when more than one has it).
std::map<Position, int> parts_at(const MeshDesc& mesh) {
  std::map<Position, int> owners;
  for (std::size_t part = 0; part < mesh.primitives.size(); ++part) {
    const PrimitiveDesc& primitive = mesh.primitives[part];
    for (std::size_t vertex = 0; vertex < vertex_count(primitive); ++vertex) {
      const auto [found, added] = owners.emplace(position_of(primitive, vertex), static_cast<int>(part));
      if (!added && found->second != static_cast<int>(part)) found->second = kSeveralParts;
    }
  }
  return owners;
}

// For each part, its vertices where another part meets it: they stay put, so the parts still meet.
std::vector<Locks> meeting_vertices(const MeshDesc& mesh) {
  const std::map<Position, int> owners = parts_at(mesh);
  std::vector<Locks> locks;
  for (const PrimitiveDesc& primitive : mesh.primitives) {
    Locks part(vertex_count(primitive), 0);
    for (std::size_t vertex = 0; vertex < part.size(); ++vertex) {
      if (owners.at(position_of(primitive, vertex)) == kSeveralParts) part[vertex] = kStays;
    }
    locks.push_back(std::move(part));
  }
  return locks;
}

unsigned int options_of(Simplifier simplifier) {
  const unsigned int absolute = meshopt_SimplifyErrorAbsolute;
  return simplifier == Simplifier::Locked ? absolute | meshopt_SimplifyLockBorder : absolute;
}

// What one part's simplification is given.
struct PartJob {
  // cppcheck-suppress uninitMemberVarNoCtor ; a reference: whoever makes one has to give it
  const PrimitiveDesc& part;
  // cppcheck-suppress uninitMemberVarNoCtor ; a reference: whoever makes one has to give it
  const Locks& locks;
  float share = 1.0f;
  float most_error = 0.0f;  // in the mesh's units
};

Indices careful(const PartJob& job, Simplifier simplifier, float& error) {
  const PrimitiveDesc& part = job.part;
  const std::vector<float> attributes = attributes_of(part);
  const Weights weights = weights_of(part);
  Indices kept(part.indices.size());
  const std::size_t count = meshopt_simplifyWithAttributes(
      kept.data(), part.indices.data(), part.indices.size(), part.positions.data(), vertex_count(part),
      kPerPosition * sizeof(float), attributes.data(), kAttributes * sizeof(float), weights.data(), kAttributes,
      job.locks.data(), target_of(part.indices.size(), job.share), job.most_error, options_of(simplifier), &error);
  kept.resize(count);
  return kept;
}

// (The sloppy simplifier's errors are shares of the part's own extent.)
Indices sloppy(const PartJob& job, float& error) {
  const PrimitiveDesc& part = job.part;
  const float scale = meshopt_simplifyScale(part.positions.data(), vertex_count(part), kPerPosition * sizeof(float));
  Indices kept(part.indices.size());
  const std::size_t count = meshopt_simplifySloppy(
      kept.data(), part.indices.data(), part.indices.size(), part.positions.data(), vertex_count(part),
      kPerPosition * sizeof(float), job.locks.data(), target_of(part.indices.size(), job.share),
      scale > 0.0f ? job.most_error / scale : 0.0f, &error);
  error *= scale;
  kept.resize(count);
  return kept;
}

Indices simplified_part(const PartJob& job, Simplifier simplifier, float& error) {
  if (simplifier == Simplifier::Sloppy) return sloppy(job, error);
  return careful(job, simplifier, error);
}

float area_of(const PrimitiveDesc& part, const Indices& indices) {
  float area = 0.0f;
  for (std::size_t at = 0; at + kPerTriangle <= indices.size(); at += kPerTriangle) {
    area += triangle_area(part, &indices[at]);
  }
  return area;
}

bool lost_a_part(const MeshDesc& mesh, const Level& level) {
  for (std::size_t part = 0; part < level.parts.size(); ++part) {
    if (level.parts[part].empty() && !mesh.primitives[part].indices.empty()) return true;
  }
  return false;
}

bool lighter(const Level& level, std::size_t heavier) {
  return static_cast<float>(triangles(level)) <= static_cast<float>(heavier) * kLeastGain;
}

bool see_through_part(const PrimitiveDesc& part, const std::vector<bool>& see_through) {
  return is_index_of(part.material, see_through.size()) && see_through[static_cast<std::size_t>(part.material)];
}

bool rigid_part(const PrimitiveDesc& part) {
  return part.joints.empty() && part.targets.empty() && !part.indices.empty();
}

std::size_t mesh_triangles(const MeshDesc& mesh) {
  std::size_t count = 0;
  for (const PrimitiveDesc& part : mesh.primitives) count += part.indices.size() / kPerTriangle;
  return count;
}

// The simplifiers a level tries, best first: the farthest is merged sloppily if it can be.
std::vector<Simplifier> simplifiers_for(bool farthest) {
  if (farthest) return {Simplifier::Sloppy, Simplifier::Open};
  return {Simplifier::Locked, Simplifier::Open};
}

// The first level `share` makes that may be drawn, lighter than `heavier` triangles; none (no
// parts) when none may.
Level first_fit(const MeshDesc& mesh, float share, bool farthest, std::size_t heavier) {
  for (const Simplifier simplifier : simplifiers_for(farthest)) {
    Level level = simplified(mesh, share, simplifier);
    if (acceptable(mesh, level, heavier)) return level;
  }
  return {};
}

}  // namespace

Level simplified(const MeshDesc& mesh, float share, Simplifier simplifier) {
  const std::vector<Locks> locks = meeting_vertices(mesh);
  const float most_error = kMostError * extent_of(mesh);
  Level level;
  for (std::size_t part = 0; part < mesh.primitives.size(); ++part) {
    float error = 0.0f;
    const PartJob job{mesh.primitives[part], locks[part], share, most_error};
    level.parts.push_back(simplified_part(job, simplifier, error));
    level.error = std::max(level.error, error);
  }
  return level;
}

bool simplifiable(const MeshDesc& mesh, const std::vector<bool>& see_through) {
  const bool parts_fit = std::all_of(mesh.primitives.begin(), mesh.primitives.end(), [&](const PrimitiveDesc& part) {
    return rigid_part(part) && !see_through_part(part, see_through) && primitive_shape_problem(part).empty();
  });
  return parts_fit && !mesh.primitives.empty() && mesh_triangles(mesh) >= kLeastTriangles;
}

std::size_t triangles(const Level& level) {
  std::size_t count = 0;
  for (const Indices& part : level.parts) count += part.size() / kPerTriangle;
  return count;
}

float area_share(const MeshDesc& mesh, const Level& level) {
  float before = 0.0f;
  float after = 0.0f;
  for (std::size_t part = 0; part < level.parts.size(); ++part) {
    before += area_of(mesh.primitives[part], mesh.primitives[part].indices);
    after += area_of(mesh.primitives[part], level.parts[part]);
  }
  return before > 0.0f ? after / before : 0.0f;
}

bool acceptable(const MeshDesc& mesh, const Level& level, std::size_t heavier) {
  const bool close = level.error <= kMostError * extent_of(mesh);
  const bool whole = level.parts.size() == mesh.primitives.size() && !lost_a_part(mesh, level);
  return whole && lighter(level, heavier) && close && area_share(mesh, level) >= kLeastArea;
}

std::vector<Level> make_levels(const MeshDesc& mesh) {
  std::vector<Level> levels;
  std::size_t heavier = mesh_triangles(mesh);
  for (std::size_t at = 0; at < std::size(kLevelShares); ++at) {
    Level level = first_fit(mesh, kLevelShares[at], at + 1 == std::size(kLevelShares), heavier);
    if (level.parts.empty()) continue;
    heavier = triangles(level);
    levels.push_back(std::move(level));
  }
  return levels;
}

float switch_screen_size(float error, float radius) {
  if (error <= 0.0f) return std::numeric_limits<float>::infinity();
  return kTwo * radius * kMostScreenError / error;
}

MeshDesc level_mesh(const MeshDesc& source, const Level& level, std::size_t number) {
  MeshDesc mesh;
  mesh.name = source.name + kLevelMark + std::to_string(number);
  mesh.bounds = source.bounds;
  for (std::size_t part = 0; part < source.primitives.size(); ++part) {
    PrimitiveDesc primitive = source.primitives[part];
    primitive.indices = level.parts[part];
    meshopt_optimizeVertexCache(primitive.indices.data(), primitive.indices.data(), primitive.indices.size(),
                                vertex_count(primitive));
    mesh_welding::keep_used_vertices(primitive);
    mesh.primitives.push_back(std::move(primitive));
  }
  return mesh;
}

}  // namespace redgem::detail_levels
