#pragma once

// What the graphics card can do beyond what every device the engine runs on can: its tier, found
// from the OpenGL its driver gave the window (a desktop window asks for the newest it has: see
// cmake/PatchRaylibNewestGl.cmake). The engine picks it; no game says it. A desktop card with
// OpenGL 4.3 or later has compute shaders, storage buffers and draws whose counts the card writes
// itself: the compute tier. Every other device (a Mac, at most OpenGL 4.1; a phone, OpenGL ES 3)
// is basic. For now the tier is only found and told (the log, `redgem shot`); work the card can
// take over is drawn on it as it comes.

#include <optional>
#include <string>

namespace redgem::render_detail {

enum class GpuTier { Basic, Compute };

// The OpenGL (or OpenGL ES) version of a context.
struct GraphicsVersion {
  int major = 0;
  int minor = 0;
  bool es = false;
};

inline constexpr GraphicsVersion kComputeVersion{4, 3, false};  // the least the compute tier needs
// Set to kBasicTierName, holds the card to the basic tier (to see or test the basic path on a card
// that has more); a desktop window then asks for OpenGL 3.3 (PatchRaylibNewestGl.cmake reads the
// same variable and name). Not a game's setting: the engine picks the tier.
inline constexpr const char* kTierVariable = "REDGEM_GPU_TIER";
inline constexpr const char* kBasicTierName = "basic";
inline constexpr const char* kComputeTierName = "compute";

// The tier of a context of `version` whose driver gave every function the compute tier calls.
// (No card needed: tested.)
GpuTier tier_of(const GraphicsVersion& version, bool has_functions);
// The tier a card that has `found` draws at when the tier variable holds `asked`.
GpuTier asked_tier(GpuTier found, const std::string& asked);
const char* tier_name(GpuTier tier);

// Finds the tier of the card the window just opened draws with (each renderer, as it is made).
void find_gpu_tier();
// The tier found last (basic before any window); held to another when asked (tests).
GpuTier gpu_tier();
void hold_gpu_tier(std::optional<GpuTier> tier);

// "OpenGL 4.6 (NVIDIA GeForce RTX 4050 Laptop GPU/PCIe/SSE2), compute tier": what the open window
// draws with.
std::string graphics_said();

}  // namespace redgem::render_detail
