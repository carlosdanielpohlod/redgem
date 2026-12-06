#include "editor/ui/agent_panel.hpp"
#include "editor/ui/dpi.hpp"

#include <imgui.h>
#include <imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>

#include <algorithm>
#include <utility>

#include "core/log.hpp"
#include "core/translations.hpp"
#include "editor/editor_config.hpp"
#include "editor/ui/agent_views.hpp"
#include "editor/ui/labels.hpp"
#include "editor/ui/palette.hpp"
#include "editor/ui/style.hpp"

namespace redgem::ui {
namespace {

using agent::AgentState;
using agent::EntryKind;

constexpr int kInputLines = 3;          // how tall the prompt box is, in lines of text
constexpr float kPickerWidth = 150.0f;  // pixels
constexpr float kEntryGap = 6.0f;       // pixels between entries
constexpr const char* kWhitespace = " \t\r\n";
constexpr float kBothSides = 2.0f;              // padding counted above and below
constexpr float kRowsUnderInput = 2.0f;         // the attachments' row and the buttons' row
constexpr float kInputBorder = 1.0f;            // pixels of accent around the message box
constexpr float kWelcomeTitleScale = 1.3f;      // of the font's size
constexpr ImVec2 kExampleAlign{0.0f, 0.5f};     // example prompts read from the left
constexpr ImVec2 kExamplePadding{12.0f, 9.0f};  // pixels
constexpr float kExampleBorder = 1.0f;          // pixels
constexpr int kExampleStyleVars = 3;
constexpr int kExampleStyleColors = 2;
// The empty panel's example prompts: what the agent can be asked, a click puts it in the box.
constexpr const char* kExampleKeys[kAgentExamples] = {
    "editor.agent.example_trees",
    "editor.agent.example_spin",
    "editor.agent.example_frame_rate",
};
// While an answer streams in, its markdown is read again at most this often (seconds): reading a
// long answer again for every piece would cost the frame more and more.
constexpr double kReparseEvery = 0.1;
constexpr float kNotMeasured = 0.0f;
constexpr const char* kPromptId = "##prompt";
constexpr const char* kHistoryPopup = "agent_history";
constexpr char kLineEnd = '\n';  // the height of an entry never drawn yet

bool blank(const std::string& text) { return text.find_first_not_of(kWhitespace) == std::string::npos; }

const char* state_text(AgentState state) {
  switch (state) {
    case AgentState::Starting:
    case AgentState::Initializing:
    case AgentState::OpeningSession:
      return tr("editor.agent.state_starting");
    case AgentState::Ready:
      return tr("editor.agent.state_ready");
    case AgentState::Prompting:
      return tr("editor.agent.state_working");
    case AgentState::Failed:
      break;
  }
  return tr("editor.agent.state_failed");
}

ImVec4 state_color(AgentState state) {
  if (state == AgentState::Failed) return palette::kError;
  return state == AgentState::Ready ? palette::kSuccess : palette::kWarning;
}

float input_height() {
  return ImGui::GetTextLineHeight() * kInputLines + ImGui::GetStyle().FramePadding.y * kBothSides;
}

// The room the context line, the prompt box and the buttons under it take.
float composer_height() {
  return ImGui::GetTextLineHeightWithSpacing() + input_height() + ImGui::GetFrameHeightWithSpacing() * kRowsUnderInput +
         ImGui::GetStyle().ItemSpacing.y;
}

// Whether markdown read when the text was `parsed_length` long is to be read again now.
bool stale(const ParsedText& parsed, const std::string& text, double now) {
  return parsed.length != text.size() && now - parsed.when >= kReparseEvery;
}

// The hint a multiline box cannot show itself, over the empty box.
void draw_hint(const char* hint) {
  const ImVec2 corner = ImGui::GetItemRectMin();
  const ImVec2 padding = ImGui::GetStyle().FramePadding;
  ImGui::GetWindowDrawList()->AddText(ImVec2(corner.x + padding.x, corner.y + padding.y),
                                      ImGui::GetColorU32(palette::kTextDisabled), hint);
}

// An entry drawn before, `height` tall, that would not show where it stands.
bool out_of_sight(float height) {
  return height > kNotMeasured && !ImGui::IsRectVisible(ImVec2(ImGui::GetContentRegionAvail().x, height));
}

// `times` the current font's size, as PushFont takes a size: before the interface's scale.
float unscaled_font_size(float times) {
  const ImGuiStyle& style = ImGui::GetStyle();
  return ImGui::GetFontSize() * times / (style.FontScaleMain * style.FontScaleDpi);
}

// Example prompts are wide buttons with a border, their text on the left.
void push_example_style() {
  ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, kExampleAlign);
  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ui::scaled(kExamplePadding.x), ui::scaled(kExamplePadding.y)));
  ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, kExampleBorder);
  ImGui::PushStyleColor(ImGuiCol_Border, palette::kFrameBorder);
  ImGui::PushStyleColor(ImGuiCol_Button, palette::kFrame);
}

