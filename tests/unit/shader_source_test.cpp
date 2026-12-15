#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <string>
#include <vector>

#include "render/auto_exposure.hpp"
#include "render/gpu_profile.hpp"
#include "render/local_shadows.hpp"
#include "render/shader_source.hpp"
#include "render/sky_fog.hpp"
#include "render/shaders/ambient_occlusion.hpp"
#include "render/shaders/antialias.hpp"
#include "render/shaders/bloom.hpp"
#include "render/shaders/exposure.hpp"
#include "render/shaders/lit_fragment.hpp"
#include "render/shaders/lit_vertex.hpp"
#include "render/shaders/motion.hpp"
#include "render/shaders/panorama.hpp"
#include "render/shaders/particle.hpp"
#include "render/shaders/shader_tables.hpp"
#include "render/shaders/shadow_depth.hpp"
#include "render/shaders/sky.hpp"
#include "render/shaders/temporal.hpp"
#include "render/shaders/tone_mapping.hpp"
#include "render/shaders/uniforms.hpp"
#include "render/shaders/water_waves.hpp"
#include "render/shaders/water_filter.hpp"
#include "render/texel_rows.hpp"

using namespace redgem;

namespace {

constexpr int kRowTexels = 64;
constexpr int kLights = 16;
constexpr const char* kBody = "\nint row(int texel) { return texel / TEXELS_PER_ROW; }\nvoid main() {}\n";
constexpr const char* kNote = "// a note before the version\n";
constexpr const char* kRowDefine = "\n#define TEXELS_PER_ROW 64";
constexpr const char* kLightDefine = "\n#define MAX_POINT_LIGHTS 16";
constexpr const char* kNoVersion = "void main() {}";
constexpr const char* kVersionWord = "#version";
constexpr const char* kDefineWord = "#define ";
// Every shader the engine compiles.
const std::string kEngineShaders[] = {shaders::lit_vertex(),
                                      shaders::lit_fragment(),
                                      shaders::depth_fragment(),
                                      shaders::depth_fragment(shaders::CasterDepth::FromPictures),
                                      shaders::kSkyVertex,
                                      shaders::sky_fragment(),
                                      shaders::sky_picture_fragment(),
                                      shaders::atmosphere_pass(shaders::kTransmittanceMain),
                                      shaders::atmosphere_pass(shaders::kMultipleMain),
                                      shaders::atmosphere_pass(shaders::kSkyViewMain),
                                      shaders::atmosphere_pass(shaders::kAerialMain),
                                      shaders::particle_vertex(),
                                      shaders::particle_fragment(),
                                      shaders::kPanoramaFragment,
                                      shaders::kAmbientOcclusionFragment,
                                      shaders::with_adapted_scale(shaders::kBrightFragment),
                                      shaders::kBlurFragment,
                                      shaders::composite_fragment(),
                                      shaders::kAntialiasFragment,
                                      shaders::motion_vertex(),
                                      shaders::motion_fragment(),
                                      shaders::kTemporalFragment,
                                      shaders::kSharpenFragment,
                                      shaders::kLuminanceFragment,
                                      shaders::kAdaptFragment};

std::string desktop_source() { return std::string(kNote) + shaders::kDesktopVersionLine + kBody; }

bool starts_with(const std::string& text, const std::string& start) {
  return text.compare(0, start.size(), start) == 0;
}

bool contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

// The number a GLSL constant `name` is set to in `source` ("const float NAME = 0.08;").
float glsl_number(const std::string& source, const std::string& name) {
  const std::string assigned = name + " = ";
  const std::size_t at = source.find(assigned);
  REQUIRE(at != std::string::npos);
  return std::stof(source.substr(at + assigned.size()));
}

}  // namespace

TEST_CASE("on phones a shader starts with their header instead of the desktop version") {
  const std::string prepared = shaders::with_header(desktop_source(), shaders::kMobileHeader, kRowTexels, kLights);
  CHECK(starts_with(prepared, shaders::kMobileHeader));
  CHECK_FALSE(contains(prepared, shaders::kDesktopVersionLine));
  CHECK_FALSE(contains(prepared, kNote));  // the version must be the very first line
}

