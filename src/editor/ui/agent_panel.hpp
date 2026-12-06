#pragma once

// The Agent panel: a conversation with a coding agent (Claude Code, Codex, or one of the user's
// own) beside the scene, as a coding assistant's chat shows it. The agent runs as its own program
// through an Agent Client Protocol adapter, works in the game's folder, and gets the editor's MCP
// tools to see and change the open scene.

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <memory>
#include <string>
#include <vector>

#include "editor/agent/agent_connection.hpp"
#include "editor/agent/agent_profiles.hpp"
#include "editor/agent/markdown_blocks.hpp"
#include "editor/agent/session_history.hpp"
#include "editor/voice/voice_input.hpp"

struct ImGuiInputTextCallbackData;

namespace redgem::ui {

// What the agent is working on, as the line over the message box says it.
struct AgentContext {
  std::string object;  // the selected object's name; empty when nothing is selected
  std::string scene;   // the open scene's name
};

// The example prompts the empty panel offers (see AgentPanel::use_example).
inline constexpr std::size_t kAgentExamples = 3;

// What the panel is given by the editor.
struct AgentPanelSetup {
  std::filesystem::path game;         // the folder the agent works in
  std::filesystem::path agents_file;  // where the list of agents is kept
  std::string client_version;
  // The MCP servers a new session gets (the editor's live tools); empty, with why, when none.
  std::function<std::vector<agent::McpServer>(std::string& error)> tool_servers;
  // The selected objects as `redgem scene get` describes them, one text each.
  std::function<std::vector<std::string>()> selection_text;
  // What the line over the message box tells of the selection and the scene.
  std::function<AgentContext()> context;
  agent::ProgramFinder find = agent::find_program;
  // Where the game's past conversations are kept (empty: none are, and there is no history).
  std::filesystem::path sessions_file;
  // Whether the game's last conversation comes back as the panel opens.
  bool reopen_last = false;
  // Voice input (dictation into the message box); none when its settings file is empty.
  voice::VoiceSetup voice;
};

// What the panel remembers of an agent's answer already read as markdown: it is read again only
// when more of it came.
struct ParsedText {
  std::size_t length = 0;
  double when = -1.0;  // ImGui's time when it was read
  std::vector<agent::Block> blocks;
};

// The settings popup's copy of the agents, edited before it is kept.
struct AgentSettings {
  std::vector<agent::AgentProfile> agents;
  std::size_t selected = 0;
  std::string arguments;    // the selected agent's, a line each
  std::string environment;  // NAME=value, a line each
  std::string error;
  voice::VoiceSettings voice;
};

class AgentPanel {
 public:
  explicit AgentPanel(AgentPanelSetup setup);
  ~AgentPanel();
  AgentPanel(const AgentPanel&) = delete;
  AgentPanel& operator=(const AgentPanel&) = delete;

  // Takes in what the agent sent; once a frame, whether the panel is shown or not.
  void poll();
  // The dockable window; `header` draws first in it (the right panel's tabs).
  void draw(const std::function<void()>& header = {});

  // What its buttons do, for the editor's tests as much as for the buttons.
  void pick(std::size_t agent);
  // A new conversation, or the past one `past_session` names (session/load).
  void start_session(const std::string& past_session = "");
  // A past conversation of the game, with the agent it was had with.
  void open_past(const agent::PastSession& session);
  const std::vector<agent::PastSession>& past_sessions() const { return past_; }
  bool send(const std::string& text);
  void stop();
  void attach_selection();
  void end_session();
  // Puts one of the empty panel's example prompts into the message box, to send or change.
  void use_example(std::size_t example);
  // The message box takes the keyboard when it is next drawn.
  void focus_input() { focus_input_ = true; }
  // The game's last conversation comes back now, if it is still to (the user opened the Agent).
  void reopen_last() { reopen_if_pending(); }
  // A prompt was sent from this panel since it was made.
  bool prompted() const { return prompted_; }

