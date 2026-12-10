#include "render/scatter_details.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

#include "render/screen_levels.hpp"

namespace redgem::render_math {
namespace {

constexpr float kNever = std::numeric_limits<float>::infinity();
// How far apart, in meters, two levels of a set that does not fade start at the least: a set's
// own level is drawn at least this far before a level made for it takes over.
constexpr float kLeastStretch = 1.0f;

// Where a level starts: its mesh, the distance, the own level it draws the records of, and
// whether it was made for that one.
struct Stop {
  int mesh = kNoIndex;
  float from = 0.0f;
  std::size_t source = 0;
  bool made = false;
};

// One of the set's own levels: its mesh, where it starts and where the next one starts, and the
// levels made for its mesh.
struct OwnLevel {
  int mesh = kNoIndex;
  float from = 0.0f;
  float end = kNever;
  const std::vector<ScatterDetail>* details = nullptr;
};

// What the made levels of a set are placed by.
struct Placing {
  float scale = 1.0f;
  float tan_half_fov = 0.0f;
  float spacing = kLeastStretch;  // the least distance between two levels' starts
  float fade = 0.0f;
  float made_reach = kFullReach;  // share of its distance a level made as the game loaded switches at
};

// The set's own levels, the last one ending at `end`.
std::vector<OwnLevel> own_levels(const ScatterSet& set, float end) {
  std::vector<OwnLevel> levels{{set.mesh, set.visible_from, kNever, &set.details}};
  for (const ScatterLod& lod : set.lods) {
    levels.back().end = lod.from;
    levels.push_back({lod.mesh, lod.from, kNever, &lod.details});
  }
  levels.back().end = end;
  return levels;
}

// Whether the set is drawn as an impostor anywhere: one asked for, starting before it ends.
bool has_impostor(const ScatterSet& set, int impostor) {
  return impostor != kNoIndex && set.impostor.on() && impostor_from(set) + set.fade < set.visible_to;
}

// Where a level made for a set's mesh may be drawn from.
float reached(const ScatterDetail& detail, const Placing& placing) {
  const float reach = detail.made ? placing.made_reach : kFullReach;
  return detail_distance(detail, placing.scale, placing.tan_half_fov) * reach;
}

// Whether the last level placed was made for `source`'s mesh, and may already be drawn at `distance`.
bool lighter_fits(const Stop& last, std::size_t source, float distance) {
  return last.made && last.source == source && distance <= last.from;
}

// The levels made for one own level, after it: each from where it may be drawn, a lighter one
// taking the place of the one before when it may already be drawn there.
void place_details(std::vector<Stop>& stops, const OwnLevel& own, std::size_t source, const Placing& placing) {
  for (const ScatterDetail& detail : *own.details) {
    const float wanted = reached(detail, placing);
    if (lighter_fits(stops.back(), source, wanted)) {
      stops.back().mesh = detail.mesh;
      continue;
    }
    const float from = std::max(wanted, stops.back().from + placing.spacing);
    if (from + placing.fade >= own.end) break;  // (it would not finish fading in)
    stops.push_back({detail.mesh, from, source, true});
  }
}

std::vector<Stop> stops_of(const ScatterSet& set, const Placing& placing, int impostor) {
  std::vector<Stop> stops;
  const bool far_impostor = has_impostor(set, impostor);
  const std::vector<OwnLevel> own = own_levels(set, far_impostor ? impostor_from(set) : set.visible_to);
  for (std::size_t source = 0; source < own.size(); ++source) {
    stops.push_back({own[source].mesh, own[source].from, source, false});
    place_details(stops, own[source], source, placing);
  }
  if (far_impostor) stops.push_back({impostor, impostor_from(set), own.size() - 1, true});
  return stops;
}

DrawnLevel drawn_from(const std::vector<Stop>& stops, std::size_t at, const ScatterSet& set) {
  const bool last = at + 1 == stops.size();
  const LevelSpan span{stops[at].from, last ? set.visible_to : stops[at + 1].from + set.fade, at > 0, !last};
  return {stops[at].mesh, span, stops[at].source, stops[at].made};
}

std::size_t triangles_of(int mesh, const std::vector<std::size_t>& triangles) {
  return is_index_of(mesh, triangles.size()) ? triangles[static_cast<std::size_t>(mesh)] : 0;
}

// The lightest of the levels made for a mesh (its last), in triangles: none when it has none.
std::optional<std::size_t> lightest_made(const std::vector<ScatterDetail>& details,
                                         const std::vector<std::size_t>& triangles) {
  if (details.empty()) return std::nullopt;
  return triangles_of(details.back().mesh, triangles);
}

// Whether `lod` is weak beside the shipped level before it (of mesh `before`), and a level made
// for the last level kept (`details`) is lighter.
bool outdone(const ScatterLod& lod, int before, const std::vector<ScatterDetail>& details,
             const std::vector<std::size_t>& triangles) {
  const std::size_t own = triangles_of(lod.mesh, triangles);
  const std::optional<std::size_t> made = lightest_made(details, triangles);
  return own > 0 && weak_level(own, triangles_of(before, triangles)) && made && *made < own;
}

// Whether a set's copies are small plants (grass, ferns, shrubs): the largest copy's bounding
// sphere, as its base mesh's made levels know it, is at most kMostPlantRadius meters.
bool small_plants(const ScatterSet& set) {
  return !set.details.empty() && set.details.front().radius * largest_scale(set) <= kMostPlantRadius;
}

// `lods` (the set's own) without the weak ones a made level outdoes (see strong_levels).
std::vector<ScatterLod> strong_lods(std::vector<ScatterLod> lods, const ScatterSet& set,
                                    const std::vector<std::size_t>& triangles) {
  std::vector<ScatterLod> kept;
  kept.reserve(lods.size());
  int before = set.mesh;
  std::vector<ScatterDetail> details = set.details;  // (of the last level kept)
  for (ScatterLod& lod : lods) {
    const int mesh = lod.mesh;
    if (!outdone(lod, before, details, triangles)) {
      details = lod.details;
      kept.push_back(std::move(lod));
    }
    before = mesh;
  }
  return kept;
}

void include_mesh(Bounds& held, int mesh, const std::vector<Bounds>& bounds) {
  if (!is_index_of(mesh, bounds.size())) return;
  const Bounds& own = bounds[static_cast<std::size_t>(mesh)];
  if (!own.valid) return;
  held.include(own.min);
  held.include(own.max);
}

void drop_see_through(std::vector<ScatterDetail>& details, const std::vector<bool>& see_through) {
  const auto drawn_through = [&see_through](const ScatterDetail& detail) {
    return is_index_of(detail.mesh, see_through.size()) && see_through[static_cast<std::size_t>(detail.mesh)];
  };
  details.erase(std::remove_if(details.begin(), details.end(), drawn_through), details.end());
}

}  // namespace

ScatterSet opaque_details(ScatterSet set, const std::vector<bool>& see_through) {
  drop_see_through(set.details, see_through);
  for (ScatterLod& lod : set.lods) drop_see_through(lod.details, see_through);
  return set;
}

bool weak_level(std::size_t lighter, std::size_t heavier) {
  return static_cast<float>(lighter) > static_cast<float>(heavier) * kWeakLevelShare;
}

ScatterSet strong_levels(ScatterSet set, const std::vector<std::size_t>& triangles) {
  if (small_plants(set)) set.lods = strong_lods(std::move(set.lods), set, triangles);
  return set;
}

float detail_distance(const ScatterDetail& detail, float scale, float tan_half_fov) {
  if (detail.below <= 0.0f || tan_half_fov <= 0.0f) return kNever;
  return detail.radius * scale / (detail.below * tan_half_fov);
}

float impostor_from(const ScatterSet& set) {
  const float last_own = set.lods.empty() ? set.visible_from : set.lods.back().from;
  return std::max(set.impostor.from, fully_drawn_from(last_own, set.fade));
}

// (Measured from where the impostor started, not where it was asked for: it waits for the last
// level to fade in.)
ScatterSet impostor_moved_out(ScatterSet set, float from) {
  if (!set.impostor.on()) return set;  // (none: its distance is endless)
  const float started = impostor_from(set);
  if (from <= started) return set;
  set.impostor.from = from;
  if (!set.lods.empty()) set.lods.back().from += from - started;
  return set;
}

std::vector<DrawnLevel> drawn_levels(const ScatterSet& set, float scale, float tan_half_fov, float made_reach,
                                     int impostor) {
  const Placing placing{scale, tan_half_fov, std::max(set.fade, kLeastStretch), set.fade, made_reach};
  const std::vector<Stop> stops = stops_of(set, placing, impostor);
  std::vector<DrawnLevel> levels;
  levels.reserve(stops.size());
  for (std::size_t at = 0; at < stops.size(); ++at) levels.push_back(drawn_from(stops, at, set));
  return levels;
}

Bounds levels_bounds(const ScatterSet& set, const std::vector<Bounds>& bounds) {
  Bounds held;
  include_mesh(held, set.mesh, bounds);
  for (const ScatterLod& lod : set.lods) include_mesh(held, lod.mesh, bounds);
  return held;
}

float largest_scale(const ScatterSet& set) {
  float largest = 0.0f;
  for (const Transform& place : set.places) largest = std::max(largest, longest_axis(place.scale));
  return largest > 0.0f ? largest : 1.0f;
}

}  // namespace redgem::render_math
