#pragma once

// Copies fading out (or in) by distance, the same in the lit pass, the shadow map's and the motion
// pass's: the
// noise that picks which of their pixels go, and whether a pixel goes. A part of a fragment
// shader, put after its version line.

namespace redgem::shaders {

inline constexpr const char* kCopyFade = R"GLSL(
const vec3 NOISE_WEIGHTS = vec3(0.06711056, 0.00583715, 52.9829189);  // interleaved gradient noise

uniform float noiseShift;  // 0..1: how the pattern is shifted this frame (0 unless set)

// A number 0..1 that changes from pixel to pixel without a pattern the eye picks up (and, shifted
// by noiseShift, from frame to frame: see temporal.hpp), for the pixel whose middle is `pixel`.
float noiseAt(vec2 pixel) { return fract(fract(NOISE_WEIGHTS.z * fract(dot(pixel, NOISE_WEIGHTS.xy))) + noiseShift); }
float pixelNoise() { return noiseAt(gl_FragCoord.xy); }

// Whether a pixel of a copy that is fading out (or in) by distance is left out: a share of the
// pixels that grows as it fades. A copy fading in leaves out exactly the pixels that one fading
// out over the same distances keeps, so two levels of detail cross over without a gap. A pixel left
// out goes only once its texels are read: a picture's smaller copy is picked by how its reads
// change across each 2 x 2 pixels, and a pixel gone before reading leaves that undefined on some
// renderers (the software one read an impostor's pictures from the wrong copies, and lost a share
// of its pixels, wherever the fade left out a neighbour).
bool fadedAway(vec4 copy) {
  if (min(copy.x, copy.y) >= 1.0) return false;  // (most copies: no noise worked out)
  float noise = pixelNoise();
  return noise >= copy.x || noise < 1.0 - copy.y;
}

// The pixel's noise for a copy's own dither (its cut-out, an impostor's cover): within the share
// of the noise its fade keeps, made 0..1 again. With the pixel's noise as it is, a copy fading in
// keeps only its noisiest pixels, which its dither, against the same noise, then leaves out where
// the copy covers less than all of the pixel: what it covers there went nowhere, as the level fading
// out has left those pixels to it.
const float FADE_TINY = 1e-6;  // a fade keeping this little keeps nothing
float keptNoise(vec4 copy) {
  float from = 1.0 - min(copy.y, 1.0);
  return clamp((pixelNoise() - from) / max(min(copy.x, 1.0) - from, FADE_TINY), 0.0, 1.0);
}
)GLSL";

}  // namespace redgem::shaders