void pop_example_style() {
  ImGui::PopStyleColor(kExampleStyleColors);
  ImGui::PopStyleVar(kExampleStyleVars);
}

// What the context line says: the selected object, or nothing, and the scene.
std::string context_text(const AgentContext& context) {
  if (context.object.empty()) return tr("editor.agent.context_none", {{"scene", context.scene}});
  return tr("editor.agent.context_object", {{"object", context.object}, {"scene", context.scene}});
}

// The transcript showed its end when this frame began (before anything new is drawn): it stays there
// while more comes, and stays where the user scrolled to otherwise, however close to the end.
bool scrolled_to_bottom() { return ImGui::GetScrollY() >= ImGui::GetScrollMaxY(); }

}  // namespace

AgentPanel::AgentPanel(AgentPanelSetup setup)
    : setup_(std::move(setup)), agents_(agent::read_agents(setup_.agents_file)) {
  if (!setup_.sessions_file.empty()) past_ = agent::read_sessions(setup_.sessions_file, setup_.game);
  // (The conversation the game was left with comes back, so that closing the editor never loses it;
  // but only once the user opens the Agent or sends a prompt: an agent is not started unasked.)
  reopen_pending_ = can_reopen_last();
  if (!setup_.voice.settings_file.empty()) voice_ = std::make_unique<voice::VoiceInput>(setup_.voice);
}

// There is a last conversation to reopen, with an agent still in the list.
bool AgentPanel::can_reopen_last() const {
  return setup_.reopen_last && !past_.empty() && agent_named(past_.front().agent) != agents_.end();
}

std::vector<agent::AgentProfile>::const_iterator AgentPanel::agent_named(const std::string& name) const {
  return std::find_if(agents_.begin(), agents_.end(),
                      [&](const agent::AgentProfile& agent) { return agent.name == name; });
}

// True when the last conversation is being brought back now (its agent started).
bool AgentPanel::reopen_if_pending() {
  if (!std::exchange(reopen_pending_, false)) return false;
  open_past(agent::PastSession(past_.front()));
  reopened_ = connection_ != nullptr;
  return reopened_;
}

// The conversation brought back failed before taking the prompt: a new one takes it.
void AgentPanel::start_over() {
  std::string text = std::move(queued_);
  start_session();
  queue(text);
}

AgentPanel::~AgentPanel() = default;

bool AgentPanel::pickable(std::size_t agent) const { return agent < agents_.size() && agent != picked_; }

void AgentPanel::pick(std::size_t agent) {
  if (!pickable(agent)) return;
  reopen_pending_ = false;
  picked_ = agent;
  end_session();
}

void AgentPanel::start_session(const std::string& past_session) {
  end_session();
  if (agents_.empty()) return;
  const auto call = agent::launch_call(agents_[picked_], setup_.find, start_error_);
  if (!call) return;
  std::string tools_error;
  std::vector<agent::McpServer> servers;
  if (setup_.tool_servers) servers = setup_.tool_servers(tools_error);
  connection_ = std::make_unique<agent::AgentConnection>(
      *call, agent::ClientSetup{setup_.game, std::move(servers), setup_.client_version, past_session});
  if (!tools_error.empty()) {
    connection_->client().transcript().add(EntryKind::Notice, tr("editor.agent.no_tools", {{"error", tools_error}}));
  }
}

