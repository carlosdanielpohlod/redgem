#pragma once

// A full-screen pass: raylib's default vertex shader feeds it (fragTexCoord, fragColor).

#include <string>

#include "render/shaders/exposure.hpp"
#include "render/shaders/srgb_decode.hpp"

namespace redgem::shaders {

// HDR scene + bloom -> exposure (the environment's, times the adapted one when auto exposure is on:
// see exposure.hpp, whose adaptedScale with_adapted_scale puts in), the grade (saturation, and
// contrast around middle grey, in linear light), a filmic tone curve (Environment::tone_curve), vignette, the sRGB
// curve (shaders/srgb_decode.hpp). Alpha carries the luma, which the anti-aliasing pass reads. Under water (underwater
// > 0) the picture wobbles a little and fades with distance into the water's own color, what its absorption leaves of
// the light (render/underwater.hpp).
inline constexpr const char* kCompositeFragment = R"GLSL(
#version 330
in vec2 fragTexCoord;
uniform sampler2D texture0;
uniform sampler2D bloomTexture;
uniform float bloomStrength;
uniform float exposure;
uniform float vignette;
uniform int toneCurve;       // 0 standard, 1 filmic, 2 AgX (Environment::tone_curve)
uniform float contrast;      // 1 = unchanged
uniform float saturation;    // 1 = unchanged
uniform float grain;         // film grain strength
uniform float aberration;    // color fringing toward the corners
uniform float motionBlur;    // 0..1: streaks away from the center, as when moving fast
uniform float backdropBlur;  // 0..1: the whole picture soft, behind a menu
uniform float time;
uniform float underwater;            // 0 above the water, 1 under it, between while crossing
uniform vec3 underwaterAbsorption;   // per meter
uniform sampler2D depthTexture;      // the scene's depth, to know how much water each pixel is seen through
uniform float nearPlane;
uniform float farPlane;
out vec4 finalColor;
const int BLUR_TAPS = 10;
const float BLUR_REACH = 0.07;        // of the way to the center, at full motion blur
const float BLUR_CLEAR_RADIUS = 0.3;  // the middle of the picture stays sharp
const int BACKDROP_RINGS = 3;         // circles of taps around each pixel, at a full backdrop blur
const int BACKDROP_SPOKES = 8;        // taps on each circle
const float BACKDROP_REACH = 0.025;   // the outer circle's radius, as a share of the picture's height
const float RING_TWIST = 0.5;         // spokes each circle is turned past the last
const float TURN = 6.2831853;
const float ABERRATION_REACH = 0.0035;
const float GRAIN_SCALE = 0.08;
const vec2 NOISE_DRIFT = vec2(173.0, 311.0);  // pixels the noise pattern jumps each frame, so it never sits still
const int FILMIC_CURVE = 1;
const int AGX_CURVE = 2;
// The standard curve is an ACES fit (the FILMIC_ constants) bent channel by channel. The filmic
// curve is the same, taken by each pixel's brightest channel and the others scaled
// with it: a color keeps its hue as it brightens, where a curve per channel slides bright greens
// toward yellow (green flattens first and red catches up). Toward white it pales instead, as film
// does: from HIGHLIGHT_START of the screen's luminance, by up to HIGHLIGHT_PALING.
const float FILMIC_A = 2.51;
const float FILMIC_B = 0.03;
const float FILMIC_C = 2.43;
const float FILMIC_D = 0.59;
const float FILMIC_E = 0.14;
const float FILMIC_TINY = 1e-6;  // a black pixel's brightest channel, so as not to divide by zero
const float BRIGHTEST_GRADED = 65504.0;  // half float's largest: the most light the grade gives the curve
const float HIGHLIGHT_START = 0.5;
const float HIGHLIGHT_PALING = 0.8;
// AgX (Troy Sobotka's; this polynomial fit after Benjamin Wrensch): the light into a wider gamut
// that bends toward white as it brightens. Flatter and paler than the filmic curve. Middle grey
// (0.18) times AGX_MID_GREY_SCALE comes out as it does through the filmic curve (0.267 linear).
const float AGX_MID_GREY_SCALE = 1.3331;
const mat3 AGX_INSET = mat3(0.842479062253094, 0.0423282422610123, 0.0423756549057051,
                            0.0784335999999992, 0.878468636469772, 0.0784336,
                            0.0792237451477643, 0.0791661274605434, 0.879142973793104);
const mat3 AGX_OUTSET = mat3(1.19687900512017, -0.0528968517574562, -0.0529716355144438,
                             -0.0980208811401368, 1.15190312990417, -0.0980434501171241,
                             -0.0990297440797205, -0.0989611768448433, 1.15107367264116);
const float AGX_MIN_EV = -12.47393;  // stops around middle grey the curve spans
const float AGX_MAX_EV = 4.026069;
const float AGX_TINY = 1e-10;        // no log of zero
const float AGX_C6 = 15.5;           // the curve's polynomial, highest power first
const float AGX_C5 = -40.14;
const float AGX_C4 = 31.96;
const float AGX_C3 = -6.868;
const float AGX_C2 = 0.4298;
const float AGX_C1 = 0.1191;
const float AGX_C0 = -0.00232;
const float LINEAR_MID_GREY = 0.18;
const vec3 LINEAR_LUMA = vec3(0.2126, 0.7152, 0.0722);  // Rec. 709, of linear light
const float VIGNETTE_START = 0.35;  // distance from the center where the darkening begins
const float VIGNETTE_END = 1.0;
const vec3 LUMA = vec3(0.299, 0.587, 0.114);
const vec2 MIDDLE = vec2(0.5);        // of the picture, in texture coordinates
const float EDGE_DISTANCE = 2.0;      // distances from the middle are counted so that the edges are at 1
const float NOISE_MIDDLE = 0.5;       // noise is 0..1: around this it darkens as often as it lightens
const vec2 NOISE_DIRECTION = vec2(12.9898, 78.233);  // the usual one-line hash: a sine too fast to follow
const float NOISE_SCALE = 43758.5453;
const float WOBBLE_REACH = 0.004;     // of the picture: how far under water bends it
const float WOBBLE_FREQUENCY = 23.0;  // ripples across the picture
const float WOBBLE_SPEED = 1.7;       // radians per second
const float FOG_SCALE = 2.0;          // particles in the water scatter as much again as it absorbs
const float FOG_COLOR_DEPTH = 4.0;    // meters of water the light reaching the camera came through
const float FOG_BRIGHTNESS = 0.35;    // linear light of the water's own color
vec3 agxCurve(vec3 x) {
  vec3 x2 = x * x;
  vec3 x4 = x2 * x2;
  return AGX_C6 * x4 * x2 + AGX_C5 * x4 * x + AGX_C4 * x4 + AGX_C3 * x2 * x + AGX_C2 * x2 + AGX_C1 * x + AGX_C0;
}

vec3 agx(vec3 color) {
  vec3 stops = clamp(log2(max(AGX_INSET * color * AGX_MID_GREY_SCALE, AGX_TINY)), AGX_MIN_EV, AGX_MAX_EV);
  vec3 shown = AGX_OUTSET * agxCurve((stops - AGX_MIN_EV) / (AGX_MAX_EV - AGX_MIN_EV));
  return linearFromSrgb(shown);  // its curve gives the screen's values: back to linear light
}

float filmicCurve(float x) {
  return clamp((x * (FILMIC_A * x + FILMIC_B)) / (x * (FILMIC_C * x + FILMIC_D) + FILMIC_E), 0.0, 1.0);
}

vec3 standard(vec3 color) {
  return vec3(filmicCurve(color.r), filmicCurve(color.g), filmicCurve(color.b));
}

vec3 filmic(vec3 color) {
  float brightest = max(max(color.r, color.g), max(color.b, FILMIC_TINY));
  vec3 shown = color * (filmicCurve(brightest) / brightest);
  float luma = dot(shown, LINEAR_LUMA);
  return mix(shown, vec3(luma), smoothstep(HIGHLIGHT_START, 1.0, luma) * HIGHLIGHT_PALING);
}

// Saturation, then contrast as a power around middle grey (in stops, as film's is), in linear light.
// The power's base and exponent stay above 0 (pow(0, 0) is undefined), its result below half
// float's largest, so a bright sun under strong contrast stays white instead of overflowing.
vec3 graded(vec3 color) {
  color = max(mix(vec3(dot(color, LINEAR_LUMA)), color, saturation), FILMIC_TINY);
  vec3 spread = pow(color / LINEAR_MID_GREY, vec3(max(contrast, FILMIC_TINY)));
  return min(LINEAR_MID_GREY * spread, vec3(BRIGHTEST_GRADED));
}

float noise(vec2 at) { return fract(sin(dot(at, NOISE_DIRECTION)) * NOISE_SCALE); }

vec2 underwaterWobble(vec2 at) {
  vec2 phase = at.yx * WOBBLE_FREQUENCY + vec2(time * WOBBLE_SPEED);
  return vec2(sin(phase.x), cos(phase.y)) * WOBBLE_REACH * underwater;
}

// How far from the camera the surface a pixel shows is, in meters (the far plane for the sky).
float viewDistance(vec2 at) {
  float ndc = texture(depthTexture, at).r * 2.0 - 1.0;
  return 2.0 * nearPlane * farPlane / (farPlane + nearPlane - ndc * (farPlane - nearPlane));
}

vec3 underwaterFog(vec3 scene, vec2 at) {
  if (underwater <= 0.0) return scene;
  vec3 through = exp(-underwaterAbsorption * viewDistance(at) * FOG_SCALE);
  vec3 water = exp(-underwaterAbsorption * FOG_COLOR_DEPTH) * FOG_BRIGHTNESS;
  return mix(scene, scene * through + water * (1.0 - through), underwater);
}

// The lit scene around a point, averaged over circles of taps (each turned half a step from the
// last, so that they do not line up): the picture behind a menu, out of focus.
vec3 backdrop(vec2 at, vec3 scene) {
  vec2 size = vec2(textureSize(texture0, 0));
  vec2 across = vec2(size.y / size.x, 1.0) * backdropBlur * BACKDROP_REACH;
  vec3 sum = scene;
  for (int ring = 1; ring <= BACKDROP_RINGS; ring++) {
    float reach = float(ring) / float(BACKDROP_RINGS);
    for (int spoke = 0; spoke < BACKDROP_SPOKES; spoke++) {
      float angle = (float(spoke) + float(ring) * RING_TWIST) * TURN / float(BACKDROP_SPOKES);
      sum += texture(texture0, at + vec2(cos(angle), sin(angle)) * across * reach).rgb;
    }
  }
  return sum / float(BACKDROP_RINGS * BACKDROP_SPOKES + 1);
}

// The lit scene at a point, with the lens's color fringes: red and blue land a little apart.
vec3 lens(vec2 at, vec2 fromMiddle) {
  vec2 fringe = fromMiddle * aberration * ABERRATION_REACH;
  return vec3(texture(texture0, at + fringe).r, texture(texture0, at).g, texture(texture0, at - fringe).b);
}

void main() {
  vec2 at = fragTexCoord + underwaterWobble(fragTexCoord);
  vec2 fromMiddle = at - MIDDLE;
  vec3 scene = lens(at, fromMiddle);
  if (motionBlur > 0.0) {
    // Speed: everything streaks away from where the camera is heading, more toward the edges.
    float streak = motionBlur * BLUR_REACH * smoothstep(BLUR_CLEAR_RADIUS, 1.0, length(fromMiddle) * EDGE_DISTANCE);
    // Each pixel starts its taps at a slightly different place: the steps between them then show
    // as fine noise instead of bands.
    float start = noise(gl_FragCoord.xy + fract(time) * NOISE_DRIFT);
    for (int tap = 1; tap < BLUR_TAPS; tap++) {
      scene += lens(at - fromMiddle * streak * ((float(tap) - start) / float(BLUR_TAPS - 1)), fromMiddle);
    }
    scene /= float(BLUR_TAPS);
  }
  if (backdropBlur > 0.0) scene = backdrop(at, scene);
  // Under water, the glow of bright things (the sun through the surface) fades into the water too.
  scene = underwaterFog(scene + texture(bloomTexture, at).rgb * bloomStrength, at);
  vec3 color = graded(scene * exposure * adaptedScale());
  color = clamp(toneCurve == AGX_CURVE ? agx(color) : (toneCurve == FILMIC_CURVE ? filmic(color) : standard(color)),
                0.0, 1.0);
  float fromCenter = length(fragTexCoord - MIDDLE) * EDGE_DISTANCE;
  color *= 1.0 - vignette * smoothstep(VIGNETTE_START, VIGNETTE_END + VIGNETTE_START, fromCenter);
  color = srgbFromLinear(color);
  color += (noise(gl_FragCoord.xy + fract(time) * NOISE_DRIFT) - NOISE_MIDDLE) * grain * GRAIN_SCALE;
  color = clamp(color, 0.0, 1.0);
  finalColor = vec4(color, dot(color, LUMA));
}
)GLSL";

// The tone mapping pass's whole source: kCompositeFragment with the adapted exposure and the sRGB
// curves after its version line.
inline std::string composite_fragment() {
  std::string text = with_adapted_scale(kCompositeFragment);
  const std::size_t line_end = text.find('\n', text.find(kVersionDirective));
  return text.insert(line_end + 1, srgb_curves());
}

}  // namespace redgem::shaders
