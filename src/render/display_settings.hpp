#pragma once

// What the player of a game chooses about how it is shown: the window (its mode, its size, how
// sharp its picture is, the pace of its frames) and how much the renderer does (a quality preset).
// A game's game.json gives the defaults; the player's choices are kept in the user's settings.

#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "render/quality.hpp"
#include "render/render_config.hpp"

namespace redgem {

// Width and height of something drawn on, in pixels.
struct SurfaceSize {
  int width = 0;
  int height = 0;
};

inline bool operator==(SurfaceSize a, SurfaceSize b) { return a.width == b.width && a.height == b.height; }
inline bool operator!=(SurfaceSize a, SurfaceSize b) { return !(a == b); }

enum class WindowMode {
  Windowed,
  Fullscreen,  // the monitor is switched to the window's size, and the window covers it
  Borderless,  // a window without borders as big as the monitor, at the monitor's own size
};

// Render scale: the share of the window's size the game's world is drawn at before it is
// stretched over the window (the interface is always drawn at the window's own size).
inline constexpr float kSmallestRenderScale = 0.5f;
inline constexpr float kLargestRenderScale = 2.0f;
inline constexpr float kFullRenderScale = 1.0f;  // drawn at the window's size: nothing is stretched
inline constexpr int kNoFrameCap = 0;            // frames come as fast as they are drawn
inline constexpr int kMostFramesPerSecond = 1000;
inline constexpr float kPlayersFullVolume = 1.0f;
// The player's interface scale (Settings.ui_scale): what the interface's own scale to the screen
// is multiplied by, for players who want it bigger (or smaller) than the game made it.
inline constexpr float kSmallestUiScale = 0.5f;
inline constexpr float kLargestUiScale = 2.0f;
inline constexpr float kGamesUiScale = 1.0f;  // as the game made it

struct DisplaySettings {
  WindowMode mode = WindowMode::Windowed;
  // The window's size (and the monitor's, in fullscreen). The game's window_width and
  // window_height unless the player chose another.
  SurfaceSize resolution;
  float render_scale = kFullRenderScale;
  bool vsync = true;                 // frames wait for the monitor's refresh
  int fps_cap = config::kTargetFps;  // frames a second at most; kNoFrameCap for no limit
  // Until game.json or the player names one, the quality is the device's (see device_quality.hpp):
  // high until the window is open and the card is known.
  QualityPreset quality = QualityPreset::High;
  bool quality_chosen = false;        // game.json or the player named the quality
  QualityCaps custom_quality;         // what QualityPreset::Custom allows
  float volume = kPlayersFullVolume;  // the game's master volume, 0 (silent) to 1
  // The volume of each group of sounds, 0 to 1: the music, the effects, the voices. Each is heard
  // at it times the master volume.
  float music_volume = kPlayersFullVolume;
  float effects_volume = kPlayersFullVolume;
  float voice_volume = kPlayersFullVolume;
  float ui_scale = kGamesUiScale;
};

const char* window_mode_name(WindowMode mode);  // "windowed", "fullscreen", "borderless"
std::optional<WindowMode> window_mode_from_name(const std::string& name);
// What the player's quality allows: its preset's caps, or custom_quality for QualityPreset::Custom.
QualityCaps quality_caps(const DisplaySettings& display);

// The settings with the quality the device draws at, unless the quality was chosen (or the device
// is not known: nothing drawn, nothing asked).
DisplaySettings with_device_quality(DisplaySettings display, std::optional<QualityPreset> device);

// A render scale held within kSmallestRenderScale..kLargestRenderScale (kFullRenderScale when it
// is not a number).
float held_render_scale(float scale);
// A player's interface scale held within kSmallestUiScale..kLargestUiScale (kGamesUiScale when it
// is not a number).
float held_ui_scale(float scale);
// Whether the world is drawn at another size than the window's.
bool scales_picture(float render_scale);
// The size the world is drawn at in a window of `window`'s size: never less than a pixel a side.
SurfaceSize scaled_size(SurfaceSize window, float render_scale);
// A size held to `largest` pixels a side, its shape kept (a picture the card can draw into).
SurfaceSize held_to_side(SurfaceSize size, int largest);
// Whether two settings ask for the same window (mode and size), and for the same pace of frames.
bool same_shape(const DisplaySettings& a, const DisplaySettings& b);
bool same_pace(const DisplaySettings& a, const DisplaySettings& b);
// A frame cap held to what a cap can be: kNoFrameCap or 1..kMostFramesPerSecond.
int held_fps_cap(int cap);

// The settings as the user's settings file keeps them, and as scripts see them (Settings):
//   {"window_mode": "windowed", "width": 1280, "height": 720, "render_scale": 1.0, "vsync": true,
//    "fps_cap": 60, "quality": "ultra", "volume": 1.0, "music_volume": 1.0, "effects_volume": 1.0,
//    "voice_volume": 1.0, "ui_scale": 1.0,
//    "custom_quality": {"msaa": 8, "antialias": true, "shadow_cascades": 4, "shadow_distance": 1.0,
//                       "local_shadows": 4, "scatter_density": 1.0, "scatter_distance": 1.0, "sky_detail": 1.0,
//                       "ambient_occlusion": 1.0, "bloom": 1.0, "level_detail": 1.0,
//                       "scene_resolution": 1.0}}
nlohmann::json display_json(const DisplaySettings& display);
// The same as kept in the user's settings file: without the quality, unless it was chosen (the
// device's own is picked again on the next run, maybe on a better card).
nlohmann::json kept_display_json(const DisplaySettings& display);
// `base` with what `json` says in place of its own: whatever is missing, or is not what it should
// be, stays as `base` has it; what is out of range is held to the range. A quality named is a
// quality chosen.
DisplaySettings display_from_json(const nlohmann::json& json, DisplaySettings base);

// Sizes a window can take on a monitor of `monitor`'s size: the usual ones that fit, smallest
// first, and the monitor's own.
std::vector<SurfaceSize> window_sizes_for(SurfaceSize monitor);

}  // namespace redgem
