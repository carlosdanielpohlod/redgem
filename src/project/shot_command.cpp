#include "project/shot_command.hpp"

#include <raylib.h>
#include <rlgl.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <utility>
#include <variant>
#include <vector>

#include "app/frame_painter.hpp"
#include "app/game_settings.hpp"
#include "app/recording.hpp"
#include "core/command_line.hpp"
#include "core/config.hpp"
#include "core/translations.hpp"
#include "editor/editor_config.hpp"
#include "project/scene_text.hpp"
#include "project/script_messages.hpp"
#include "project/tool_play.hpp"
#include "render/card_memory.hpp"
#include "render/device_quality.hpp"
#include "render/gpu_tier.hpp"
#include "render/frame_costs.hpp"
#include "render/frame_hitches.hpp"
#include "render/frame_pacer.hpp"
#include "render/texture_loading.hpp"
#include "render/picture_check.hpp"
#include "render/quality.hpp"
#include "render/renderer.hpp"
#include "render/window.hpp"

namespace redgem::tools {
namespace {

constexpr const char* kAtOption = "--at";
constexpr const char* kSizeOption = "--size";
constexpr const char* kCameraOption = "--camera";
constexpr const char* kFromOption = "--from";
constexpr const char* kLookAtOption = "--look-at";
constexpr const char* kFovOption = "--fov";
constexpr const char* kQualityOption = "--quality";
constexpr const char* kToOption = "--to";
// What the command takes after its name.
ToolGrammar grammar() {
  return {{kSceneOption, kAtOption, kFramesOption, kSizeOption, kCameraOption, kFromOption, kLookAtOption, kFovOption,
           kQualityOption, kToOption},
          {command_line::kHelpOption}};
}
constexpr char kSideSeparator = ',';
constexpr std::size_t kSides = 3;
constexpr std::size_t kXSide = 0;
constexpr std::size_t kYSide = 1;
constexpr std::size_t kZSide = 2;
constexpr int kLargestDecimals = 0;
constexpr double kDefaultAt = 1.0;  // seconds: what starts moving at once has moved
constexpr FrameSize kDefaultSize{512, 288};
constexpr const char* kPictureExtension = ".png";
constexpr int kSecondsDecimals = 2;
// The words of the line: the game, then the picture's file.
constexpr std::size_t kGameWord = 0;
constexpr std::size_t kPictureWord = 1;
constexpr std::size_t kWords = 2;
// What a frame cost is told as the mean of the frames just before the picture, this many.
constexpr long long kCostedFrames = 60;
constexpr int kCostDecimals = 1;
constexpr const char* kPassSeparator = ", ";
constexpr double kTrianglesPerMillion = 1.0e6;
constexpr int kMillionsDecimals = 2;
constexpr int kRateDecimals = 1;
constexpr double kTen = 10.0;
constexpr double kRoundingHalf = 0.5;        // an amount rounds up from half its last decimal
constexpr std::size_t kMostStallsTold = 10;  // of a walk's stalls, the slowest
constexpr const char* kCauseSeparator = ", ";
using FrameClock = std::chrono::steady_clock;
using Milliseconds = std::chrono::duration<double, std::milli>;

// The window a shot is drawn with: hidden, nobody needs to see it.
WindowSettings hidden_window(FrameSize size) {
  SetConfigFlags(FLAG_WINDOW_HIDDEN);
  WindowSettings settings;
  settings.width = size.width;
  settings.height = size.height;
  return settings;
}

// How many of a picture's pixels came back see-through, when that is too many for a picture drawn
// whole (see picture_check.hpp); 0 for a picture drawn whole.
std::size_t too_many_see_through(const Image& image) {
  if (image.format != PIXELFORMAT_UNCOMPRESSED_R8G8B8A8) return 0;
  const auto pixels = static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height);
  const auto* rgba = static_cast<const std::uint8_t*>(image.data);
  return unfinished(rgba, pixels) ? see_through_pixels(rgba, pixels) : 0;
}

// Shows a game to nobody, frame by frame off screen, and keeps the picture of one frame.
class ShotPresenter final : public Presenter {
 public:
  // `step_seconds`: the game's fixed step, what each frame counts as.
  // `display`: the game's, at the quality to draw with; `held`: --quality set it, so what the
  // game's scripts ask for later does not change it.
  ShotPresenter(FrameSize size, long long frame, std::filesystem::path file, float step_seconds,
                const DisplaySettings& display, bool held)
      : window_(hidden_window(size)),
        renderer_(window_),
        painter_(renderer_),
        picture_(LoadRenderTexture(size.width, size.height)),
        frame_(frame),
        file_(std::move(file)),
        step_seconds_(step_seconds),
        quality_held_(held),
        device_quality_(redgem::device_quality(query_device_traits())) {
    renderer_.set_gpu_timing(true);
    draw_at(with_device_quality(display, device_quality_));
  }
  ~ShotPresenter() override { UnloadRenderTexture(picture_); }
  ShotPresenter(const ShotPresenter&) = delete;
  ShotPresenter& operator=(const ShotPresenter&) = delete;