TEST_CASE("on desktop a shader keeps its version line, moved to the very start") {
  const std::string prepared =
      shaders::with_header(desktop_source(), shaders::kDesktopVersionLine, kRowTexels, kLights);
  CHECK(starts_with(prepared, shaders::kDesktopVersionLine));
  CHECK_FALSE(contains(prepared, kNote));
}

TEST_CASE("a shader learns the engine's limits right after its header, before its own code") {
  const std::string prepared = shaders::with_header(desktop_source(), shaders::kMobileHeader, kRowTexels, kLights);
  const std::string expected = std::string(shaders::kMobileHeader) + kRowDefine + kLightDefine + kBody;
  CHECK(prepared == expected);
}

TEST_CASE("text without a version line is left as it is") {
  CHECK(shaders::with_header(kNoVersion, shaders::kMobileHeader, kRowTexels, kLights) == kNoVersion);
}

TEST_CASE("every engine shader is prepared with a version first and the engine's own numbers") {
  const std::string rows =
      std::string(kDefineWord) + shaders::kTexelRowName + " " + std::to_string(render_math::kTexelsPerRow) + "\n";
  const std::string lights =
      std::string(kDefineWord) + shaders::kPointLightLimitName + " " + std::to_string(shaders::kMaxPointLights) + "\n";
  for (const std::string& source : kEngineShaders) {
    const std::string prepared = shaders::for_this_gpu(source.c_str());
    CHECK(starts_with(prepared, kVersionWord));
    CHECK(contains(prepared, rows));
    CHECK(contains(prepared, lights));
  }
}

TEST_CASE("no engine shader sets a limit of its own that could disagree with the engine's") {
  for (const std::string& source : kEngineShaders) {
    CHECK_FALSE(contains(source, std::string(kDefineWord) + shaders::kPointLightLimitName));
    CHECK_FALSE(contains(source, std::string(kDefineWord) + shaders::kTexelRowName));
  }
}

TEST_CASE("the shaders start with what this build's graphics API wants") {
  const std::string prepared = shaders::for_this_gpu(shaders::lit_vertex().c_str());
  CHECK(starts_with(prepared, gpu_profile::kShaderHeader));
}

TEST_CASE("the lit vertex shader holds no array of bones: a skeleton's bones are fetched from the frame's texels") {
  CHECK_FALSE(contains(shaders::lit_vertex(), "boneMatrices["));
  CHECK(contains(shaders::lit_vertex(), std::string("uniform sampler2D ") + shaders::kFrameTexels));
  CHECK(contains(shaders::lit_vertex(), "texelFetch"));
}

TEST_CASE("the motion pass places each vertex as the lit pass does, from this frame's texels and the last one's") {
  const std::string motion = shaders::motion_vertex();
  CHECK(contains(motion, shaders::kVertexPlacement));
  CHECK(contains(shaders::lit_vertex(), shaders::kVertexPlacement));
  CHECK(contains(motion, std::string("uniform sampler2D ") + shaders::kPreviousTexels));
}

TEST_CASE("both passes place a still copy where it was from this frame's own record, and others from the last one's") {
  const std::string placement = shaders::kVertexPlacement;
  CHECK(contains(placement, std::string("uniform float ") + shaders::kStillTexels));
  CHECK(contains(placement, "placedBy(toWorld, position, ground, frameTexels, record, clock, true)"));
  CHECK(contains(placement, "placed(previousTexels, record, clock, true)"));
  for (const std::string& vertex : {shaders::motion_vertex(), shaders::lit_vertex()}) {
    CHECK(contains(vertex, "placedBefore("));
    CHECK_FALSE(contains(vertex, "* placed(previousTexels"));
  }
}

