// System test: the editor's ways to its panels. The activity rail down the left side, the right
// panel's Agent and Inspect tabs, the Agent's empty state and its first-run callout, and the
// Inspector's "Ask the Agent".
#include <doctest/doctest.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>

#include <imgui.h>
#include <imgui_internal.h>

#include "core/config.hpp"
#include "core/platform.hpp"
#include "editor/editor_app.hpp"
#include "editor/editor_config.hpp"
#include "editor/editor_preferences.hpp"
#include "editor/ui/dpi.hpp"
#include "editor/ui/side_rail.hpp"
#include "project/editor_setup.hpp"
#include "temp_dirs.hpp"
#include "window_mouse.hpp"
#include "window_picture.hpp"

using namespace redgem;

namespace {

constexpr int kWarmupFrames = 10;
constexpr int kPictureFrames = 3;           // more than the buffers a window swaps between
constexpr int kClickFrames = 3;             // frames for the mouse to get somewhere, press and let go
constexpr int kMostFrames = 2000;           // a bound for the Changes panel's look at the repository
constexpr float kAgentTabAcross = 0.25f;    // of the right panel's width: the Agent tab's middle
constexpr float kInspectTabAcross = 0.75f;  // the Inspect tab's
constexpr float kIntoButton = 4.0f;         // pixels inside a button's right edge
constexpr const char* kRailWindow = "##rail";
constexpr const char* kSelected = "Crate1";
constexpr std::size_t kChangedFiles = 3;
constexpr float kDividerGaps = 2.0f;  // the divider has its gap above and below

// The rail's buttons, top to bottom (the Agent's and the Inspect's are under the divider).
enum RailRow { kSceneRow, kAssetsRow, kChangesRow, kAgentRow, kInspectRow };
constexpr int kRowsAboveDivider = kAgentRow;

std::filesystem::path copy_game(const std::string& name) {
  const std::filesystem::path dir = test::temp_root() / name;
  std::filesystem::remove_all(dir);
  std::filesystem::copy(REDGEM_PLATFORMER_DIR, dir, std::filesystem::copy_options::recursive);
  return dir;
}

std::unique_ptr<EditorApp> open_editor(const std::filesystem::path& game) {
  EditorOptions options = editor_options(GpuChoice::Auto);
  options.clock = [] { return config::kDefaultFixedDeltaSeconds; };
  // (The Agent is given an object as its name: what the editor's tools say of it is theirs to test.)
  options.agent.describe_object = [](const SceneDesc& scene, int object) { return scene.nodes[object].name; };
  auto created = EditorApp::create(game, std::move(options));
  if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  return std::move(std::get<std::unique_ptr<EditorApp>>(created));
}

void run(EditorApp& app, int frames) {
  for (int i = 0; i < frames; ++i) app.frame();
}

void picture(EditorApp& app, const std::string& name) {
  run(app, kPictureFrames);
  CHECK(test::save_window_picture(std::filesystem::path(REDGEM_SCREENSHOT_DIR) / "editor" / (name + ".png")));
}

void click_at(EditorApp& app, ImVec2 point) {
  test::move_window_mouse(point.x, point.y);
  ImGuiIO& io = ImGui::GetIO();
  io.AddMousePosEvent(point.x, point.y);
  run(app, kClickFrames);
  io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
  run(app, kClickFrames);
  io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
  run(app, kClickFrames);
}

const ImGuiWindow* window_named(const char* name) {
  const ImGuiWindow* window = ImGui::FindWindowByName(name);
  REQUIRE(window != nullptr);
  return window;
}

bool drawn(const char* name) {
  const ImGuiWindow* window = ImGui::FindWindowByName(name);
  return window != nullptr && window->Active;
}

// The middle of a button of the rail, as the rail lays them out.
ImVec2 rail_point(RailRow row) {
  const ImGuiWindow* rail = window_named(kRailWindow);
  const float step = ui::scaled(editor_config::kRailButtonHeight + editor_config::kRailButtonGap);
  float y = rail->Pos.y + ui::scaled(editor_config::kRailTop) + step * static_cast<float>(row) +
            ui::scaled(editor_config::kRailButtonHeight) * kHalf;
  if (row >= kRowsAboveDivider)
    y += ui::scaled(editor_config::kRailDividerGap * kDividerGaps + editor_config::kRailButtonGap);
  return {rail->Pos.x + rail->Size.x * kHalf, y};
}

// The middle of one of the right panel's tabs, at the top of whichever of its windows is drawn.
ImVec2 side_tab_point(ui::SideTab tab) {
  const ImGuiWindow* agent = ImGui::FindWindowByName(editor_config::kAgentWindow);
  const ImGuiWindow* side = drawn(editor_config::kAgentWindow) ? agent : window_named(editor_config::kInspectorWindow);
  const float across = tab == ui::SideTab::Agent ? kAgentTabAcross : kInspectTabAcross;
  const float y = side->DC.CursorStartPos.y + ui::scaled(editor_config::kSideTabHeight) * kHalf;
  return {side->Pos.x + side->Size.x * across, y};
}

// A user folder of the test's own while it lives: the editor's preferences start empty there.
class UserFolder {
 public:
  explicit UserFolder(const std::string& name) : previous_(platform::user_data_dir()) {
    folder_ = test::temp_root() / name;
    std::filesystem::remove_all(folder_);
    platform::set_user_data_dir(folder_);
  }
  ~UserFolder() { platform::set_user_data_dir(previous_); }
  UserFolder(const UserFolder&) = delete;
  UserFolder& operator=(const UserFolder&) = delete;

