#pragma once

// The tables the shaders index in loops: the soft shadows' disc of taps and the water's waves.
// Their numbers live here alone. On the desktop each is a uniform the engine sets once a program
// links (a constant one, its loop kept rolled in a large shader, is copied into slow memory for
// every pixel, and a uniform's initializer is not honoured by every driver); OpenGL ES, with no
// such uniforms, gets each written in as a constant. A shader names a table where it would declare
// it with a line `REDGEM_TABLE(NAME)` (shader_source.hpp's with_tables).

#include "scene/water_waves.hpp"

namespace redgem::shaders {

struct ShaderTable {
  const char* name;     // as the shaders name it
  const char* type;     // its entries' GLSL type
  int components;       // floats an entry
  int count;            // entries
  const float* values;  // components * count of them
};

inline constexpr int kSoftTaps = 16;  // the shaders' SOFT_TAPS
inline constexpr float kSoftDisc[] = {-0.942f, -0.399f, 0.946f,  -0.769f, -0.094f, -0.929f, 0.345f, 0.294f,
                                      -0.916f, 0.458f,  -0.815f, -0.879f, -0.383f, 0.277f,  0.975f, 0.756f,
                                      0.443f,  -0.975f, 0.537f,  -0.474f, -0.265f, -0.419f, 0.792f, 0.191f,
                                      -0.242f, 0.997f,  -0.814f, 0.914f,  0.200f,  0.786f,  0.144f, -0.141f};

// The waves' own are the simulation's too, which floats bodies on them: scene/water_waves.hpp.
using redgem::kWaterComponents;
using redgem::kWaterPhases;
using redgem::kWaterWaveCount;

// The ripples' finite log-band of heights: equal L2 weights.
inline constexpr int kWaterDetailCount = 12;  // the shaders' WATER_DETAIL_COUNT
inline constexpr float kWaterDetailComponents[] = {
    0.9939367674f,  0.1099531824f,   0.5084255560f, 0.158113883008f, -0.2621564185f, 0.9650253946f,
    0.3756597507f,  0.158113883008f, 0.7183267597f, 0.6957058763f,   0.3210140430f,  0.158113883008f,
    0.9561460767f,  -0.2928902183f,  0.2371872419f, 0.158113883008f, 0.1416896437f,  0.9899111298f,
    0.1752502389f,  0.158113883008f, 0.9351982192f, 0.3541246827f,   0.1497572940f,  0.158113883008f,
    0.7618238114f,  -0.6477842854f,  0.1106509834f, 0.158113883008f, 0.5223395608f,  0.8527375817f,
    0.0945550314f,  0.158113883008f, 0.9989674974f, -0.0454305962f,  0.0698637571f,  0.158113883008f,
    -0.1094144198f, 0.9939962197f,   0.0516201463f, 0.158113883008f, 0.8174767766f,  0.5759615610f,
    0.0441111719f,  0.158113883008f, 0.8991948659f, -0.4375483894f,  0.0325923661f,  0.158113883008f};
inline constexpr float kWaterDetailPhases[] = {3.8832220775f, 1.4832588477f, 5.3664809252f, 2.9665176954f,
                                               0.5665544657f, 4.4497765432f, 2.0498133134f, 5.9330353909f,
                                               3.5330721612f, 1.1331089314f, 5.0163310089f, 2.6163677792f};

inline constexpr int kVec4 = 4;
inline constexpr int kVec3 = 3;
inline constexpr int kVec2 = 2;
inline constexpr int kScalar = 1;
inline constexpr ShaderTable kShaderTables[] = {
    {"SOFT_DISC", "vec2", kVec2, kSoftTaps, kSoftDisc},
    {"WATER_COMPONENTS", "vec4", kVec4, kWaterWaveCount, kWaterComponents},
    {"WATER_PHASES", "vec2", kVec2, kWaterWaveCount, kWaterPhases},
    {"WATER_DETAIL_COMPONENTS", "vec4", kVec4, kWaterDetailCount, kWaterDetailComponents},
    {"WATER_DETAIL_PHASES", "float", kScalar, kWaterDetailCount, kWaterDetailPhases},
};

}  // namespace redgem::shaders
