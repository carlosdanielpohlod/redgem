// A pond as a level shows it: still water made of several mesh chunks over a gravel bed, a beach
// sloping up out of it, rocks breaking its surface, and a waterfall falling down a cliff into it.
// The water fades in softly where it meets the ground, its sun glint is broad and soft with no
// cells or seams between chunks, and the falling sheet is streaked, see-through water.
#include <doctest/doctest.h>
#include <raylib.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "render_system/render_stage.hpp"
#include "scene/fall_mist.hpp"
#include "scene/flowing_water.hpp"
#include "scene/particle_emitters.hpp"

using namespace redgem;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

enum PondMaterial : int { kPondWater, kGravel, kStone, kSheet, kPool };
constexpr int kShotWidth = 960;
constexpr int kShotHeight = 540;
constexpr float kChunkSize = 8.0f;  // meters a side of each of the pond's chunks
constexpr int kChunkCells = 32;     // quads a side of each chunk (a quarter meter apart)
constexpr int kChunksAcross = 2;
constexpr float kBedDepth = 1.2f;  // meters under the water's surface
constexpr redgem::Color kPondColor{0.02f, 0.06f, 0.05f, 1.0f};
constexpr float kPondRoughness = 0.05f;
constexpr redgem::Color kGravelColor{0.30f, 0.27f, 0.22f, 1.0f};
constexpr float kGravelRoughness = 0.9f;
constexpr redgem::Color kStoneColor{0.26f, 0.25f, 0.24f, 1.0f};
constexpr float kStoneRoughness = 0.8f;
constexpr float kSunIntensity = 3.0f;
constexpr int kEveryOther = 2;  // (and halves: a median's place)
constexpr Vec3 kCliffAt{0.0f, 2.5f, -9.0f};
constexpr Vec3 kCliffSize{14.0f, 8.0f, 2.0f};
constexpr float kLip = 6.5f;  // meters over the water the sheet leaves the cliff's top
constexpr Vec3 kLipAt{0.0f, kLip, -7.9f};
constexpr Vec3 kFootAt{0.0f, 0.0f, -6.6f};
constexpr float kFallWidth = 3.0f;
constexpr float kFallPool = 2.5f;
// Banks: slabs tilted up out of the water, the near one a gentle beach, the sides steeper.
struct Bank {
  Vec3 at;
  Vec3 size;
  Vec3 axis;
  float tilt;  // radians
};
constexpr std::array<Bank, 3> kBanks{{{{0.0f, 0.35f, 8.0f}, {24.0f, 0.4f, 20.0f}, {1.0f, 0.0f, 0.0f}, -0.18f},
                                      {{-10.0f, 0.9f, 0.0f}, {8.0f, 0.4f, 24.0f}, {0.0f, 0.0f, 1.0f}, -0.35f},
                                      {{10.0f, 0.9f, 0.0f}, {8.0f, 0.4f, 24.0f}, {0.0f, 0.0f, 1.0f}, 0.35f}}};
constexpr float kMistStep = 1.0f / 30.0f;
constexpr int kMistSteps = 120;
constexpr Vec3 kGravity{0.0f, -9.81f, 0.0f};

struct Rock {
  Vec3 at;
  Vec3 size;
};
constexpr std::array<Rock, 4> kRocks{{{{-3.0f, -0.2f, 0.5f}, {2.4f, 1.4f, 1.8f}},
                                      {{2.8f, -0.4f, 2.0f}, {1.6f, 1.2f, 1.4f}},
                                      {{4.5f, -0.3f, -3.5f}, {2.8f, 1.8f, 2.2f}},
                                      {{-5.0f, -0.5f, -4.0f}, {2.0f, 1.6f, 2.0f}}}};

