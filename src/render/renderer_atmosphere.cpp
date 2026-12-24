// The air (Environment::atmosphere): its tables, made on the graphics card (shaders/atmosphere.hpp),
// the sky they draw with its clouds, the haze they lay on far things, the sun as it comes through,
// and the light of their sky, worked out from a picture of it as a sky picture's is.

#include "render/renderer_impl.hpp"

#include <chrono>
#include <utility>

#include "render/cloud_noise.hpp"
#include "render/shaders/atmosphere.hpp"
#include "render/sky_specular.hpp"
#include "render/terrain_textures.hpp"
#include "render/shaders/sky.hpp"
#include "render/shaders/uniforms.hpp"

namespace redgem {
namespace {

using namespace render_detail;
using render_math::to_raylib;

constexpr int kTableFormat = PIXELFORMAT_UNCOMPRESSED_R16G16B16A16;    // half floats: filtered everywhere
constexpr int kPictureFormat = PIXELFORMAT_UNCOMPRESSED_R32G32B32A32;  // read back as floats
constexpr int kNoiseFormat = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
constexpr int kOneLevel = 1;
constexpr int kLightFormat = PIXELFORMAT_UNCOMPRESSED_R16G16B16A16;
constexpr std::size_t kFloatsPerTexel = 4;
constexpr auto kNoWait = std::chrono::seconds(0);

// A table: a float target, filtered, its edges held (the sky view wraps around the horizon).
RenderTexture2D load_table(int width, int height, int format) {
  RenderTexture2D table = LoadRenderTexture(width, height);
  rlUnloadTexture(table.texture.id);
  table.texture.id = rlLoadTexture(nullptr, width, height, format, kOneLevel);
  table.texture.format = format;
  rlFramebufferAttach(table.id, table.texture.id, RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_TEXTURE2D, 0);
  SetTextureFilter(table.texture, TEXTURE_FILTER_BILINEAR);
  SetTextureWrap(table.texture, TEXTURE_WRAP_CLAMP);
  return table;
}

Texture2D load_cloud_noise() {
  const std::vector<std::uint8_t> texels = render_math::cloud_noise();
  Texture2D noise{};
  noise.id =
      rlLoadTexture(texels.data(), render_math::kCloudNoiseSide, render_math::kCloudNoiseSide, kNoiseFormat, kOneLevel);
  noise.width = render_math::kCloudNoiseSide;
  noise.height = render_math::kCloudNoiseSide;
  noise.mipmaps = kOneLevel;
  noise.format = kNoiseFormat;
  GenTextureMipmaps(&noise);
  SetTextureFilter(noise, TEXTURE_FILTER_TRILINEAR);
  SetTextureWrap(noise, TEXTURE_WRAP_REPEAT);
  return noise;
}

void unload_table(RenderTexture2D& table) {
  if (loaded(table)) UnloadRenderTexture(table);
  table = RenderTexture2D{};
}

// The picture read back (rows bottom first) as a sky picture is laid (rows top first).
FloatImage picture_of(const std::vector<float>& texels, int width, int height) {
  FloatImage picture = black_image(static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height));
  for (int row = 0; row < height; ++row) {
    for (int x = 0; x < width; ++x) {
      const float* texel = &texels[(static_cast<std::size_t>(row) * width + x) * kFloatsPerTexel];
      const std::size_t at = picture.index(static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(height - 1 - row));
      std::copy(texel, texel + kChannelsPerPixel, &picture.rgb[at]);
    }
  }
  return picture;
}

// Tells a shader's sampler which texture slot it reads.
void assign_slot(const Shader& program, const char* sampler, int slot) {
  const int location = GetShaderLocation(program, sampler);
  if (location < 0) return;
  rlEnableShader(program.id);
  rlSetUniform(location, &slot, SHADER_UNIFORM_INT, 1);
  rlDisableShader();
}

// The air is there when asked for, the card has the texture units its tables are bound to, and a
// sun lights it: without one, the sky's colors (Environment::sky_top and the rest) light the scene
// and nothing fades far things toward black.
bool card_holds_air() { return has_texture_units(kHighestAirSlot + 1); }

bool air_lit(const Environment& env, const SceneLights& lights) {
  return env.atmosphere && card_holds_air() && render_math::luminance(lights.sun_color) > 0.0f;
}

}  // namespace

