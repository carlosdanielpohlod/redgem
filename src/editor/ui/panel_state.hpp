#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "core/import_settings.hpp"
#include "core/log.hpp"
#include "editor/edit_stream.hpp"
#include "editor/inspector_logic.hpp"
#include "editor/selection.hpp"

// What the panels remember between frames: the hierarchy's search, half-typed names, open
// dialogs, which messages the console lists. One of these belongs to each editor, so nothing
// carries over from one game to the next, nor from one editor to another.
namespace redgem::ui {

struct HierarchyState {
  std::string filter;           // the search field
  std::vector<int> rows;        // the objects of the rows listed last frame, top to bottom (for Shift-click)
  std::vector<int> rows_drawn;  // the same, as this frame lists them
  GroupPress press;             // a press on a row of a selection of several, until the button is up
};

// What a text field of the Inspector is doing.
struct TextFieldState {
  std::string buffer;
  std::string original;
  int object = kNoIndex;  // the object the field showed when typing started
  bool editing = false;
};

struct InspectorState {
  EditStream edits;                                    // the drag in progress, as one undo step
  std::map<unsigned int, TextFieldState> text_fields;  // by widget id
  std::string new_script_name;                         // Add Component > Script
  std::string new_property_key;                        // Add Component > Property
  int new_property_type = 0;                           // of the kinds the menu offers
  inspector_logic::GroupTargets group_tag;             // whom the Tag of several objects is typed for
};

// The folders of a game the Project panel lists.
enum class ProjectFolder { Scripts, Models, Sounds, Scenes, Images, Prefabs };

// The asset the Inspector shows while no object is selected (a click on a model, a picture or a
// sound in the Project panel), and its import settings as edited and not yet applied.
struct AssetState {
  std::string folder;          // the game's folder it is in ("models"); empty for none
  std::string name;            // its tile's name inside that folder ("trees/oak.glb"; a sound's has no extension)
  std::filesystem::path file;  // the file itself
  std::optional<import_settings::Settings> draft;
  std::string problem;  // why its settings cannot be read, or why the last edit was refused
};

struct ProjectState {
  std::string new_prefab_name;
  std::string new_script_name;
  ProjectFolder folder = ProjectFolder::Scripts;  // the one whose files are shown
  AssetState asset;
};

// Which kinds of messages the Console lists (the buttons at its top toggle them).
struct ConsoleFilters {
  bool info = true;
  bool warnings = true;
  bool errors = true;

  bool shows(log::Level level) const {
    if (level == log::Level::Error) return errors;
    return level == log::Level::Warning ? warnings : info;
  }
};

struct ConsoleState {
  ConsoleFilters filters;
};

// The Story panel: the dialogues and quests its lists showed when last opened, and those picked.
struct StoryState {
  std::vector<std::string> dialogues;
  std::vector<std::string> quests;
  std::string dialogue;
  std::string quest;
};

// The Menu panel: the layer edited, and whether the panel has the keyboard (Ctrl+Z then undoes its
// changes, not the scene's).
struct MenuThemeState {
  std::string screen;  // empty: the menus' theme, every screen's
  bool focused = false;
};

struct ScriptTabsState {
  std::string pending_close;  // a tab closed with unsaved changes, waiting for the dialog
};

struct PanelState {
  HierarchyState hierarchy;
  InspectorState inspector;
  ProjectState project;
  ConsoleState console;
  StoryState story;
  MenuThemeState menu_theme;
  ScriptTabsState script_tabs;
};

// Another scene opens: what the panels held of the last one's objects goes (the search, half-typed
// names, a streamed edit, which would land on the new scene's objects), without touching the new
// scene. What is the game's (the Project panel, the Console, the script tabs) stays.
inline void forget_scene(PanelState& state) {
  state.hierarchy = HierarchyState{};
  state.inspector = InspectorState{};
}

}  // namespace redgem::ui