// A level grid's vertices: `cells` quads a side, `size` meters a side, centered on its origin, facing up.
void grid_vertices(PrimitiveDesc& grid, float size, int cells) {
  const float step = size / static_cast<float>(cells);
  for (int row = 0; row <= cells; ++row) {
    for (int column = 0; column <= cells; ++column) {
      const float x = -size * kHalf + step * static_cast<float>(column);
      const float z = -size * kHalf + step * static_cast<float>(row);
      grid.positions.insert(grid.positions.end(), {x, 0.0f, z});
      grid.normals.insert(grid.normals.end(), {0.0f, 1.0f, 0.0f});
      grid.texcoords.insert(grid.texcoords.end(), {x / size, z / size});
    }
  }
}
// Its two triangles a quad.
void grid_triangles(PrimitiveDesc& grid, int cells) {
  const auto corner = [cells](int row, int column) { return static_cast<std::uint32_t>(row * (cells + 1) + column); };
  for (int row = 0; row < cells; ++row) {
    for (int column = 0; column < cells; ++column) {
      grid.indices.insert(grid.indices.end(),
                          {corner(row, column), corner(row + 1, column), corner(row + 1, column + 1),
                           corner(row, column), corner(row + 1, column + 1), corner(row, column + 1)});
    }
  }
}
MeshDesc grid_mesh(const char* name, int material, float size, int cells) {
  PrimitiveDesc grid;
  grid.material = material;
  grid_vertices(grid, size, cells);
  grid_triangles(grid, cells);
  MeshDesc mesh{name, {grid}, {}, {}, {}};
  mesh.bounds.include({-size * kHalf, 0.0f, -size * kHalf});
  mesh.bounds.include({size * kHalf, 0.0f, size * kHalf});
  return mesh;
}

MaterialDesc plain_material(const char* name, redgem::Color color, float roughness) {
  MaterialDesc material;
  material.name = name;
  material.base_color = color;
  material.roughness = roughness;
  return material;
}

MaterialDesc pond_water() {
  MaterialDesc water = plain_material("Pond", kPondColor, kPondRoughness);
  water.water.enabled = true;
  return water;
}

NodeDesc pond_environment() {
  NodeDesc node;
  node.name = "Environment";
  node.props = {{"environment", true},
                {"ambient", 1.0},
                {"shadows", 1.0},
                {"ambient_occlusion", 0.0},
                {"bloom", 0.0},
                {"vignette", 0.0},
                {"fog_density", 0.0},
                {"auto_exposure", false},
                {"sky_top", std::string("#2d5f9e")},
                {"sky_horizon", std::string("#dfe8ef")}};
  return node;
}

NodeDesc sun_toward(Vec3 way) {
  NodeDesc node;
  node.name = "Sun";
  node.light = LightDesc{};
  node.light->intensity = kSunIntensity;
  node.local.rotation = quat_look_rotation(normalize(way), Vec3::up());
  return node;
}

NodeDesc node_of(const char* name, int mesh, Vec3 position, Vec3 scale = Vec3::one()) {
  NodeDesc node;
  node.name = name;
  node.mesh = mesh;
  node.local.position = position;
  node.local.scale = scale;
  return node;
}

int add_mesh(SceneDesc& desc, MeshDesc mesh) {
  desc.meshes.push_back(std::move(mesh));
  return static_cast<int>(desc.meshes.size() - 1);
}

// The pond's chunks; every other one `coarser` times as coarse (chunks a level exported in pieces).
void add_pond_chunks(SceneDesc& desc, int coarser) {
  const int fine = add_mesh(desc, grid_mesh("PondChunk", kPondWater, kChunkSize, kChunkCells));
  const int coarse = add_mesh(desc, grid_mesh("PondCoarseChunk", kPondWater, kChunkSize, kChunkCells / coarser));
  for (int row = 0; row < kChunksAcross; ++row) {
    for (int column = 0; column < kChunksAcross; ++column) {
      const float offset = kChunkSize * (static_cast<float>(kChunksAcross) - 1.0f) * kHalf;
      const Vec3 at{kChunkSize * static_cast<float>(column) - offset, 0.0f,
                    kChunkSize * static_cast<float>(row) - offset};
      const bool even = (row + column) % kEveryOther == 0;
      desc.nodes.push_back(node_of("Pond", even ? fine : coarse, at));
    }
  }
}

void add_ground(SceneDesc& desc) {
  const int bed = add_mesh(desc, grid_mesh("Bed", kGravel, kChunkSize * 4.0f, 1));
  desc.nodes.push_back(node_of("Bed", bed, {0.0f, -kBedDepth, 0.0f}));
  const int cube = add_mesh(desc, test::cube_mesh(kGravel));
  for (const Bank& bank : kBanks) {
    desc.nodes.push_back(node_of("Bank", cube, bank.at, bank.size));
    desc.nodes.back().local.rotation = quat_from_axis_angle(bank.axis, bank.tilt);
  }
  const int cliff = add_mesh(desc, test::cube_mesh(kStone));
  desc.nodes.push_back(node_of("Cliff", cliff, kCliffAt, kCliffSize));
  const int rock = add_mesh(desc, test::shape_mesh(PrimitiveShape::Sphere, kStone));
  for (const Rock& each : kRocks) desc.nodes.push_back(node_of("Rock", rock, each.at, each.size));
}