void render_detail::assign_air_slots(const Shader& program) {
  const std::pair<const char*, int> slots[] = {{shaders::kTransmittanceTable, kTransmittanceSlot},
                                               {shaders::kMultipleTable, kMultipleSlot},
                                               {shaders::kSkyViewTable, kSkyViewSlot},
                                               {shaders::kAerialTable, kAerialSlot},
                                               {shaders::kCloudNoise, kCloudNoiseSlot}};
  for (const auto& [sampler, slot] : slots) assign_slot(program, sampler, slot);
}

void Renderer::Impl::compile_air_shaders() {
  transmittance_shader =
      compile_shader(nullptr, shaders::atmosphere_pass(shaders::kTransmittanceMain).c_str(), "air transmittance");
  multiple_shader = compile_shader(nullptr, shaders::atmosphere_pass(shaders::kMultipleMain).c_str(), "air multiple");
  sky_view_shader = compile_shader(nullptr, shaders::atmosphere_pass(shaders::kSkyViewMain).c_str(), "air sky view");
  aerial_shader = compile_shader(nullptr, shaders::atmosphere_pass(shaders::kAerialMain).c_str(), "air aerial");
  sky_picture_shader = compile_shader(nullptr, shaders::sky_picture_fragment().c_str(), "air sky picture");
  if (!card_holds_air()) return;  // its slots are past the card's units: the air stays off
  for (const Shader* program : {&transmittance_shader, &multiple_shader, &sky_view_shader, &aerial_shader,
                                &sky_picture_shader, &sky_shader, &particle_shader, &decal_shader})
    assign_air_slots(*program);
}

void Renderer::Impl::prepare_air(const Environment& env, const Camera3D& camera, SceneLights& lights) {
  air.on = air_lit(env, lights);
  air.sky = air.on && env.sky_image.empty();  // a sky picture still draws the sky
  if (!air.on) return;
  air.sun_color = lights.sun_color;
  air.to_sun = -normalize(lights.sun_direction);
  air.eye_height = render_math::height_in_air(camera.position.y);
  draw_air(env);
  if (air.sky)
    lights.sun_color = render_math::sunlight_through_air(air.model, air.sun_color, air.to_sun, camera.position.y);
}

void Renderer::Impl::draw_air(const Environment& env) {
  load_air_targets();
  rlDrawRenderBatchActive();
  rlDisableColorBlend();  // every texel replaced, alpha carrying data
  make_air_tables(env);
  bind_air_tables();
  draw_air_views();
  if (air.sky) refresh_air_light(env);
  rlEnableColorBlend();
}

void Renderer::Impl::load_air_targets() {
  if (loaded(air.transmittance)) return;
  air.transmittance = load_table(render_math::kTransmittanceWidth, render_math::kTransmittanceHeight, kTableFormat);
  air.multiple = load_table(render_math::kMultipleSide, render_math::kMultipleSide, kTableFormat);
  air.sky_view = load_table(render_math::kSkyViewWidth, render_math::kSkyViewHeight, kTableFormat);
  rlTextureParameters(air.sky_view.texture.id, RL_TEXTURE_WRAP_S, RL_TEXTURE_WRAP_REPEAT);
  air.aerial =
      load_table(render_math::kAerialSide * render_math::kAerialSlices, render_math::kAerialSide, kTableFormat);
  air.picture = load_table(render_math::kAirPictureWidth, render_math::kAirPictureHeight, kPictureFormat);
  air.cloud_noise = load_cloud_noise();
}

void Renderer::Impl::make_air_tables(const Environment& env) {
  const render_math::Atmosphere model = render_math::earth_atmosphere(env.atmosphere_haze);
  if (air_tables_current(model, env.ground)) return;
  air.model = model;
  air.ground = env.ground;
  air.tables_made = true;  // (the sky's light is of the air before until its key says it is stale)
  draw_air_table(transmittance_shader, air.transmittance);
  draw_multiple_table();
}

bool Renderer::Impl::air_tables_current(const render_math::Atmosphere& model, Vec3 ground) const {
  if (!air.tables_made) return false;
  return approx_equal(model.mie_scattering, air.model.mie_scattering, kEpsilon) &&
         approx_equal(ground, air.ground, kEpsilon);
}

void Renderer::Impl::draw_multiple_table() {
  // (The multiple table's own sampler reads a stand-in while it is drawn, never itself.)
  bind_for_the_frame(multiple_shader, GetShaderLocation(multiple_shader, shaders::kMultipleTable), kMultipleSlot,
                     sky_default_texture.id);
  bind_for_the_frame(multiple_shader, GetShaderLocation(multiple_shader, shaders::kTransmittanceTable),
                     kTransmittanceSlot, air.transmittance.texture.id);
  draw_air_table(multiple_shader, air.multiple);
}