void AgentPanel::open_past(const agent::PastSession& session) {
  reopen_pending_ = false;
  const auto found = agent_named(session.agent);
  if (found == agents_.end()) {
    end_session();
    start_error_ = tr("editor.agent.agent_gone", {{"agent", session.agent}});
    return;
  }
  picked_ = static_cast<std::size_t>(found - agents_.begin());
  start_session(session.id);
  title_ = {session.id, session.title};
}

void AgentPanel::end_session() {
  connection_.reset();  // (stops the agent's program)
  reopened_ = false;
  title_ = {};
  start_error_.clear();
  queued_.clear();
  parsed_.clear();
  heights_.clear();
}

bool AgentPanel::send(const std::string& text) {
  if (blank(text)) return false;
  prompted_ = true;
  // (The user goes on with the conversation they left, once it is back: should it not come back,
  // a new one takes the prompt.)
  if (reopen_if_pending()) return queue(text);
  if (!live()) {
    start_session();
    return queue(text);
  }
  return prompt_now(text);
}

// The prompt waits for the conversation to be ready (see poll).
bool AgentPanel::queue(const std::string& text) {
  queued_ = text;
  return connection_ != nullptr;
}

// Sends a prompt to a conversation that is ready, and remembers the conversation for the game.
bool AgentPanel::prompt_now(const std::string& text) {
  if (!connection_->client().prompt(text, attached_)) return false;
  attached_.clear();
  note_prompt(text);
  return true;
}

void AgentPanel::note_prompt(const std::string& text) {
  if (setup_.sessions_file.empty()) return;
  const std::string& id = connection_->client().session_id();
  // (A conversation is titled by its own first message: one started in place of a past one that
  // could not be reopened gets a title of its own.)
  if (title_.session != id) title_ = {id, agent::session_title(text)};
  std::string error;
  const auto kept = agent::remember_session(setup_.sessions_file, setup_.game,
                                            {id, agents_[picked_].name, title_.text, agent::seconds_now()}, error);
  if (!kept) return log::warning(error);
  past_ = *kept;
}

void AgentPanel::stop() {
  if (running()) connection_->client().cancel();
}

void AgentPanel::attach_selection() {
  attached_ = setup_.selection_text ? setup_.selection_text() : std::vector<std::string>{};
  hint_ = attached_.empty() ? tr("editor.agent.nothing_selected") : "";
}

bool AgentPanel::running() const { return connection_ != nullptr && connection_->client().busy(); }

// A conversation that can take a prompt now or once it is ready: started, and not failed.
bool AgentPanel::live() const { return connection_ != nullptr && connection_->client().state() != AgentState::Failed; }

void AgentPanel::poll() {
  poll_voice();
  if (!connection_) return;
  connection_->poll();
  if (queued_.empty()) return;
  if (connection_->client().state() == AgentState::Failed)
    return std::exchange(reopened_, false) ? start_over() : give_back_queued();
  if (connection_->client().state() != AgentState::Ready) return;
  reopened_ = false;
  prompt_now(queued_);
  queued_.clear();
}

// A prompt the session failed before taking goes back into the box, to send again (once the box is
// drawn: see take_back_returned).
void AgentPanel::give_back_queued() {
  returned_ = std::move(queued_);
  queued_.clear();
}

// The box is let go of first when it is being typed in: ImGui would put back what it holds over
// what is written into input_ meanwhile.
void AgentPanel::take_back_returned() {
  if (returned_.empty()) return;
  if (ImGui::GetActiveID() == ImGui::GetID(kPromptId)) ImGui::ClearActiveID();
  input_ = input_.empty() ? returned_ : returned_ + kLineEnd + input_;
  returned_.clear();
  cursor_ = std::string::npos;
}

void AgentPanel::draw(const std::function<void()>& header) {
  const bool shown = ImGui::Begin(window_title(editor_config::kAgentTitle, editor_config::kAgentWindow));
  if (shown) {
    if (header) header();
    draw_toolbar();
    draw_problem();
    draw_transcript();
    draw_composer();
    draw_settings();
    draw_voice_offer();
  }
  ImGui::End();
}

