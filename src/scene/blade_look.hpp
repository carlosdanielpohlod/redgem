#pragma once

// Grass blades made by the graphics card (Grass.field): a blade mesh's vertices only say which
// blade they belong to and where along it they are, and the vertex shader shapes each blade from
// its look and from a hash of its copy's place and its own number (render/shaders/grass_blades.hpp).
// A mesh whose look has no blades is an ordinary mesh.

#include <cstddef>
#include <vector>

#include "core/math.hpp"

namespace redgem {

inline constexpr int kNoBlades = 0;
// A look's numbers when not given (see BladeLook).
inline constexpr float kBladeRadius = 0.5f;
inline constexpr float kShortestBlade = 0.3f;
inline constexpr float kLongestBlade = 0.8f;
inline constexpr float kBladeWidth = 0.012f;
inline constexpr float kBladeTilt = 0.45f;
inline constexpr float kBladeCurl = 1.9f;
inline constexpr float kBladeRootShade = 0.3f;
inline constexpr float kTuftRadius = 0.12f;
inline constexpr float kTuftFan = 0.6f;
inline constexpr float kSeedHead = 0.2f;
inline constexpr float kSeedHeadWidth = 0.012f;
inline constexpr float kStemLength = 1.25f;
inline constexpr float kSpikeletLength = 0.15f;           // of its stem's length
inline constexpr float kSpikeletSpread = 0.5f;            // radians from upright
inline constexpr Vec3 kSeedHeadTint{0.95f, 0.85f, 0.6f};  // ripe seed, straw-colored
inline constexpr Vec3 kDryTint{1.0f, 0.88f, 0.6f};
// The most cells of an atlas whose looks (CardAtlas::cells) a card mesh takes: the shader holds them
// where a blade mesh holds its picture's blades (render_math::kMostBladeColumns).
inline constexpr int kMostCellLooks = 32;
inline constexpr std::size_t kFloatsPerCellLook = 3;

// Cards in place of blades (GroundCover.field): each "blade" is a flat card showing one cell of its
// material's picture, an atlas of `columns` by `rows` cells (a fallen leaf, clover, moss, a small
// fern), its root at the cell's bottom edge. A card is `aspect` times as wide as it is long and does
// not narrow; it leans `least_tilt` to the look's `tilt` radians from upright (a right angle: lying
// on the ground) and curls the look's `curl` more by its tip (below zero: its tip curls up). Fewer,
// lighter levels grow their cards whole, not only wider. No columns: blades.
// `crossed` cards stand in pairs, the second turned a right angle about the first's root, so a
// standing card seen edge on still shows the other. `cells`, when not empty, gives each cell of the
// atlas (row by row) its own look, kFloatsPerCellLook numbers each: the share of the cards that
// show it or a cell before it (the last 1), and the least and most it leans (radians). Empty, the
// cells are shown as often as each other and lean `least_tilt` to the look's `tilt`.
struct CardAtlas {
  int columns = 0;
  int rows = 0;
  float aspect = 1.0f;
  float least_tilt = 0.0f;
  bool crossed = false;
  std::vector<float> cells;
};

// How the blades of a blade mesh grow: a copy's blades stand within `radius` meters of its origin,
// each `shortest` to `longest` meters long, `width` meters wide at its root and narrowing to a
// point. A blade leans up to `tilt` radians from upright at its root and curls up to `curl` more
// by its tip. Its color goes from `root_shade` of its picture's at the root to all of it at the
// tip (the clump's own shadow). A lighter level draws fewer blades, each `widen` times as wide.
// Between `thin_from` and `thin_to` meters (a switch between levels, judged as passes judge them,
// when `thins_to_switch`) the blades thin out to `kept` of them, and the segments become
// `next_segments` (0: as they are): see scene/blade_levels.hpp.
// The blades may stand in `tufts` tufts a patch, `tuft_radius` from each tuft's middle, leaning
// `fan` more at its edge, the tufts' heights `tuft_heights` apart (a share); `stems` of them are
// seed stems `stem_length` times as long, nearly upright and thin, their last `head` a seed head
// `head_width` wide tinted `head_tint`. With `spikelets`, each stem takes that many blades after it
// as its head's branches (a panicle): `spikelet_length` of its length, splayed `spread` from
// upright, `head_width` wide and tinted as its head. `dry` of them are tinted `dry_tint`, their brightness
// differs by `brightness`, and a tuft's heart is `heart` as bright at the root as its edge. The
// others' tips dry: up to `dry_tips` of a blade's length (each its own share) turns to `dry_tint`
// toward its tip.
struct BladeLook {
  int blades = kNoBlades;
  int segments = 1;
  float radius = kBladeRadius;
  float shortest = kShortestBlade;
  float longest = kLongestBlade;
  float width = kBladeWidth;
  float widen = 1.0f;
  float tilt = kBladeTilt;
  float curl = kBladeCurl;
  float root_shade = kBladeRootShade;
  float thin_from = 0.0f;
  float thin_to = 0.0f;
  bool thins_to_switch = false;
  float kept = 1.0f;
  int next_segments = 0;
  int tufts = 0;
  float tuft_radius = kTuftRadius;
  float fan = kTuftFan;
  float tuft_heights = 0.0f;
  float stems = 0.0f;
  float head = kSeedHead;
  float head_width = kSeedHeadWidth;
  float stem_length = kStemLength;
  int spikelets = 0;
  float spikelet_length = kSpikeletLength;
  float spread = kSpikeletSpread;
  float dry = 0.0f;
  float heart = 1.0f;
  float brightness = 0.0f;
  float dry_tips = 0.0f;
  Vec3 head_tint = kSeedHeadTint;
  Vec3 dry_tint = kDryTint;
  CardAtlas cards{};

  bool any() const { return blades > kNoBlades; }
  bool draws_cards() const { return cards.columns > 0; }
};

}  // namespace redgem
