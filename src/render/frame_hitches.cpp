#include "render/frame_hitches.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace redgem {
namespace {

constexpr std::string_view kEventNames[kFrameEventCount] = {"shader compile", "streaming", "texture upload",
                                                            "mesh upload"};

FrameEvents& counted() {
  static FrameEvents events{};
  return events;
}

bool& collecting() {
  static bool on = false;
  return on;
}

double mean_of(const std::vector<TimedFrame>& frames) {
  const double total = std::accumulate(frames.begin(), frames.end(), 0.0,
                                       [](double sum, const TimedFrame& frame) { return sum + frame.ms; });
  return total / static_cast<double>(frames.size());
}

std::vector<double> times_of(const std::vector<TimedFrame>& frames) {
  std::vector<double> times;
  times.reserve(frames.size());
  for (const TimedFrame& frame : frames) times.push_back(frame.ms);
  return times;
}

bool stalled(const TimedFrame& frame, double mean_ms) { return frame.ms > kStallTimesMean * mean_ms; }

// The events of frame `at` and of the `behind` frames before it, added up.
FrameEvents events_up_to(const std::vector<TimedFrame>& frames, std::size_t at, std::size_t behind) {
  FrameEvents sum{};
  const std::size_t first = at > behind ? at - behind : 0;
  for (std::size_t frame = first; frame <= at; ++frame) {
    for (std::size_t event = 0; event < kFrameEventCount; ++event) sum[event] += frames[frame].events[event];
  }
  return sum;
}

std::vector<Stall> stalls_of(const std::vector<TimedFrame>& frames, double mean_ms, std::size_t behind) {
  std::vector<Stall> stalls;
  for (std::size_t at = 0; at < frames.size(); ++at) {
    if (!stalled(frames[at], mean_ms)) continue;
    const TimedFrame& frame = frames[at];
    stalls.push_back({frame.step, frame.ms, likeliest_cause(events_up_to(frames, at, behind)), frame.step_ms});
  }
  return stalls;
}

}  // namespace

void collect_frame_events(bool on) {
  collecting() = on;
  counted() = FrameEvents{};
}

void count_frame_event(FrameEvent event) {
  if (collecting()) ++counted()[static_cast<std::size_t>(event)];
}

FrameEvents take_frame_events() {
  const FrameEvents events = counted();
  counted() = FrameEvents{};
  return events;
}

std::string_view frame_event_name(FrameEvent event) { return kEventNames[static_cast<std::size_t>(event)]; }

std::optional<FrameEvent> likeliest_cause(const FrameEvents& events) {
  for (std::size_t event = 0; event < kFrameEventCount; ++event) {
    if (events[event] > 0) return static_cast<FrameEvent>(event);
  }
  return std::nullopt;
}

StallTally tally_stalls(const std::vector<Stall>& stalls) {
  StallTally tally;
  for (const Stall& stall : stalls) {
    if (stall.cause) {
      ++tally.by_cause[static_cast<std::size_t>(*stall.cause)];
    } else {
      ++tally.unknown;
    }
  }
  return tally;
}

double percentile(std::vector<double> values, double share) {
  if (values.empty()) return 0.0;
  std::sort(values.begin(), values.end());
  const auto rank = static_cast<std::size_t>(std::ceil(share * static_cast<double>(values.size())));
  return values[std::clamp<std::size_t>(rank, 1, values.size()) - 1];
}

HitchReport hitch_report(const std::vector<TimedFrame>& frames, std::size_t frames_behind) {
  HitchReport report;
  if (frames.empty()) return report;
  const std::vector<double> times = times_of(frames);
  report.frames = frames.size();
  report.mean_ms = mean_of(frames);
  report.p99_ms = percentile(times, kWorstFramesShare);
  report.max_ms = *std::max_element(times.begin(), times.end());
  report.stalls = stalls_of(frames, report.mean_ms, frames_behind);
  return report;
}

}  // namespace redgem
