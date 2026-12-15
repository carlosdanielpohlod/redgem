#pragma once

#include <filesystem>
#include <optional>
#include <string>

#include "editor/editor_config.hpp"
#include "editor/editor_fly_bindings.hpp"

namespace redgem {

inline constexpr float kMinFlySpeed = 0.1f;
inline constexpr float kMaxFlySpeed = 100.0f;
inline constexpr float kMinSnapStep = 0.01f;
inline constexpr float kMaxSnapStep = 100.0f;
inline constexpr float kMaxRotateSnap = 180.0f;
inline constexpr float kMinEditorScale = 0.75f;
inline constexpr float kMaxEditorScale = 2.0f;

struct EditorPreferences {
  float fly_speed = editor_config::kDefaultFlySpeed;
  float translate_snap = editor_config::kTranslateSnap;
  float rotate_snap = editor_config::kRotateSnapDegrees;
  float scale_snap = editor_config::kScaleSnap;
  FlyBindings fly_bindings{};
  std::optional<float> interface_scale = std::nullopt;
  // Play shows the game alone, over the whole screen (the toolbar's button, or F11 while playing).
  bool play_fullscreen = false;
  // What the editor showed once and keeps quiet about since: the first-run callout beside the
  // Agent tab was dismissed, the Agent was opened (its rail button's dot), and used (its tab's NEW).
  bool agent_tip_dismissed = false;
  bool agent_opened = false;
  bool agent_used = false;
};

// The once-only notes above, as a list (to read and write them all alike).
struct EditorNote {
  bool EditorPreferences::* field;
  const char* setting;
};
inline constexpr EditorNote kEditorNotes[] = {
    {&EditorPreferences::agent_tip_dismissed, "agent_tip_dismissed"},
    {&EditorPreferences::agent_opened, "agent_opened"},
    {&EditorPreferences::agent_used, "agent_used"},
};

// The default preferences, with the once-only notes of `current` kept (Restore defaults never
// brings a dismissed callout back).
EditorPreferences defaults_keeping_notes(const EditorPreferences& current);

std::filesystem::path editor_preferences_file();
EditorPreferences read_editor_preferences(const std::filesystem::path& file);
bool write_editor_preferences(const std::filesystem::path& file, const EditorPreferences& previous,
                              const EditorPreferences& values, std::string& error);

}  // namespace redgem