  const std::vector<agent::AgentProfile>& agents() const { return agents_; }
  std::size_t picked() const { return picked_; }
  // The conversation running (nullptr before the first session, or after a failed start's error).
  agent::AgentConnection* connection() { return connection_.get(); }
  // Why a session could not start (the adapter missing, the editor's tools unavailable).
  const std::string& start_error() const { return start_error_; }
  const std::vector<std::string>& attached() const { return attached_; }
  // What the message box holds.
  const std::string& input() const { return input_; }
  // Voice input (nullptr when there is none).
  voice::VoiceInput* voice() { return voice_.get(); }

 private:
  void give_back_queued();
  void take_back_returned();
  bool pickable(std::size_t agent) const;
  bool wants_login() const;
  bool shows_hint() const;
  void send_input();
  void draw_toolbar();
  void draw_history();
  void draw_history_list();
  bool is_current(const agent::PastSession& session) const;
  std::vector<agent::AgentProfile>::const_iterator agent_named(const std::string& name) const;
  bool reopen_if_pending();
  bool queue(const std::string& text);
  void start_over();
  bool can_reopen_last() const;
  void note_prompt(const std::string& text);
  bool prompt_now(const std::string& text);
  void draw_agent_picker();
  void draw_status();
  void draw_problem();
  void draw_transcript();
  void draw_entries(agent::AgentClient& client);
  void draw_entry(agent::AgentClient& client, std::size_t index);
  void draw_or_pass(agent::AgentClient& client, std::size_t index);
  void forget_before(std::size_t first);
  void forget_heights_if_resized();
  static void draw_text_entry(const agent::Entry& entry);
  static void answer(agent::AgentClient& client, std::size_t index, const std::optional<std::string>& option);
  void draw_welcome();
  void take_example();
  bool draw_prompt_box();
  void draw_examples();
  void draw_context();
  void draw_composer();
  void draw_attachments();
  void draw_input();
  void draw_actions();
  void draw_settings();
  void draw_settings_buttons();
  void open_settings();
  void keep_settings();
  bool can_send() const;
  bool running() const;
  bool live() const;
  const std::vector<agent::Block>& markdown(std::size_t entry, const std::string& text);
  // Voice input (agent_voice_view.cpp).
  void poll_voice();
  void handle_voice_keys();
  void let_go_of_input();
  void take_dictated();
  static int follow_cursor(ImGuiInputTextCallbackData* data);
  void draw_voice_button();
  bool draw_voice_status();
  bool draw_voice_error();
  void draw_recording();
  void draw_download_progress();
  void draw_voice_offer();
  void draw_voice_settings();
  void draw_model_status();
  bool keep_voice_settings();

  AgentPanelSetup setup_;
  std::vector<agent::AgentProfile> agents_;
  std::size_t picked_ = 0;
  std::unique_ptr<agent::AgentConnection> connection_;
  std::string start_error_;
  std::string input_;
  std::string returned_;  // a queued prompt given back, put into the box when it is next drawn
  std::string queued_;    // a prompt sent before the session was ready, sent once it is
  std::string hint_;      // a word under the prompt box (nothing selected to attach)
  bool focus_input_ = false;
  std::vector<std::string> attached_;         // context for the next prompt
  std::map<std::size_t, ParsedText> parsed_;  // by entry number
  std::map<std::size_t, float> heights_;      // how tall each entry was last drawn, by number
  float measured_scale_ = 0.0f;
  float measured_width_ = 0.0f;           // the width those heights were measured at
  std::vector<agent::PastSession> past_;  // the game's past conversations, newest first
  // The conversation's title (from its first message), and the session it belongs to.
  struct Title {
    std::string session;
    std::string text;
  };
  Title title_;
  bool reopen_pending_ = false;  // the game's last conversation comes back when the Agent is first opened or used
  AgentSettings settings_;
  bool settings_open_ = false;
  std::unique_ptr<voice::VoiceInput> voice_;
  std::string dictated_;                     // dictated text, put into the box when it is next drawn
  std::size_t cursor_ = std::string::npos;   // where the box's cursor was last (npos: at its end)
  std::optional<std::size_t> place_cursor_;  // where it goes as the box is next edited
  bool shortcut_held_ = false;               // Ctrl+Space pressed and not let go yet
  bool prompted_ = false;
  bool reopened_ = false;  // the connection is the last conversation brought back, which may yet fail
  std::string example_;    // an example prompt picked, put into the box when it is next drawn
};

}  // namespace redgem::ui
