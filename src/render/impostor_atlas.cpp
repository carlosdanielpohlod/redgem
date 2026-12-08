#include "render/impostor_atlas.hpp"

#include <algorithm>
#include <cmath>

namespace redgem::render_math {
namespace {

constexpr float kTiny = 1e-6f;      // a length this short has no direction
constexpr float kGridSpan = 2.0f;   // the grid's -1..1, as 0..1 is doubled
constexpr float kByteMax = 255.0f;  // a channel's brightest
constexpr std::size_t kRed = 0;
constexpr std::size_t kGreen = 1;
constexpr std::size_t kBlue = 2;
constexpr std::size_t kAlpha = 3;
constexpr std::uint8_t kEmpty = 0;  // the alpha of a texel nothing was drawn on

// The quad's corners, by their UVs, and the two triangles across them (counter-clockwise seen
// from the eye: the shader puts u along the right and v up).
constexpr float kCorners[] = {0.0f, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f, 0.0f, 1.0f};
constexpr std::uint32_t kQuadIndices[] = {0, 1, 2, 0, 2, 3};
constexpr std::size_t kQuadVertices = 4;
constexpr std::size_t kUvFloats = 2;
constexpr std::size_t kCoordinates = 3;  // floats a position takes
constexpr int kBothSides = 2;            // a cell's padding, along one side and the opposite one
constexpr int kNextFrame = 1;            // a blend reaches the frame after its cell's first

float from_grid(float share) { return share * kGridSpan - 1.0f; }
float to_grid(float span) { return span * kHalf + kHalf; }

std::uint8_t byte_of(float unit) {
  return static_cast<std::uint8_t>(std::lround(std::clamp(unit, 0.0f, 1.0f) * kByteMax));
}

// One cell's texels, as offsets into either texture's bytes.
struct Cell {
  int x = 0;
  int y = 0;
  int side = 0;
  int atlas = 0;
  std::size_t offset(int across, int up) const {
    const auto texel =
        static_cast<std::size_t>(y + up) * static_cast<std::size_t>(atlas) + static_cast<std::size_t>(x + across);
    return texel * kImpostorChannels;
  }
};

Cell cell_of(const ImpostorAtlas& atlas, int column, int row) {
  const int side = cell_side(atlas);
  return {column * side, row * side, side, atlas.side};
}

// What was drawn of a cell, added up: its colors, and how many texels.
struct ColorSum {
  std::array<double, kAlpha> channels{};
  double texels = 0.0;
  void add(const std::uint8_t* texel) {
    if (texel[kAlpha] == kEmpty) return;
    for (std::size_t channel = kRed; channel < kAlpha; ++channel) channels[channel] += texel[channel];
    texels += 1.0;
  }
};

// The mean color of what was drawn in a cell (black when nothing was).
std::array<std::uint8_t, kImpostorChannels> mean_color(const std::vector<std::uint8_t>& color, const Cell& cell) {
  ColorSum sum;
  for (int up = 0; up < cell.side; ++up) {
    for (int across = 0; across < cell.side; ++across) sum.add(&color[cell.offset(across, up)]);
  }
  const double seen = std::max(sum.texels, 1.0);
  const std::array<double, kAlpha>& channels = sum.channels;
  return {static_cast<std::uint8_t>(channels[kRed] / seen), static_cast<std::uint8_t>(channels[kGreen] / seen),
          static_cast<std::uint8_t>(channels[kBlue] / seen), kEmpty};
}

// A direction as a normal texel stores it (each axis from -1..1 to 0..255), with `depth` after it.
std::array<std::uint8_t, kImpostorChannels> normal_texel(Vec3 normal, std::uint8_t depth) {
  return {byte_of(to_grid(normal.x)), byte_of(to_grid(normal.y)), byte_of(to_grid(normal.z)), depth};
}

void paint_empty(ImpostorPixels& pixels, const Cell& cell, const std::array<std::uint8_t, kImpostorChannels>& color,
                 Vec3 facing) {
  for (int up = 0; up < cell.side; ++up) {
    for (int across = 0; across < cell.side; ++across) {
      const std::size_t at = cell.offset(across, up);
      if (pixels.color[at + kAlpha] != kEmpty) continue;
      std::copy(color.begin(), color.end(), pixels.color.begin() + static_cast<std::ptrdiff_t>(at));
      const auto normal = normal_texel(facing, pixels.surface[at + kAlpha]);
      std::copy(normal.begin(), normal.end(), pixels.surface.begin() + static_cast<std::ptrdiff_t>(at));
    }
  }
}

}  // namespace

int cell_side(const ImpostorAtlas& atlas) { return atlas.side / atlas.frames; }

float cell_inset(const ImpostorAtlas& atlas) {
  return static_cast<float>(kImpostorPadding) / static_cast<float>(cell_side(atlas));
}

GridPoint hemi_octahedral(Vec3 toward) {
  toward.y = std::max(toward.y, 0.0f);
  const float sum = std::fabs(toward.x) + toward.y + std::fabs(toward.z);
  if (sum <= kTiny) return {kHalf, kHalf};
  const float x = toward.x / sum;
  const float z = toward.z / sum;
  return {to_grid(x + z), to_grid(x - z)};
}

Vec3 hemi_direction(GridPoint point) {
  const float u = from_grid(point.u);
  const float v = from_grid(point.v);
  const float x = (u + v) * kHalf;
  const float z = (u - v) * kHalf;
  return normalize(Vec3{x, 1.0f - std::fabs(x) - std::fabs(z), z});
}

Vec3 frame_direction(const ImpostorAtlas& atlas, int column, int row) {
  const auto last = static_cast<float>(atlas.frames - 1);
  return hemi_direction({static_cast<float>(column) / last, static_cast<float>(row) / last});
}

ViewBasis view_basis(Vec3 toward) {
  const Vec3 forward = normalize(toward);
  const Vec3 across = cross(Vec3::up(), forward);
  const Vec3 right = length(across) < kTiny ? Vec3{1.0f, 0.0f, 0.0f} : normalize(across);
  return {right, cross(forward, right), forward};
}

std::array<FrameWeight, kFramesBlended> nearest_frames(const ImpostorAtlas& atlas, Vec3 toward) {
  const GridPoint point = hemi_octahedral(toward);
  const auto last = static_cast<float>(atlas.frames - 1);
  const float u = point.u * last;
  const float v = point.v * last;
  const int column = std::clamp(static_cast<int>(std::floor(u)), 0, atlas.frames - 1 - kNextFrame);
  const int row = std::clamp(static_cast<int>(std::floor(v)), 0, atlas.frames - 1 - kNextFrame);
  const float across = u - static_cast<float>(column);
  const float up = v - static_cast<float>(row);
  if (across + up <= 1.0f) {
    return {{{column, row, 1.0f - across - up}, {column + kNextFrame, row, across}, {column, row + kNextFrame, up}}};
  }
  return {{{column + kNextFrame, row + kNextFrame, across + up - 1.0f},
           {column + kNextFrame, row, 1.0f - up},
           {column, row + kNextFrame, 1.0f - across}}};
}

CellView frame_view(const ImpostorAtlas& atlas, int column, int row) {
  const int side = cell_side(atlas);
  return {column * side + kImpostorPadding, row * side + kImpostorPadding, side - kBothSides * kImpostorPadding};
}

ImpostorSphere impostor_sphere(const Bounds& bounds, const std::vector<const float*>& positions,
                               const std::vector<std::size_t>& vertices) {
  const Vec3 center = bounds.center();
  float farthest = 0.0f;
  for (std::size_t part = 0; part < positions.size() && part < vertices.size(); ++part) {
    for (std::size_t vertex = 0; vertex < vertices[part]; ++vertex) {
      farthest = std::max(farthest, length(vec3_from(positions[part] + vertex * kCoordinates) - center));
    }
  }
  if (farthest <= kTiny) farthest = std::max(length(bounds.half_extents()), kTiny);
  return {center, farthest};
}

Matrix bake_view(const ImpostorSphere& sphere, const ViewBasis& basis) {
  const float scale = 1.0f / sphere.radius;
  const Vec3 right = basis.right * scale;
  const Vec3 up = basis.up * scale;
  const Vec3 deep = basis.toward * -scale;  // nearer the eye: nearer 0 (depth -1)
  const Vec3 c = sphere.center;
  return {right.x, right.y, right.z, -dot(c, right),  // (raylib's Matrix: row by row)
          up.x,    up.y,    up.z,    -dot(c, up),    deep.x, deep.y, deep.z, -dot(c, deep), 0.0f, 0.0f, 0.0f, 1.0f};
}

void fill_background(ImpostorPixels& pixels, const ImpostorAtlas& atlas) {
  for (int row = 0; row < atlas.frames; ++row) {
    for (int column = 0; column < atlas.frames; ++column) {
      const Cell cell = cell_of(atlas, column, row);
      paint_empty(pixels, cell, mean_color(pixels.color, cell), frame_direction(atlas, column, row));
    }
  }
}

float coverage(const std::uint8_t* texels, std::size_t count, float cutoff, float scale) {
  std::size_t drawn = 0;
  for (std::size_t texel = 0; texel < count; ++texel) {
    drawn += texels[texel * kImpostorChannels + kAlpha] * scale >= cutoff * kByteMax ? 1 : 0;
  }
  return static_cast<float>(drawn) / static_cast<float>(std::max<std::size_t>(count, 1));
}

namespace {

constexpr int kCoverageSteps = 12;  // halvings of the search for a level's alpha scale
constexpr float kLargestScale = 8.0f;

// The alpha scale that draws `wanted` of a level's texels at `cutoff` (found by halving).
float coverage_scale(const std::uint8_t* texels, std::size_t count, float cutoff, float wanted) {
  float low = 1.0f;
  float high = kLargestScale;
  for (int step = 0; step < kCoverageSteps; ++step) {
    const float middle = (low + high) * kHalf;
    (coverage(texels, count, cutoff, middle) < wanted ? low : high) = middle;
  }
  return high;
}

void scale_alpha(std::uint8_t* texels, std::size_t count, float scale) {
  for (std::size_t texel = 0; texel < count; ++texel) {
    std::uint8_t& alpha = texels[texel * kImpostorChannels + kAlpha];
    alpha = static_cast<std::uint8_t>(std::min(kByteMax, std::round(alpha * scale)));
  }
}

}  // namespace

void keep_coverage(std::vector<std::uint8_t>& chain, int side, int levels, float cutoff) {
  const auto first = static_cast<std::size_t>(side) * static_cast<std::size_t>(side);
  const float wanted = coverage(chain.data(), first, cutoff);
  std::size_t at = first;
  for (int level = 1; level < levels; ++level) {
    const auto across = static_cast<std::size_t>(std::max(side >> level, 1));
    std::uint8_t* texels = chain.data() + at * kImpostorChannels;
    if (coverage(texels, across * across, cutoff) < wanted) {
      scale_alpha(texels, across * across, coverage_scale(texels, across * across, cutoff, wanted));
    }
    at += across * across;
  }
}

PrimitiveDesc impostor_quad() {
  PrimitiveDesc quad;
  for (std::size_t corner = 0; corner < kQuadVertices; ++corner) {
    const float u = kCorners[corner * kUvFloats];
    const float v = kCorners[corner * kUvFloats + 1];
    quad.positions.insert(quad.positions.end(), {from_grid(u), from_grid(v), 0.0f});
    quad.normals.insert(quad.normals.end(), {0.0f, 0.0f, 1.0f});
    quad.texcoords.insert(quad.texcoords.end(), {u, v});
  }
  quad.indices.assign(std::begin(kQuadIndices), std::end(kQuadIndices));
  return quad;
}

}  // namespace redgem::render_math