void add_waterfall(SceneDesc& desc) {
  FallShape fall;
  fall.points = {kLipAt, kFootAt};
  fall.width = kFallWidth;
  fall.pool = kFallPool;
  const int mesh = add_mesh(desc, fall_mesh("Waterfall", fall, kSheet, kPool, kLipAt));
  desc.nodes.push_back(node_of("Waterfall", mesh, kLipAt));
  NodeDesc foot;
  foot.name = "Foot";
  foot.local.position = kFootAt;
  desc.nodes.push_back(foot);
}

// The pond seen from `camera` looking at `target`, the sun's light going `sun` way.
SceneDesc pond_scene(Vec3 camera, Vec3 target, Vec3 sun, int coarser = 1) {
  SceneDesc desc;
  FallShape fall;
  desc.materials = {pond_water(), plain_material("Gravel", kGravelColor, kGravelRoughness),
                    plain_material("Stone", kStoneColor, kStoneRoughness), sheet_material("Sheet", fall, FlowLook{}),
                    flowing_material("Pool", WaterFlow::Pool, FlowLook{})};
  NodeDesc eye = test::camera_at(camera);
  eye.local.rotation = quat_look_rotation(target - camera, Vec3::up());
  desc.nodes = {eye, pond_environment(), sun_toward(sun)};
  add_pond_chunks(desc, coarser);
  add_ground(desc);
  add_waterfall(desc);
  return desc;
}

ParticleSystem risen_mist(const Scene& scene) {
  ParticleSystem particles;
  particles.set_gravity(kGravity);
  ParticleEmitters emitters;
  const FallMist mist = fall_mist();
  emitters.create(scene, scene.handle(scene.find("Foot")), mist.burst, mist.rate);
  for (int step = 0; step < kMistSteps; ++step) {
    emitters.advance(kMistStep, scene, particles);
    particles.update(kMistStep);
  }
  return particles;
}

Picture pond_shot(RenderStage& stage, const SceneDesc& desc, const std::string& name, double clock = 0.0) {
  stage.set_clock(clock);
  stage.upload(desc);
  const Scene scene = Scene::from_desc(desc);
  const ParticleSystem mist = risen_mist(scene);
  return stage.draw(scene, name, &mist);
}

// Views: the whole pond, the beach and a rock close up, low against the sun for its glint, and the fall.
constexpr Vec3 kOverviewEye{-7.0f, 3.5f, 13.0f};
constexpr Vec3 kOverviewAt{0.0f, 1.0f, -3.0f};
constexpr Vec3 kShoreEye{-0.5f, 1.4f, 6.5f};
constexpr Vec3 kShoreAt{-3.0f, -0.2f, 1.0f};
constexpr Vec3 kGlintEye{0.0f, 3.0f, 4.5f};
constexpr Vec3 kGlintAt{0.0f, 0.0f, -1.0f};
constexpr Vec3 kFallEye{-2.0f, 2.2f, 4.0f};
constexpr Vec3 kFallAt{0.0f, 2.5f, -7.0f};
constexpr Vec3 kSunRaking{0.6f, -0.45f, -0.5f};
constexpr Vec3 kSunAhead{0.1f, -0.75f, 0.65f};
constexpr Vec3 kRockEye{-1.2f, 1.1f, 3.2f};
constexpr Vec3 kRockAt{-3.0f, 0.0f, 0.5f};

}  // namespace

namespace {

int channels(::Color c) { return c.r + c.g + c.b; }
int channels_at(const Picture& picture, int x, int y) {
  return channels(picture.pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(picture.width) +
                                 static_cast<std::size_t>(x)]);
}
// Moves the pond's chunks far under everything: the same view, dry.
void drain(SceneDesc& desc) {
  constexpr float kBuried = -100.0f;
  for (NodeDesc& node : desc.nodes)
    if (node.name == "Pond") node.local.position.y = kBuried;
}