void Renderer::Impl::bind_air_tables() {
  const std::pair<int, unsigned int> tables[] = {{kTransmittanceSlot, air.transmittance.texture.id},
                                                 {kMultipleSlot, air.multiple.texture.id},
                                                 {kSkyViewSlot, air.sky_view.texture.id},
                                                 {kAerialSlot, air.aerial.texture.id},
                                                 {kCloudNoiseSlot, air.cloud_noise.id}};
  for (const auto& [slot, texture] : tables) {
    rlActiveTextureSlot(slot);
    rlEnableTexture(texture);
  }
  rlActiveTextureSlot(0);
}

void Renderer::Impl::draw_air_views() {
  for (const Shader* pass : {&sky_view_shader, &aerial_shader}) {
    send(*pass, shaders::kEyeHeight, air.eye_height);
    send(*pass, shaders::kToSun, to_raylib(air.to_sun));
    send(*pass, shaders::kAerialFarthest, render_math::kAerialFarthest);
  }
  draw_air_table(sky_view_shader, air.sky_view);
  draw_air_table(aerial_shader, air.aerial);
}

void Renderer::Impl::draw_air_table(const Shader& pass, const RenderTexture2D& table) {
  send_air_model(pass);
  const auto width = static_cast<float>(table.texture.width);
  const auto height = static_cast<float>(table.texture.height);
  BeginTextureMode(table);
  BeginShaderMode(pass);
  send(pass, shaders::kTargetSize, Vector2{width, height});
  DrawTexturePro(sky_default_texture, {0.0f, 0.0f, 1.0f, 1.0f}, {0.0f, 0.0f, width, height}, {0.0f, 0.0f}, 0.0f,
                 kWhite);
  EndShaderMode();
  EndTextureMode();
}

void Renderer::Impl::send_air_model(const Shader& program) const {
  const render_math::Atmosphere& model = air.model;
  send(program, shaders::kRayleighScattering, to_raylib(model.rayleigh_scattering));
  send(program, shaders::kRayleighHeight, model.rayleigh_height);
  send(program, shaders::kMieScattering, model.mie_scattering);
  send(program, shaders::kMieAbsorption, model.mie_absorption);
  send(program, shaders::kMieHeight, model.mie_height);
  send(program, shaders::kMieAnisotropy, model.mie_anisotropy);
  send(program, shaders::kOzoneAbsorption, to_raylib(model.ozone_absorption));
  send(program, shaders::kOzoneMiddle, model.ozone_middle);
  send(program, shaders::kOzoneHalfWidth, model.ozone_half_width);
  send(program, shaders::kBottomRadius, model.bottom_radius);
  send(program, shaders::kTopRadius, model.top_radius);
  send(program, shaders::kGroundAlbedo, to_raylib(air.ground));
}

void Renderer::Impl::send_air_reading(const Shader& program, const Environment& env) const {
  send_air_model(program);
  send(program, shaders::kSunAboveAir, to_raylib(air.sun_color * kPi));
  send(program, shaders::kAerialFarthest, render_math::kAerialFarthest);
  send(program, shaders::kAerialScale, env.aerial_perspective / render_math::kMetersPerKilometer);
  send(program, shaders::kCloudCover, air.sky ? env.clouds : 0.0f);
  send(program, shaders::kCloudHeight, env.cloud_height);
  const Vec3 drift = render_math::kCloudDriftWay * (render_math::kCloudDriftSpeed * now());
  send(program, shaders::kCloudDrift, Vector2{drift.x, drift.z});
}

render_math::SkyLightKey Renderer::Impl::air_light_key(const Environment& env) const {
  return {
      air.to_sun,    render_math::tint_of(air.sun_color), env.atmosphere_haze, env.clouds, env.cloud_height, env.ground,
      air.eye_height};
}

void Renderer::Impl::refresh_air_light(const Environment& env) {
  collect_air_light();
  if (air.readback.buffer != 0) {
    take_air_picture();
    return;
  }
  const render_math::SkyLightKey wanted = air_light_key(env);
  if (air.next.valid() || (air.light_made && !render_math::sky_light_stale(air.made, wanted))) return;
  draw_air_picture(env);
  air.next_key = wanted;
  if (air.light_made)
    air.readback = start_float_readback(air.picture.id, render_math::kAirPictureWidth, render_math::kAirPictureHeight);
  else
    make_air_light_now();  // the first one: no frame is drawn without the sky's light
}

