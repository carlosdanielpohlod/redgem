#pragma once

// The renderer's numbers: what a scene is drawn with when it does not say, and the limits of what
// is drawn.

#include <cstddef>

namespace redgem::config {

inline constexpr int kTargetFps = 60;
// What a side of a game's window may be, in pixels (game.json and the player's settings are not
// trusted to be sane).
inline constexpr int kMinWindowSide = 320;
inline constexpr int kMaxWindowSide = 16384;

// --- Quality an environment may ask for ------------------------------------------
inline constexpr int kMostSamples = 8;   // samples a pixel: what every desktop card holds (phones: 4)
inline constexpr int kMostCascades = 4;  // pictures of the sun's shadow map (render_math::kMaxShadowCascades)
// Point and spot lights that cast shadows in one frame (render_math::kMaxLocalShadows).
inline constexpr int kMostLocalShadows = 4;
inline constexpr float kDefaultShadowDistance = 150.0f;  // meters the cascades reach, unless the environment says
inline constexpr float kFarthestShadows = 2000.0f;       // meters
// Meters: the nearest shadows reach. More than any camera's near plane, so that a cascade has room.
inline constexpr float kNearestShadows = 1.0f;
inline constexpr float kWidestSunDegrees = 10.0f;  // shadow_softness: wider makes every shadow a blur

// --- Cameras and lights ----------------------------------------------------------
inline constexpr float kDefaultCameraDistance = 10.0f;
inline constexpr float kDefaultSunIntensity = 1.0f;
// Used when the scene has no sun light (direction the light travels, normalized at runtime).
inline constexpr float kDefaultSunDirectionX = -1.0f;
inline constexpr float kDefaultSunDirectionY = -2.0f;
inline constexpr float kDefaultSunDirectionZ = -1.0f;
// Blender light strengths are exported raw: sun in W/m^2, point lights in Watts.
inline constexpr float kSunStrengthScale = 0.4f;
inline constexpr float kPointWattScale = 0.002f;
inline constexpr float kDefaultPointLightRange = 20.0f;
inline constexpr std::size_t kMaxVerticesPerMesh = 65535;  // raylib uses 16-bit indices
inline constexpr int kFpsCounterX = 10;
inline constexpr int kFpsCounterY = 10;

}  // namespace redgem::config