  SurfaceSize surface_size() const override { return {picture_.texture.width, picture_.texture.height}; }
  int text_width(const std::string& text, int size) const override { return renderer_.text_width(text, size); }
  void capture_cursor(bool) override {}
  bool open() const override { return !taken_; }
  float frame_seconds() const override { return step_seconds_; }
  std::size_t pictures_on_card(int generation) const override { return painter_.pictures_on_card(generation); }
  // A game's scripts may set its quality (a settings menu restoring a choice), as in its window.
  void apply_display(const DisplaySettings& display) override {
    if (!quality_held_) draw_at(display);
  }
  // A game that names no quality is drawn as it would be in a window on this card, or at the one
  // --quality holds (so that its scripts see that one).
  std::optional<QualityPreset> device_quality() const override { return quality_held_ ? quality_ : device_quality_; }

  // Every frame is drawn, so that what builds up over frames (smoothed edges, trails) is there.
  // No swap holds the frames back: the pacer keeps them from piling up ahead of the card.
  void present(const FrameView& view) override {
    drawing_from_ = FrameClock::now();
    if (steps_ == first_costed_frame()) costs_before_ = renderer_.gpu_timings().totals;
    renderer_.set_clock(static_cast<double>(steps_) * step_seconds_);
    painter_.paint(view, &picture_);
    rlDrawRenderBatchActive();
    pacer_.frame_drawn();
    time_frame();
    if (steps_ == frame_) take();
  }

  // How many fixed steps the game has run, as the frame about to be presented shows it.
  void at_step(long long steps) { steps_ = steps; }
  bool taken() const { return taken_; }
  const std::string& graphics() const { return graphics_; }
  bool saved() const { return saved_; }
  // What went wrong with the picture taken, if anything: the card ran out of memory, or the
  // picture came back see-through over much of it (that many pixels; 0 when drawn whole).
  bool out_of_memory() const { return out_of_memory_; }
  std::size_t unfinished_pixels() const { return unfinished_pixels_; }
  const CardMemory& memory() const { return memory_; }
  // The mean frame of the ones before the picture (the card's answers lag a few frames behind).
  const FrameCost& cost() const { return cost_; }
  QualityPreset quality() const { return quality_; }
  // How long each frame after the first (the scene's upload) took, from the end of the one before
  // to its own (its step, its drawing and the wait for the card), and what happened in it.
  const std::vector<TimedFrame>& timed_frames() const { return timed_; }
  // Frames are timed, and what happens in them counted, from now until stop_timing (a walk).
  void start_timing() {
    timing_ = true;
    collect_frame_events(true);
  }
  void stop_timing() {
    timing_ = false;
    collect_frame_events(false);
  }

 private:
  void time_frame() {
    if (!timing_) return;
    const FrameClock::time_point now = FrameClock::now();
    const FrameEvents events = take_frame_events();
    if (last_frame_end_) {
      const double step_ms = Milliseconds(drawing_from_ - *last_frame_end_).count();
      timed_.push_back({steps_, Milliseconds(now - *last_frame_end_).count(), events, step_ms});
    }
    last_frame_end_ = now;
  }
  void draw_at(const DisplaySettings& display) {
    quality_ = display.quality;
    renderer_.set_quality(quality_caps(display));
  }
  long long first_costed_frame() const { return frame_ > kCostedFrames ? frame_ - kCostedFrames : 0; }
  void take() {
    Image image = LoadImageFromTexture(picture_.texture);
    ImageFlipVertical(&image);  // (a framebuffer's rows start at the bottom)
    unfinished_pixels_ = too_many_see_through(image);
    out_of_memory_ = card_out_of_memory();
    memory_ = query_card_memory();
    graphics_ = render_detail::graphics_said();
    cost_ = mean_frame(costs_before_, renderer_.gpu_timings().totals);
    saved_ = ExportImage(image, file_.string().c_str());
    UnloadImage(image);
    taken_ = true;
  }

