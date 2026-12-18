// Part of EditorApp: the panels that work beside the scene. The Agent panel, given what the editor
// hands an agent, the Story panel's runs and the Changes panel.

#include "editor/editor_app.hpp"
#include "editor/story_preview.hpp"

namespace redgem {

void EditorApp::make_agent_panel(const AgentHooks& hooks) {
  ui::AgentPanelSetup setup;
  setup.game = session_->game_dir();
  setup.agents_file = hooks.agents_file.empty() ? agent::agents_file() : hooks.agents_file;
  setup.client_version = hooks.client_version;
  setup.sessions_file = hooks.sessions_file;
  setup.reopen_last = hooks.reopen_last_session;
  setup.voice = hooks.voice;
  if (hooks.tool_servers) {
    setup.tool_servers = [this, servers = hooks.tool_servers](std::string& error) { return servers(*this, error); };
  }
  setup.selection_text = [this, describe = hooks.describe_object] { return selection_text(describe); };
  setup.context = [this] { return agent_context(); };
  agent_panel_ = std::make_unique<ui::AgentPanel>(std::move(setup));
}

void EditorApp::make_panels(const AgentHooks& hooks) {
  story_ = std::make_unique<StoryPreview>(session_->game_dir());
  menu_theme_ = std::make_unique<MenuThemeEdit>(session_->game_dir());
  menu_preview_ = std::make_unique<MenuPreview>(session_->game_dir());
  make_agent_panel(hooks);
  make_changes_panel();
}

void EditorApp::make_changes_panel() {
  ui::ChangesPanelSetup setup;
  setup.game = session_->game_dir();
  setup.save_open_work = [this] {
    if (session_->document().dirty()) save();
  };
  changes_panel_ = std::make_unique<ui::ChangesPanel>(std::move(setup));
}

ui::AgentContext EditorApp::agent_context() const {
  const ObjectId selected = session_->selection();
  const std::string object = selected == kNoObject ? std::string() : session_->document().node(selected).name;
  return {object, session_->scene_name()};
}

std::vector<std::string> EditorApp::selection_text(
    const std::function<std::string(const SceneDesc&, int)>& describe) const {
  std::vector<std::string> texts;
  if (!describe) return texts;
  for (const ObjectId id : session_->selected().ids()) texts.push_back(describe(session_->scene_desc(), id));
  return texts;
}

}  // namespace redgem
