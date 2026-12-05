#pragma once

// Meshes for the level-of-detail tests: a gently rolling sheet that simplifies well, and a sphere.

#include <cmath>
#include <cstdint>

#include "core/math.hpp"
#include "scene/scene_desc.hpp"

namespace redgem::test {

inline constexpr float kRollHeight = 0.02f;  // meters the sheet rises and falls
inline constexpr float kRollLength = 1.5f;   // radians of the roll across the sheet

// A square sheet a meter across, `cells` quads along each side (two triangles each), rolling a
// little so its simplified levels stray by measurable amounts, drawn with `material`.
inline MeshDesc rolling_sheet(int cells, int material = kNoIndex) {
  MeshDesc mesh;
  mesh.name = "sheet";
  PrimitiveDesc part;
  part.material = material;
  const auto per_side = static_cast<std::uint32_t>(cells + 1);
  for (std::uint32_t row = 0; row < per_side; ++row) {
    for (std::uint32_t column = 0; column < per_side; ++column) {
      const float x = static_cast<float>(column) / static_cast<float>(cells);
      const float z = static_cast<float>(row) / static_cast<float>(cells);
      const float y = kRollHeight * std::sin(x * kRollLength * kTwo * kPi) * std::cos(z * kRollLength * kTwo * kPi);
      part.positions.insert(part.positions.end(), {x - kHalf, y, z - kHalf});
      part.normals.insert(part.normals.end(), {0.0f, 1.0f, 0.0f});
      part.texcoords.insert(part.texcoords.end(), {x, z});
      mesh.bounds.include({x - kHalf, y, z - kHalf});
    }
  }
  for (std::uint32_t row = 0; row < per_side - 1; ++row) {
    for (std::uint32_t column = 0; column < per_side - 1; ++column) {
      const std::uint32_t corner = row * per_side + column;
      part.indices.insert(part.indices.end(), {corner, corner + per_side, corner + 1});
      part.indices.insert(part.indices.end(), {corner + 1, corner + per_side, corner + per_side + 1});
    }
  }
  mesh.primitives.push_back(std::move(part));
  return mesh;
}

// A sphere of radius `radius` with `rings` rings of `rings * 2` quads each, drawn with `material`.
inline MeshDesc sphere_mesh(int rings, float radius, int material = kNoIndex) {
  MeshDesc mesh;
  mesh.name = "sphere";
  PrimitiveDesc part;
  part.material = material;
  const auto around = static_cast<std::uint32_t>(rings * 2);
  for (std::uint32_t ring = 0; ring <= static_cast<std::uint32_t>(rings); ++ring) {
    const float up = kPi * static_cast<float>(ring) / static_cast<float>(rings);
    for (std::uint32_t step = 0; step <= around; ++step) {
      // (The seam's two columns of vertices share their places exactly, as a model's do.)
      const float turn = kTwo * kPi * static_cast<float>(step % around) / static_cast<float>(around);
      const Vec3 normal{std::sin(up) * std::cos(turn), std::cos(up), std::sin(up) * std::sin(turn)};
      part.positions.insert(part.positions.end(), {normal.x * radius, normal.y * radius, normal.z * radius});
      part.normals.insert(part.normals.end(), {normal.x, normal.y, normal.z});
      part.texcoords.insert(part.texcoords.end(), {static_cast<float>(step) / static_cast<float>(around),
                                                   static_cast<float>(ring) / static_cast<float>(rings)});
      mesh.bounds.include(normal * radius);
    }
  }
  for (std::uint32_t ring = 0; ring < static_cast<std::uint32_t>(rings); ++ring) {
    for (std::uint32_t step = 0; step < around; ++step) {
      const std::uint32_t corner = ring * (around + 1) + step;
      part.indices.insert(part.indices.end(), {corner, corner + 1, corner + around + 1});
      part.indices.insert(part.indices.end(), {corner + 1, corner + around + 2, corner + around + 1});
    }
  }
  mesh.primitives.push_back(std::move(part));
  return mesh;
}

}  // namespace redgem::test