TEST_CASE("the lit pass writes where its pixels moved from as the motion pass does, into a second color") {
  const std::string fragment = shaders::lit_fragment();
  CHECK(contains(fragment, shaders::kMotionOf));
  CHECK(contains(shaders::motion_fragment(), shaders::kMotionOf));
  CHECK(contains(fragment, "layout(location = 0) out vec4 finalColor;"));
  CHECK(contains(fragment, "layout(location = 1) out vec4 motionColor;"));
  CHECK(contains(fragment, std::string("uniform float ") + shaders::kWritesMotion));
  CHECK(contains(shaders::lit_vertex(), shaders::kLitMotionVertex));
  CHECK(contains(shaders::lit_vertex(), std::string("uniform sampler2D ") + shaders::kPreviousTexels));
}

TEST_CASE("every pass that places vertices shapes them with the engine's shape-key numbers") {
  const std::string limits = shaders::shape_key_limits();
  CHECK(contains(limits, "MORPH_TEXELS = " + std::to_string(render_math::kMorphTexels) + ";"));
  CHECK(contains(limits, "MORPH_TEXEL = " + std::to_string(render_math::kMorphTexel) + ";"));
  CHECK(contains(limits, "TEXELS_PER_MORPH_VERTEX = " + std::to_string(render_math::kTexelsPerMorphVertex) + ";"));
  for (const std::string& source : {shaders::lit_vertex(), shaders::motion_vertex()}) {
    CHECK(contains(source, limits));
    CHECK(contains(source, std::string("uniform sampler2D ") + shaders::kMorphTexels));
    CHECK(contains(source, std::string("uniform float ") + shaders::kMorphFirst));
    CHECK(contains(source, "gl_VertexID"));
  }
}

TEST_CASE("the lit pass and the shadow map's leave out the same pixels of a fading copy, written once") {
  constexpr const char* kNoiseName = "NOISE_WEIGHTS =";
  for (const std::string& source : {shaders::lit_fragment(), shaders::depth_fragment()}) {
    CHECK(source.find(shaders::kCopyFade) != std::string::npos);
    CHECK(source.find(kNoiseName) == source.rfind(kNoiseName));  // defined once
  }
}

TEST_CASE("the shadow map reads an impostor's cut-out and the depth its picture shows, none of its normals") {
  const std::string depth = shaders::depth_fragment(shaders::CasterDepth::FromPictures);
  CHECK(depth.find("impostorCoverage()") != std::string::npos);
  // The depth (the surface's alpha), read at full size from the picture nearest the sun.
  CHECK(depth.find(std::string("textureLod(") + shaders::kImpostorSurface) != std::string::npos);
  CHECK(depth.find(std::string("texture(") + shaders::kImpostorSurface) == std::string::npos);
  CHECK(depth.find("impostorTexel") == std::string::npos);  // (colors, normals and depths blended)
  // The lit and motion passes still blend three pictures, lit by their normals.
  for (const std::string& source : {shaders::lit_fragment(), shaders::motion_fragment()}) {
    CHECK(source.find("impostorTexel()") != std::string::npos);
    CHECK(source.find(shaders::kImpostorSurface) != std::string::npos);
  }
}

TEST_CASE("only the impostors' shadow program writes its pixels' depth: every other caster keeps early depth tests") {
  constexpr const char* kWritesDepth = "gl_FragDepth";
  CHECK_FALSE(contains(shaders::depth_fragment(shaders::CasterDepth::AsDrawn), kWritesDepth));
  CHECK(contains(shaders::depth_fragment(shaders::CasterDepth::FromPictures), kWritesDepth));
}

TEST_CASE("the coating shader is enabled only when a scene asks for layered materials") {
  const shaders::LitFeatures plain;
  const shaders::LitFeatures coated{false, false, true};
  CHECK(plain != coated);
  CHECK_FALSE(contains(shaders::lit_fragment(plain), shaders::kClearcoatSwitch));
  CHECK(contains(shaders::lit_fragment(coated), shaders::kClearcoatSwitch));
}

