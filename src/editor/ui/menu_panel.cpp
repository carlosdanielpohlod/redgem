// The Menu panel: how the game's menus look (game.json's "menu" section, see
// editor/menu_theme_edit.hpp), key by key, for every screen or for one. Its fields are drawn from
// the keys the engine's theme has (editor/menu_preview.hpp): each shows what the screen is drawn
// with now, its own layer's value marked, which × gives back to the layer under it. Every change
// is an undo step written to game.json; Preview plays the game with a screen of its menu open,
// which shows every change as it is made.

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "core/log.hpp"
#include "core/translations.hpp"
#include "editor/editor_config.hpp"
#include "editor/menu_preview.hpp"
#include "editor/menu_theme_edit.hpp"
#include "editor/project_files.hpp"
#include "editor/ui/labels.hpp"
#include "editor/ui/panels.hpp"
#include "editor/ui/style.hpp"

namespace redgem::ui {
namespace {

using Path = std::vector<std::string>;
using Change = std::optional<MenuJson>;  // a field's new value, when it was changed

constexpr int kChannels = 3;
constexpr float kChannelTop = 255.0f;
constexpr const char* kHexFormat = "#%02x%02x%02x";
constexpr std::size_t kHexLength = 7;  // "#rrggbb"
constexpr int kHexBase = 16;
constexpr int kHexDigits = 2;
constexpr std::size_t kTextLength = 256;
constexpr int kMarginSides = 4;
constexpr int kPointParts = 3;
constexpr std::size_t kGradientColors = 2;  // its top's and its bottom's
constexpr float kNumberStep = 0.5f;
constexpr float kPointStep = 0.1f;   // meters
constexpr float kLeastSize = 0.01f;  // a size is above 0
constexpr int kAlphaTop = 255;
constexpr double kShownScale = 100.0;         // numbers are kept to two decimals, as their fields show them
constexpr const char* kStartColor = "black";  // an optional color given a value
constexpr float kStartSize = 100.0f;          // an optional size given a value
constexpr const char* kTitleScreen = "title";

// What every field is drawn with.
struct Fields {
  MenuThemeEdit& edit;
  const ThemeSchema& schema;
  const ProjectFiles& files;
  // cppcheck-suppress uninitMemberVarNoCtor ; a reference: whoever makes one has to give it
  const std::string& screen;  // the layer edited: "" for every screen's
};

// A key, its path in the theme, and what the screen is drawn with now.
struct Field {
  const ThemeKey& key;
  Path path;
  MenuJson value;
};

bool has_key(const MenuJson& json, const std::string& key) { return json.is_object() && json.contains(key); }

const MenuJson* at_path(const MenuJson& json, const Path& path) {
  const MenuJson* at = &json;
  for (const std::string& key : path) {
    if (!has_key(*at, key)) return nullptr;
    at = &at->at(key);
  }
  return at;
}

// This layer's value, else the menus' theme's (under a screen's own), else the engine's.
MenuJson shown(const Fields& fields, const Path& path) {
  if (const MenuJson* own = fields.edit.value_at({fields.screen, path})) return *own;
  const MenuJson* menus = fields.screen.empty() ? nullptr : fields.edit.value_at({"", path});
  if (menus != nullptr) return *menus;
  const MenuJson* engine = at_path(fields.schema.defaults, path);
  return engine != nullptr ? *engine : MenuJson();
}

std::string text_of(const MenuJson& value) { return value.is_string() ? value.get<std::string>() : std::string(); }

float number_of(const MenuJson& value) { return value.is_number() ? value.get<float>() : 0.0f; }

// The number at a place of a list; 0 past its end, or for what is no list.
float number_at(const MenuJson& list, std::size_t at) {
  return list.is_array() && at < list.size() ? number_of(list[at]) : 0.0f;
}

// A number as its field shows it (two decimals), not the float it was dragged as.
MenuJson rounded(float value) { return std::round(static_cast<double>(value) * kShownScale) / kShownScale; }

bool is_hex_color(const std::string& text) { return text.size() == kHexLength && text[0] == '#'; }

bool is_rgb(const MenuJson& channels) { return channels.is_array() && channels.size() == kChannels; }

bool is_gradient(const MenuJson& value) { return value.is_array() && value.size() == kGradientColors; }

// "#rrggbb" as [r, g, b]; null for a text that is not one.
MenuJson hex_channels(const std::string& text) {
  if (!is_hex_color(text)) return MenuJson();
  MenuJson channels = MenuJson::array();
  for (int at = 0; at < kChannels; ++at) {
    const std::string digits = text.substr(1 + static_cast<std::size_t>(at * kHexDigits), kHexDigits);
    channels.push_back(std::strtol(digits.c_str(), nullptr, kHexBase));
  }
  return channels;
}

// A color as the picker takes it (0 to 1 each): a name of the theme's colors, "#rrggbb" or [r, g, b].
std::array<float, kChannels> rgb_of(const MenuJson& value, const MenuJson& named) {
  const std::string name = text_of(value);
  MenuJson channels = value;
  if (!name.empty()) channels = named.contains(name) ? named.at(name) : hex_channels(name);
  std::array<float, kChannels> rgb{};
  if (!is_rgb(channels)) return rgb;
  for (int at = 0; at < kChannels; ++at) rgb[at] = number_of(channels[at]) / kChannelTop;
  return rgb;
}

int channel_of(float share) { return static_cast<int>(std::lround(share * kChannelTop)); }

MenuJson hex_of(const std::array<float, kChannels>& rgb) {
  const auto [red, green, blue] = rgb;
  char text[kHexLength + 1];
  std::snprintf(text, sizeof(text), kHexFormat, channel_of(red), channel_of(green), channel_of(blue));
  return MenuJson(text);
}

Change color_picker(const char* id, const MenuJson& value, const MenuJson& named) {
  std::array<float, kChannels> rgb = rgb_of(value, named);
  if (!ImGui::ColorEdit3(id, rgb.data(), ImGuiColorEditFlags_NoInputs)) return std::nullopt;
  return hex_of(rgb);
}

Change color_field(const Fields& fields, const Field& field) {
  Change picked = color_picker("##color", field.value, fields.schema.colors);
  const std::string name = text_of(field.value);
  if (!name.empty()) {
    ImGui::SameLine();
    ImGui::TextColored(muted_color(), "%s", name.c_str());
  }
  return picked;
}

bool either_changed(const Change& one, const Change& other) { return one.has_value() || other.has_value(); }

// A gradient's top and bottom.
Change colors_field(const Fields& fields, const Field& field) {
  MenuJson colors = is_gradient(field.value) ? field.value : MenuJson::array({kStartColor, kStartColor});
  const Change top = color_picker("##top", colors[0], fields.schema.colors);
  ImGui::SameLine();
  const Change bottom = color_picker("##bottom", colors[1], fields.schema.colors);
  if (!either_changed(top, bottom)) return std::nullopt;
  if (top) colors[0] = *top;
  if (bottom) colors[1] = *bottom;
  return colors;
}

// How far a number may go, and how fast a drag moves it.
struct NumberRange {
  float step;
  float least;
  float most;  // (least and most both 0: no bounds)
};

NumberRange range_of(const std::string& kind) {
  if (kind == "size") return {kNumberStep, kLeastSize, FLT_MAX};
  if (kind == "count") return {kNumberStep, 0.0f, FLT_MAX};
  return {kNumberStep, 0.0f, 0.0f};
}

Change number_field(const Fields&, const Field& field) {
  float number = number_of(field.value);
  const NumberRange range = range_of(field.key.kind);
  if (!ImGui::DragFloat("##number", &number, range.step, range.least, range.most, "%.2f")) return std::nullopt;
  return rounded(number);
}

Change share_field(const Fields&, const Field& field) {
  float share = number_of(field.value);
  if (!ImGui::SliderFloat("##share", &share, 0.0f, 1.0f, "%.2f")) return std::nullopt;
  return rounded(share);
}

Change alpha_field(const Fields&, const Field& field) {
  int alpha = static_cast<int>(number_of(field.value));
  if (!ImGui::SliderInt("##alpha", &alpha, 0, kAlphaTop)) return std::nullopt;
  return MenuJson(alpha);
}

// Whether a picker shows its `none` text: nothing is picked, and the key may be nothing.
bool shows_none(const std::string& current, const char* none) { return current.empty() && none != nullptr; }

// One of the names a key takes, or (with a `none` text) nothing.
Change name_picker(const std::string& current, const std::vector<std::string>& names, const char* none) {
  const char* preview = shows_none(current, none) ? none : current.c_str();
  if (!ImGui::BeginCombo("##names", preview)) return std::nullopt;
  Change picked;
  if (none != nullptr && ImGui::Selectable(none, current.empty())) picked = MenuJson();
  for (const std::string& name : names) {
    if (ImGui::Selectable(name.c_str(), name == current)) picked = MenuJson(name);
  }
  ImGui::EndCombo();
  return picked;
}

Change enum_field(const Fields&, const Field& field) {
  return name_picker(text_of(field.value), field.key.names, nullptr);
}

bool is_face_list(const MenuJson& value) { return value.is_array() && !value.empty(); }

// Whether a face picked goes in place of a list's first (the engine's own font replaces the list).
bool replaces_first_face(const MenuJson& value, const MenuJson& picked) {
  return is_face_list(value) && !picked.is_null();
}

// A font: a face of fonts/, or the engine's own. Of a list of faces the first is picked, and the
// others (the faces for what it has no letters for) stay.
Change font_field(const Fields& fields, const Field& field) {
  const MenuJson& value = field.value;
  const MenuJson& first = is_face_list(value) ? value[0] : value;
  Change picked = name_picker(text_of(first), fields.files.fonts, tr("editor.menu_theme.engine_font"));
  if (!picked) return std::nullopt;
  if (!replaces_first_face(value, *picked)) return picked;
  MenuJson faces = value;
  faces[0] = *picked;
  return faces;
}

// The pictures of images/ by the names a theme gives them (their file's, without its extension).
std::vector<std::string> picture_names(const ProjectFiles& files) {
  std::vector<std::string> names;
  names.reserve(files.images.size());
  for (const std::string& file : files.images) names.push_back(std::filesystem::path(file).stem().string());
  return names;
}

Change image_field(const Fields& fields, const Field& field) {
  return name_picker(text_of(field.value), picture_names(fields.files), tr("editor.menu_theme.none"));
}

Change sound_field(const Fields& fields, const Field& field) {
  return name_picker(text_of(field.value), fields.files.sounds, tr("editor.menu_theme.none"));
}

// A text; an empty one is none, where the key may be none (else it is not taken).
Change text_field(const Fields&, const Field& field) {
  std::array<char, kTextLength> text{};
  std::snprintf(text.data(), text.size(), "%s", text_of(field.value).c_str());
  if (!ImGui::InputText("##text", text.data(), text.size())) return std::nullopt;
  const std::string typed = text.data();
  if (typed.empty()) return field.key.optional ? Change(MenuJson()) : std::nullopt;
  return MenuJson(typed);
}

Change margins_field(const Fields&, const Field& field) {
  std::array<float, kMarginSides> sides{};
  for (int side = 0; side < kMarginSides; ++side) {
    sides[side] = field.value.is_array() ? number_at(field.value, side) : number_of(field.value);
  }
  if (!ImGui::DragFloat4("##margins", sides.data(), kNumberStep, 0.0f, FLT_MAX, "%.0f")) return std::nullopt;
  MenuJson margins = MenuJson::array();
  for (const float side : sides) margins.push_back(rounded(side));
  return margins;
}

Change point_editor(const char* id, const MenuJson& point) {
  std::array<float, kPointParts> parts{};
  for (int part = 0; part < kPointParts; ++part) parts[part] = number_at(point, part);
  if (!ImGui::DragFloat3(id, parts.data(), kPointStep)) return std::nullopt;
  MenuJson moved = MenuJson::array();
  for (const float part : parts) moved.push_back(rounded(part));
  return moved;
}

Change point_field(const Fields&, const Field& field) { return point_editor("##point", field.value); }

// One point of a path: moved, or (its button pressed) taken away.
Change point_row(MenuJson points, std::size_t at) {
  ImGui::PushID(static_cast<int>(at));
  const Change moved = point_editor("##point", points[at]);
  ImGui::SameLine();
  const bool removed = icon_button(ICON_FA_TRASH, tr("editor.menu_theme.remove_point"));
  ImGui::PopID();
  if (removed) {
    points.erase(at);
    return points;
  }
  if (!moved) return std::nullopt;
  points[at] = *moved;
  return points;
}

// A camera path's points, each moved or taken away, and one more added after the last.
Change points_field(const Fields&, const Field& field) {
  const MenuJson points = field.value.is_array() ? field.value : MenuJson::array();
  Change changed;
  for (std::size_t at = 0; at < points.size(); ++at) {
    const Change row = point_row(points, at);
    if (!changed) changed = row;  // (one change a frame: the first)
  }
  if (!ImGui::Button(icon_label(ICON_FA_PLUS, "editor.menu_theme.add_point"))) return changed;
  MenuJson longer = points;
  longer.push_back(points.empty() ? MenuJson::array({0, 0, 0}) : points.back());
  return longer;
}

MenuJson with_icon(MenuJson icons, const std::string& option, const MenuJson& picture) {
  if (picture.is_null()) {
    icons.erase(option);
  } else {
    icons[option] = picture;
  }
  return icons;
}

// An icon for each of the menus' own options: a picture of images/, or none.
Change icons_field(const Fields& fields, const Field& field) {
  const MenuJson icons = field.value.is_object() ? field.value : MenuJson::object();
  const std::vector<std::string> pictures = picture_names(fields.files);
  Change changed;
  for (const std::string& option : fields.schema.option_ids) {
    ImGui::PushID(option.c_str());
    ImGui::TextColored(muted_color(), "%s", option.c_str());
    ImGui::SameLine();
    const Change picked = name_picker(text_of(icons.value(option, MenuJson())), pictures, tr("editor.menu_theme.none"));
    ImGui::PopID();
    if (picked) changed = with_icon(changed ? *changed : icons, option, *picked);
  }
  return changed;
}

using Widget = Change (*)(const Fields&, const Field&);

struct KindWidget {
  const char* kind;
  Widget widget;
};

constexpr KindWidget kWidgets[] = {{"color", color_field},   {"colors", colors_field},   {"size", number_field},
                                   {"count", number_field},  {"number", number_field},   {"share", share_field},
                                   {"alpha", alpha_field},   {"enum", enum_field},       {"font", font_field},
                                   {"image", image_field},   {"sound", sound_field},     {"text", text_field},
                                   {"group", text_field},    {"margins", margins_field}, {"point", point_field},
                                   {"points", points_field}, {"icons", icons_field}};

Widget widget_of(const std::string& kind) {
  for (const KindWidget& entry : kWidgets) {
    if (kind == entry.kind) return entry.widget;
  }
  return nullptr;
}

// Whether a key that may be nothing says so with a box (the kinds that name a file, or a text, say
// so in their own field).
bool boxed_optional(const ThemeKey& key) {
  return key.optional && (key.kind == "color" || key.kind == "size" || key.kind == "point");
}

MenuJson start_value(const std::string& kind) {
  if (kind == "color") return kStartColor;
  if (kind == "size") return kStartSize;
  return MenuJson::array({0, 0, 0});
}

// A box that gives the key a value or takes it to none, then (with a value) its field.
Change optional_widget(const Fields& fields, const Field& field, Widget widget) {
  bool given = !field.value.is_null();
  if (ImGui::Checkbox("##given", &given)) return given ? start_value(field.key.kind) : MenuJson();
  if (!given) return std::nullopt;
  ImGui::SameLine();
  ImGui::SetNextItemWidth(-FLT_MIN);
  return widget(fields, field);
}

Change field_widget(const Fields& fields, const Field& field) {
  const Widget widget = widget_of(field.key.kind);
  if (widget == nullptr) {
    ImGui::TextColored(muted_color(), "%s", field.value.dump().c_str());
    return std::nullopt;
  }
  return boxed_optional(field.key) ? optional_widget(fields, field, widget) : widget(fields, field);
}

// The key's name (marked when this layer sets it), and × to give it back to the layer under it.
bool key_label(const std::string& name, bool own) {
  ImGui::AlignTextToFramePadding();
  ImGui::TextColored(own ? accent_color() : muted_color(), "%s", name.c_str());
  ImGui::SameLine(ImGui::GetFontSize() * editor_config::kMenuLabelWidth);
  const bool cleared = own && icon_button(ICON_FA_XMARK, tr("editor.menu_theme.clear"));
  if (own) ImGui::SameLine();
  ImGui::SetNextItemWidth(-FLT_MIN);
  return cleared;
}

void draw_key(const Fields& fields, const ThemeKey& key, const Path& path) {
  ImGui::PushID(key.name.c_str());
  const ThemePlace place{fields.screen, path};
  const bool own = fields.edit.value_at(place) != nullptr;
  const bool cleared = key_label(key.name, own);
  const Change changed = field_widget(fields, Field{key, path, shown(fields, path)});
  ImGui::PopID();
  if (cleared) return fields.edit.clear(place);
  if (!changed) return;
  if (!fields.edit.set(place, *changed, true))
    log::warning(tr("editor.menu_theme.not_settable"));  // a drag: one change
}

void draw_keys(const Fields& fields, const std::vector<ThemeKey>& keys, const Path& under);

// (A section's keys are told apart from another's of the same name: background.image, logo.image.)
void draw_section(const Fields& fields, const ThemeKey& section, const Path& path, bool top) {
  const bool open = top ? ImGui::CollapsingHeader(section.name.c_str()) : ImGui::TreeNode(section.name.c_str());
  if (!open) return;
  ImGui::PushID(section.name.c_str());
  draw_keys(fields, section.keys, path);
  ImGui::PopID();
  if (!top) ImGui::TreePop();
}

void draw_keys(const Fields& fields, const std::vector<ThemeKey>& keys, const Path& under) {
  for (const ThemeKey& key : keys) {
    Path path = under;
    path.push_back(key.name);
    key.section() ? draw_section(fields, key, path, under.empty()) : draw_key(fields, key, path);
  }
}

// The layers that can be edited: every screen's, then each screen's own.
std::vector<std::string> screen_names(const MenuThemeEdit& edit, const ThemeSchema& schema) {
  std::vector<std::string> names = schema.screens;
  for (const std::string& name : edit.screens()) {
    if (std::find(names.begin(), names.end(), name) == names.end()) names.push_back(name);
  }
  return names;
}

void draw_layer_picker(const MenuThemeEdit& edit, const ThemeSchema& schema, MenuThemeState& state) {
  const char* all = tr("editor.menu_theme.all_screens");
  ImGui::SetNextItemWidth(ImGui::GetFontSize() * editor_config::kMenuLayerWidth);
  if (!ImGui::BeginCombo("##layer", state.screen.empty() ? all : state.screen.c_str())) return;
  if (ImGui::Selectable(all, state.screen.empty())) state.screen.clear();
  for (const std::string& name : screen_names(edit, schema)) {
    if (ImGui::Selectable(name.c_str(), name == state.screen)) state.screen = name;
  }
  ImGui::EndCombo();
}

// The screen a preview shows: the one edited, or the title screen while every screen's is.
std::string previewed(const MenuThemeState& state) { return state.screen.empty() ? kTitleScreen : state.screen; }

void draw_history_buttons(MenuThemeEdit& edit) {
  ImGui::BeginDisabled(!edit.can_undo());
  if (icon_button(ICON_FA_ROTATE_LEFT, tr("editor.menu_theme.undo"))) edit.undo();
  ImGui::EndDisabled();
  ImGui::SameLine();
  ImGui::BeginDisabled(!edit.can_redo());
  if (icon_button(ICON_FA_ROTATE_RIGHT, tr("editor.menu_theme.redo"))) edit.redo();
  ImGui::EndDisabled();
}

// Preview (or Stop the preview); a preview follows the screen edited.
void draw_preview_button(const MenuPreview& preview, const MenuThemeState& state, MenuPanelResult& result) {
  if (preview.screen().empty()) {
    if (ImGui::Button(icon_label(ICON_FA_PLAY, "editor.menu_theme.preview"))) result.preview = previewed(state);
    return;
  }
  if (preview.screen() != previewed(state)) result.preview = previewed(state);
  if (ImGui::Button(icon_label(ICON_FA_STOP, "editor.menu_theme.stop_preview"))) result.stop_preview = true;
}

void draw_toolbar(MenuThemeEdit& edit, const MenuPreview& preview, const ThemeSchema& schema, MenuThemeState& state,
                  MenuPanelResult& result) {
  draw_layer_picker(edit, schema, state);
  ImGui::SameLine();
  draw_preview_button(preview, state, result);
  ImGui::SameLine();
  draw_history_buttons(edit);
}

void draw_problems(MenuPreview& preview, const MenuThemeEdit& edit) {
  for (const std::string& problem : preview.problems(edit.menu(), edit.version())) {
    ImGui::TextColored(warning_color(), "%s", problem.c_str());
  }
  for (const std::string* error : {&preview.error(), &preview.show_error(), &edit.save_error()}) {
    if (!error->empty()) ImGui::TextColored(error_color(), "%s", error->c_str());
  }
}

// Ctrl+Z and Ctrl+Shift+Z (or Ctrl+Y) undo and redo the panel's changes while it has the keyboard.
void use_history_keys(MenuThemeEdit& edit) {
  if (ImGui::GetIO().WantTextInput) return;
  if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Z)) edit.undo();
  if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z)) edit.redo();
  if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Y)) edit.redo();
}