 private:
  std::filesystem::path previous_;
  std::filesystem::path folder_;
};

// Git, quietly, in a folder; true when it succeeded.
bool git(const std::filesystem::path& folder, const std::string& arguments) {
  const std::string command = "git -C \"" + folder.string() +
                              "\" -c user.name=RedGem -c user.email=test@redgem.invalid " + "-c commit.gpgsign=false " +
                              arguments + " > /dev/null 2>&1";
  return std::system(command.c_str()) == 0;
}

void append(const std::filesystem::path& file, const std::string& text) {
  std::ofstream out(file, std::ios::app);
  out << text;
}

// Frames until the Changes panel looked at the repository and found `count` changed files.
bool changes_counted(EditorApp& app, std::size_t count) {
  for (int frame = 0; frame < kMostFrames; ++frame) {
    app.frame();
    if (!app.changes_panel().busy() && app.changes_panel().pending_changes() == count) return true;
  }
  return false;
}

}  // namespace

TEST_CASE("the editor opens on the Agent tab, and the right panel's tabs switch to Inspect and back") {
  const UserFolder user("redgem_layout_tabs_user");
  const auto game = copy_game("redgem_layout_tabs");
  auto app = open_editor(game);
  app->session().select_by_name(kSelected);
  run(*app, kWarmupFrames);
  CHECK(app->side_tab() == ui::SideTab::Agent);
  CHECK(drawn(editor_config::kAgentWindow));
  CHECK_FALSE(drawn(editor_config::kInspectorWindow));
  CHECK_FALSE(app->preferences().agent_opened);  // (shown at first, never opened by the user)

  click_at(*app, side_tab_point(ui::SideTab::Inspect));
  run(*app, kClickFrames);
  CHECK(app->side_tab() == ui::SideTab::Inspect);
  CHECK(drawn(editor_config::kInspectorWindow));
  CHECK_FALSE(drawn(editor_config::kAgentWindow));
  picture(*app, "editor_inspect_tab");

  click_at(*app, side_tab_point(ui::SideTab::Agent));
  run(*app, kClickFrames);
  CHECK(app->side_tab() == ui::SideTab::Agent);
  CHECK(drawn(editor_config::kAgentWindow));
  CHECK(app->preferences().agent_opened);
  CHECK(read_editor_preferences(editor_preferences_file()).agent_opened);
  app.reset();
  std::filesystem::remove_all(game);
}

TEST_CASE("the rail's buttons bring their panels back and forward") {
  const UserFolder user("redgem_layout_rail_user");
  const auto game = copy_game("redgem_layout_rail");
  auto app = open_editor(game);
  run(*app, kWarmupFrames);
  app->panels() = {false, false, false};
  run(*app, kClickFrames);
  CHECK_FALSE(drawn(editor_config::kHierarchyWindow));

  click_at(*app, rail_point(kSceneRow));
  CHECK(app->panels().hierarchy);
  CHECK(drawn(editor_config::kHierarchyWindow));

  click_at(*app, rail_point(kAssetsRow));
  CHECK(app->panels().bottom);
  CHECK(window_named(editor_config::kProjectWindow)->DockTabIsVisible);

  click_at(*app, rail_point(kChangesRow));
  CHECK(window_named(editor_config::kChangesWindow)->DockTabIsVisible);
  CHECK_FALSE(window_named(editor_config::kProjectWindow)->DockTabIsVisible);

  click_at(*app, rail_point(kInspectRow));
  CHECK(app->side_shows(ui::SideTab::Inspect));
  CHECK(drawn(editor_config::kInspectorWindow));

  click_at(*app, rail_point(kAgentRow));
  CHECK(app->side_shows(ui::SideTab::Agent));
  CHECK(app->preferences().agent_opened);  // (the rail button's dot is gone)
  app.reset();
  std::filesystem::remove_all(game);
}