// Shares of the picture (left, right, top, bottom).
struct Share {
  float left;
  float right;
  float top;
  float bottom;
};
int column_of(const Picture& picture, float share) {
  return static_cast<int>(share * static_cast<float>(picture.width));
}
int row_of(const Picture& picture, float share) { return static_cast<int>(share * static_cast<float>(picture.height)); }

// Looking at the foot of the cliff from over the water: each column runs from the dry rock (top) into
// the pond.
constexpr Vec3 kBeachEye{-2.8f, 1.0f, -4.5f};
constexpr Vec3 kBeachAt{-2.8f, 0.0f, -8.0f};
constexpr Share kBeachColumns{0.4f, 0.6f, 0.0f, 1.0f};
constexpr int kBandRows = 6;               // rows (of 540; a line along the contact had 1)
constexpr double kMostContactShare = 0.2;  // of the band's brightest (a line along the contact had 0.32)

// Down one column from the dry rock into the pond: how many rows the shore foam brightens the rock
// under the water (a band, or a bright line), and how bright it is at the very contact, of its peak.
constexpr int kFoamBrighter = 45;  // sum of channels over the dry picture's
constexpr int kContactChange = 6;  // the first row the water changes the picture this much is the contact
constexpr int kFoamRows = 60;      // rows past the contact the band is looked for in
struct FoamBand {
  int rows = 0;
  double contact = 0.0;
};
FoamBand foam_band(const Picture& wet, const Picture& dry, int x) {
  int y = 0;
  while (y < wet.height - 1 && std::abs(channels_at(wet, x, y) - channels_at(dry, x, y)) < kContactChange) ++y;
  FoamBand band;
  int peak = 0;
  for (int row = y; row < std::min(y + kFoamRows, wet.height); ++row) {
    const int brighter = channels_at(wet, x, row) - channels_at(dry, x, row);
    peak = std::max(peak, brighter);
    if (brighter > kFoamBrighter) ++band.rows;
  }
  // (A band never brighter than the dry rock is no band: all of it counts as at the contact.)
  const int at_contact = std::max(channels_at(wet, x, y) - channels_at(dry, x, y), 0);
  band.contact = peak > kFoamBrighter ? static_cast<double>(at_contact) / peak : 1.0;
  return band;
}
// The median band down the columns of the view's middle.
FoamBand median_band(const Picture& wet, const Picture& dry) {
  std::vector<int> rows;
  std::vector<double> contacts;
  for (int x = column_of(wet, kBeachColumns.left); x < column_of(wet, kBeachColumns.right); ++x) {
    const FoamBand band = foam_band(wet, dry, x);
    rows.push_back(band.rows);
    contacts.push_back(band.contact);
  }
  const auto middle = static_cast<std::ptrdiff_t>(rows.size()) / kEveryOther;
  std::nth_element(rows.begin(), rows.begin() + middle, rows.end());
  std::nth_element(contacts.begin(), contacts.begin() + middle, contacts.end());
  return {rows[static_cast<std::size_t>(middle)], contacts[static_cast<std::size_t>(middle)]};
}

// The sun's glint, seen low across the pond toward the sun: how bright it is, and how many of its
// pixels step hard from the next (the edges of sharp little plates of light).
constexpr Share kGlint{0.3f, 0.7f, 0.62f, 0.98f};
constexpr int kHardStep = 150;           // a step this big (sum of channels) between two pixels is a hard edge
constexpr double kGlintShows = 300.0;    // mean sum of channels over the glint (the sand under it alone: 250)
constexpr double kFewHardShare = 0.002;  // of its pixels (sharp glints of one pixel's block each had 0.008)

struct Glint {
  double mean = 0.0;
  std::size_t hard = 0;
  std::size_t count = 0;
};
Glint glint_of(const Picture& picture) {
  Glint glint;
  for (int y = row_of(picture, kGlint.top); y < row_of(picture, kGlint.bottom); ++y) {
    for (int x = column_of(picture, kGlint.left); x < column_of(picture, kGlint.right); ++x) {
      const int here = channels_at(picture, x, y);
      glint.mean += here;
      const bool across = std::abs(here - channels_at(picture, x + 1, y)) > kHardStep;
      if (across || std::abs(here - channels_at(picture, x, y + 1)) > kHardStep) ++glint.hard;
      ++glint.count;
    }
  }
  glint.mean /= static_cast<double>(glint.count);
  return glint;
}

}  // namespace

