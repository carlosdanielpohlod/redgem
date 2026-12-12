#pragma once

#include <string>

#include "core/math.hpp"
#include "render/auto_exposure.hpp"
#include "render/quality.hpp"
#include "scene/property.hpp"
#include "scene/scene.hpp"

namespace redgem {

// The tone curves (the order is the tone mapping shader's toneCurve).
enum class ToneCurve { Standard, Filmic, Agx };

// Fog that throws on all of the light it is lit by, every color alike.
inline constexpr Vec3 kWhiteFog{1.0f, 1.0f, 1.0f};

// How a scene looks beyond its objects: sky, fog, ambient light and post-processing.
// Colors are linear RGB.
struct Environment {
  Vec3 sky_top;                    // straight up
  Vec3 sky_horizon;                // around the horizon (also what the sun glow tints)
  Vec3 ground;                     // below the horizon (lights surfaces from below)
  Vec3 fog_color{kWhiteFog};       // the air's tint: the share of each color of its light it throws on
  float fog_density = 0.0f;        // exponential fog per meter (at fog_height)
  float fog_height = 0.0f;         // meters: where the fog is fog_density thick
  float fog_falloff = 0.0f;        // per meter up, the fog thins by e this many times (0: as thick everywhere)
  float fog_sun_scatter = 0.0f;    // how much sunlight the fog throws toward the eye (0: none)
  float haze = 0.0f;               // the thin air of long distances, per meter at height 0 (0: none)
  float fog_start = 0.0f;          // meters from the eye with no air (fog, haze, the atmosphere's) at all
  float fog_ramp = 0.0f;           // meters past fog_start over which the air comes in (0: all at once)
  float ambient = 0.0f;            // strength of the sky's light on surfaces
  float exposure = 0.0f;           // brightness multiplier before tone mapping
  float bloom = 0.0f;              // glow around bright things (0 = off)
  float vignette = 0.0f;           // darkening toward the corners (0 = off)
  float sun_glow = 0.0f;           // brightness of the sun's disc and halo in the sky
  float wind = 0.0f;               // how much foliage sways (0 = still)
  float shadows = 0.0f;            // darkness of the sun's shadows (0 = none, 1 = full)
  float ambient_occlusion = 0.0f;  // darkening of creases and contacts (0 = none, 1 = full)
  // The finished picture's grade, like a film's.
  float contrast = 0.0f;    // 1 leaves it as it is; above, darks get darker and lights lighter
  float saturation = 0.0f;  // 1 leaves colors as they are; 0 is black and white
  float grain = 0.0f;       // film grain (0 = none)
  float aberration = 0.0f;  // color fringes toward the corners, as through a lens (0 = none)
  // The curve from the scene's light to the screen's: standard (an ACES fit, channel by channel:
  // bright greens slide toward yellow), filmic (the same fit keeping each color's hue as it
  // brightens, pale toward white as film is), or AgX (flatter and paler).
  ToneCurve tone_curve = ToneCurve::Standard;
  // The sky as a picture (a file of the game's images folder), drawn behind everything and
  // lighting the scene in place of the gradient. Empty: the gradient.
  std::string sky_image;
  float sky_rotation = 0.0f;   // radians the picture is turned around the vertical
  float sky_intensity = 1.0f;  // its brightness, and that of its light
  // Quality, for scenes that ask for it.
  int msaa = 0;                  // samples per pixel of the scene's picture (0: one, smoothed afterwards)
  int shadow_cascades = 1;       // pictures of the sun's shadow map, farther and farther from the camera
  float shadow_distance = 0.0f;  // meters from the camera the cascades reach
  float shadow_softness = 0.0f;  // radians across the sun: wider shadow edges farther from their casters (0: fixed)
  // Point and spot lights that may cast shadows at once (of those whose `cast_shadow` is on).
  int local_shadows = config::kMostLocalShadows;
  // Edges smoothed with the frames before (see temporal.hpp) instead of after the picture is drawn.
  bool temporal_antialias = false;
  // The brightest that glowing particles together make a pixel, in linear light: many of them over
  // each other come near it instead of washing out to white (0 = no limit).
  float glow_limit = 0.0f;
  // The exposure adapting to the scene's brightness, as eyes do (off unless said).
  AutoExposure auto_exposure;
  // How much sunlight comes through leaves lit from behind (textured cut-out and blended
  // materials: see material_alpha.hpp), 0 (none) to 1.
  float foliage_translucency = 0.0f;
  // How much leaves darken toward their crown's heart and underside (foliage materials: see
  // crown_shade.hpp), 0 (off) to 1.
  float foliage_occlusion = 0.0f;
  // The air (see atmosphere.hpp). On, the sky, the light it gives surfaces, the sun's color and the
  // haze on far things come from it; a sky picture still draws the sky and lights the scene, and
  // the air only hazes far things then.
  bool atmosphere = false;
  float atmosphere_haze = 1.0f;     // the air's aerosols: 1 a clear day, more a hazier one
  float aerial_perspective = 1.0f;  // the world's distances times this, through the air (0: no haze on things)
  float clouds = 0.0f;              // how much of the sky a layer of clouds covers: 0 to 1
  float cloud_height = 0.0f;        // meters: the clouds' underside
};

// Whether the air (fog, haze, the atmosphere's) starts away from the eye.
bool air_starts_away(const Environment& env);

// A clear day: what scenes without an environment object get.
Environment default_environment();

// The defaults with whatever the props override:
//   sky_top, sky_horizon, ground_color, fog_color   "#rrggbb"
//   fog_density, fog_falloff, fog_sun_scatter, haze, ambient, exposure, bloom, vignette, sun_glow, wind, shadows,
//   ambient_occlusion, contrast, saturation, grain, aberration, glow_limit   numbers
//   fog_height (meters, any sign), fog_start, fog_ramp (meters, 0 or more)
//   tone_mapping ("filmic" or "agx"; anything else is the standard curve)
//   sky_image (a name), sky_rotation (degrees), sky_intensity
//   msaa (samples: 2, 4 or 8), shadow_cascades (1 to 4), shadow_distance (meters),
//   shadow_softness (degrees across the sun: the real one is about half a degree),
//   local_shadows (0 to 4 point and spot lights casting shadows at once),
//   antialias ("temporal": with the frames before)
//   auto_exposure (true or false), exposure_min_ev, exposure_max_ev, exposure_compensation (EV,
//   within kWidestExposureEv either way), exposure_speed_up, exposure_speed_down (per second),
//   foliage_translucency, foliage_occlusion (0 to 1)
//   atmosphere (true or false), atmosphere_haze, aerial_perspective, clouds (0 to 1), cloud_height
//   (meters)
Environment environment_from_props(const PropertyMap& props);

// Every setting of the list above as the properties that read back as `env`, colors as "#rrggbb"
// (the nearest such), angles in degrees. Those of environment_from_props({}) are what a scene that
// says nothing of a setting gets.
PropertyMap environment_props(const Environment& env);

// The sky picture and quality settings of `env` as those properties.
void write_sky_and_quality(const Environment& env, PropertyMap& props);

// The auto exposure properties of the list above.
void read_auto_exposure(const PropertyMap& props, AutoExposure& settings);

// Writes auto exposure's settings as the properties of the list above: read back, they are the same.
void write_auto_exposure(const AutoExposure& settings, PropertyMap& props);

// The sky picture and quality properties of the list above.
void read_sky_and_quality(const PropertyMap& props, Environment& env);

// What the graphics card turned out to be able to do. A feature it cannot do is dropped from every
// environment quietly, as a quality that does not allow it would drop it.
struct GpuAbilities {
  bool multisampling = true;  // drawing several samples a pixel, and copying them into one
  bool temporal = true;       // copying the frame's depth and colors for the frames after it
  bool local_shadows = true;  // a depth atlas for the shadows of point and spot lights
  bool kept_shadows = true;   // a copy of the far shadow cascades, kept from frame to frame
};

// What a level's environment gets of what it asks for under a quality and on a card: never more
// than it asked for. Under QualityPreset::Ultra on a card that can do everything it is unchanged.
Environment within_quality(Environment env, const QualityCaps& caps, const GpuAbilities& gpu);

// The environment of the first live object with `environment = true`, or the default.
Environment scene_environment(const Scene& scene);

}  // namespace redgem