void Renderer::Impl::make_air_light_now() {
  const std::vector<float> texels =
      read_float_pixels(air.picture.id, render_math::kAirPictureWidth, render_math::kAirPictureHeight);
  const FloatImage picture = picture_of(texels, render_math::kAirPictureWidth, render_math::kAirPictureHeight);
  air.gradient = render_math::sky_gradient_of(picture);
  upload_air_light(render_math::sky_light_of(picture));
  air.made = air.next_key;
}

// Once the card has copied the picture out, its light is worked out on another thread.
void Renderer::Impl::take_air_picture() {
  if (!readback_done(air.readback)) return;
  const std::vector<float> texels = finish_float_readback(air.readback);
  if (texels.empty()) return;  // the card would not give it: the light kept, tried again next frame
  FloatImage picture = picture_of(texels, render_math::kAirPictureWidth, render_math::kAirPictureHeight);
  air.next_gradient = render_math::sky_gradient_of(picture);  // given with its light
  air.next = std::async(std::launch::async, [sky = std::move(picture)] { return render_math::sky_light_of(sky); });
}

// The air's sky without its sun, for a sun of luminance 1 (its color kept), into air.picture: the
// light it gives is scaled by the sun's when it is sent (send_air_light).
void Renderer::Impl::draw_air_picture(const Environment& env) {
  send_air_reading(sky_picture_shader, env);
  send(sky_picture_shader, shaders::kSunAboveAir, to_raylib(render_math::tint_of(air.sun_color)));
  send(sky_picture_shader, shaders::kSunDirection, to_raylib(-air.to_sun));
  send(sky_picture_shader, shaders::kEyePosition,
       Vector3{0.0f, air.eye_height * render_math::kMetersPerKilometer, 0.0f});
  draw_air_table(sky_picture_shader, air.picture);
}

void Renderer::Impl::collect_air_light() {
  if (!air.next.valid() || air.next.wait_for(kNoWait) != std::future_status::ready) return;
  upload_air_light(air.next.get());
  air.made = air.next_key;
  air.gradient = air.next_gradient;
}

void Renderer::Impl::upload_air_light(const render_math::SkyLight& light) {
  if (air.reflections != 0) rlUnloadTexture(air.reflections);
  air.reflections = rlLoadTextureCubemap(light.reflections.data(), render_math::kSkyCubeSize, kLightFormat,
                                         render_math::kSkyCubeLevels);
  air.irradiance = light.irradiance;
  air.light_made = true;
  ensure_reflectance_table();
}

bool Renderer::Impl::sky_light_ready() const { return loaded(sky.picture) || (air.sky && air.light_made); }

void Renderer::Impl::send_air_light() {
  const render_math::HarmonicFloats harmonics = render_math::harmonic_floats(air.irradiance);
  const float intensity = render_math::luminance(air.sun_color) * kPi;
  send(shader, shaders::kSkyTurn, Vector2{1.0f, 0.0f});
  send(shader, shaders::kSkyIntensity, intensity);
  SetShaderValueV(shader, lit_uniforms.sky_irradiance, harmonics.data(), SHADER_UNIFORM_VEC3,
                  render_math::kSkyHarmonics);
  bind_cube_for_the_frame(shader, lit_uniforms.sky_reflections, kSkyReflectionSlot, air.reflections);
  bind_for_the_frame(shader, lit_uniforms.sky_reflectance, kSkyReflectanceSlot, sky_reflectance);
}

render_math::SkyGradient Renderer::Impl::sky_gradient(const Environment& env) const {
  if (!air.sky || !air.light_made) return {env.sky_top, env.sky_horizon};
  const float intensity = render_math::luminance(air.sun_color) * kPi;
  return {air.gradient.top * intensity, air.gradient.horizon * intensity};
}

void Renderer::Impl::release_air() {
  if (air.next.valid()) air.next.wait();
  render_detail::release(air.readback);
  for (RenderTexture2D* table : {&air.transmittance, &air.multiple, &air.sky_view, &air.aerial, &air.picture})
    unload_table(*table);
  if (loaded(air.cloud_noise)) UnloadTexture(air.cloud_noise);
  if (air.reflections != 0) rlUnloadTexture(air.reflections);
  air = AirState{};
  unload_air_shaders();
}

void Renderer::Impl::unload_air_shaders() {
  for (Shader* program :
       {&transmittance_shader, &multiple_shader, &sky_view_shader, &aerial_shader, &sky_picture_shader}) {
    if (loaded(*program)) UnloadShader(*program);
    *program = Shader{};
  }
}

}  // namespace redgem
