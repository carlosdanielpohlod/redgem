#pragma once

// How much of the sky each surface sees. The scene's depth is drawn as seen from several directions
// spread over the sky, each into a tile of one depth atlas around the camera; the lit shader looks a
// surface up in each and keeps the sky's light only from the directions nothing covers (an
// interior's ceiling, a wood's canopy, a cliff over a path hide theirs). What the views are, where
// they are drawn from and which is drawn again when is worked out here, with no window and no
// graphics card, so it can be tested; the lit shader works out the same tiles (SKY_* in
// shaders/lit_sky_occlusion.hpp).

#include <array>

#include "core/math.hpp"

namespace redgem::render_math {

inline constexpr int kSkyViews = 16;              // SKY_VIEWS in the lit shader
inline constexpr int kSkyTilesAcross = 4;         // SKY_TILES_ACROSS in the lit shader
inline constexpr int kSkyAtlasSize = 2048;        // texels along each side of the atlas
inline constexpr int kSkyTileTexels = kSkyAtlasSize / kSkyTilesAcross;
inline constexpr int kSkyRows = 3;  // SKY_ROWS: of each view's matrix the shader takes x, y and depth
// A view says all to this share of its half width, and fades out to its edge (SKY_EDGE_FADE).
inline constexpr float kSkyEdgeFade = 0.8f;
inline constexpr float kSkyViewExtent = 160.0f;   // meters across each view (a square round its middle)
// Each view sits this far (meters) back from its middle, and holds as much depth again past it:
// what covers the sky farther off along a direction (past 100 m of a view 10 degrees up: 17 m up)
// counts for little, and a low view as deep as the sun's would take in a strip of the land
// hundreds of meters long, its casters costing a frame several milliseconds.
inline constexpr float kSkyViewDistance = 100.0f;
inline constexpr float kSkyViewDepth = 2.0f * kSkyViewDistance;
// The lowest direction looked from (the sine of its height over the horizon): lower, the ground's
// own slopes hide most of it, and what stands far off is past the views.
inline constexpr float kLowestSkyView = 0.17f;
// A view is drawn again round the eye once the eye is this far (meters, across the ground) from
// its middle: it still reaches 56 m past the eye every way.
inline constexpr float kSkyViewMove = 24.0f;
// So the views say all this far (meters, across the ground) from the camera, and nothing past the
// next: SKY_SAY_NEAR and SKY_SAY_FAR in the lit shader.
inline constexpr float kSkySayNear = kSkyEdgeFade * kSkyViewExtent / 2.0f - kSkyViewMove;
inline constexpr float kSkySayFar = kSkyViewExtent / 2.0f - kSkyViewMove;
// ... or once it has climbed or dropped this far (meters) from it: the low views look nearly
// level, and the eye's height moves it across them as much.
inline constexpr float kSkyViewClimb = 30.0f;
// Every this many frames one view is drawn again anyway (one after another), so that what was
// built, moved or taken away since shades the sky it covers: all of them in about 8 s at 60 frames
// a second.
inline constexpr int kSkyRefreshFrames = 30;
inline constexpr int kNoSkyView = -1;
// The views draw only what stands still (a character or a car that goes by would leave its mark on
// the sky for seconds): the first ones wait until the scene's objects have stood still long enough
// to be told from those that move (render_math::kSettleFrames, and the frame after).
inline constexpr int kSkySettleFrames = 31;
// Once all are drawn, a frame draws a view only this many frames after the last: a view costs a
// few milliseconds, and the eye going by redraws one after another.
inline constexpr int kSkyDrawGap = 4;

// Direction `view` looks from (toward the scene it looks the other way): spread evenly over the
// sky's solid angle, from near overhead down to kLowestSkyView, each turned a golden angle on.
Vec3 sky_view_direction(int view);

// Where each view was drawn round, and whether it was.
struct SkyViews {
  std::array<Vec3, kSkyViews> middles{};
  std::array<bool, kSkyViews> drawn{};
  int frames_since = 0;  // since a view was last drawn
  int next_refresh = 0;  // the view the next refresh draws
};

// Whether a view drawn round `middle` is too far from `eye` (across the ground, or up or down) to be
// kept.
bool sky_view_stale(Vec3 middle, Vec3 eye);

// The view a frame draws, kNoSkyView for none: one never drawn first, then the one farthest from
// the eye when it is stale, else every kSkyRefreshFrames frames the next in turn.
int sky_view_due(const SkyViews& views, Vec3 eye);

// Whether a frame may draw a view: not until a new scene has settled, then one a frame until all
// are drawn (none is read before), then one each kSkyDrawGap frames.
bool sky_view_this_frame(const SkyViews& views);

// Notes that `view` was drawn round `eye` (or that a frame went by with none: kNoSkyView).
void note_sky_view(SkyViews& views, int view, Vec3 eye);

// Has every view drawn again, one after another, the farthest first: still read until it is (a shape
// changed, what it held is a frame or so late, not gone).
void redraw_sky_views(SkyViews& views);

// The corner of view `view`'s tile in the atlas, as a share of its side (the tile is
// 1 / kSkyTilesAcross wide).
struct SkyTile {
  float x = 0.0f;
  float y = 0.0f;
};
SkyTile sky_tile(int view);

}  // namespace redgem::render_math