void AgentPanel::draw_toolbar() {
  draw_agent_picker();
  ImGui::SameLine();
  if (icon_button(ICON_FA_PLUS, tr("editor.agent.new_session"))) start_session();
  ImGui::SameLine();
  draw_history();
  ImGui::SameLine();
  if (icon_button(ICON_FA_GEAR, tr("editor.agent.settings"))) open_settings();
  ImGui::SameLine();
  draw_status();
  ImGui::Separator();
}

// The game's past conversations: picking one reopens it.
void AgentPanel::draw_history() {
  if (setup_.sessions_file.empty()) return;
  if (icon_button(ICON_FA_CLOCK_ROTATE_LEFT, tr("editor.agent.history"))) ImGui::OpenPopup(kHistoryPopup);
  popup(kHistoryPopup, [this] { draw_history_list(); });
}

void AgentPanel::draw_history_list() {
  if (past_.empty()) return ImGui::TextColored(palette::kMuted, "%s", tr("editor.agent.history_empty"));
  const std::int64_t now = agent::seconds_now();
  for (std::size_t index = 0; index < past_.size(); ++index) {
    const agent::PastSession& session = past_[index];
    ImGui::PushID(static_cast<int>(index));
    if (ImGui::Selectable(session.title.c_str(), is_current(session))) open_past(agent::PastSession(session));
    ImGui::SameLine();
    ImGui::TextColored(palette::kMuted, "%s, %s", session.agent.c_str(),
                       agent::time_ago(session.last_used, now).c_str());
    ImGui::PopID();
  }
}

// The conversation the panel shows now.
bool AgentPanel::is_current(const agent::PastSession& session) const {
  return connection_ != nullptr && connection_->client().session_id() == session.id;
}

void AgentPanel::draw_agent_picker() {
  ImGui::SetNextItemWidth(ui::scaled(kPickerWidth));
  const char* shown = agents_.empty() ? "" : agents_[picked_].name.c_str();
  if (!ImGui::BeginCombo("##agent", shown)) return;
  for (std::size_t index = 0; index < agents_.size(); ++index) {
    ImGui::PushID(static_cast<int>(index));
    if (ImGui::Selectable(agents_[index].name.c_str(), index == picked_)) pick(index);
    ImGui::PopID();
  }
  ImGui::EndCombo();
}

void AgentPanel::draw_status() {
  if (!connection_) return ImGui::TextColored(palette::kMuted, "%s", tr("editor.agent.state_none"));
  const AgentState state = connection_->client().state();
  ImGui::TextColored(state_color(state), "%s", ICON_FA_CIRCLE);
  ImGui::SameLine();
  ImGui::TextColored(palette::kMuted, "%s", state_text(state));
}

void AgentPanel::draw_problem() {
  if (!start_error_.empty()) agent_view::draw_error(start_error_);
  if (!wants_login()) return;
  ImGui::TextColored(palette::kWarning, "%s", ICON_FA_TRIANGLE_EXCLAMATION);
  ImGui::SameLine();
  ImGui::TextWrapped("%s", agent::login_hint(agents_[picked_]).c_str());
}

// The session failed because the agent wants its user to log in, and the panel knows how.
bool AgentPanel::wants_login() const {
  if (connection_ == nullptr || !connection_->client().needs_login()) return false;
  return !agent::login_hint(agents_[picked_]).empty();
}

void AgentPanel::draw_transcript() {
  ImGui::BeginChild("transcript", ImVec2(0.0f, -composer_height()));
  const bool at_bottom = scrolled_to_bottom();
  if (connection_) {
    draw_entries(connection_->client());
  } else if (start_error_.empty()) {
    draw_welcome();
  }
  // (Every frame, not only when an entry came: an answer keeps growing after it came, as its markdown
  // is read again and the heights of entries out of sight are measured.)
  // (Scrolled to where the content ends now, which ImGui keeps within the end once it knows how tall
  // the transcript is: the next frame begins at the very end.)
  if (at_bottom) ImGui::SetScrollY(ImGui::GetCursorPosY());
  ImGui::EndChild();
}

