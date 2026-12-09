#include "render/quality.hpp"

#include <algorithm>
#include <tuple>
#include <utility>

namespace redgem {
namespace {

using QualityName = std::pair<QualityPreset, const char*>;
constexpr QualityName kQualityNames[] = {{QualityPreset::Low, "low"},
                                         {QualityPreset::Medium, "medium"},
                                         {QualityPreset::High, "high"},
                                         {QualityPreset::Ultra, "ultra"},
                                         {QualityPreset::Custom, "custom"}};

// What each preset below ultra allows: a card that draws high runs a level at its best but for
// the farthest shadows and grass; medium halves what costs most; low draws a plain picture.
// (Two samples a pixel at high: about a tenth faster than four on a dense level. With temporal
// smoothing the picture hardly differs; a level that turns it off shows its edges a little more.)
constexpr int kHighSamples = 2;
constexpr int kHighCascades = 3;
constexpr float kHighReach = 0.75f;  // of the shadows' and the scattered copies' distance
constexpr float kHighDensity = 0.75f;
constexpr int kHighLocalShadows = 2;  // point and spot lights casting shadows
constexpr int kMediumSamples = 2;
constexpr int kMediumCascades = 2;
constexpr float kMediumReach = 0.5f;
constexpr float kMediumDensity = 0.5f;
constexpr float kMediumSky = 0.25f;  // 2048 pixels across
constexpr float kMediumOcclusion = 0.5f;
constexpr int kMediumLocalShadows = 1;
constexpr float kLowReach = 0.35f;
constexpr float kLowDensity = 0.25f;
constexpr float kLowSky = 0.125f;  // 1024
// How far made levels of detail hold: high a little nearer than ultra, medium and low at a quarter
// of its distances (a pixel off where they take over; see detail_levels.hpp).
constexpr float kHighLevelDetail = 0.7f;
constexpr float kLeastLevelDetail = 0.25f;
constexpr float kMostLevelDetail = 1.0f;
// The share of the output's sides the scene is drawn at, rebuilt to full size from the frames
// before. High draws the window's size: at three quarters, dense swaying grass came out softer
// than at full size, for about a tenth more frames on a scene its triangles cost most. Medium and
// low draw fewer pixels (low, without the frames before, is only stretched).
constexpr float kHighSceneResolution = 1.0f;
constexpr float kMediumSceneResolution = 0.67f;
constexpr float kLowSceneResolution = 0.5f;

// The passes' level biases at the least level detail and at the most, in between along the share.
// The water shows the reflection sharp: from high's level detail up, it takes the picture's levels.
constexpr float kLeastDetailShadowBias = 2.0f;
constexpr float kMostDetailShadowBias = 1.0f;
// High's: the most a dense forest's shadows took with no change seen (1.8 began to show on the
// nearest tree's leaves), for about a twentieth of the shadows' cost.
constexpr float kHighDetailShadowBias = 1.6f;
constexpr float kLeastDetailReflectionBias = 2.0f;
constexpr float kSharpReflectionBias = 1.0f;

// The value at `at` (kLeastLevelDetail to `full`, held there above) on the line from `least` to
// `most`.
float along_detail(float at, float full, float least, float most) {
  const float share = (std::min(at, full) - kLeastLevelDetail) / (full - kLeastLevelDetail);
  return least + (most - least) * share;
}

// The shadows' level bias at `at`: from the least level detail's to high's, then on to the most's.
float shadow_bias_at(float at) {
  if (at <= kHighLevelDetail) return along_detail(at, kHighLevelDetail, kLeastDetailShadowBias, kHighDetailShadowBias);
  const float share = (at - kHighLevelDetail) / (kMostLevelDetail - kHighLevelDetail);
  return kHighDetailShadowBias + (kMostDetailShadowBias - kHighDetailShadowBias) * share;
}

QualityCaps high_caps() {
  QualityCaps caps;
  caps.msaa = kHighSamples;
  caps.shadow_cascades = kHighCascades;
  caps.shadow_distance = kHighReach;
  caps.local_shadows = kHighLocalShadows;
  caps.scatter_density = kHighDensity;
  caps.scatter_distance = kHighReach;
  caps.level_detail = kHighLevelDetail;
  caps.scene_resolution = kHighSceneResolution;
  return caps;
}

QualityCaps medium_caps() {
  QualityCaps caps;
  caps.msaa = kMediumSamples;
  caps.shadow_cascades = kMediumCascades;
  caps.shadow_distance = kMediumReach;
  caps.local_shadows = kMediumLocalShadows;
  caps.scatter_density = kMediumDensity;
  caps.scatter_distance = kMediumReach;
  caps.sky_detail = kMediumSky;
  caps.ambient_occlusion = kMediumOcclusion;
  caps.level_detail = kLeastLevelDetail;
  caps.scene_resolution = kMediumSceneResolution;
  return caps;
}

QualityCaps low_caps() {
  QualityCaps caps;
  caps.msaa = 0;
  caps.temporal_antialias = false;
  caps.shadow_cascades = 1;
  caps.shadow_distance = kLowReach;
  caps.local_shadows = 0;
  caps.scatter_density = kLowDensity;
  caps.scatter_distance = kLowReach;
  caps.sky_detail = kLowSky;
  caps.ambient_occlusion = 0.0f;
  caps.bloom = 0.0f;
  caps.level_detail = kLeastLevelDetail;
  caps.scene_resolution = kLowSceneResolution;
  return caps;
}

}  // namespace

bool operator==(const QualityCaps& a, const QualityCaps& b) {
  const auto fields = [](const QualityCaps& caps) {
    return std::make_tuple(caps.msaa, caps.temporal_antialias, caps.shadow_cascades, caps.shadow_distance,
                           caps.local_shadows, caps.scatter_density, caps.scatter_distance, caps.sky_detail,
                           caps.ambient_occlusion, caps.bloom, caps.level_detail, caps.scene_resolution);
  };
  return fields(a) == fields(b);
}

LevelDetail level_detail_of(const QualityCaps& caps) {
  const float at = std::clamp(caps.level_detail, kLeastLevelDetail, kMostLevelDetail);
  return {at, shadow_bias_at(at), along_detail(at, kHighLevelDetail, kLeastDetailReflectionBias, kSharpReflectionBias)};
}

const char* quality_name(QualityPreset quality) {
  for (const auto& [preset, name] : kQualityNames) {
    if (preset == quality) return name;
  }
  return kQualityNames[0].second;  // (every preset has its name)
}

std::optional<QualityPreset> quality_from_name(const std::string& name) {
  for (const auto& [preset, known] : kQualityNames) {
    if (name == known) return preset;
  }
  return std::nullopt;
}

QualityCaps preset_caps(QualityPreset quality) {
  switch (quality) {
    case QualityPreset::Low:
      return low_caps();
    case QualityPreset::Medium:
      return medium_caps();
    case QualityPreset::High:
      return high_caps();
    default:
      return {};
  }
}

}  // namespace redgem
