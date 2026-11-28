#include "project/run_profile.hpp"

#include <stdexcept>

#include "app/engine.hpp"
#include "core/frame_profiler.hpp"
#include "core/translations.hpp"
#include "project/scene_text.hpp"
#include "script/script_profile.hpp"

namespace redgem::tools {
namespace {

constexpr int kMillisecondDecimals = 2;
constexpr int kRateDecimals = 1;
constexpr const char* kIndent = "  ";
constexpr const char* kFrameName = "frame";  // (the whole frame, before its phases)

FrameProfiler& profiler(Engine& engine) {
  FrameProfiler* value = engine.script_context().profiler;
  if (value == nullptr) throw std::logic_error("an engine without its frame profiler");
  return *value;
}

std::string milliseconds(double value) { return number_text(value, kMillisecondDecimals); }

std::string timing_line(const std::string& name, double mean, double peak) {
  return kIndent +
         tr("project.run.profile_timing",
            {{"name", name}, {"mean", milliseconds(mean)}, {"peak", milliseconds(peak)}}) +
         "\n";
}

// The frame, then each phase that took any time.
std::string timing_lines(const ProfileSummary& summary) {
  std::string text = timing_line(kFrameName, summary.mean.frame_ms, summary.peak.frame_ms);
  for (std::size_t index = 0; index < kProfilePhaseCount; ++index) {
    if (summary.peak.phase_ms[index] <= 0.0) continue;
    const std::string name(profile_phase_name(static_cast<ProfilePhase>(index)));
    text += timing_line(name, summary.mean.phase_ms[index], summary.peak.phase_ms[index]);
  }
  return text;
}

std::string frames_text(const ProfileSummary& summary) {
  const std::string heading = tr(
      "project.run.profile_frames",
      {{"frames", std::to_string(summary.samples)}, {"rate", number_text(summary.frames_per_second, kRateDecimals)}});
  return heading + "\n" + timing_lines(summary);
}

std::string scripts_text(const ScriptProfile& profile) {
  if (profile.samples() == 0) return std::string(tr("project.run.profile_no_samples")) + "\n";
  std::string text = tr("project.run.profile_scripts", {{"samples", std::to_string(profile.samples())}}) + "\n";
  for (const ScriptMethodStat& method : profile.top(kProfiledMethodsShown))
    text += kIndent + script_method_line(method, profile.samples()) + "\n";
  return text;
}

}  // namespace

void start_run_profile(Engine& engine) { profiler(engine).set_enabled(true); }

std::string run_profile_text(Engine& engine) {
  return frames_text(profiler(engine).summary()) + scripts_text(engine.scripts().vm().sampler().profile());
}

}  // namespace redgem::tools
