// RedGem's mark (branding/redgem-mark.svg) drawn with ImGui's shapes: the same facets in the same
// 120-unit square, the left part stroked and the right part filled, split along a slanted line.

#include "editor/ui/brand_mark.hpp"

#include <algorithm>
#include <cstddef>

#include "editor/ui/dpi.hpp"
#include "editor/ui/palette.hpp"

namespace redgem::ui {
namespace {

using namespace palette;

constexpr float kViewBox = 120.0f;    // the mark's square, in the SVG's units
constexpr float kStrokeUnits = 5.0f;  // the wireframe's lines, in those units (as small marks draw them)
constexpr float kMinStroke = 1.0f;    // pixels: thinner lines would vanish
constexpr float kMarkHeight = 0.9f;   // of a frame's height, in the menu bar
constexpr float kWordGap = 6.0f;      // pixels between the mark and the wordmark
constexpr float kHalf = 0.5f;
constexpr const char* kWordRed = "RED";  // the wordmark: a name, never translated
constexpr const char* kWordGem = "GEM";

// The slanted line the mark is split along: the wireframe is on its left, the rendered half on its right.
constexpr ImVec2 kSplitTop{68.0f, 0.0f};
constexpr ImVec2 kSplitBottom{50.0f, 120.0f};

constexpr ImVec4 kWire = rgb(0xff5a74);

constexpr std::size_t kMostCorners = 4;
struct Facet {
  std::size_t corners = 0;
  ImVec2 points[kMostCorners];
  ImVec4 fill;
};
constexpr Facet kFacets[] = {
    {3, {{10, 46}, {36, 18}, {44, 46}}, rgb(0xff8fa0)},  {4, {{36, 18}, {84, 18}, {76, 46}, {44, 46}}, rgb(0xffd0d7)},
    {3, {{84, 18}, {110, 46}, {76, 46}}, rgb(0xb40f39)}, {3, {{10, 46}, {44, 46}, {60, 108}}, rgb(0xf0375c)},
    {3, {{44, 46}, {76, 46}, {60, 108}}, rgb(0xe3204b)}, {3, {{76, 46}, {110, 46}, {60, 108}}, rgb(0x7a0928)},
};

// The point where a segment whose ends are on either side of a line (`start_side`, `end_side`) meets it.
ImVec2 crossing(ImVec2 start, ImVec2 end, float start_side, float end_side) {
  const float along = start_side / (start_side - end_side);
  return ImVec2(start.x + (end.x - start.x) * along, start.y + (end.y - start.y) * along);
}

bool kept(float side) { return side >= 0.0f; }

// Two points on either side of the line.
bool crosses(float start_side, float end_side) { return kept(start_side) != kept(end_side); }

// What an edge of a polygon adds to its clipped self: its start when it is kept, and where it
// crosses the line.
void add_clipped_edge(std::vector<ImVec2>& clipped, ImVec2 start, ImVec2 end, ImVec2 from, ImVec2 to) {
  const float start_side = line_side(from, to, start);
  const float end_side = line_side(from, to, end);
  if (kept(start_side)) clipped.push_back(start);
  if (crosses(start_side, end_side)) clipped.push_back(crossing(start, end, start_side, end_side));
}

ImVec2 on_screen(ImVec2 point, ImVec2 corner, float scale) {
  return ImVec2(corner.x + point.x * scale, corner.y + point.y * scale);
}

std::vector<ImVec2> corners_of(const Facet& facet) {
  return std::vector<ImVec2>(facet.points, facet.points + facet.corners);
}

void draw_wire(ImDrawList& draw, const Facet& facet, ImVec2 corner, float scale) {
  const ImU32 color = ImGui::ColorConvertFloat4ToU32(kWire);
  const float thickness = std::max(kMinStroke, kStrokeUnits * scale);
  for (std::size_t index = 0; index < facet.corners; ++index) {
    const auto part =
        clip_segment(facet.points[index], facet.points[(index + 1) % facet.corners], kSplitTop, kSplitBottom);
    if (part)
      draw.AddLine(on_screen(part->first, corner, scale), on_screen(part->second, corner, scale), color, thickness);
  }
}

void draw_solid(ImDrawList& draw, const Facet& facet, ImVec2 corner, float scale) {
  std::vector<ImVec2> shape = clip_polygon(corners_of(facet), kSplitBottom, kSplitTop);
  for (ImVec2& point : shape) point = on_screen(point, corner, scale);
  if (shape.empty()) return;
  draw.AddConvexPolyFilled(shape.data(), static_cast<int>(shape.size()), ImGui::ColorConvertFloat4ToU32(facet.fill));
}

}  // namespace

float line_side(ImVec2 from, ImVec2 to, ImVec2 point) {
  return (to.x - from.x) * (point.y - from.y) - (to.y - from.y) * (point.x - from.x);
}

std::vector<ImVec2> clip_polygon(const std::vector<ImVec2>& polygon, ImVec2 from, ImVec2 to) {
  std::vector<ImVec2> clipped;
  for (std::size_t index = 0; index < polygon.size(); ++index) {
    add_clipped_edge(clipped, polygon[index], polygon[(index + 1) % polygon.size()], from, to);
  }
  return clipped;
}

std::optional<std::pair<ImVec2, ImVec2>> clip_segment(ImVec2 start, ImVec2 end, ImVec2 from, ImVec2 to) {
  const float start_side = line_side(from, to, start);
  const float end_side = line_side(from, to, end);
  if (!kept(start_side) && !kept(end_side)) return std::nullopt;
  if (!crosses(start_side, end_side)) return std::make_pair(start, end);
  const ImVec2 cut = crossing(start, end, start_side, end_side);
  return kept(start_side) ? std::make_pair(start, cut) : std::make_pair(cut, end);
}

void draw_brand_mark(ImDrawList& draw, ImVec2 corner, float size) {
  const float scale = size / kViewBox;
  for (const Facet& facet : kFacets) draw_wire(draw, facet, corner, scale);
  for (const Facet& facet : kFacets) draw_solid(draw, facet, corner, scale);
}

void draw_brand() {
  const float size = ImGui::GetFrameHeight() * kMarkHeight;
  const float line = ImGui::GetTextLineHeight();
  const ImVec2 at = ImGui::GetCursorScreenPos();
  draw_brand_mark(*ImGui::GetWindowDrawList(), ImVec2(at.x, at.y + (line - size) * kHalf), size);
  ImGui::Dummy(ImVec2(size, line));
  ImGui::SameLine(0.0f, scaled(kWordGap));
  ImGui::TextColored(kTextBright, "%s", kWordRed);
  ImGui::SameLine(0.0f, 0.0f);
  ImGui::TextColored(kAccent, "%s", kWordGem);
}

}  // namespace redgem::ui