namespace {

constexpr std::size_t kMinimumWaterComponents = 6;
constexpr std::size_t kMaximumWaterComponents = 8;
constexpr std::size_t kWaveFields = 4;
constexpr std::size_t kWaveLengthField = 2;
constexpr std::size_t kWaveWeightField = 3;
constexpr float kDominantWaterX = 0.8f;
constexpr float kDominantWaterZ = 0.6f;
constexpr float kMinimumDirectionAgreement = 0.9f;  // less than 26 degrees from the dominant direction
constexpr float kMinimumWavelengthRatio = 1.15f;    // distinct scales, rather than almost duplicated carriers
constexpr float kMinimumDirectionSpread = 0.5f;     // waves spread on both sides of the dominant direction
using WaterComponent = std::array<float, kWaveFields>;

std::vector<WaterComponent> water_components() {
  std::vector<WaterComponent> components;
  for (int wave = 0; wave < shaders::kWaterWaveCount; ++wave) {
    WaterComponent component{};
    for (std::size_t field = 0; field < kWaveFields; ++field)
      component[field] = shaders::kWaterComponents[static_cast<std::size_t>(wave) * kWaveFields + field];
    components.push_back(component);
  }
  return components;
}

float water_direction_offset(const WaterComponent& component) {
  return kDominantWaterX * component[1] - kDominantWaterZ * component[0];
}

}  // namespace

TEST_CASE("water spectrum bounds displacement with normalized positive weights and distinct length scales") {
  const auto components = water_components();
  REQUIRE(components.size() >= kMinimumWaterComponents);
  CHECK(components.size() <= kMaximumWaterComponents);
  float weight = 0.0f;
  float previous_length = std::numeric_limits<float>::infinity();
  for (const auto& component : components) {
    CHECK(component[kWaveWeightField] > 0.0f);
    CHECK(component[kWaveLengthField] > 0.0f);
    CHECK(previous_length / component[kWaveLengthField] > kMinimumWavelengthRatio);
    weight += component[kWaveWeightField];
    previous_length = component[kWaveLengthField];
  }
  CHECK(weight == doctest::Approx(1.0f));
}

TEST_CASE("water carriers share one prevailing direction without forming a perpendicular wave grid") {
  const auto components = water_components();
  REQUIRE(components.size() >= kMinimumWaterComponents);
  float lowest = 1.0f;
  float highest = -1.0f;
  for (const auto& component : components) {
    CHECK(component[0] * component[0] + component[1] * component[1] == doctest::Approx(1.0f));
    CHECK(component[0] * kDominantWaterX + component[1] * kDominantWaterZ >= kMinimumDirectionAgreement);
    lowest = std::min(lowest, water_direction_offset(component));
    highest = std::max(highest, water_direction_offset(component));
  }
  CHECK(highest - lowest >= kMinimumDirectionSpread);
}

TEST_CASE("water normal filtering is fragment only and keeps vertex and motion geometry unfiltered") {
  shaders::LitFeatures water;
  water.water = true;
  CHECK(contains(shaders::lit_fragment(water), shaders::kWaterFilter));
  CHECK_FALSE(contains(shaders::lit_fragment(), shaders::kWaterFilter));
  CHECK_FALSE(contains(shaders::lit_vertex(), shaders::kWaterFilter));
  CHECK_FALSE(contains(shaders::motion_vertex(), shaders::kWaterFilter));
  CHECK(contains(shaders::lit_vertex(), shaders::kWaterWaves));
  CHECK(contains(shaders::motion_vertex(), shaders::kWaterWaves));
}