TEST_CASE("pond water meets a steep rock face in a soft band of foam, not a hard bright line") {
  RenderStage stage(kShotWidth, kShotHeight);
  SceneDesc desc = pond_scene(kBeachEye, kBeachAt, kSunRaking);
  const Picture wet = pond_shot(stage, desc, "pond_cliff_wet");
  drain(desc);
  const Picture dry = pond_shot(stage, desc, "pond_cliff_dry");
  const FoamBand band = median_band(wet, dry);
  CHECK(band.rows >= kBandRows);            // a band, not a line along the contact
  CHECK(band.contact < kMostContactShare);  // rising out of the water from the contact
}

TEST_CASE("the sun's glint on a rippled pond is broad and soft, not a scatter of hard plates") {
  RenderStage stage(kShotWidth, kShotHeight);
  const Picture glint = pond_shot(stage, pond_scene(kGlintEye, kGlintAt, kSunAhead), "pond_glint");
  const Glint seen = glint_of(glint);
  CHECK(seen.mean > kGlintShows);                                      // it is there, a broad bright path
  CHECK(static_cast<double>(seen.hard) < seen.count * kFewHardShare);  // and soft: few hard-edged plates
}

namespace {

// The falling sheet, seen from the pond: its middle, its two frayed sides, and the cliff beside it.
constexpr Share kSheetMiddle{0.47f, 0.53f, 0.25f, 0.55f};
constexpr Share kSheetSides{0.30f, 0.70f, 0.15f, 0.6f};
constexpr Share kCliffBeside{0.08f, 0.18f, 0.25f, 0.55f};
constexpr redgem::Color kWhiteRock{0.9f, 0.9f, 0.9f, 1.0f};
constexpr redgem::Color kBlackRock{0.0f, 0.0f, 0.0f, 1.0f};
constexpr double kSeeThrough = 0.22;  // of the rock's change that shows through the sheet's middle (an
                                      // all but opaque white curtain let 0.15 through)
constexpr double kMostWander = 0.9;   // pixels a row its sides strayed beyond their slant (regular waves: 1.35)
constexpr std::size_t kFewHardSteps = 20;

double mean_of(const Picture& picture, const Share& share) {
  double sum = 0.0;
  int count = 0;
  for (int y = row_of(picture, share.top); y < row_of(picture, share.bottom); ++y) {
    for (int x = column_of(picture, share.left); x < column_of(picture, share.right); ++x) {
      sum += channels_at(picture, x, y);
      ++count;
    }
  }
  return sum / count;
}
std::size_t hard_steps_across(const Picture& picture, const Share& share) {
  std::size_t hard = 0;
  for (int y = row_of(picture, share.top); y < row_of(picture, share.bottom); ++y) {
    for (int x = column_of(picture, share.left); x < column_of(picture, share.right); ++x)
      if (std::abs(channels_at(picture, x, y) - channels_at(picture, x + 1, y)) > kHardStep) ++hard;
  }
  return hard;
}
// How far the sheet's side wanders from row to row (pixels, beyond its overall slant): where, out
// from its middle, it first lets most of the rock behind show (`step` -1 its left side, 1 its right).
constexpr float kSideCover = 0.3f;
int side_at(const Picture& white, const Picture& black, double rock, int y, int step) {
  int x = column_of(white, kHalf);
  const auto cover = [&](int at) { return 1.0 - (channels_at(white, at, y) - channels_at(black, at, y)) / rock; };
  while (x > 0 && x < white.width - 1 && cover(x) > kSideCover) x += step;
  return x;
}
double side_wander(const Picture& white, const Picture& black, int step) {
  const double rock = mean_of(white, kCliffBeside) - mean_of(black, kCliffBeside);
  const int first = row_of(white, kSheetSides.top);
  const int last = row_of(white, kSheetSides.bottom);
  double travel = 0.0;
  for (int y = first; y < last; ++y)
    travel += std::abs(side_at(white, black, rock, y + 1, step) - side_at(white, black, rock, y, step));
  const double slant = std::abs(side_at(white, black, rock, last, step) - side_at(white, black, rock, first, step));
  return (travel - slant) / (last - first);
}
Picture fall_over_rock(RenderStage& stage, redgem::Color rock, const std::string& name) {
  SceneDesc desc = pond_scene(kFallEye, kFallAt, kSunRaking);
  desc.materials[kStone].base_color = rock;
  return pond_shot(stage, desc, name);
}

}  // namespace