// Once nothing is held (a drag let go), the next change is a step of its own, and game.json gets
// what changed.
void settle(MenuThemeEdit& edit) {
  if (ImGui::IsAnyItemActive()) return;
  edit.end_gesture();
  if (!edit.save_due()) return;
  std::string error;
  if (!edit.save(error)) log::error("game.json: " + error);  // (once: shown in the panel until it is written)
}

void draw_body(MenuThemeEdit& edit, MenuPreview& preview, const ProjectFiles& files, MenuThemeState& state,
               MenuPanelResult& result) {
  const ThemeSchema* schema = preview.schema();
  if (schema == nullptr) {
    ImGui::TextColored(error_color(), "%s", preview.error().c_str());
    return;
  }
  draw_toolbar(edit, preview, *schema, state, result);
  draw_problems(preview, edit);
  ImGui::Separator();
  draw_keys(Fields{edit, *schema, files, state.screen}, schema->keys, {});
}

}  // namespace

MenuPanelResult draw_menu_theme(MenuThemeEdit& edit, MenuPreview& preview, const ProjectFiles& files,
                                MenuThemeState& state) {
  MenuPanelResult result;
  edit.reload_if_changed();
  // (Only a tab in front is drawn: the engine its fields are asked of starts when it is first shown.)
  const bool shown = ImGui::Begin(window_title(editor_config::kMenuThemeTitle, editor_config::kMenuThemeWindow));
  state.focused = shown && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
  if (state.focused) use_history_keys(edit);
  if (shown) draw_body(edit, preview, files, state, result);
  ImGui::End();
  settle(edit);
  return result;
}

}  // namespace redgem::ui