TEST_CASE("the lit shader's shadows of point and spot lights use the renderer's own numbers") {
  const std::string lit = shaders::lit_fragment();
  CHECK(contains(lit, "MAX_LOCAL_SHADOWS = " + std::to_string(render_math::kMaxLocalShadows) + ";"));
  CHECK(contains(lit, "LOCAL_TILES_ACROSS = " + std::to_string(render_math::kLocalTilesAcross) + ".0;"));
  CHECK(contains(lit, "LOCAL_ATLAS_TEXELS = " + std::to_string(render_math::kLocalShadowAtlasSize) + ".0;"));
  CHECK(contains(lit, "LOCAL_POLE = 0.99;"));
  CHECK(render_math::kStraightUpOrDown == doctest::Approx(0.99f));
  CHECK(contains(lit, std::string("uniform vec4 ") + shaders::kPointLightSpots));
  CHECK(contains(shaders::particle_vertex(), std::string("uniform vec4 ") + shaders::kPointLightSpots));
}

TEST_CASE("particles take as many lights' shadows as the lit shader, from the same atlas") {
  const std::string limit = "PARTICLE_LOCAL_SHADOWS = " + std::to_string(render_math::kMaxLocalShadows) + ";";
  CHECK(contains(shaders::particle_vertex(), limit));
  CHECK(contains(shaders::particle_fragment(), limit));
  CHECK(contains(shaders::particle_fragment(), std::string("uniform sampler2D ") + shaders::kLocalShadowMap));
  CHECK(contains(shaders::particle_fragment(), std::string("uniform int ") + shaders::kLocalShadowCount));
  CHECK(contains(shaders::particle_vertex(), std::string("uniform int ") + shaders::kLocalShadowCount));
}

TEST_CASE("the tone mapping pass takes auto exposure's adapted brightness, and the lit pass light through leaves") {
  for (const char* pass : {shaders::kCompositeFragment, shaders::kBrightFragment}) {
    const std::string exposed = shaders::with_adapted_scale(pass);
    CHECK(starts_with(exposed.substr(exposed.find(kVersionWord)), shaders::kDesktopVersionLine));
    CHECK(contains(exposed, std::string("uniform sampler2D ") + shaders::kExposureTexture));
    CHECK(contains(exposed, std::string("uniform float ") + shaders::kAutoExposure));
    CHECK(contains(exposed, std::string("uniform float ") + shaders::kExposureCompensation));
    CHECK(exposed.find(kVersionWord) < exposed.find(shaders::kExposureTexture));  // after its version line
  }
  CHECK(contains(shaders::kAdaptFragment, std::string("uniform sampler2D ") + shaders::kLuminanceTexture));
  CHECK(contains(shaders::kLuminanceFragment, std::string("uniform vec2 ") + shaders::kCellSize));
  CHECK(contains(shaders::lit_fragment(), std::string("uniform float ") + shaders::kFoliageTranslucency));
  CHECK(contains(shaders::lit_fragment(), std::string("uniform float ") + shaders::kFoliageOcclusion));
  CHECK(contains(shaders::lit_fragment(), "const float CROWN_DARKEST"));
}

TEST_CASE("the screen's picture is encoded with the same sRGB curve color pictures are decoded with") {
  const std::string composite = shaders::composite_fragment();
  CHECK(contains(composite, "vec3 srgbFromLinear("));
  CHECK(contains(composite, "color = srgbFromLinear(color);"));
  CHECK(contains(composite, "return linearFromSrgb(shown);"));  // AgX's screen values, back to light
  CHECK_FALSE(contains(composite, "GAMMA"));
  CHECK(composite.find(kVersionWord) < composite.find("SRGB_POWER"));  // after its version line
  const std::string lit = shaders::lit_fragment();
  const std::size_t tint = lit.find("linearFromSrgb(texture(specularColorMap");
  REQUIRE(tint != std::string::npos);
  CHECK(lit.find("vec3 linearFromSrgb(vec3 shown);") < tint);  // declared before the tint reads it
  CHECK(contains(lit, shaders::kSrgbDecode));                  // and defined
}

