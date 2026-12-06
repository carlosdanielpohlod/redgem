#pragma once

#include <imgui.h>

#include <optional>
#include <utility>
#include <vector>

// RedGem's mark, as the site and branding/redgem-mark.svg draw it: a ruby, its left half a
// wireframe and its right half rendered (what a 3D engine does), drawn with ImGui's shapes.
namespace redgem::ui {

// The part of a convex polygon on the side of the line through `from` and `to` where
// line_side() is not negative (empty when it is all on the other side).
std::vector<ImVec2> clip_polygon(const std::vector<ImVec2>& polygon, ImVec2 from, ImVec2 to);
// The part of a segment on that same side, if any.
std::optional<std::pair<ImVec2, ImVec2>> clip_segment(ImVec2 start, ImVec2 end, ImVec2 from, ImVec2 to);
// Which side of the line through `from` and `to` a point is on: positive, negative, or 0 on it.
float line_side(ImVec2 from, ImVec2 to, ImVec2 point);

// The mark in a square `size` pixels wide whose top-left corner is `corner`.
void draw_brand_mark(ImDrawList& draw, ImVec2 corner, float size);
// The mark then the RED GEM wordmark, as items of the current window (the menu bar's left end).
void draw_brand();

}  // namespace redgem::ui
