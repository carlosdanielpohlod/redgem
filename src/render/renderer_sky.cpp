// The sky as a picture (Environment::sky_image): loaded when the environment first names it, then
// drawn behind everything and lighting every surface in place of the gradient sky.

#include "render/renderer_impl.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "render/half_float.hpp"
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

// Whether the picture loaded is the one asked for, as wide as asked.
bool sky_loaded_as(const SkyTextures& sky, const std::string& name, std::uint32_t widest) {
  return sky.name == name && sky.widest == widest;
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

// The turn from the world into the picture: the picture is turned by `rotation`, so a direction
// of the world is turned back by as much to find where it falls on it.
Vector2 turn_into_picture(float rotation) { return {std::cos(-rotation), std::sin(-rotation)}; }

}  // namespace

void Renderer::Impl::use_sky_picture(const Environment& env) {
  const std::uint32_t widest = sky_widest(quality.sky_detail);
  if (sky_loaded_as(sky, env.sky_image, widest)) return;
  release_sky_picture();
  sky.name = env.sky_image;
  sky.widest = widest;
  if (sky.name.empty()) return;
  const std::optional<FloatImage> picture = load_sky_picture(images_dir, sky.name, widest);
  if (picture) upload_sky_picture(*picture);
}

void Renderer::Impl::upload_sky_picture(const FloatImage& picture) {
  const render_math::SkyLight light = render_math::sky_light_of(picture);
  sky.picture = picture_texture(picture);
  sky.reflections = rlLoadTextureCubemap(light.reflections.data(), render_math::kSkyCubeSize, kLightFormat,
                                         render_math::kSkyCubeLevels);
  sky.irradiance = light.irradiance;
  ensure_reflectance_table();
  sky_material.maps[MATERIAL_MAP_ALBEDO].texture = sky.picture;
}

void Renderer::Impl::ensure_reflectance_table() {
  if (sky.reflectance == 0) sky.reflectance = reflectance_texture();
}

void Renderer::Impl::release_sky_picture() {
  if (loaded(sky.picture)) UnloadTexture(sky.picture);
  if (sky.reflections != 0) rlUnloadTexture(sky.reflections);
  sky.picture = Texture2D{};
  sky.reflections = 0;
  sky.name.clear();
  sky_material.maps[MATERIAL_MAP_ALBEDO].texture = sky_default_texture;
}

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
  bind_for_the_frame(shader, lit_uniforms.sky_reflectance, kSkyReflectanceSlot, sky.reflectance);
}

void Renderer::Impl::release_sky_light() {
  release_sky_picture();
  if (sky.reflectance != 0) rlUnloadTexture(sky.reflectance);
  sky.reflectance = 0;
}

}  // namespace redgem
