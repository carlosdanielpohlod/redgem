#pragma once

// The ways to the panels: the activity rail down the left side (Scene, Assets, Changes, then Agent
// and Inspect), and the two big tabs at the top of the right panel (Agent and Inspect).

#include <imgui.h>

#include <cstddef>
#include <optional>
#include <string>

namespace redgem::ui {

// What the right panel shows.
enum class SideTab { Agent, Inspect };

// The rail's buttons, top to bottom.
enum class RailItem { Scene, Assets, Changes, Agent, Inspect };

// How a rail button looks.
struct RailLook {
  const char* icon = "";
  const char* label = "";  // its text, translated
  bool chosen = false;     // what it opens is what shows
  bool accent = false;     // drawn in the accent color whether chosen or not (the Agent's)
  bool dot = false;        // a dot in its corner: what it opens was never opened
  std::size_t badge = 0;   // a count in its corner; none at 0
};
// A rail button, as wide as the rail allows. True when it was clicked.
bool rail_button(const char* id, const RailLook& look);
// The line between the rail's groups of buttons.
void rail_divider();
// What a badge says of a count: the count, or "99+" past that.
std::string badge_text(std::size_t count);

// The right panel's tab strip as it is drawn.
struct SideTabs {
  SideTab chosen = SideTab::Agent;
  bool agent_new = false;  // the Agent was never used: its tab says NEW
};
struct SideTabsResult {
  std::optional<SideTab> clicked;
  ImVec2 agent_min{};  // the Agent tab's corners, on the screen
  ImVec2 agent_max{};
};
// Two equal tabs across the window, each its icon and its name; the chosen one underlined.
SideTabsResult draw_side_tabs(const SideTabs& tabs);

}  // namespace redgem::ui
