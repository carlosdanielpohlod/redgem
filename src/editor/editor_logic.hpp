#pragma once

// What the editor decides without needing a window: names it shows, where things go in its
// layout, and the math of the Scene view. Kept apart from the drawing code so it can be tested.

#include <array>
#include <filesystem>
#include <string>
#include <vector>

#include "core/math.hpp"
#include "scene/scene_desc.hpp"
#include "scene/shapes/terrain.hpp"
#include "scene/transform.hpp"

namespace redgem::editor_logic {

inline constexpr int kBoxCorners = 8;

// A rectangle of the window, in pixels.
struct Rect {
  float min_x = 0.0f;
  float min_y = 0.0f;
  float max_x = 0.0f;
  float max_y = 0.0f;
};

// --- Names -----------------------------------------------------------------------------------

// "RedGem Editor - <game> - <scene>", with " *" for unsaved changes and " [playing]" while the
// game runs.
std::string window_title(const std::string& game, const std::string& scene, bool unsaved, bool playing);
// The folder Build fills: "<game>-build" for the system the editor runs on, or
// "<game>-build-<target>" for another one.
std::string build_folder_name(const std::string& game, const std::string& target, bool is_host_target);
// "~/RedGemGames/x" reads better than the full home path.
std::string pretty_path(const std::string& path, const std::string& home);
// "~/games/x" as typed in a path field, with the home folder written out.
std::filesystem::path expand_home(const std::filesystem::path& typed, const std::filesystem::path& home);
// "platformer" -> "Platformer".
std::string capitalized(std::string name);
std::string lowercase(std::string text);
// True when `name` contains `wanted` (already lowercase), whatever the case of the name.
bool name_contains(const std::string& name, const std::string& wanted);

// --- Layout ----------------------------------------------------------------------------------

// Where something `size` wide starts so that it sits in the middle of `available`.
float centered_start(float available, float size);
// The dark pill behind the Scene view's hint: in the view's bottom-left corner, around a text of
// `text_width` x `text_height`. The view starts at (view_x, view_y) and is `view_height` tall.
Rect hint_pill(float view_x, float view_y, float view_height, float text_width, float text_height, float scale = 1);
// What the Scene view's hint says: how to move around, how to shape the selected terrain, or who
// has the keyboard while the game plays.
enum class ViewportHint { Fly, TerrainSelected, Sculpting, GameHasKeyboard, ClickTheGame };
struct ViewportState {
  bool playing = false;
  bool focused = false;  // the Scene view has the keyboard
  bool terrain_selected = false;
  bool sculpting = false;  // the terrain brush is on
};
ViewportHint viewport_hint(const ViewportState& state);
// How many tiles `tile_width` wide (with `spacing` between them) fit in a row; at least one.
int tile_columns(float available_width, float spacing, float tile_width);
// Share of the space left of the Hierarchy that the Inspector takes, so that it ends up
// kInspectorWidth of the whole window.
float inspector_split_ratio();

// --- Lists -----------------------------------------------------------------------------------

// Position of `value` in `names`, or `fallback` when it is not one of them.
int index_of(const char* const* names, int count, const std::string& value, int fallback);
// The list without the item at `index`.
std::vector<std::string> without_item(std::vector<std::string> items, std::size_t index);
// The materials a mesh uses, each once, in the order its parts use them.
std::vector<int> materials_of(const MeshDesc& mesh);

// --- Numbers ---------------------------------------------------------------------------------

// The vector with no part below `lowest` (a glow that is never negative).
Vec3 at_least(Vec3 value, float lowest);
// The number at least `least` from zero, on its own side of it (a scale that never reaches zero:
// a negative one mirrors). Zero itself goes to `least`.
float away_from_zero(float value, float least);
Vec3 away_from_zero(Vec3 value, float least);

// --- Scene view ------------------------------------------------------------------------------

// The corners of a box given in an object's local space, in the world. Corner i takes the box's
// maximum on x, y, z where bits 0, 1, 2 of i are set.
std::array<Vec3, kBoxCorners> box_corners(const Transform& world, const Bounds& bounds);
// Where something dropped on the Scene view lands: on the ground (y = 0) under the mouse ray, or
// at `fallback` when the ray aims at the sky or meets the ground too far away.
Vec3 drop_point(Vec3 ray_origin, Vec3 ray_direction, Vec3 fallback);
// A ball around something: what the camera frames.
struct Sphere {
  Vec3 center;
  float radius = 0.0f;
};
// A ball around all of `spheres` (at their middle, wide enough for the farthest), for framing
// several objects. The first one for one; an empty ball for none.
Sphere enclosing(const std::vector<Sphere>& spheres);
// One fly-camera axis from its two keys: -1, 0 or 1.
float fly_axis(bool negative_down, bool positive_down);

// --- Terrain brush ---------------------------------------------------------------------------

// Raise becomes Lower and Lower becomes Raise (holding Shift); the other brushes stay.
SculptMode reversed(SculptMode mode);
// True for the brushes whose amount is a height in meters (Raise, Lower).
bool moves_ground(SculptMode mode);
// How much a brush held for `seconds` does: meters for Raise and Lower, a share for the others.
float brush_amount(SculptMode mode, float strength, float seconds);
// A point of the world in an object's own space, and back.
Vec3 to_local(const Transform& world, Vec3 point);
Vec3 to_world(const Transform& world, Vec3 point);
// A brush given in the world (meters) as the terrain's own grid sees it, whatever its scale.
TerrainBrush local_brush(const Transform& terrain_world, Vec3 world_point, float radius, float amount, SculptMode mode);

// --- Play ------------------------------------------------------------------------------------

// Whether `key` went down since the last frame: the keyboard says it was pressed, or it is among
// the presses queued since then (a quick tap, down and up within one slow frame, leaves only that).
bool key_went_down(int key, bool pressed_now, const std::vector<int>& queued);
// Esc stops a running game unless the user is busy in the editor (typing in a field, a drag, a
// dialog); while the game holds the pointer it always does: Esc is then the only way back.
struct EscapeState {
  bool playing = false;
  bool pointer_captured = false;
  bool busy = false;
};
bool escape_stops_game(const EscapeState& state);

}  // namespace redgem::editor_logic
