#include "render/blade_columns.hpp"

#include <algorithm>

namespace redgem::render_math {
namespace {

constexpr std::size_t kChannels = 4;
constexpr std::size_t kAlpha = 3;
constexpr float kMiddle = 0.5f;

// The longest run of solid texels down one column: its first row and how many rows it holds.
struct Run {
  int first = 0;
  int rows = 0;
};

bool solid(const std::uint8_t* rgba, int width, int x, int y) {
  const std::size_t texel =
      (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x));
  return rgba[texel * kChannels + kAlpha] >= kSolidAlpha;
}

Run longest_run(const std::uint8_t* rgba, int width, int height, int x) {
  Run best;
  Run now;
  for (int y = 0; y < height; ++y) {
    if (!solid(rgba, width, x, y)) {
      now.rows = 0;
      continue;
    }
    if (now.rows == 0) now.first = y;
    ++now.rows;
    if (now.rows > best.rows) best = now;
  }
  return best;
}

BladeColumn column_of(const Run& run, int x, int width, int height) {
  const auto across = static_cast<float>(width);
  const auto down = static_cast<float>(height);
  return {(static_cast<float>(x) + kMiddle) / across, static_cast<float>(run.first) / down,
          static_cast<float>(run.first + run.rows) / down};
}

// At most kMostBladeColumns of `found`, taken at even steps through them.
std::vector<BladeColumn> spread(const std::vector<BladeColumn>& found) {
  if (found.size() <= static_cast<std::size_t>(kMostBladeColumns)) return found;
  std::vector<BladeColumn> kept;
  kept.reserve(static_cast<std::size_t>(kMostBladeColumns));
  for (int i = 0; i < kMostBladeColumns; ++i)
    kept.push_back(found[found.size() * static_cast<std::size_t>(i) / static_cast<std::size_t>(kMostBladeColumns)]);
  return kept;
}

// A run long enough to be a blade, not a speck: at least kLeastBladeRun of the picture's height.
bool long_enough(const Run& run, int height) {
  return run.rows > 0 && static_cast<float>(run.rows) >= kLeastBladeRun * static_cast<float>(height);
}

}  // namespace

std::vector<BladeColumn> blade_columns(const std::uint8_t* rgba, int width, int height) {
  std::vector<BladeColumn> found;
  for (int x = 0; rgba != nullptr && x < width; ++x) {
    const Run run = longest_run(rgba, width, height, x);
    if (long_enough(run, height)) found.push_back(column_of(run, x, width, height));
  }
  if (found.empty()) return {BladeColumn{kMiddle, 0.0f, 1.0f}};
  return spread(found);
}

std::vector<float> column_floats(const std::vector<BladeColumn>& columns) {
  std::vector<float> floats;
  floats.reserve(columns.size() * kFloatsPerBladeColumn);
  for (const BladeColumn& column : columns) floats.insert(floats.end(), {column.u, column.v_tip, column.v_root});
  return floats;
}

}  // namespace redgem::render_math
