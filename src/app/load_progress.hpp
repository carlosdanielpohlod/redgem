#pragma once

// How far a scene read in the background has come, from 0 to 1 (Game.loading_progress): the share
// of the whole each step of a load is counted as. The file is read and its pictures decoded on the
// loader's thread (SceneLoad::progress), then the scene is made ready over the loading frames
// (SceneActivation::progress): its bodies, its navigation grid, and what it is drawn with sent to
// the graphics card.

#include <algorithm>
#include <cstddef>

namespace redgem::load_progress {

inline constexpr float kNone = 0.0f;
inline constexpr float kAll = 1.0f;

// Of the whole load: the read on the loader's thread; making it ready over the frames is the rest.
inline constexpr float kReadShare = 0.5f;
// Of the read: the file parsed and its terrains' layers read; decoding its pictures (when the game
// draws them) is the rest.
inline constexpr float kParsedShare = 0.4f;
// Of making it ready: its bodies, then its navigation grid, then its pictures and meshes sent to
// the graphics card (the three add up to all of it). The grid counts as baked or not, however
// many frames its bake takes.
inline constexpr float kBodiesShare = 0.3f;
inline constexpr float kNavigationShare = 0.2f;
inline constexpr float kUploadShare = kAll - kBodiesShare - kNavigationShare;

// `done` of `total` as a share; all of it when there is nothing to do.
inline float share_of(std::size_t done, std::size_t total) {
  if (total == 0) return kAll;
  return std::min(kAll, static_cast<float>(done) / static_cast<float>(total));
}

// The read's share of the whole load, `read` (0 to 1) of it done.
inline float while_reading(float read) { return kReadShare * read; }

// The whole load's share once the read is done and `ready` (0 to 1) of making it ready is.
inline float while_activating(float ready) { return kReadShare + (kAll - kReadShare) * ready; }

}  // namespace redgem::load_progress
