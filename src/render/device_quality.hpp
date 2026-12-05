#pragma once

// The quality a game starts at on a device whose player has not chosen one, and whose game.json
// names none: picked from what the graphics card is. A computer's own (integrated) chip and a
// phone draw low or medium, a graphics card of its own (discrete) draws high. Ultra is only ever
// the player's choice (or the game's): a card that can hold it at a steady pace is not told apart
// from one that cannot by what the driver says of it.

#include <optional>
#include <string>
#include <vector>

#include "render/quality.hpp"

namespace redgem {

// What the driver tells of the graphics card, once a window is open.
struct DeviceTraits {
  std::string renderer;  // GL_RENDERER: "NVIDIA GeForce RTX 4050 Laptop GPU/PCIe/SSE2", "Mesa Intel(R) UHD..."
  int gl_major = 0;      // the OpenGL (or OpenGL ES) version the context has; 0 when not told
  int gl_minor = 0;
  bool mobile = false;           // OpenGL ES: a phone's or a tablet's chip
  std::optional<int> memory_mb;  // the card's whole memory, when its driver tells (see card_memory.hpp)
};

// What a game falls back to when nothing is known of the card.
inline constexpr QualityPreset kUnknownDeviceQuality = QualityPreset::High;

// The quality the device draws at until its player chooses one. A pure function of what the
// driver told, so that every kind of card can be tested.
QualityPreset device_quality(const DeviceTraits& device);

// "quality high picked for NVIDIA GeForce RTX 4050 Laptop GPU/PCIe/SSE2 (OpenGL 4.6, 6141 MB of
// graphics memory)...": for the log.
std::string device_quality_said(const DeviceTraits& device);

// The engine asks for an OpenGL 3.3 context, and most drivers then tell 3.3 whatever the card can
// do. What a card can do is told by its extensions instead: the device's version raised to the
// highest whose mark the driver offers (ARB_direct_state_access 4.5, ARB_compute_shader 4.3,
// ARB_tessellation_shader 4.0). OpenGL ES contexts tell their own version: left as they are.
void raise_to_extensions(DeviceTraits& device, const std::vector<std::string>& extensions);

// Asks the driver (a window must be open).
DeviceTraits query_device_traits();

}  // namespace redgem
