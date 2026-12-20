#include "render/device_quality.hpp"

#include <algorithm>
#include <cctype>
#include <string_view>

#include "core/string_helpers.hpp"
#include "core/translations.hpp"
#include "render/card_memory.hpp"
#include "render/gl_extras.hpp"

namespace redgem {
namespace {

struct GlVersion {
  int major;
  int minor;
};

// The extensions that mark what a desktop card can do, the highest first.
struct VersionMark {
  std::string_view extension;
  GlVersion version{};
};
constexpr VersionMark kVersionMarks[] = {
    {"GL_ARB_direct_state_access", {4, 5}}, {"GL_ARB_compute_shader", {4, 3}}, {"GL_ARB_tessellation_shader", {4, 0}}};
// Below these, a card is from before the features the renderer leans on came in (tessellation-era
// desktop OpenGL on a card of its own; 4.1 on a computer's own chip, the most a Mac offers; OpenGL
// ES 3.2 on phones): it draws one step lower.
constexpr GlVersion kModernDiscreteGl{4, 0};
constexpr GlVersion kModernIntegratedGl{4, 1};
constexpr GlVersion kModernMobileGl{3, 2};
// A card of its own with less memory than this (a "3 GB" card, say) runs out at high: medium.
// ("4 GB" cards tell 4096 MB, or a little less where the driver keeps some.)
constexpr int kSmallestHighCardMegabytes = 3900;
constexpr const char* kDesktopApiName = "OpenGL";
constexpr const char* kMobileApiName = "OpenGL ES";

// What the drivers of a computer's own graphics chip call it, in small letters: Intel's chips
// (but its Arc cards); AMD's chips in its processors, by their names on Windows and their code
// names on Linux; Apple's.
constexpr std::string_view kIntegratedNames[] = {"intel",
                                                 "radeon graphics",
                                                 "radeon(tm) graphics",
                                                 "radeon vega",
                                                 "radeon(tm) vega",
                                                 "vega 3 graphics",
                                                 "vega 6 graphics",
                                                 "vega 8 graphics",
                                                 "vega 10 graphics",
                                                 "vega 11 graphics",
                                                 "r5 graphics",
                                                 "r7 graphics",
                                                 "renoir",
                                                 "cezanne",
                                                 "rembrandt",
                                                 "phoenix",
                                                 "raphael",
                                                 "van gogh",
                                                 "mendocino",
                                                 "picasso",
                                                 "raven",
                                                 "radeon 780m",
                                                 "radeon 760m",
                                                 "radeon 680m",
                                                 "radeon 660m",
                                                 "apple m"};
// Intel's cards of their own: the Arc A and B series (an Arc with no such number is a chip).
constexpr std::string_view kDiscreteIntelNames[] = {"arc(tm) a", "arc(tm) b", "arc a", "arc b"};
// Drivers that draw on the processor, or in a virtual machine, with no graphics card of their own.
constexpr std::string_view kWithoutCardNames[] = {"llvmpipe",
                                                  "softpipe",
                                                  "swiftshader",
                                                  "software rasterizer",
                                                  "apple software renderer",
                                                  "microsoft basic render",
                                                  "virgl",
                                                  "svga3d",
                                                  "vmware",
                                                  "parallels"};

template <std::size_t N>
bool names_any(const std::string& renderer, const std::string_view (&names)[N]) {
  const std::string said = lowered(renderer);
  return std::any_of(std::begin(names), std::end(names),
                     [&said](std::string_view name) { return said.find(name) != std::string::npos; });
}

bool knows_nothing(const DeviceTraits& device) { return device.renderer.empty() && !device.memory_mb; }
bool drawn_without_card(const DeviceTraits& device) { return names_any(device.renderer, kWithoutCardNames); }
bool intel_arc_card(const DeviceTraits& device) { return names_any(device.renderer, kDiscreteIntelNames); }

bool integrated_chip(const DeviceTraits& device) {
  return names_any(device.renderer, kIntegratedNames) && !intel_arc_card(device);
}

bool version_told(const DeviceTraits& device) { return device.gl_major > 0; }

bool below(GlVersion version, GlVersion other) {
  return version.major < other.major || (version.major == other.major && version.minor < other.minor);
}

// Whether the driver told a version, and it is below `modern`.
bool older_than(const DeviceTraits& device, GlVersion modern) {
  return version_told(device) && below({device.gl_major, device.gl_minor}, modern);
}

bool offers(const std::vector<std::string>& extensions, std::string_view name) {
  return std::find(extensions.begin(), extensions.end(), name) != extensions.end();
}

// The highest version whose mark is among `extensions`; {0, 0} for none.
GlVersion marked_version(const std::vector<std::string>& extensions) {
  for (const VersionMark& mark : kVersionMarks) {
    if (offers(extensions, mark.extension)) return mark.version;
  }
  return {0, 0};
}

bool small_card(const DeviceTraits& device) {
  return device.memory_mb && *device.memory_mb < kSmallestHighCardMegabytes;
}

QualityPreset mobile_quality(const DeviceTraits& device) {
  return older_than(device, kModernMobileGl) ? QualityPreset::Low : QualityPreset::Medium;
}

QualityPreset integrated_quality(const DeviceTraits& device) {
  return older_than(device, kModernIntegratedGl) ? QualityPreset::Low : QualityPreset::Medium;
}

QualityPreset discrete_quality(const DeviceTraits& device) {
  const bool held_back = small_card(device) || older_than(device, kModernDiscreteGl);
  return held_back ? QualityPreset::Medium : QualityPreset::High;
}

std::string version_said(const DeviceTraits& device) {
  if (!version_told(device)) return tr("game.device_quality.version_unknown");
  const std::string api = device.mobile ? kMobileApiName : kDesktopApiName;
  return api + " " + std::to_string(device.gl_major) + "." + std::to_string(device.gl_minor);
}

std::string memory_said(const DeviceTraits& device) {
  if (!device.memory_mb) return tr("game.device_quality.memory_unknown");
  return tr("game.device_quality.memory", {{"megabytes", std::to_string(*device.memory_mb)}});
}

}  // namespace

QualityPreset device_quality(const DeviceTraits& device) {
  if (knows_nothing(device)) return kUnknownDeviceQuality;
  if (drawn_without_card(device)) return QualityPreset::Low;
  if (device.mobile) return mobile_quality(device);
  if (integrated_chip(device)) return integrated_quality(device);
  return discrete_quality(device);
}

std::string device_quality_said(const DeviceTraits& device) {
  const std::string card = device.renderer.empty() ? tr("game.device_quality.card_unknown") : device.renderer;
  return tr("game.device_quality.picked", {{"quality", quality_name(device_quality(device))},
                                           {"card", card},
                                           {"version", version_said(device)},
                                           {"memory", memory_said(device)}});
}

void raise_to_extensions(DeviceTraits& device, const std::vector<std::string>& extensions) {
  const GlVersion marked = marked_version(extensions);
  if (device.mobile || !below({device.gl_major, device.gl_minor}, marked)) return;
  device.gl_major = marked.major;
  device.gl_minor = marked.minor;
}

DeviceTraits query_device_traits() {
  const render_detail::DeviceDescription told = render_detail::device_description();
  DeviceTraits device;
  device.renderer = told.renderer;
  device.gl_major = told.major;
  device.gl_minor = told.minor;
  device.mobile = told.mobile;
  device.memory_mb = query_card_memory().total_mb;
  raise_to_extensions(device, told.extensions);
  return device;
}

}  // namespace redgem
