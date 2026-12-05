#include "render/gpu_tier.hpp"

#include "core/platform.hpp"
#include "render/gl_extras.hpp"

#if defined(GRAPHICS_API_OPENGL_ES3)
#include <GLES3/gl3.h>
#else
#include "external/glad.h"  // raylib's loader: its functions are loaded once raylib opens a window
#endif

namespace redgem::render_detail {
namespace {

constexpr const char* kDesktopApi = "OpenGL ";
constexpr const char* kMobileApi = "OpenGL ES ";

std::optional<GpuTier> held_tier;
GpuTier found_tier = GpuTier::Basic;

bool at_least(const GraphicsVersion& version, const GraphicsVersion& least) {
  return version.major > least.major || (version.major == least.major && version.minor >= least.minor);
}

GraphicsVersion version_of(const DeviceDescription& device) { return {device.major, device.minor, device.mobile}; }

#if defined(GRAPHICS_API_OPENGL_ES3)
bool has_compute_functions() { return false; }
#else
// (Loaded by raylib with the rest of OpenGL, as far as the context's version goes: null past it.)
bool has_compute_functions() {
  const bool compute = glad_glDispatchCompute != nullptr && glad_glMemoryBarrier != nullptr;
  const bool buffers = glad_glBindBufferBase != nullptr && glad_glBindImageTexture != nullptr;
  return compute && buffers && glad_glDrawElementsIndirect != nullptr;
}
#endif

}  // namespace

GpuTier tier_of(const GraphicsVersion& version, bool has_functions) {
  const bool desktop_compute = !version.es && at_least(version, kComputeVersion);
  return desktop_compute && has_functions ? GpuTier::Compute : GpuTier::Basic;
}

GpuTier asked_tier(GpuTier found, const std::string& asked) { return asked == kBasicTierName ? GpuTier::Basic : found; }

const char* tier_name(GpuTier tier) { return tier == GpuTier::Compute ? kComputeTierName : kBasicTierName; }

void find_gpu_tier() {
  const GpuTier card = tier_of(version_of(device_description()), has_compute_functions());
  found_tier = asked_tier(card, platform::environment(kTierVariable));
}

GpuTier gpu_tier() { return held_tier ? *held_tier : found_tier; }

void hold_gpu_tier(std::optional<GpuTier> tier) { held_tier = tier; }

std::string graphics_said() {
  const DeviceDescription device = device_description();
  return (device.mobile ? kMobileApi : kDesktopApi) + std::to_string(device.major) + "." +
         std::to_string(device.minor) + " (" + device.renderer + "), " + tier_name(gpu_tier()) + " tier";
}

}  // namespace redgem::render_detail
