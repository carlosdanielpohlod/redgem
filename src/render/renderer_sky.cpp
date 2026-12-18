// The sky as a picture (Environment::sky_image): loaded when the environment names it and no
// kept copy of it is on the card (see sky_cache.hpp), then drawn behind everything and lighting
// every surface in place of the gradient sky.

#include "render/renderer_impl.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include "render/half_float.hpp"
#include "render/sky_cache.hpp"
#include "render/sky_directions.hpp"
#include "render/sky_light.hpp"
#include "render/sky_picture.hpp"
#include "render/sky_specular.hpp"
#include "render/shaders/atmosphere.hpp"
#include "render/shaders/uniforms.hpp"

namespace redgem {
namespace {

using namespace render_detail;
using render_math::kSkyHarmonics;

constexpr int kLightFormat = PIXELFORMAT_UNCOMPRESSED_R16G16B16A16;  // half floats: filtered on phones too
constexpr int kOneLevel = 1;
// Pixels across the narrowest sky picture a quality loads: its light still has the cube's detail.
constexpr std::uint32_t kNarrowestSky = 512;
// Rows of a sky picture sent to the card at a time: 16 MB of an 8K picture's half floats.
constexpr std::uint32_t kSkyStripRows = 256;

// Pixels across a sky picture is loaded at most at, under a quality's share of the widest and the
// widest texture the card takes.
std::uint32_t sky_widest(float detail) {
  static const auto card_widest = static_cast<std::uint32_t>(largest_target_side());
  const auto widest = static_cast<float>(render_math::kSkyPictureWidest) * std::clamp(detail, 0.0f, 1.0f);
  return std::min(card_widest, std::max(kNarrowestSky, static_cast<std::uint32_t>(widest)));
}

// Whether the sky being drawn is the one asked for, as wide as asked, from this folder. Its
// file is not looked at again while it is being drawn: a change to it is noticed when the sky
// is swapped away and back (the kept copy's stamp no longer matches), as a scene loaded anew
// with the same sky kept the picture before.
bool sky_drawn_as(const std::optional<SkyCacheKey>& key, const std::filesystem::path& folder, const std::string& name,
                  std::uint32_t widest) {
  return key && key->folder == folder && key->name == name && key->widest == widest;
}

// What a kept sky takes on the card: its picture's half floats, and its cube of reflections
// (every level, six faces). A name that meant no readable picture takes nothing.
std::size_t sky_bytes(const SkyTextures& sky) {
  constexpr std::size_t kBytesPerTexel = 8;  // four half floats
  std::size_t bytes = 0;
  if (loaded(sky.picture)) {
    bytes +=
        static_cast<std::size_t>(sky.picture.width) * static_cast<std::size_t>(sky.picture.height) * kBytesPerTexel;
  }
  if (sky.reflections != 0) {
    for (int level = 0; level < render_math::kSkyCubeLevels; ++level) {
      const std::size_t side = static_cast<std::size_t>(render_math::kSkyCubeSize >> level);
      bytes += side * side * render_math::kCubeMapFaces * kBytesPerTexel;
    }
  }
  return bytes;
}

// Lets go of a sky's textures on the card.
void unload_sky(SkyTextures& sky) {
  if (loaded(sky.picture)) UnloadTexture(sky.picture);
  if (sky.reflections != 0) rlUnloadTexture(sky.reflections);
  sky = SkyTextures{};
}

void unload_skies(std::vector<SkyTextures> skies) {
  for (SkyTextures& sky : skies) unload_sky(sky);
}

// Puts the sky being drawn away in the cache, for a swap back, and leaves no sky drawn. A sky
// of no name (none asked for) holds no picture and is not kept.
void put_away(SkyCache<SkyTextures>& cache, const std::optional<SkyCacheKey>& key, SkyTextures& sky) {
  if (key && !key->name.empty()) unload_skies(cache.put(*key, sky, sky_bytes(sky)));
  sky = SkyTextures{};
}

// The picture to load and upload for a sky asked for: none when a kept copy is drawn instead,
// or no sky is asked for, or its file cannot be read (said in a warning).
std::optional<FloatImage> picture_to_load(const std::optional<SkyTextures>& kept, const std::filesystem::path& folder,
                                          const std::string& name, std::uint32_t widest) {
  if (kept || name.empty()) return std::nullopt;
  return load_sky_picture(folder, name, widest);
}

// The picture sent into `texture` a strip of kSkyStripRows rows at a time (see picture_texels),
// each waited for: the driver holds a copy of what it was sent until the card has it, and an 8K
// sky sent whole had it hold 268 MB on top of the picture while a scene loads.
void send_strips(const Texture2D& texture, const FloatImage& picture) {
  for (std::uint32_t first = 0; first < picture.height; first += kSkyStripRows) {
    const std::uint32_t rows = std::min(kSkyStripRows, picture.height - first);
    const std::vector<std::uint16_t> strip = render_math::picture_texels(picture, {first, first + rows});
    rlUpdateTexture(texture.id, 0, static_cast<int>(first), texture.width, static_cast<int>(rows), kLightFormat,
                    strip.data());
    finish_card_work();
  }
}

Texture2D picture_texture(const FloatImage& picture) {
  Texture2D texture{};
  texture.id = rlLoadTexture(nullptr, static_cast<int>(picture.width), static_cast<int>(picture.height), kLightFormat,
                             kOneLevel);
  texture.width = static_cast<int>(picture.width);
  texture.height = static_cast<int>(picture.height);
  texture.mipmaps = kOneLevel;
  texture.format = kLightFormat;
  if (texture.id == 0) return texture;  // (a card without half-float textures: no sky picture)
  send_strips(texture, picture);
  SetTextureFilter(texture, TEXTURE_FILTER_BILINEAR);
  // Around the horizon the picture wraps; at the poles it must not.
  rlTextureParameters(texture.id, RL_TEXTURE_WRAP_S, RL_TEXTURE_WRAP_REPEAT);
  rlTextureParameters(texture.id, RL_TEXTURE_WRAP_T, RL_TEXTURE_WRAP_CLAMP);
  return texture;
}

unsigned int reflectance_texture() {
  const std::vector<std::uint16_t> table = render_math::reflectance_table();
  const int side = render_math::kReflectanceTableSize;
  const unsigned int id = rlLoadTexture(table.data(), side, side, kLightFormat, kOneLevel);
  rlTextureParameters(id, RL_TEXTURE_MIN_FILTER, RL_TEXTURE_FILTER_LINEAR);
  rlTextureParameters(id, RL_TEXTURE_MAG_FILTER, RL_TEXTURE_FILTER_LINEAR);  // read between its entries
  rlTextureParameters(id, RL_TEXTURE_WRAP_S, RL_TEXTURE_WRAP_CLAMP);
  rlTextureParameters(id, RL_TEXTURE_WRAP_T, RL_TEXTURE_WRAP_CLAMP);
  return id;
}

// What the sky asked for is known by, its file stamped before anything is loaded, so a file
// changed while it loads is noticed at the next swap back instead of being kept as if the kept
// picture were the new one.
SkyCacheKey sky_key_for(const std::filesystem::path& folder, const std::string& name, std::uint32_t widest) {
  return SkyCacheKey{folder, name, widest, name.empty() ? std::nullopt : sky_picture_stamp(folder, name)};
}

// The turn from the world into the picture: the picture is turned by `rotation`, so a direction
// of the world is turned back by as much to find where it falls on it.
Vector2 turn_into_picture(float rotation) { return {std::cos(-rotation), std::sin(-rotation)}; }

}  // namespace

void Renderer::Impl::use_sky_picture(const Environment& env) {
  const std::uint32_t widest = sky_widest(quality.sky_detail);
  if (sky_drawn_as(sky_key, images_dir, env.sky_image, widest)) return;
  const SkyCacheKey key = sky_key_for(images_dir, env.sky_image, widest);
  std::vector<SkyTextures> stale;
  const std::optional<SkyTextures> kept = env.sky_image.empty() ? std::nullopt : sky_cache.take(key, stale);
  put_away(sky_cache, sky_key, sky);  // after taking: putting away cannot evict the sky asked for
  sky_key = key;
  if (kept)
    sky = *kept;  // drawn before, its file unchanged: no reading it, no working its light out
  else if (const std::optional<FloatImage> picture = picture_to_load(kept, images_dir, env.sky_image, widest))
    upload_sky_picture(*picture);
  unload_skies(std::move(stale));
  sky_material.maps[MATERIAL_MAP_ALBEDO].texture = loaded(sky.picture) ? sky.picture : sky_default_texture;
}

void Renderer::Impl::upload_sky_picture(const FloatImage& picture) {
  const render_math::SkyLight light = render_math::sky_light_of(picture);
  sky.picture = picture_texture(picture);
  sky.reflections = rlLoadTextureCubemap(light.reflections.data(), render_math::kSkyCubeSize, kLightFormat,
                                         render_math::kSkyCubeLevels);
  sky.irradiance = light.irradiance;
  ensure_reflectance_table();
}

void Renderer::Impl::ensure_reflectance_table() {
  if (sky_reflectance == 0) sky_reflectance = reflectance_texture();
}

void Renderer::Impl::drop_cached_skies() { unload_skies(sky_cache.clear()); }

void Renderer::Impl::send_sky_light(const Environment& env) {
  const float pictured = loaded(sky.picture) ? render_math::kOn : render_math::kOff;
  const Vector2 turn = turn_into_picture(env.sky_rotation);
  send(sky_shader, shaders::kSkyLight, pictured);
  send(sky_shader, shaders::kSkyAir, air.sky ? render_math::kOn : render_math::kOff);
  for (const Shader* program : {&shader, &sky_shader}) {
    send(*program, shaders::kSkyTurn, turn);
    send(*program, shaders::kSkyIntensity, env.sky_intensity);
  }
  if (loaded(sky.picture))
    send_picture_light();
  else if (sky_light_ready())
    send_air_light();
}

void Renderer::Impl::send_picture_light() {
  const render_math::HarmonicFloats harmonics = render_math::harmonic_floats(sky.irradiance);
  SetShaderValueV(shader, lit_uniforms.sky_irradiance, harmonics.data(), SHADER_UNIFORM_VEC3, kSkyHarmonics);
  bind_cube_for_the_frame(shader, lit_uniforms.sky_reflections, kSkyReflectionSlot, sky.reflections);
  bind_for_the_frame(shader, lit_uniforms.sky_reflectance, kSkyReflectanceSlot, sky_reflectance);
}

void Renderer::Impl::release_sky_light() {
  unload_sky(sky);
  sky_key.reset();
  drop_cached_skies();
  if (sky_reflectance != 0) rlUnloadTexture(sky_reflectance);
  sky_reflectance = 0;
  sky_material.maps[MATERIAL_MAP_ALBEDO].texture = sky_default_texture;
}

}  // namespace redgem
