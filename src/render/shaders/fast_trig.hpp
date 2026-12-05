#pragma once

// Arc tangent and arc sine as short polynomials, for the lit shader, which turns two directions a
// pixel into places on the surroundings' panorama: the built-in ones cost several times more, and these
// are off by less than a sixtieth of a degree (see fast_atan2 and fast_asin below, tested).

#include <cmath>
#include <iomanip>
#include <sstream>
#include <string>

namespace redgem::shaders {

// atan(a) for a in 0..1: a (C1 + a^2 (C3 + a^2 (C5 + a^2 (C7 + a^2 (C9 + a^2 C11))))), a minimax fit
// off by about a hundred-thousandth of a radian, so the two halves of each octant meet on its
// diagonal with no visible step.
inline constexpr float kAtanC1 = 0.99997726f;
inline constexpr float kAtanC3 = -0.33262347f;
inline constexpr float kAtanC5 = 0.19354346f;
inline constexpr float kAtanC7 = -0.11643287f;
inline constexpr float kAtanC9 = 0.05265332f;
inline constexpr float kAtanC11 = -0.01172120f;
// acos(x) for x in 0..1: sqrt(1 - x) (C0 + x (C1 + x (C2 + x C3))); C0 is a quarter turn, so the arc
// sine is exactly 0 at 0 (no step across the horizon).
inline constexpr float kAcosC0 = 1.57079633f;
inline constexpr float kAcosC1 = -0.2121144f;
inline constexpr float kAcosC2 = 0.0742610f;
inline constexpr float kAcosC3 = -0.0187293f;
inline constexpr float kHalfTurnRadians = 3.14159265f;
inline constexpr float kQuarterTurnRadians = 1.57079633f;
inline constexpr float kSmallestDivisor = 1e-20f;  // keeps a zero vector from dividing by zero

// The same polynomials on the processor, to test them.
inline float fast_atan2(float y, float x) {
  const float ax = std::fabs(x);
  const float ay = std::fabs(y);
  const float a = std::fmin(ax, ay) / std::fmax(std::fmax(ax, ay), kSmallestDivisor);
  const float s = a * a;
  float r = a * (kAtanC1 + s * (kAtanC3 + s * (kAtanC5 + s * (kAtanC7 + s * (kAtanC9 + s * kAtanC11)))));
  if (ay > ax) r = kQuarterTurnRadians - r;
  if (x < 0.0f) r = kHalfTurnRadians - r;
  return y < 0.0f ? -r : r;
}

inline float fast_asin(float x) {
  const float ax = std::fabs(x);
  const float r =
      kQuarterTurnRadians - std::sqrt(1.0f - ax) * (kAcosC0 + ax * (kAcosC1 + ax * (kAcosC2 + ax * kAcosC3)));
  return x < 0.0f ? -r : r;
}

inline constexpr int kGlslDigits = 9;  // enough for a float to come out as it went in

inline std::string fast_atan2_glsl() {
  std::ostringstream out;
  out << std::setprecision(kGlslDigits) << "float fastAtan2(float y, float x) {\n"
      << "  float ax = abs(x);\n  float ay = abs(y);\n"
      << "  float a = min(ax, ay) / max(max(ax, ay), " << kSmallestDivisor << ");\n"
      << "  float s = a * a;\n"
      << "  float r = a * (" << kAtanC1 << " + s * (" << kAtanC3 << " + s * (" << kAtanC5 << " + s * (" << kAtanC7
      << " + s * (" << kAtanC9 << " + s * " << kAtanC11 << ")))));\n"
      << "  if (ay > ax) r = " << kQuarterTurnRadians << " - r;\n"
      << "  if (x < 0.0) r = " << kHalfTurnRadians << " - r;\n"
      << "  return y < 0.0 ? -r : r;\n}\n";
  return out.str();
}

inline std::string fast_asin_glsl() {
  std::ostringstream out;
  out << std::setprecision(kGlslDigits) << "float fastAsin(float x) {\n  float ax = abs(x);\n"
      << "  float r = " << kQuarterTurnRadians << " - sqrt(1.0 - ax) * (" << kAcosC0 << " + ax * (" << kAcosC1
      << " + ax * (" << kAcosC2 << " + ax * " << kAcosC3 << ")));\n"
      << "  return x < 0.0 ? -r : r;\n}\n";
  return out.str();
}

// The GLSL of fastAtan2 and fastAsin, with the numbers above.
inline std::string fast_trig() { return fast_atan2_glsl() + fast_asin_glsl(); }

}  // namespace redgem::shaders