TEST_CASE("the adaptation shader exposes for middle grey, and guards the highlights, as the engine's math does") {
  const std::string grey = std::to_string(render_math::kMiddleGreyLog2).substr(0, 6);  // "-2.473"
  CHECK(contains(shaders::kAdaptFragment, "MIDDLE_GREY_LOG2 = " + grey));
  const std::string adapt = shaders::kAdaptFragment;
  CHECK(glsl_number(adapt, "HIGHLIGHT_SHARE") == doctest::Approx(render_math::kHighlightShare));
  CHECK(glsl_number(adapt, "HIGHLIGHT_ROOM") == doctest::Approx(render_math::kHighlightRoom));
  CHECK(glsl_number(adapt, "HIGHLIGHT_GUARD") == doctest::Approx(render_math::kHighlightGuard));
  CHECK(glsl_number(adapt, "HIGHLIGHT_BINS") == doctest::Approx(static_cast<float>(render_math::kHighlightBins)));
  CHECK(glsl_number(adapt, "HIGHLIGHT_BIN_LOW") == doctest::Approx(render_math::kHighlightBinLow));
  CHECK(glsl_number(adapt, "HIGHLIGHT_BIN_WIDTH") == doctest::Approx(render_math::kHighlightBinWidth));
  CHECK(glsl_number(adapt, "EDGE_WEIGHT") == doctest::Approx(render_math::kEdgeWeight));
  CHECK(glsl_number(adapt, "METERING_SPREAD") == doctest::Approx(render_math::kMeteringSpread));
  CHECK(glsl_number(adapt, "DARK_CLIP") == doctest::Approx(render_math::kDarkClip));
  CHECK(glsl_number(adapt, "BRIGHT_CLIP") == doctest::Approx(render_math::kBrightClip));
}

TEST_CASE("the air's light over the sky and the particles takes the sun's share the lit shader's air does") {
  const std::string lit = shaders::lit_fragment(shaders::LitFeatures{});
  CHECK(glsl_number(lit, "AIR_SUN_AROUND") == doctest::Approx(render_math::kAirSunAround));
}

TEST_CASE("the lit shader reads the air's haze and clouds only when the scene has the air") {
  shaders::LitFeatures air;
  air.atmosphere = true;
  CHECK(contains(shaders::lit_fragment(air), "#define ATMOSPHERE"));
  CHECK(contains(shaders::lit_fragment(air), std::string("uniform sampler2D ") + shaders::kAerialTable));
  CHECK_FALSE(contains(shaders::lit_fragment(), shaders::kAerialTable));
  CHECK(shaders::lit_fragment(air) != shaders::lit_fragment());
}

namespace {

constexpr const char* kSoftDiscMark = "REDGEM_TABLE(SOFT_DISC)";
constexpr const char* kUnknownMark = "REDGEM_TABLE(NO_SUCH_TABLE)";

}  // namespace

TEST_CASE("a table named in a shader becomes a uniform the engine sets, or on OpenGL ES its numbers") {
  const std::string source = std::string("before\n") + kSoftDiscMark + "\nafter";
  const std::string uniform = shaders::with_tables(source, false);
  CHECK(contains(uniform, "uniform vec2 SOFT_DISC[" + std::to_string(shaders::kSoftTaps) + "];"));
  CHECK_FALSE(contains(uniform, shaders::kTableMarkOpen));
  const std::string constant = shaders::with_tables(source, true);
  CHECK(contains(constant, "const vec2 SOFT_DISC[" + std::to_string(shaders::kSoftTaps) + "] = vec2["));
  CHECK(contains(constant, "vec2(-0.94"));  // (the first tap, to nine digits)
  CHECK(contains(constant, "after"));
}

TEST_CASE("a table no engine table is called is left for the compiler to refuse, the next still declared") {
  const std::string source = std::string(kUnknownMark) + "\n" + kSoftDiscMark;
  const std::string declared = shaders::with_tables(source, false);
  CHECK(contains(declared, kUnknownMark));
  CHECK(contains(declared, "uniform vec2 SOFT_DISC["));
}

TEST_CASE("every engine shader comes out with its tables declared") {
  for (const std::string& source : kEngineShaders)
    CHECK_FALSE(contains(shaders::for_this_gpu(source.c_str()), shaders::kTableMarkOpen));
}
