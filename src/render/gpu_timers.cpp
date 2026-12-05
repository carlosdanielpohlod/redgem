#include "render/gpu_timers.hpp"

#include <rlgl.h>

#include <algorithm>

#include "render/gl_extras.hpp"

namespace redgem {
namespace {

std::uint64_t& draw_call_counter() {
  static std::uint64_t count = 0;
  return count;
}

std::uint64_t& triangle_counter() {
  static std::uint64_t count = 0;
  return count;
}

std::size_t index_of(GpuPass pass) { return static_cast<std::size_t>(pass); }

}  // namespace

std::size_t gpu_write_set(std::uint64_t frame) { return static_cast<std::size_t>(frame % kGpuTimerFrames); }

std::size_t gpu_set_before(std::uint64_t frame, std::size_t age) {
  return static_cast<std::size_t>((frame + kGpuTimerFrames - age % kGpuTimerFrames) % kGpuTimerFrames);
}

void count_draw_call(std::uint64_t triangles) {
  ++draw_call_counter();
  triangle_counter() += triangles;
}

std::uint64_t draw_calls_so_far() { return draw_call_counter(); }

std::uint64_t triangles_so_far() { return triangle_counter(); }

void GpuTimers::set_enabled(bool enabled) {
  if (enabled == enabled_) return;
  finish_frame();
  enabled_ = enabled;
  timings_ = {};
  issued_ = {};
}

// Asks the card once whether it can time, and makes the queries when it can.
bool GpuTimers::loaded() {
  if (checked_) return supported_;
  checked_ = true;
  supported_ = render_detail::has_timer_queries();
  if (!supported_) return false;
  for (QuerySet& set : queries_) {
    for (unsigned int& query : set) query = render_detail::make_timer_query();
  }
  return true;
}

bool GpuTimers::active() { return enabled_ && loaded(); }

void GpuTimers::start_frame() {
  if (!active()) return;
  finish_frame();
  ++frame_;
  // (Oldest first. A set the card has still not answered for is given up as it is written again.)
  for (std::size_t age = kGpuTimerFrames - 1; age > 0; --age) collect(gpu_set_before(frame_, age));
  issued_[gpu_write_set(frame_)] = {};
  sent_ = {};
  draws_before_frame_ = draw_calls_so_far();
  in_frame_ = true;
}

// A frame counts once the card has answered for every pass it timed in it; an answer not there yet
// is looked for again next frame.
bool GpuTimers::all_answered(std::size_t set) const {
  const IssuedSet& issued = issued_[set];
  if (std::none_of(issued.begin(), issued.end(), [](bool timed) { return timed; })) return false;
  for (std::size_t pass = 0; pass < kGpuPassCount; ++pass) {
    if (issued[pass] && !render_detail::timer_ready(queries_[set][pass])) return false;
  }
  return true;
}

// (A pass the frame did not draw, such as see-through surfaces in a scene with none, took no time.)
void GpuTimers::read_answers(std::size_t set) {
  PassMilliseconds frame{};
  for (std::size_t pass = 0; pass < kGpuPassCount; ++pass) {
    if (issued_[set][pass]) frame[pass] = gpu_milliseconds(render_detail::timer_nanoseconds(queries_[set][pass]));
  }
  issued_[set] = {};
  add_gpu_frame(timings_.totals, frame);
  timings_.last.gpu_ms = frame;
  timings_.last.measured = true;
  timings_.measured = true;
}

void GpuTimers::collect(std::size_t set) {
  if (all_answered(set)) read_answers(set);
}

// (What raylib still holds back is sent first, so that it counts for the pass it was drawn in.)
void GpuTimers::begin(GpuPass pass) {
  if (!in_frame_) return;
  stop_pass();
  rlDrawRenderBatchActive();
  const std::size_t set = gpu_write_set(frame_);
  render_detail::begin_timer(queries_[set][index_of(pass)]);
  issued_[set][index_of(pass)] = true;
  running_ = pass;
  pass_started_ = Clock::now();
  triangles_before_pass_ = triangles_so_far();
}

void GpuTimers::stop_pass() {
  if (!running_) return;
  rlDrawRenderBatchActive();
  render_detail::end_timer();
  const std::chrono::duration<double, std::milli> spent = Clock::now() - pass_started_;
  sent_.ms[index_of(*running_)] += spent.count();
  sent_.triangles[index_of(*running_)] += triangles_so_far() - triangles_before_pass_;
  running_.reset();
}

void GpuTimers::finish_frame() {
  if (!in_frame_) return;
  stop_pass();
  sent_.draw_calls = draw_calls_so_far() - draws_before_frame_;
  add_cpu_frame(timings_.totals, sent_);
  timings_.last.cpu_ms = sent_.ms;
  timings_.last.draw_calls = static_cast<double>(sent_.draw_calls);
  for (std::size_t pass = 0; pass < kGpuPassCount; ++pass)
    timings_.last.triangles[pass] = static_cast<double>(sent_.triangles[pass]);
  in_frame_ = false;
}

void GpuTimers::release() {
  finish_frame();
  for (QuerySet& set : queries_) {
    for (unsigned int& query : set) render_detail::release_timer_query(query);
  }
  queries_ = {};
  issued_ = {};
  checked_ = false;
  supported_ = false;
}

}  // namespace redgem
