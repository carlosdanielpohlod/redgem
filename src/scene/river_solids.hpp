#pragma once

// What stands out of a river's water: rock, banks and ground, from the faces of the scene's still,
// solid meshes round it (none of water, see-through or cut out as leaves are, none of a skinned or
// moving body). A point of the surface is in them where the nearest face straight over it faces up:
// it is under a rock's or a bank's top, inside it. Rock with no collider counts as much as rock with
// one.

#include <cstdint>
#include <vector>

#include "scene/flowing_water.hpp"
#include "scene/scene.hpp"
#include "scene/scene_desc.hpp"

namespace redgem {

class RiverSolids {
 public:
  // The faces round `river` of the scene's objects.
  RiverSolids(const Scene& scene, const SceneDesc& desc, const RiverShape& river);

  // Whether a point of the river's surface (world space) is in something standing out of it.
  bool solid(Vec3 surface) const;

  std::size_t faces() const { return faces_.size(); }

  struct Face {
    Vec3 a;
    Vec3 b;
    Vec3 c;
  };
  // The boxes round the river's stretches (in some space), and the box round them all.
  struct Reaches {
    Bounds around;
    std::vector<Bounds> boxes;
  };

 private:
  void add_object(const Scene& scene, const SceneDesc& desc, ObjectId id);
  void add_primitive(const PrimitiveDesc& primitive, const Transform& world, const Reaches& reaches);
  void add_face(const Face& face);
  void sort_faces();
  void list_face(std::uint32_t face);
  int column_of(float x) const;
  int row_of(float z) const;
  bool near_river(const Bounds& box) const;
  const std::vector<std::uint32_t>* cell_at(Vec3 point) const;

  std::vector<Bounds> reaches_;  // boxes round stretches of the river, from under its water to over it
  Bounds around_;                // round all of them
  std::vector<Face> faces_;
  std::vector<float> tops_;  // how high each face reaches
  // The faces sorted into square cells of the level ground (x, z) round the river, each listing
  // the faces over it.
  float cell_ = 1.0f;
  int columns_ = 0;
  int rows_ = 0;
  std::vector<std::vector<std::uint32_t>> cells_;
};

}  // namespace redgem
