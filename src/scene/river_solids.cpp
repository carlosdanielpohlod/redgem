#include "scene/river_solids.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>

#include "scene/flow_path.hpp"
#include "scene/props.hpp"
#include "scene/triangle_index.hpp"
#include "scene/water_geometry.hpp"

namespace redgem {
namespace {

// The faces looked at reach this far over the water (rock as high stands in it) and this far under it.
constexpr float kProbeOver = 8.0f;
constexpr float kProbeUnder = 0.3f;
constexpr float kReachSpacing = 1.0f;          // meters between the samples of the river its boxes are round,
constexpr std::size_t kReachSamples = 8;       // this many to a box
constexpr float kCellSize = 0.25f;             // meters: the faces' cells, at the least,
constexpr std::size_t kMostCells = 1u << 20u;  // and at most this many
constexpr std::size_t kTriangleCorners = 3;
constexpr int kBoxCorners = 8;
// Faces seen this nearly edge on from above (their level area under this share of their area) are
// walls: a ray down never meets them.
constexpr float kLeastLevelShare = 1.0e-3f;
// A face reaches this share of its size past its edges: a point on the line between two faces may be
// a rounding outside both (which one it falls to differs from one processor to another), and the
// rock would have a crack there.
constexpr float kEdgeReach = 1.0e-4f;

Vec3 world_point(Vec3 local, const Transform& world) {
  const Vec3 scaled{local.x * world.scale.x, local.y * world.scale.y, local.z * world.scale.z};
  return world.position + rotate(world.rotation, scaled);
}

// The box round a stretch of the river: its surface, as wide as it is with its skirts, from under
// its water to over it.
void include_sample(Bounds& box, const FlowSample& sample) {
  const Vec3 side = sample.across * (sample.width * kHalf + kRiverSkirtOut);
  for (const Vec3 edge : {sample.point - side, sample.point + side}) {
    box.include(edge - Vec3{0.0f, kProbeUnder, 0.0f});
    box.include(edge + Vec3{0.0f, kProbeOver, 0.0f});
  }
}

std::vector<Bounds> reaches_of(const RiverShape& river) {
  const std::vector<FlowSample> samples = sample_flow_path(river.path, kReachSpacing);
  std::vector<Bounds> reaches;
  for (std::size_t first = 0; first < samples.size(); first += kReachSamples) {
    Bounds box;
    const std::size_t last = std::min(first + kReachSamples, samples.size() - 1);
    for (std::size_t i = first; i <= last; ++i) include_sample(box, samples[i]);
    reaches.push_back(box);
  }
  return reaches;
}

Bounds around_all(const std::vector<Bounds>& reaches) {
  Bounds around;
  for (const Bounds& box : reaches) {
    around.include(box.min);
    around.include(box.max);
  }
  return around;
}

bool moves(const GameObject& object) {
  const std::optional<std::string> body = get_string(object.props, props::kBody);
  return body.has_value() && *body != props::kBodyStatic;
}

// Whether an object is a coarser level of detail of something, drawn only while small on screen:
// its finest level is what stands in the water (a coarser one bulges out past it).
bool coarser_level(const GameObject& object) {
  return object.screen_level.radius > 0.0f && std::isfinite(object.screen_level.to);
}

// Whether an object's mesh may stand in the water: alive, drawn as it is (no skeleton), not moving,
// its finest level.
bool still_mesh(const Scene& scene, ObjectId id) {
  if (!scene.is_alive(id)) return false;
  const GameObject& object = scene.at(id);
  return object.mesh != kNoIndex && object.skin == kNoIndex && !object.prefab && !moves(object) &&
         !coarser_level(object);
}

// Whether a material is solid: not water, not see-through, not cut out (leaves, grass).
bool solid_material(const SceneDesc& desc, int material) {
  if (!is_index_of(material, desc.materials.size())) return true;
  const MaterialDesc& look = desc.materials[static_cast<std::size_t>(material)];
  return !look.water.enabled && look.alpha_mode == AlphaMode::Opaque && !look.foliage.value_or(false);
}

// A point of the world in an object's own space (its scale none of it 0).
Vec3 local_point(Vec3 point, const Transform& world) {
  const Vec3 turned = rotate(conjugate(world.rotation), point - world.position);
  return {turned.x / world.scale.x, turned.y / world.scale.y, turned.z / world.scale.z};
}

// The box in an object's own space round a box of the world.
Bounds local_box(const Bounds& box, const Transform& world) {
  Bounds local;
  for (int corner = 0; corner < kBoxCorners; ++corner) {
    const Vec3 point{(corner & 1) != 0 ? box.max.x : box.min.x, (corner & 2) != 0 ? box.max.y : box.min.y,
                     (corner & 4) != 0 ? box.max.z : box.min.z};
    local.include(local_point(point, world));
  }
  return local;
}

bool flat(const Transform& world) { return world.scale.x == 0.0f || world.scale.y == 0.0f || world.scale.z == 0.0f; }

// Whether a box is round any of the river's stretches (first, whether it is round them all).
bool near_any(const Bounds& box, const RiverSolids::Reaches& reaches) {
  if (!boxes_overlap(box, reaches.around)) return false;
  return std::any_of(reaches.boxes.begin(), reaches.boxes.end(),
                     [&](const Bounds& reach) { return boxes_overlap(box, reach); });
}

// The river's stretches in an object's own space (most of a big mesh's faces are far from them, and
// are passed over before they are moved into the world).
RiverSolids::Reaches local_reaches(const std::vector<Bounds>& boxes, const Transform& world) {
  RiverSolids::Reaches reaches;
  for (const Bounds& reach : boxes) {
    reaches.boxes.push_back(local_box(reach, world));
    reaches.around.include(reaches.boxes.back().min);
    reaches.around.include(reaches.boxes.back().max);
  }
  return reaches;
}

Bounds face_box(const RiverSolids::Face& face) {
  Bounds box;
  for (const Vec3 corner : {face.a, face.b, face.c}) box.include(corner);
  return box;
}

// Twice the level (x, z) area of a face, signed by which way round it goes seen from above: below 0
// for a face whose front faces up.
float level_area(const RiverSolids::Face& face) {
  return (face.b.x - face.a.x) * (face.c.z - face.a.z) - (face.c.x - face.a.x) * (face.b.z - face.a.z);
}

// How high a face is straight over or under `point` (level), if it is there at all.
std::optional<float> height_under(const RiverSolids::Face& face, Vec3 point) {
  const float area = level_area(face);
  const Vec3 edge_b = face.b - face.a;
  const Vec3 edge_c = face.c - face.a;
  if (std::fabs(area) <= kLeastLevelShare * length(cross(edge_b, edge_c))) return std::nullopt;
  const float u = ((point.x - face.a.x) * edge_c.z - edge_c.x * (point.z - face.a.z)) / area;
  const float v = (edge_b.x * (point.z - face.a.z) - (point.x - face.a.x) * edge_b.z) / area;
  const bool off_it = u < -kEdgeReach || v < -kEdgeReach || u + v > 1.0f + kEdgeReach;
  if (off_it) return std::nullopt;
  return face.a.y + edge_b.y * u + edge_c.y * v;
}

}  // namespace

RiverSolids::RiverSolids(const Scene& scene, const SceneDesc& desc, const RiverShape& river)
    : reaches_(reaches_of(river)), around_(around_all(reaches_)) {
  if (!around_.valid) return;
  for (std::size_t id = 0; id < scene.size(); ++id) {
    if (still_mesh(scene, static_cast<ObjectId>(id))) add_object(scene, desc, static_cast<ObjectId>(id));
  }
  sort_faces();
}

bool RiverSolids::near_river(const Bounds& box) const {
  if (!boxes_overlap(box, around_)) return false;
  return std::any_of(reaches_.begin(), reaches_.end(), [&](const Bounds& reach) { return boxes_overlap(box, reach); });
}

void RiverSolids::add_object(const Scene& scene, const SceneDesc& desc, ObjectId id) {
  const GameObject& object = scene.at(id);
  if (!is_index_of(object.mesh, desc.meshes.size())) return;
  const MeshDesc& mesh = desc.meshes[static_cast<std::size_t>(object.mesh)];
  const Transform world = scene.world_transform(id);
  if (flat(world) || !near_river(water_world_bounds(mesh.bounds, world))) return;
  const Reaches reaches = local_reaches(reaches_, world);
  for (const PrimitiveDesc& primitive : mesh.primitives) {
    if (solid_material(desc, primitive.material)) add_primitive(primitive, world, reaches);
  }
}

void RiverSolids::add_primitive(const PrimitiveDesc& primitive, const Transform& world, const Reaches& reaches) {
  const std::size_t corners = listed_corners(primitive);
  for (std::size_t first = 0; first + kTriangleCorners <= corners; first += kTriangleCorners) {
    const std::size_t second = mirrors(world) ? first + 2 : first + 1;  // (its front kept its front)
    const std::size_t third = mirrors(world) ? first + 1 : first + 2;
    const Face local{listed_corner(primitive, first), listed_corner(primitive, second),
                     listed_corner(primitive, third)};
    if (near_any(face_box(local), reaches))
      add_face({world_point(local.a, world), world_point(local.b, world), world_point(local.c, world)});
  }
}

void RiverSolids::add_face(const Face& face) {
  faces_.push_back(face);
  tops_.push_back(face_box(face).max.y);
}

int RiverSolids::column_of(float x) const {
  return std::clamp(static_cast<int>(std::floor((x - around_.min.x) / cell_)), 0, columns_ - 1);
}
int RiverSolids::row_of(float z) const {
  return std::clamp(static_cast<int>(std::floor((z - around_.min.z) / cell_)), 0, rows_ - 1);
}

// Each face is listed in every cell its box is over.
void RiverSolids::list_face(std::uint32_t face) {
  const Bounds box = face_box(faces_[face]);
  for (int row = row_of(box.min.z); row <= row_of(box.max.z); ++row) {
    for (int column = column_of(box.min.x); column <= column_of(box.max.x); ++column)
      cells_[static_cast<std::size_t>(row) * static_cast<std::size_t>(columns_) + static_cast<std::size_t>(column)]
          .push_back(face);
  }
}

void RiverSolids::sort_faces() {
  const float wide = around_.max.x - around_.min.x;
  const float deep = around_.max.z - around_.min.z;
  cell_ = std::max(kCellSize, std::sqrt(wide * deep / static_cast<float>(kMostCells)));
  columns_ = std::max(1, static_cast<int>(std::ceil(wide / cell_)));
  rows_ = std::max(1, static_cast<int>(std::ceil(deep / cell_)));
  cells_.assign(static_cast<std::size_t>(columns_) * static_cast<std::size_t>(rows_), {});
  for (std::size_t face = 0; face < faces_.size(); ++face) list_face(static_cast<std::uint32_t>(face));
}

const std::vector<std::uint32_t>* RiverSolids::cell_at(Vec3 point) const {
  const int column = static_cast<int>(std::floor((point.x - around_.min.x) / cell_));
  const int row = static_cast<int>(std::floor((point.z - around_.min.z) / cell_));
  if (cells_.empty() || column < 0 || column >= columns_ || row < 0 || row >= rows_) return nullptr;
  return &cells_[static_cast<std::size_t>(row) * static_cast<std::size_t>(columns_) + static_cast<std::size_t>(column)];
}

// In something where the nearest face over the point faces up: its top (a rock's, a bank's), seen
// from inside. Under a face facing down (a ledge's underside, a branch's) the water runs on.
bool RiverSolids::solid(Vec3 surface) const {
  const std::vector<std::uint32_t>* cell = cell_at(surface);
  if (cell == nullptr) return false;
  float nearest = INFINITY;
  bool up = false;
  for (const std::uint32_t face : *cell) {
    if (tops_[face] <= surface.y) continue;  // (all of it under the water)
    const std::optional<float> height = height_under(faces_[face], surface);
    if (!height || *height <= surface.y || *height >= nearest) continue;
    nearest = *height;
    up = level_area(faces_[face]) < 0.0f;
  }
  return up;
}

}  // namespace redgem
