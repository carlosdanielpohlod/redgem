// The activity rail's buttons and the right panel's tabs: drawn by hand (icon over or beside a
// name, a badge, an underline), each an invisible button for the mouse.

#include "editor/ui/side_rail.hpp"

#include <imgui_internal.h>

#include <algorithm>
#include <cfloat>
#include <optional>

#include "core/translations.hpp"
#include "editor/editor_config.hpp"
#include "editor/ui/dpi.hpp"
#include "editor/ui/palette.hpp"
#include "editor/ui/style.hpp"

namespace redgem::ui {
namespace {

using namespace editor_config;
using namespace palette;

constexpr float kHalf = 0.5f;
constexpr float kBothSides = 2.0f;         // padding counted left and right
constexpr float kRounding = 8.0f;          // pixels
constexpr float kRailIconScale = 1.15f;    // of the font's size
constexpr float kRailLabelScale = 0.72f;   // of the font's size
constexpr float kRailInnerTop = 8.0f;      // pixels above a rail button's icon
constexpr float kRailIconGap = 4.0f;       // pixels between its icon and its name
constexpr float kBadgeHeight = 16.0f;      // pixels
constexpr float kBadgePadding = 4.0f;      // pixels left and right of its text
constexpr float kBadgeInset = 3.0f;        // pixels from the button's corner
constexpr float kDotRadius = 3.5f;         // pixels
constexpr float kDotInset = 7.0f;          // pixels from the button's corner to the dot's middle
constexpr float kTabContentGap = 8.0f;     // pixels between a tab's icon, name and badge
constexpr float kUnderline = 2.0f;         // pixels
constexpr float kTabBadgeScale = 0.7f;     // of the font's size
constexpr float kTabBadgePadding = 6.0f;   // pixels left and right of NEW
constexpr float kTabBadgeRounding = 4.0f;  // pixels
constexpr std::size_t kMostShownCount = 99;
constexpr const char* kTooMany = "99+";
constexpr const char* kAgentTabId = "##side_agent";
constexpr const char* kInspectTabId = "##side_inspect";

ImU32 color(const ImVec4& value) { return ImGui::ColorConvertFloat4ToU32(value); }

ImVec2 text_size(float size, const char* text) { return ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0.0f, text); }

// Text of a size, its middle at `middle_x` and its top at `top`.
void centered_text(ImDrawList& draw, float size, float middle_x, float top, const ImVec4& tint, const char* text) {
  const float width = text_size(size, text).x;
  draw.AddText(ImGui::GetFont(), size, ImVec2(middle_x - width * kHalf, top), color(tint), text);
}

ImVec4 rail_text_color(const RailLook& look) {
  if (look.accent) return kAccentText;
  return look.chosen ? kTextBright : kMuted;
}

// What is behind a rail button; nothing at all when it is neither chosen nor under the mouse.
std::optional<ImVec4> rail_back(const RailLook& look, bool hovered) {
  if (look.chosen) return look.accent ? kAccentRail : kHeader;
  if (hovered) return kFrame;
  return std::nullopt;
}

void draw_rail_face(ImDrawList& draw, ImVec2 min, ImVec2 max, const RailLook& look) {
  const float middle = (min.x + max.x) * kHalf;
  const float icon = ImGui::GetFontSize() * kRailIconScale;
  const float top = min.y + scaled(kRailInnerTop);
  centered_text(draw, icon, middle, top, rail_text_color(look), look.icon);
  const float label_top = top + icon + scaled(kRailIconGap);
  centered_text(draw, ImGui::GetFontSize() * kRailLabelScale, middle, label_top, rail_text_color(look), look.label);
}

// A count in a pill whose top-right corner is near `corner`.
void draw_badge(ImDrawList& draw, ImVec2 corner, std::size_t count) {
  const std::string text = badge_text(count);
  const float size = ImGui::GetFontSize() * kRailLabelScale;
  const float height = scaled(kBadgeHeight);
  const float width = std::max(height, text_size(size, text.c_str()).x + scaled(kBadgePadding) * kBothSides);
  const ImVec2 min(corner.x - scaled(kBadgeInset) - width, corner.y + scaled(kBadgeInset));
  draw.AddRectFilled(min, ImVec2(min.x + width, min.y + height), color(kBadge), height * kHalf);
  const float top = min.y + (height - size) * kHalf;
  centered_text(draw, size, min.x + width * kHalf, top, kTextBright, text.c_str());
}

void draw_rail_marks(ImDrawList& draw, ImVec2 min, ImVec2 max, const RailLook& look) {
  if (look.badge > 0) draw_badge(draw, ImVec2(max.x, min.y), look.badge);
  if (!look.dot) return;
  const ImVec2 middle(max.x - scaled(kDotInset), min.y + scaled(kDotInset));
  draw.AddCircleFilled(middle, scaled(kDotRadius), color(kAccent));
}

// How a tab of the right panel looks.
struct TabFace {
  const char* id;
  const char* icon;
  const char* label;
  bool chosen;
  bool badge;  // NEW after its name
};

float tab_badge_width(const char* text) {
  return text_size(ImGui::GetFontSize() * kTabBadgeScale, text).x + scaled(kTabBadgePadding) * kBothSides;
}

// The width of what a tab shows: its icon, its name and its badge, with the gaps between.
float tab_content_width(const TabFace& face, const char* badge) {
  const float gap = scaled(kTabContentGap);
  const float text = ImGui::CalcTextSize(face.icon).x + gap + ImGui::CalcTextSize(face.label).x;
  return face.badge ? text + gap + tab_badge_width(badge) : text;
}

void draw_tab_badge(ImDrawList& draw, float left, float middle_y, const char* text) {
  const float size = ImGui::GetFontSize() * kTabBadgeScale;
  const float width = tab_badge_width(text);
  const float height = size + scaled(kTabBadgeRounding);
  const ImVec2 min(left, middle_y - height * kHalf);
  draw.AddRectFilled(min, ImVec2(left + width, min.y + height), color(kAccent), scaled(kTabBadgeRounding));
  centered_text(draw, size, left + width * kHalf, middle_y - size * kHalf, kOnAccent, text);
}

void draw_tab_back(ImDrawList& draw, ImVec2 min, ImVec2 max, bool chosen, bool hovered) {
  const ImDrawFlags top_corners = ImDrawFlags_RoundCornersTop;
  if (chosen) {
    draw.AddRectFilled(min, max, color(kAccentTab), scaled(kRounding), top_corners);
    draw.AddRectFilled(ImVec2(min.x, max.y - scaled(kUnderline)), max, color(kAccent));
  } else if (hovered) {
    draw.AddRectFilled(min, max, color(kFrame), scaled(kRounding), top_corners);
  }
}

void draw_tab_face(ImDrawList& draw, ImVec2 min, ImVec2 max, const TabFace& face) {
  const char* badge = tr("editor.side.new");
  const ImVec4 tint = face.chosen ? kAccentText : kMuted;
  const float gap = scaled(kTabContentGap);
  const float middle_y = (min.y + max.y) * kHalf;
  const float top = middle_y - ImGui::GetTextLineHeight() * kHalf;
  float x = (min.x + max.x - tab_content_width(face, badge)) * kHalf;
  draw.AddText(ImVec2(x, top), color(tint), face.icon);
  x += ImGui::CalcTextSize(face.icon).x + gap;
  draw.AddText(ImVec2(x, top), color(tint), face.label);
  if (face.badge) draw_tab_badge(draw, x + ImGui::CalcTextSize(face.label).x + gap, middle_y, badge);
}

bool side_tab(const TabFace& face, float width) {
  const bool clicked = ImGui::InvisibleButton(face.id, ImVec2(width, scaled(kSideTabHeight)));
  ImDrawList& draw = *ImGui::GetWindowDrawList();
  const ImVec2 min = ImGui::GetItemRectMin();
  const ImVec2 max = ImGui::GetItemRectMax();
  draw_tab_back(draw, min, max, face.chosen, ImGui::IsItemHovered());
  draw_tab_face(draw, min, max, face);
  return clicked;
}

// The border under the tabs, across the whole window.
void draw_tabs_border() {
  const ImGuiWindow* window = ImGui::GetCurrentWindow();
  const float y = ImGui::GetItemRectMax().y;
  window->DrawList->AddLine(ImVec2(window->Pos.x, y), ImVec2(window->Pos.x + window->Size.x, y), color(kBorder));
}

}  // namespace