TEST_CASE("a waterfall into the pond is streaked see-through water with soft sides, not a white cut-out curtain") {
  RenderStage stage(kShotWidth, kShotHeight);
  const Picture white = fall_over_rock(stage, kWhiteRock, "pond_fall_white_rock");
  const Picture black = fall_over_rock(stage, kBlackRock, "pond_fall_black_rock");
  const double through = (mean_of(white, kSheetMiddle) - mean_of(black, kSheetMiddle)) /
                         (mean_of(white, kCliffBeside) - mean_of(black, kCliffBeside));
  CHECK(through > kSeeThrough);  // the rock behind shows through it
  // Its sides thin out softly, not zigzagging down the fall as one even, cut-out wave.
  CHECK((side_wander(white, black, -1) + side_wander(white, black, 1)) * kHalf < kMostWander);
  CHECK(hard_steps_across(white, kSheetSides) + hard_steps_across(black, kSheetSides) < kFewHardSteps);
}

namespace {

// Low across where four chunks meet, looking along the seam between two, two of them four times as coarse as the
// others.
constexpr Vec3 kSeamEye{0.0f, 1.6f, 7.0f};
constexpr Vec3 kSeamAt{0.0f, 0.0f, 0.0f};
constexpr Vec3 kSunHigh{0.3f, -0.9f, 0.3f};
constexpr int kCoarser = 4;
constexpr double kMostSeamContrast = 1.5;  // a line along the seam would stand well over the other columns
constexpr int kSeamReach = 2;              // pixels either side of a column a step is measured across
constexpr float kSeamTop = 0.55f;          // the rows of near water, under the rocks and the fall
constexpr float kSeamBottom = 0.95f;

// How much the picture changes across the column `x` (sum of channels, on average down it).
double step_across(const Picture& picture, int x) {
  double sum = 0.0;
  const int top = row_of(picture, kSeamTop);
  const int bottom = row_of(picture, kSeamBottom);
  for (int y = top; y < bottom; ++y)
    sum += std::abs(channels_at(picture, x + kSeamReach, y) - channels_at(picture, x - kSeamReach, y));
  return sum / (bottom - top);
}
// The step across the seam (the picture's middle column), over the mean step across the others.
double seam_contrast(const Picture& picture) {
  const int middle = picture.width / 2;
  double seam = 0.0;
  for (int x = middle - kSeamReach; x <= middle + kSeamReach; ++x) seam = std::max(seam, step_across(picture, x));
  double others = 0.0;
  int count = 0;
  for (int x = kSeamReach; x < picture.width - kSeamReach; ++x) {
    if (std::abs(x - middle) <= kSeamReach + kSeamReach) continue;
    others += step_across(picture, x);
    ++count;
  }
  return seam / (others / count);
}

}  // namespace

TEST_CASE("pond chunks of different density meet with no line between their waves") {
  RenderStage stage(kShotWidth, kShotHeight);
  const SceneDesc desc = pond_scene(kSeamEye, kSeamAt, kSunHigh, kCoarser);
  CHECK(seam_contrast(pond_shot(stage, desc, "pond_seam")) < kMostSeamContrast);
}

namespace {
constexpr int kClipped = 250;  // a channel this bright has blown out
bool clipped(::Color c) { return c.r >= kClipped && c.g >= kClipped && c.b >= kClipped; }
}  // namespace

// The pond from the views a player sees it from (their pictures are kept with the run's screenshots).
TEST_CASE("the pond, its rocks and its waterfall never blow out to white from any view") {
  RenderStage stage(kShotWidth, kShotHeight);
  const std::array<Picture, 4> views{
      pond_shot(stage, pond_scene(kOverviewEye, kOverviewAt, kSunRaking), "pond_overview"),
      pond_shot(stage, pond_scene(kShoreEye, kShoreAt, kSunRaking), "pond_shore"),
      pond_shot(stage, pond_scene(kRockEye, kRockAt, kSunRaking), "pond_rock"),
      pond_shot(stage, pond_scene(kFallEye, kFallAt, kSunRaking), "pond_fall")};
  for (const Picture& view : views) CHECK(view.find(clipped).count < view.pixels.size() / 100);
}