TEST_CASE("an example prompt of the empty Agent panel fills its message box") {
  const UserFolder user("redgem_layout_examples_user");
  const auto game = copy_game("redgem_layout_examples");
  auto app = open_editor(game);
  app->session().select_by_name(kSelected);
  run(*app, kWarmupFrames);
  ui::AgentPanel& panel = app->agent_panel();
  CHECK(panel.connection() == nullptr);  // (the empty state: no conversation yet)
  CHECK(panel.input().empty());
  CHECK(app->agent_context().object == kSelected);
  CHECK(app->agent_context().scene == app->session().scene_name());

  panel.use_example(1);
  run(*app, kClickFrames);
  CHECK(panel.input() == "Make the selected object spin slowly");
  panel.use_example(0);  // (another example takes the place of the first)
  run(*app, kClickFrames);
  CHECK(panel.input() == "Plant a few trees around the selected object");
  CHECK(panel.connection() == nullptr);  // (filled, not sent)
  app.reset();
  std::filesystem::remove_all(game);
}

TEST_CASE("the Inspector's Ask the Agent shows the Agent with the object attached") {
  const UserFolder user("redgem_layout_ask_user");
  const auto game = copy_game("redgem_layout_ask");
  auto app = open_editor(game);
  app->session().select_by_name(kSelected);
  app->show_side_tab(ui::SideTab::Inspect);
  run(*app, kWarmupFrames);
  CHECK(app->agent_panel().attached().empty());

  app->ask_agent_about_selection();
  run(*app, kClickFrames);
  CHECK(app->side_shows(ui::SideTab::Agent));
  REQUIRE(app->agent_panel().attached().size() == 1);
  CHECK(app->agent_panel().attached()[0].find(kSelected) != std::string::npos);
  app.reset();
  std::filesystem::remove_all(game);
}

TEST_CASE("the Agent's first-run callout goes for good once dismissed") {
  const UserFolder user("redgem_layout_tip_user");
  const auto game = copy_game("redgem_layout_tip");
  {
    auto app = open_editor(game);
    app->session().select_by_name(kSelected);
    run(*app, kWarmupFrames);
    REQUIRE(app->agent_tip_shown());
    picture(*app, "editor_layout");  // the rail, the Agent's empty state, NEW and the callout

    const ImGuiWindow* tip = window_named(editor_config::kAgentTipWindow);
    const ImVec2 got_it(tip->Pos.x + tip->Size.x - tip->WindowPadding.x - kIntoButton,
                        tip->Pos.y + tip->Size.y - tip->WindowPadding.y - ImGui::GetFrameHeight() * kHalf);
    click_at(*app, got_it);
    CHECK_FALSE(app->agent_tip_shown());
    CHECK(read_editor_preferences(editor_preferences_file()).agent_tip_dismissed);
  }
  auto again = open_editor(game);  // (the editor opened again: the callout is not)
  run(*again, kWarmupFrames);
  CHECK_FALSE(again->agent_tip_shown());
  again.reset();
  std::filesystem::remove_all(game);
}

TEST_CASE("the rail's Changes badge counts the files changed since the last version") {
  const UserFolder user("redgem_layout_changes_user");
  const auto game = copy_game("redgem_layout_changes");
  REQUIRE(git(game, "init -q"));
  auto app = open_editor(game);
  run(*app, kWarmupFrames);
  REQUIRE(git(game, "add -A"));
  REQUIRE(git(game, "commit -q -m base"));
  REQUIRE(app->changes_panel().refresh());
  REQUIRE(changes_counted(*app, 0));

  append(game / "game.json", "\n");
  append(game / config::kScriptsDirName / "player.rb", "\n# changed\n");
  append(game / "notes.txt", "a new file\n");
  REQUIRE(app->changes_panel().refresh());
  REQUIRE(changes_counted(*app, kChangedFiles));
  CHECK(ui::badge_text(app->changes_panel().pending_changes()) == "3");
  picture(*app, "editor_changes_badge");
  app.reset();
  std::filesystem::remove_all(game);
}