bool rail_button(const char* id, const RailLook& look) {
  const ImVec2 size(scaled(kRailButtonWidth), scaled(kRailButtonHeight));
  ImGui::SetCursorPosX((ImGui::GetWindowWidth() - size.x) * kHalf);
  const bool clicked = ImGui::InvisibleButton(id, size);
  ImDrawList& draw = *ImGui::GetWindowDrawList();
  const ImVec2 min = ImGui::GetItemRectMin();
  const ImVec2 max = ImGui::GetItemRectMax();
  if (const auto back = rail_back(look, ImGui::IsItemHovered())) {
    draw.AddRectFilled(min, max, color(*back), scaled(kRounding));
  }
  draw_rail_face(draw, min, max, look);
  draw_rail_marks(draw, min, max, look);
  return clicked;
}

void rail_divider() {
  const float width = scaled(kRailDividerWidth);
  const float gap = scaled(kRailDividerGap);
  const ImVec2 at = ImGui::GetCursorScreenPos();
  const float left = ImGui::GetWindowPos().x + (ImGui::GetWindowWidth() - width) * kHalf;
  ImGui::GetWindowDrawList()->AddLine(ImVec2(left, at.y + gap), ImVec2(left + width, at.y + gap), color(kBorder));
  ImGui::Dummy(ImVec2(width, gap * kBothSides));
}

std::string badge_text(std::size_t count) { return count > kMostShownCount ? kTooMany : std::to_string(count); }

SideTabsResult draw_side_tabs(const SideTabs& tabs) {
  SideTabsResult result;
  const float gap = scaled(kSideTabGap);
  const float width = (ImGui::GetContentRegionAvail().x - gap) * kHalf;
  const bool agent = tabs.chosen == SideTab::Agent;
  if (side_tab({kAgentTabId, ICON_FA_WAND_MAGIC, tr("editor.side.agent"), agent, tabs.agent_new}, width))
    result.clicked = SideTab::Agent;
  result.agent_min = ImGui::GetItemRectMin();
  result.agent_max = ImGui::GetItemRectMax();
  ImGui::SameLine(0.0f, gap);
  if (side_tab({kInspectTabId, ICON_FA_MAGNIFYING_GLASS, tr("editor.side.inspect"), !agent, false}, width))
    result.clicked = SideTab::Inspect;
  draw_tabs_border();
  ImGui::Spacing();
  return result;
}

}  // namespace redgem::ui