void AgentPanel::draw_entries(agent::AgentClient& client) {
  // (Widgets of one session's entries are told apart from another's: what was opened in the last
  // session stays closed in this one.)
  ImGui::PushID(connection_.get());
  const auto& entries = client.transcript().entries();
  if (!entries.empty()) forget_before(entries.front().number);
  forget_heights_if_resized();
  for (std::size_t index = 0; index < entries.size(); ++index) {
    ImGui::PushID(static_cast<int>(entries[index].number));
    draw_or_pass(client, index);
    ImGui::PopID();
  }
  if (client.busy()) agent_view::draw_working();
  ImGui::PopID();
}

// An entry out of sight takes its room alone (as tall as it was last drawn), so that a long
// conversation costs a frame what shows of it.
void AgentPanel::draw_or_pass(agent::AgentClient& client, std::size_t index) {
  const std::size_t number = client.transcript().entries()[index].number;
  const auto known = heights_.find(number);
  const float height = known == heights_.end() ? kNotMeasured : known->second;
  if (out_of_sight(height)) {
    ImGui::Dummy(ImVec2(0.0f, height - ImGui::GetStyle().ItemSpacing.y));
    return;
  }
  const float top = ImGui::GetCursorPosY();
  draw_entry(client, index);
  ImGui::Dummy(ImVec2(0.0f, ui::scaled(kEntryGap)));
  heights_[number] = ImGui::GetCursorPosY() - top;
}

// What was kept of entries the conversation let go.
void AgentPanel::forget_before(std::size_t first) {
  parsed_.erase(parsed_.begin(), parsed_.lower_bound(first));
  heights_.erase(heights_.begin(), heights_.lower_bound(first));
}

// Text wraps anew when the width or interface scale changes.
void AgentPanel::forget_heights_if_resized() {
  const float width = ImGui::GetContentRegionAvail().x;
  const float scale = ui::scaled(1.0f);
  const bool changed = width != measured_width_ || scale != measured_scale_;
  if (changed) heights_.clear();
  measured_width_ = width;
  measured_scale_ = scale;
}

void AgentPanel::draw_entry(agent::AgentClient& client, std::size_t index) {
  const agent::Entry& entry = client.transcript().entries()[index];
  switch (entry.kind) {
    case EntryKind::Agent:
      return agent_view::draw_markdown(markdown(entry.number, entry.text));
    case EntryKind::Tool:
      return agent_view::draw_tool(entry.tool);
    case EntryKind::Plan:
      return agent_view::draw_plan(entry.plan);
    case EntryKind::Permission:
      return answer(client, entry.number, agent_view::draw_permission(entry.permission));
    default:
      return draw_text_entry(entry);
  }
}

// What the user said, a thought, a notice or an error: text, each in its own look.
void AgentPanel::draw_text_entry(const agent::Entry& entry) {
  if (entry.kind == EntryKind::User) return agent_view::draw_user(entry.text);
  if (entry.kind == EntryKind::Thought) return agent_view::draw_thought(entry.text);
  if (entry.kind == EntryKind::Error) return agent_view::draw_error(entry.text);
  agent_view::draw_notice(entry.text);
}

void AgentPanel::answer(agent::AgentClient& client, std::size_t index, const std::optional<std::string>& option) {
  if (option) client.choose(index, *option);
}

const std::vector<agent::Block>& AgentPanel::markdown(std::size_t entry, const std::string& text) {
  ParsedText& parsed = parsed_[entry];
  const double now = ImGui::GetTime();
  if (stale(parsed, text, now)) parsed = {text.size(), now, agent::parse_markdown(text)};
  return parsed.blocks;
}

// What the panel is for, before any conversation: what the agent does, and prompts to start from.
void AgentPanel::draw_welcome() {
  ImGui::PushFont(nullptr, unscaled_font_size(kWelcomeTitleScale));
  ImGui::TextColored(palette::kTextBright, "%s", tr("editor.agent.welcome_title"));
  ImGui::PopFont();
  ImGui::PushStyleColor(ImGuiCol_Text, palette::kMuted);
  ImGui::TextWrapped("%s", tr("editor.agent.welcome_text"));
  ImGui::PopStyleColor();
  ImGui::Spacing();
  draw_examples();
}