  Window window_;
  Renderer renderer_;
  FramePainter painter_;
  FramePacer pacer_;
  RenderTexture2D picture_{};
  long long frame_;
  std::filesystem::path file_;
  float step_seconds_;
  bool quality_held_;
  QualityPreset device_quality_;
  QualityPreset quality_ = QualityPreset::High;
  long long steps_ = 0;
  bool taken_ = false;
  bool saved_ = false;
  bool out_of_memory_ = false;
  std::size_t unfinished_pixels_ = 0;
  CardMemory memory_;
  std::string graphics_;
  FrameCostTotals costs_before_;
  FrameCost cost_;
  std::optional<FrameClock::time_point> last_frame_end_;
  FrameClock::time_point drawing_from_;
  std::vector<TimedFrame> timed_;
  bool timing_ = false;
};

struct ShotRequest {
  PlayRequest play;
  std::filesystem::path file;
  FrameSize size = kDefaultSize;
  long long frame = 0;
  std::optional<QualityPreset> quality;  // --quality; the game's own when not given
  std::optional<Vec3> to;                // --to: the camera of --from moves there by the picture
};

ToolResult usage_failure(const std::string& problem) {
  return failed(problem + "\n\n" + tr("project.shot.usage"), kExitUsage);
}

// Whether `amount` shows as more than zero with `decimals` decimals.
bool shows(double amount, int decimals) { return amount >= kRoundingHalf * std::pow(kTen, -decimals); }

// "shadows 22.6, surfaces 54.1, ...": the passes whose amount, divided by `unit`, shows as more
// than zero.
std::string passes_said(const PassMilliseconds& passes, double unit = 1.0, int decimals = kCostDecimals) {
  std::string text;
  for (std::size_t pass = 0; pass < kGpuPassCount; ++pass) {
    const double amount = passes[pass] / unit;
    if (!shows(amount, decimals)) continue;
    if (!text.empty()) text += kPassSeparator;
    text += std::string(gpu_pass_name(static_cast<GpuPass>(pass))) + " " + number_text(amount, decimals);
  }
  return text;
}

// "4.12 million triangles (shadows 1.5, surfaces 2.6)", without the passes when none shows.
std::string triangles_said(const FrameCost& cost) {
  const std::string millions = number_text(sum_of(cost.triangles) / kTrianglesPerMillion, kMillionsDecimals);
  const std::string passes = passes_said(cost.triangles, kTrianglesPerMillion, kMillionsDecimals);
  if (passes.empty()) return tr("project.shot.frame_triangles_total", {{"millions", millions}});
  return tr("project.shot.frame_triangles", {{"millions", millions}, {"passes", passes}});
}

std::string cost_said(const FrameCost& cost) {
  if (!cost.measured) return tr("project.shot.frame_cost_unknown");
  return tr("project.shot.frame_cost", {{"gpu", number_text(sum_of(cost.gpu_ms), kCostDecimals)},
                                        {"passes", passes_said(cost.gpu_ms)},
                                        {"cpu", number_text(sum_of(cost.cpu_ms), kCostDecimals)},
                                        {"draws", number_text(cost.draw_calls, 0)},
                                        {"triangles", triangles_said(cost)}});
}

// "frame rate: 61.3 frames a second (...)"; nothing for a frame not timed.
std::string rate_said(const FrameCost& cost) {
  const double rate = frames_per_second(cost);
  if (rate <= 0.0) return "";
  return tr("project.shot.frame_rate", {{"rate", number_text(rate, kRateDecimals)}}) + "\n";
}

// "step 212: 48.3 ms, shader compile".
// What each cause is called, in the language in use (by FrameEvent).
constexpr const char* kCauseKeys[kFrameEventCount] = {
    "project.shot.cause_shader_compile", "project.shot.cause_streaming", "project.shot.cause_texture_upload",
    "project.shot.cause_mesh_upload"};

std::string cause_name(const std::optional<FrameEvent>& cause) {
  return tr(cause ? kCauseKeys[static_cast<std::size_t>(*cause)] : "project.shot.cause_unknown");
}

std::string stall_said(const Stall& stall) {
  const std::string cause = cause_name(stall.cause);
  return tr("project.shot.stall", {{"step", std::to_string(stall.step)},
                                   {"ms", number_text(stall.ms, kCostDecimals)},
                                   {"step_ms", number_text(stall.step_ms, kCostDecimals)},
                                   {"cause", cause}});
}

// "shader compile 2, texture upload 5, nothing counted 1": the causes that held up any.
std::string causes_said(const StallTally& tally) {
  std::vector<std::string> parts;
  for (std::size_t event = 0; event < kFrameEventCount; ++event) {
    if (tally.by_cause[event] == 0) continue;
    parts.push_back(cause_name(static_cast<FrameEvent>(event)) + " " + std::to_string(tally.by_cause[event]));
  }
  if (tally.unknown > 0) parts.push_back(cause_name(std::nullopt) + " " + std::to_string(tally.unknown));
  std::string text;
  for (const std::string& part : parts) text += (text.empty() ? "" : kCauseSeparator) + part;
  return text;
}

// The slowest of the stalls, slowest first.
std::vector<Stall> slowest(std::vector<Stall> stalls) {
  const auto told = std::min(stalls.size(), kMostStallsTold);
  std::partial_sort(stalls.begin(), stalls.begin() + static_cast<std::ptrdiff_t>(told), stalls.end(),
                    [](const Stall& a, const Stall& b) { return a.ms > b.ms; });
  stalls.resize(told);
  return stalls;
}

std::string hitches_said(const HitchReport& report) {
  std::string text = tr("project.shot.walk", {{"frames", std::to_string(report.frames)},
                                              {"mean", number_text(report.mean_ms, kCostDecimals)},
                                              {"p99", number_text(report.p99_ms, kCostDecimals)},
                                              {"max", number_text(report.max_ms, kCostDecimals)},
                                              {"stalls", std::to_string(report.stalls.size())},
                                              {"over", number_text(kStallTimesMean * report.mean_ms, kCostDecimals)}});
  if (!report.stalls.empty()) text += " (" + causes_said(tally_stalls(report.stalls)) + ")";
  text += "\n";
  for (const Stall& stall : slowest(report.stalls)) text += stall_said(stall) + "\n";
  return text;
}

// What a shot that moved its camera tells of its frames; nothing for one that did not.
std::string walk_said(const ShotRequest& request, const ShotPresenter& shot) {
  if (!request.to) return "";
  const std::vector<TimedFrame>& frames = shot.timed_frames();
  std::string text = hitches_said(hitch_report(frames, kFramesAhead));
  if (frames.size() < static_cast<std::size_t>(request.frame)) text += std::string(tr("project.shot.walk_cut")) + "\n";
  return text;
}

// The display the shot draws with: the game's, at the quality the line asks for.
DisplaySettings shot_display(const ShotRequest& request) {
  DisplaySettings display = read_game_settings(request.play.game_dir).display;
  if (!request.quality) return display;
  display.quality = *request.quality;
  display.quality_chosen = true;
  return display;
}

std::string said(const ShotRequest& request, const MessageCollector& messages, const ShotPresenter& shot) {
  const double seconds = static_cast<double>(request.frame) / steps_per_second(request.play.game_dir);
  return messages.lines() +
         tr("project.shot.saved", {{"file", request.file.string()},
                                   {"width", std::to_string(request.size.width)},
                                   {"height", std::to_string(request.size.height)},
                                   {"scene", request.play.scene},
                                   {"seconds", number_text(seconds, kSecondsDecimals)},
                                   {"quality", quality_name(shot.quality())}}) +
         "\n" + tr("project.shot.graphics", {{"graphics", shot.graphics()}}) + "\n" + card_memory_said(shot.memory()) +
         "\n" + cost_said(shot.cost()) + "\n" + rate_said(shot.cost()) + walk_said(request, shot);
}

// What is wrong with a picture that was taken and saved: the card ran out of memory, or did not
// draw it whole. Nothing when it is right.
std::optional<std::string> picture_problem(const ShotRequest& request, const ShotPresenter& shot) {
  const std::string file = request.file.string();
  if (shot.out_of_memory())
    return tr("project.shot.out_of_card_memory", {{"file", file}, {"memory", card_memory_said(shot.memory())}});
  if (shot.unfinished_pixels() == 0) return std::nullopt;
  return tr("project.shot.unfinished", {{"count", std::to_string(shot.unfinished_pixels())}, {"file", file}});
}

// Whether the line asks for a walk: where it starts (--from, --look-at) and where it ends (--to).
bool asks_walk(const ShotRequest& request) { return request.play.pose.has_value() && request.to.has_value(); }

// The camera of --from, `step` steps into its way to --to (there by the picture's step).
// False once the camera is gone (the game loaded another scene).
bool move_along(Engine& engine, const ShotRequest& request, long long step) {
  if (!asks_walk(request)) return false;
  const float share = static_cast<float>(step) / static_cast<float>(std::max(request.frame, 1LL));
  const CameraPose start = request.play.pose.value_or(CameraPose{});  // (both given: asks_walk)
  return move_placed_camera(engine.scene(), pose_along(start, request.to.value_or(start.from), share));
}

// Whether the walk goes on this step: it was asked for, and its camera is still there.
bool walks_on(Engine& engine, const ShotRequest& request, long long step, bool& walking) {
  walking = walking && move_along(engine, request, step);
  return walking;
}

// Shows the game as it starts, then plays until the picture is taken, or the game ends first.
// (Each frame runs its step before it is shown: the frame of step N shows the game N steps in.)
// With --to, the camera is moved its share of the way before each step.
void play_to_picture(Engine& engine, ShotPresenter& shot, const ShotRequest& request) {
  bool walking = request.to.has_value();
  if (walking) shot.start_timing();
  long long steps = 0;
  shot.at_step(steps);
  engine.present();
  while (!shot.taken() && !engine.finished()) {
    shot.at_step(++steps);
    if (!walks_on(engine, request, steps, walking)) shot.stop_timing();
    engine.frame(engine.fixed_delta());
  }
  shot.stop_timing();  // (nothing counts frame events once the walk is over)
}

// What a shot that was played to its moment says: that it saved the picture, or why not, or what is
// wrong with it.
ToolResult outcome(const ShotRequest& request, const ShotPresenter& shot, const MessageCollector& messages) {
  if (!shot.taken()) return failed(messages.lines() + tr("project.shot.ended_early"));
  if (!shot.saved()) return failed(tr("project.shot.cannot_write", {{"file", request.file.string()}}));
  if (const auto problem = picture_problem(request, shot)) return failed(messages.lines() + *problem);
  return ToolResult{kExitSuccess, said(request, messages, shot), {}};
}

ToolResult shoot(const ShotRequest& request) {
  const render_detail::SceneTextureLimitsInForce limits(read_game_settings(request.play.game_dir).textures);
  ScratchFolder scratch;
  MessageCollector messages(request.play.game_dir);
  const auto step_seconds = static_cast<float>(1.0 / steps_per_second(request.play.game_dir));
  ShotPresenter shot(request.size, request.frame, request.file, step_seconds, shot_display(request),
                     request.quality.has_value());
  auto created = engine_for(request.play, &shot, scratch);
  if (auto* problem = std::get_if<std::string>(&created)) return failed(messages.lines() + *problem);
  play_to_picture(*std::get<std::unique_ptr<Engine>>(created), shot, request);
  return outcome(request, shot, messages);
}

// When and how big the picture is, from the line, into `request`. False when the line says
// something that is no time or no size.
bool read_timing(const ToolLine& line, ShotRequest& request) {
  const auto size_given = line.value(kSizeOption);
  const auto size = size_given ? frame_size_from(*size_given) : kDefaultSize;
  const auto frame = moment_asked(line, kAtOption, kDefaultAt, steps_per_second(request.play.game_dir));
  if (!size || !frame) return false;
  request.size = *size;
  request.frame = *frame;
  return true;
}

// The quality --quality names, into `request` (the game's own when not given). False for a name
// that is no quality.
bool read_quality(const ToolLine& line, ShotRequest& request) {
  const auto name = line.value(kQualityOption);
  if (!name) return true;
  request.quality = quality_from_name(*name);
  return request.quality.has_value();
}

// A side of "x,y,z": a number no farther than the tools reach.
std::optional<float> side_from(const std::string& text) {
  const auto number = number_from(text);
  if (!number || std::fabs(*number) > static_cast<double>(config::kLargestCoordinate)) return std::nullopt;
  return static_cast<float>(*number);
}

// "x,y,z" as a point; nothing for anything else.
std::optional<Vec3> point_from(const std::string& text) {
  std::vector<float> sides;
  std::istringstream stream(text);
  for (std::string part; std::getline(stream, part, kSideSeparator);) {
    const auto side = side_from(part);
    if (!side) return std::nullopt;
    sides.push_back(*side);
  }
  if (sides.size() != kSides) return std::nullopt;
  return Vec3{sides[kXSide], sides[kYSide], sides[kZSide]};
}

// The point an option gives; nothing when it is not given, or is no point.
std::optional<Vec3> point_option(const ToolLine& line, const char* option) {
  const auto text = line.value(option);
  if (!text) return std::nullopt;
  return point_from(*text);
}

// The lens --fov gives, into `request` (the camera's own when not given): vertical degrees,
// the range camera_fov takes. False for anything else.
bool read_fov(const ToolLine& line, ShotRequest& request) {
  const auto text = line.value(kFovOption);
  if (!text) return true;
  const auto degrees = number_from(*text);
  if (!degrees || !std::isfinite(*degrees) || *degrees < editor_config::kMinFovDegrees ||
      *degrees > editor_config::kMaxFovDegrees)
    return false;
  request.play.fov_degrees = static_cast<float>(*degrees);
  return true;
}

bool asks_pose(const ToolLine& line) { return line.value(kFromOption) || line.value(kLookAtOption); }

// The pose of two points apart; nothing for a point missing, or two at one place.
std::optional<CameraPose> pose_between(const std::optional<Vec3>& from, const std::optional<Vec3>& look_at) {
  if (!from || !look_at) return std::nullopt;
  if (length(*look_at - *from) <= kEpsilon) return std::nullopt;
  return CameraPose{*from, *look_at};
}

// The pose --from and --look-at give, into `request` (none when neither is given). False when they
// are not two points apart.
bool read_pose(const ToolLine& line, ShotRequest& request) {
  if (!asks_pose(line)) return true;
  request.play.pose = pose_between(point_option(line, kFromOption), point_option(line, kLookAtOption));
  return request.play.pose.has_value();
}

// The point --to gives, into `request` (none when not given). False when it is no point, or the line
// gives no --from and --look-at to start from.
bool read_way(const ToolLine& line, ShotRequest& request) {
  if (!line.value(kToOption)) return true;
  request.to = point_option(line, kToOption);
  return request.to.has_value() && request.play.pose.has_value() && request.frame > 0;
}

// Whether the line asks for a pose and a camera of the scene at once.
bool names_two_cameras(const ToolLine& line) { return asks_pose(line) && line.value(kCameraOption).has_value(); }

std::string pose_problem() {
  return tr("project.shot.needs_pose", {{"largest", number_text(config::kLargestCoordinate, kLargestDecimals)}});
}

// The line's camera options, into `request`: the pose or the named camera, the lens, the way.
// What is wrong with them, if anything.
std::optional<std::string> camera_problem(const ToolLine& line, ShotRequest& request) {
  if (names_two_cameras(line)) return tr("project.shot.pose_or_camera");
  if (!read_pose(line, request)) return pose_problem();
  if (!read_fov(line, request)) return tr("project.shot.needs_fov");
  if (!read_way(line, request)) return tr("project.shot.needs_way");
  return std::nullopt;
}

// The line's options, into `request`; what is wrong with them, if anything.
std::optional<std::string> options_problem(const ToolLine& line, ShotRequest& request) {
  if (!read_timing(line, request)) return tr("project.shot.needs_size_and_time");
  if (!read_quality(line, request)) return tr("project.shot.needs_quality");
  return camera_problem(line, request);
}

// The shot a line asks for; what is wrong with the line otherwise.
std::variant<ShotRequest, std::string> request_of(const ToolLine& line) {
  ShotRequest request;
  if (line.words.size() != kWords) return tr("project.shot.needs_game_and_file");
  request.play = {line.words[kGameWord], line.value(kSceneOption).value_or(config::kMainSceneName),
                  line.value(kCameraOption)};
  request.file = line.words[kPictureWord];
  if (request.file.extension() != kPictureExtension) return tr("project.shot.needs_png");
  if (auto problem = options_problem(line, request)) return *problem;
  return request;
}

}  // namespace

ToolResult run_shot_command(const std::vector<std::string>& args) {
  std::string error;
  const auto line = read_tool_line(args, 0, grammar(), error);
  if (!line) return usage_failure(error);
  if (line->has(command_line::kHelpOption)) return ToolResult{kExitSuccess, tr("project.shot.usage"), {}};
  auto request = request_of(*line);
  if (auto* problem = std::get_if<std::string>(&request)) return usage_failure(*problem);
  try {
    return shoot(std::get<ShotRequest>(request));
  } catch (const std::runtime_error& problem) {  // no window to draw with
    return failed(problem.what());
  }
}

}  // namespace redgem::tools
