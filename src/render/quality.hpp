#pragma once

// How much the renderer does for a level, as the player of a game chooses it: a preset (low to
// ultra) or what the player set one by one (custom).

#include <optional>
#include <string>

#include "render/render_config.hpp"

namespace redgem {

enum class QualityPreset { Low, Medium, High, Ultra, Custom };

// The most a quality preset lets a level's environment ask for. A level gets what it asked for
// or less, never more: shares multiply what it asked for, the others hold it under them.
struct QualityCaps {
  int msaa = config::kMostSamples;                // samples per pixel
  bool temporal_antialias = true;                 // edges smoothed with the frames before
  int shadow_cascades = config::kMostCascades;    // pictures of the sun's shadow map
  float shadow_distance = 1.0f;                   // share of the meters the level's shadows reach
  int local_shadows = config::kMostLocalShadows;  // point and spot lights casting shadows (0: none)
  float scatter_density = 1.0f;                   // share of a scattered set's copies that are drawn
  float scatter_distance = 1.0f;                  // share of how far away scattered copies are drawn
  float sky_detail = 1.0f;                        // share of the sky picture's width, and of its light's
  float ambient_occlusion = 1.0f;                 // share of how dark creases get
  float bloom = 1.0f;                             // share of the glow around bright things
  float level_detail = 1.0f;                      // share of how far levels of detail made as the game
                                                  // loaded hold before a lighter one (see LevelDetail)
  float scene_resolution = 1.0f;                  // share of the output's width and height the 3D scene
                                                  // is drawn at, then rebuilt at full size from the
                                                  // frames before (0.5 to 1; see temporal.hpp)
};

// How a quality's level detail draws the levels of detail made as the game loaded: they take over
// at `made_reach` of the distance they were made for, and the shadow maps and the reflection judge
// every level as if it were `shadow_bias` and `reflection_bias` times as far (lighter levels where
// they show less). The best quality draws them barely apart from the meshes they were made from.
struct LevelDetail {
  float made_reach = 1.0f;
  float shadow_bias = 1.0f;
  float reflection_bias = 1.0f;
};

LevelDetail level_detail_of(const QualityCaps& caps);

bool operator==(const QualityCaps& a, const QualityCaps& b);
inline bool operator!=(const QualityCaps& a, const QualityCaps& b) { return !(a == b); }

const char* quality_name(QualityPreset quality);  // "low", "medium", "high", "ultra", "custom"
std::optional<QualityPreset> quality_from_name(const std::string& name);

// What a preset allows. Ultra (and Custom, until the player says otherwise) allows everything a
// level asks for.
QualityCaps preset_caps(QualityPreset quality);

}  // namespace redgem