void AgentPanel::draw_examples() {
  ImGui::TextColored(palette::kMuted, "%s", tr("editor.agent.try"));
  push_example_style();
  for (std::size_t example = 0; example < kAgentExamples; ++example) {
    ImGui::PushID(static_cast<int>(example));
    if (ImGui::Button(tr(kExampleKeys[example]), ImVec2(editor_config::kFillWidth, 0.0f))) use_example(example);
    ImGui::PopID();
  }
  pop_example_style();
}

void AgentPanel::use_example(std::size_t example) {
  if (example < kAgentExamples) example_ = tr(kExampleKeys[example]);
}

// An example picked goes into the box in place of what it held (let go of first, like a prompt
// given back: see take_back_returned), and the box takes the keyboard.
void AgentPanel::take_example() {
  if (example_.empty()) return;
  if (ImGui::GetActiveID() == ImGui::GetID(kPromptId)) ImGui::ClearActiveID();
  input_ = std::exchange(example_, std::string());
  cursor_ = std::string::npos;
  focus_input_ = true;
}

// The selected object and the scene: what the agent's tools work on.
void AgentPanel::draw_context() {
  const AgentContext context = setup_.context ? setup_.context() : AgentContext{};
  ImGui::TextColored(palette::kMuted, "%s", context_text(context).c_str());
}

void AgentPanel::draw_composer() {
  draw_context();
  draw_attachments();
  draw_input();
  draw_actions();
}

void AgentPanel::draw_attachments() {
  if (draw_voice_status()) return;
  if (attached_.empty()) {
    ImGui::TextColored(palette::kWarning, "%s", hint_.c_str());
    return;
  }
  const std::string count = std::to_string(attached_.size());
  ImGui::TextColored(palette::kAccentHover, "%s %s", ICON_FA_PAPERCLIP,
                     tr("editor.agent.attached", {{"count", count}}).c_str());
  ImGui::SameLine();
  if (ImGui::SmallButton(ICON_FA_XMARK)) attached_.clear();
  tooltip(tr("editor.agent.detach"));
}

void AgentPanel::draw_input() {
  take_back_returned();
  handle_voice_keys();
  take_dictated();
  take_example();
  if (std::exchange(focus_input_, false)) ImGui::SetKeyboardFocusHere();
  const bool entered = draw_prompt_box();
  if (shows_hint()) draw_hint(tr("editor.agent.input_hint"));
  if (!entered) return;
  send_input();
  focus_input_ = true;
}

// The message box, framed in the accent color. True when Enter sent what it holds.
bool AgentPanel::draw_prompt_box() {
  const ImGuiInputTextFlags flags = ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CtrlEnterForNewLine |
                                    ImGuiInputTextFlags_CallbackAlways;
  ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, kInputBorder);
  ImGui::PushStyleColor(ImGuiCol_Border, palette::kAccent);
  const bool entered = ImGui::InputTextMultiline(kPromptId, &input_, ImVec2(editor_config::kFillWidth, input_height()),
                                                 flags, &AgentPanel::follow_cursor, this);
  ImGui::PopStyleColor();
  ImGui::PopStyleVar();
  return entered;
}

void AgentPanel::send_input() {
  if (!send(input_)) return;
  input_.clear();
  cursor_ = std::string::npos;
}

// The box is empty and not being typed in: it shows what it is for.
bool AgentPanel::shows_hint() const { return input_.empty() && !ImGui::IsItemActive(); }

void AgentPanel::draw_actions() {
  if (icon_button(ICON_FA_PAPERCLIP, tr("editor.agent.attach"))) attach_selection();
  draw_voice_button();
  ImGui::SameLine(ImGui::GetContentRegionAvail().x - ImGui::GetFrameHeight() * editor_config::kIconButtonWidth);
  if (running()) {
    if (icon_button(ICON_FA_CIRCLE_STOP, tr("editor.agent.stop"))) stop();
    return;
  }
  ImGui::BeginDisabled(blank(input_));
  if (icon_button(ICON_FA_PAPER_PLANE, tr("editor.agent.send"))) send_input();
  ImGui::EndDisabled();
}

}  // namespace redgem::ui
