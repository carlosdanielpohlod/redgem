// Drawing decals: the marks scripts lay on the scene's surfaces (scene/decals.hpp), drawn over the
// opaque objects they lie on and before anything see-through. Each darkens what is under it (its
// color multiplies it), so a mark takes the light and shade of its surface without being lit; a
// painted one is laid over it in its own color instead, lighter than its surface if its color is.
// Both are seen through the scene's air as their surface is (shaders/decal.hpp): a darkening mark
// is drawn a second time to add back the air's light its multiplying took off.

#include "render/culling.hpp"
#include "render/renderer_impl.hpp"

namespace redgem {
namespace {

using namespace render_detail;

constexpr int kSpotSide = 64;                       // texels a side of the soft round spot
constexpr float kSpotFalloff = 0.6f;                // the share of its radius marked wholly, before it fades out
constexpr float kPictureTop = 1.0f;                 // a picture's rows go down from its top; a decal's go up
constexpr ::Color kSpotMiddle{255, 255, 255, 255};  // marks wholly, in the decal's color
constexpr ::Color kSpotEdge{255, 255, 255, 0};      // marks nothing

// Whether an object the frame draws is shown at the viewer's distance from it.
// (`scale` is the frame's level scale: level_span.hpp.)
bool shown_from(const ObjectSight& sight, Vec3 viewer, float scale) {
  const Vec3 center = sight.sight.sphere.center;
  const render_math::LevelSpan span = judged_span(sight, scale);
  return sight.drawn && !outside_distance_range(center, viewer, span.from, span.to);
}

// A decal's piece is on an object still there, drawn this frame and at the distance it is shown
// from (of several versions of a model, only the one shown keeps its marks).
bool on_a_drawn_object(const std::vector<ObjectSight>& sights, ObjectId id, Vec3 viewer, float scale) {
  if (id == kNoObject || static_cast<std::size_t>(id) >= sights.size()) return false;
  return shown_from(sights[static_cast<std::size_t>(id)], viewer, scale);
}

// How a mark mixes with what is drawn under it. The picture's alpha is left alone every way: it
// is not see-through where a mark is. Darkening multiplies (what the shader gives is the color to
// multiply by), then its air's light is added back; painting covers, as opaque as the mark is
// there, its color already through the air.
void blend_decal(bool paint, bool air_glow) {
  if (paint) {
    rlSetBlendFactorsSeparate(RL_SRC_ALPHA, RL_ONE_MINUS_SRC_ALPHA, RL_ZERO, RL_ONE, RL_FUNC_ADD, RL_FUNC_ADD);
  } else if (air_glow) {
    rlSetBlendFactorsSeparate(RL_ONE, RL_ONE, RL_ZERO, RL_ONE, RL_FUNC_ADD, RL_FUNC_ADD);
  } else {
    rlSetBlendFactorsSeparate(RL_DST_COLOR, RL_ZERO, RL_ZERO, RL_ONE, RL_FUNC_ADD, RL_FUNC_ADD);
  }
  rlSetBlendMode(RL_BLEND_CUSTOM_SEPARATE);
}

// Switching how marks mix: what is batched so far goes out under the old way first.
void mix_as(bool paint, bool air_glow, const Shader& shader, int paint_switch, int air_glow_switch) {
  rlDrawRenderBatchActive();
  blend_decal(paint, air_glow);
  send(shader, paint_switch, paint ? render_math::kOn : render_math::kOff);
  send(shader, air_glow_switch, air_glow ? render_math::kOn : render_math::kOff);
}

// (The picture is given after rlBegin: a batch that turns to triangles starts on the blank one.)
void send_corners(const std::vector<DecalCorner>& corners, const Texture2D& picture, const redgem::Color& color) {
  rlBegin(RL_TRIANGLES);
  rlSetTexture(picture.id);
  rlColor4f(color.r, color.g, color.b, color.a);
  for (const DecalCorner& corner : corners) {
    rlTexCoord2f(corner.u, kPictureTop - corner.v);
    rlVertex3f(corner.position.x, corner.position.y, corner.position.z);
  }
  rlEnd();
}

}  // namespace

void Renderer::Impl::gather_decals(const Scene& scene, Vec3 viewer) {
  frame_decals.clear();
  if (decals == nullptr) return;
  for (const Decal& decal : decals->decals()) gather_decal(scene, decal, viewer);
}

void Renderer::Impl::gather_decal(const Scene& scene, const Decal& decal, Vec3 viewer) {
  FrameDecal drawn{decal_picture(decal.image), decal.color, decal.paint, {}};
  const float scale = render_math::kNoLevelBias;  // (the picture's own levels)
  for (const DecalPiece& piece : decal.pieces) {
    const ObjectId host = scene.resolve(piece.host);
    if (!on_a_drawn_object(sights, host, viewer, scale)) continue;
    const std::vector<DecalCorner> corners = world_corners(piece, worlds[static_cast<std::size_t>(host)]);
    drawn.corners.insert(drawn.corners.end(), corners.begin(), corners.end());
  }
  if (!drawn.corners.empty()) frame_decals.push_back(std::move(drawn));
}

// Its picture from the game's images folder; the soft spot for none, or one the folder lacks.
const Texture2D* Renderer::Impl::decal_picture(const std::string& image) {
  const Texture2D* picture = image.empty() ? nullptr : ui_image(image);
  if (picture != nullptr) return picture;
  if (decal_spot.id == 0) {
    const Image spot = GenImageGradientRadial(kSpotSide, kSpotSide, kSpotFalloff, kSpotMiddle, kSpotEdge);
    decal_spot = LoadTextureFromImage(spot);
    UnloadImage(spot);
  }
  return &decal_spot;
}

// One run of marks that mix the same way, in the order placed: the batch is flushed only where
// how they mix switches. A darkening run goes out twice, multiplied in and then with its air's
// light added back, before any mark placed over it.
void Renderer::Impl::draw_decal_run(std::size_t first, std::size_t past) {
  const bool paint = frame_decals[first].paint;
  mix_as(paint, false, decal_shader, decal_paint, decal_air_glow);
  for (std::size_t i = first; i < past; ++i)
    send_corners(frame_decals[i].corners, *frame_decals[i].picture, frame_decals[i].color);
  if (paint) return;
  mix_as(false, true, decal_shader, decal_paint, decal_air_glow);
  for (std::size_t i = first; i < past; ++i)
    send_corners(frame_decals[i].corners, *frame_decals[i].picture, frame_decals[i].color);
}

void Renderer::Impl::draw_decals() {
  if (frame_decals.empty()) return;
  begin_decals();
  for (std::size_t first = 0; first < frame_decals.size();) {
    std::size_t past = first + 1;
    while (past < frame_decals.size() && frame_decals[past].paint == frame_decals[first].paint) ++past;
    draw_decal_run(first, past);
    first = past;
  }
  end_decals();
}

void Renderer::Impl::begin_decals() {
  rlDrawRenderBatchActive();
  BeginShaderMode(decal_shader);
  if (air.on) {  // the atmosphere's aerial table, as the particles read it (begin_particles)
    rlActiveTextureSlot(kAerialSlot);
    rlEnableTexture(air.aerial.texture.id);
    rlActiveTextureSlot(0);
  }
  rlDisableDepthMask();
  rlDisableBackfaceCulling();
  set_polygon_offset(true);
}

void Renderer::Impl::end_decals() {
  rlDrawRenderBatchActive();
  rlSetTexture(0);
  rlSetBlendMode(BLEND_ALPHA);
  set_polygon_offset(false);
  rlEnableBackfaceCulling();
  rlEnableDepthMask();
  EndShaderMode();
}

void Renderer::Impl::release_decals() {
  frame_decals.clear();
  if (decal_spot.id != 0) UnloadTexture(decal_spot);
  decal_spot = Texture2D{};
}

}  // namespace redgem
