#pragma once

// The custom properties a scene's objects carry (glTF node extras, set in Blender or in the
// editor) and the words some of them take: the one contract between whoever makes a scene and
// the parts of the engine that read it.

namespace redgem::props {

// --- The properties of any object -------------------------------------------------
inline constexpr const char* kScript = "script";
inline constexpr const char* kBody = "body";
inline constexpr const char* kCollider = "collider";
inline constexpr const char* kTrigger = "trigger";
inline constexpr const char* kTag = "tag";
inline constexpr const char* kMass = "mass";
// Kilograms per cubic meter, as a whole: a body less dense than water (1000) floats in it.
inline constexpr const char* kDensity = "density";
// The collision layer of its body, one of game.json's physics layers (physics/collision_layers.hpp).
inline constexpr const char* kLayer = "layer";
// A hit box (Hitboxes.build): a kinematic volume under a bone of an animated character, kept where
// the bone is every frame, and the part of the body it stands for (head, chest...) that a shot
// tells by it. Experimental.
inline constexpr const char* kHitbox = "hitbox";
inline constexpr const char* kRegion = "region";
inline constexpr const char* kVisible = "visible";
// The object's mesh only gives its collider a size: it is never drawn, though what is under it is.
inline constexpr const char* kColliderOnly = "collider_only";
inline constexpr const char* kWheel = "wheel";
// A vehicle's tuning: which wheels the engine drives (`drive`: all, front or rear), its most
// torque (newton meters), and its suspension (meters of travel, bounces a second, damping 0 to 1).
inline constexpr const char* kDrive = "drive";
inline constexpr const char* kDriveAll = "all";
inline constexpr const char* kDriveFront = "front";
inline constexpr const char* kDriveRear = "rear";
inline constexpr const char* kDrives[] = {kDriveAll, kDriveFront, kDriveRear};
inline constexpr const char* kEngineTorque = "engine_torque";
inline constexpr const char* kSuspensionTravel = "suspension_travel";
inline constexpr const char* kSuspensionFrequency = "suspension_frequency";
inline constexpr const char* kSuspensionDamping = "suspension_damping";
// How hard its tires hold the road, times the usual car's: 0 is ice, 1 the usual, more a
// racing slick.
inline constexpr const char* kTireGrip = "tire_grip";
// Its gears (how many forward ones, and the first and top ratios, the ones between spaced
// evenly), its engine's torque curve (the share of `engine_torque` at low revs and at the
// redline, and where between them it peaks), and its engine's revs (the redline it cannot pass
// and the revs it shifts up and down at, in revs a minute).
inline constexpr const char* kGearCount = "gear_count";
inline constexpr const char* kFirstGearRatio = "first_gear_ratio";
inline constexpr const char* kTopGearRatio = "top_gear_ratio";
inline constexpr const char* kLowRpmTorque = "low_rpm_torque";
inline constexpr const char* kTorquePeakAt = "torque_peak_at";
inline constexpr const char* kHighRpmTorque = "high_rpm_torque";
inline constexpr const char* kRedlineRpm = "redline_rpm";
inline constexpr const char* kShiftUpRpm = "shift_up_rpm";
inline constexpr const char* kShiftDownRpm = "shift_down_rpm";
// A terrain: a square grid mesh made in the editor, whose ground can be sculpted there.
inline constexpr const char* kTerrain = "terrain";
inline constexpr const char* kTerrainSize = "terrain_size";    // meters across
inline constexpr const char* kTerrainCells = "terrain_cells";  // quads per side
// Any ground mesh: its ground layers, blended by weights, are those of the game's
// terrains/<name>.json (see scene/ground/terrain_layers.hpp). Experimental.
inline constexpr const char* kTerrainLayers = "terrain_layers";
inline constexpr const char* kPrefab = "prefab";
// An empty placement resolves this GLB from the game folder when its scene loads.
inline constexpr const char* kPrefabFile = "prefab_file";
// On such a placement: what it changes in the parts it inherits (scene/prefab_overrides.hpp).
inline constexpr const char* kPrefabOverrides = "prefab_overrides";
// On an object added under a placement: the path of the inherited part it hangs from (none: the
// placement itself).
inline constexpr const char* kPrefabParent = "prefab_parent";
// On the object an imported model sits under: its file inside models/ ("trees/oak.glb"), so the
// editor can import it again when its import settings change.
inline constexpr const char* kModelFile = "model_file";
inline constexpr const char* kTint = "tint";
inline constexpr const char* kGlow = "glow";
inline constexpr float kBrightestGlow = 1000.0f;  // times a material's own glow, at most
// Levels of detail: an object is drawn only while its distance from the camera (meters) is at
// least `visible_from` and less than `visible_to`. Several versions of a model, each with its own
// range, make a detailed one up close and a light one far away.
inline constexpr const char* kVisibleFrom = "visible_from";
inline constexpr const char* kVisibleTo = "visible_to";
// Past `impostor_from` meters (and until `visible_to`) the object is drawn as an impostor of its
// mesh: a quad showing pictures of it taken from all around, `impostor_atlas` pixels across,
// `impostor_views` pictures along each side (scene/impostor.hpp).
inline constexpr const char* kImpostorFrom = "impostor_from";
inline constexpr const char* kImpostorAtlas = "impostor_atlas";
inline constexpr const char* kImpostorViews = "impostor_views";
// Levels of detail by how big an object looks: drawn while its bounding sphere covers at least
// `screen_size_from` and less than `screen_size_to` of the view's height (sphere of `lod_radius`
// meters in its own space, times its scale). Next to a switch, the two levels cross over with a
// dither `lod_fade` wide (a share of the distance at which the object fills the view's height).
// Experimental: the editor writes them when it makes a model's levels of detail.
inline constexpr const char* kScreenSizeFrom = "screen_size_from";
inline constexpr const char* kScreenSizeTo = "screen_size_to";
inline constexpr const char* kLodRadius = "lod_radius";
inline constexpr const char* kLodFade = "lod_fade";
// On a level the editor made: its number (1 is the first lighter one).
inline constexpr const char* kLodLevel = "lod_level";
// On an object whose levels were made as the game loaded (scene/auto_lods.hpp), and on each of
// them: their switches move with the quality's level detail (render/quality.hpp).
inline constexpr const char* kLodMade = "lod_made";
// False keeps an object out of the shadows (a sky dome, a glow): it is still drawn. On a point
// or spot light, true makes it cast shadows (off unless said).
inline constexpr const char* kCastShadow = "cast_shadow";
// Whether wind sways an object's foliage (its foliage materials: see kFoliage). Not said, it does
// unless a skeleton moves the object (a character's hair follows its head, not the wind). On such
// an object only a material that says foliage = true is foliage (render_math::with_found_foliage).
inline constexpr const char* kSway = "sway";
// True draws an object, and everything under it, as the view model: a first-person weapon or
// hands, drawn over the world (it never goes into a wall), with the view model's field of view,
// a light of its own, and no shadow on the world.
inline constexpr const char* kViewModel = "view_model";

// --- The properties of a material (glTF material extras) --------------------------
// How a blended material shows what is behind it: mixed with it, sorted farthest first (the
// default), or `kDithered` (see MaterialDesc::dithered).
inline constexpr const char* kTransparency = "transparency";
inline constexpr const char* kDithered = "dithered";
// How a material answers light: as plain surfaces do (the default), or `kSkin` (see MaterialDesc::skin).
inline constexpr const char* kShading = "shading";
inline constexpr const char* kSkin = "skin";
// How far light spreads in skin's flesh, times the usual (a number, 0 for none; see
// MaterialDesc::scatter), how far each channel spreads as a share of the farthest ("#rrggbb"; see
// MaterialDesc::scatter_color), and the glTF texture whose red says where the material is skin
// (its index in the file's textures; see MaterialDesc::skin_mask_image).
inline constexpr const char* kScatter = "scatter";
inline constexpr const char* kScatterColor = "scatter_color";
inline constexpr const char* kSkinMask = "skin_mask";
// Whether a material is foliage (see MaterialDesc::foliage): true or false. Not said, the engine
// tells from how it is drawn.
inline constexpr const char* kFoliage = "foliage";
// How much of the environment's foliage_translucency a foliage material lets through, 0 to 1 (see
// MaterialDesc::translucency): 0 for a fence or a grille cut out as leaves are.
inline constexpr const char* kTranslucency = "translucency";
// The glTF texture whose red says where a foliage material's leaves let that light through, 0 to 1
// (its index in the file's textures; see MaterialDesc::translucency_image).
inline constexpr const char* kTranslucencyMap = "translucency_map";
inline constexpr const char* kWater = "water";
inline constexpr const char* kWaveHeight = "wave_height";
inline constexpr const char* kWavelength = "wavelength";
inline constexpr const char* kWaveSpeed = "wave_speed";
inline constexpr const char* kAbsorptionRed = "absorption_red";
inline constexpr const char* kAbsorptionGreen = "absorption_green";
inline constexpr const char* kAbsorptionBlue = "absorption_blue";
inline constexpr const char* kFoamWidth = "foam_width";
inline constexpr const char* kWhitecaps = "whitecaps";
inline constexpr const char* kRefraction = "refraction";

// --- Physics: what `body` and `collider` may be set to ----------------------------
inline constexpr const char* kBodyStatic = "static";
inline constexpr const char* kBodyDynamic = "dynamic";
inline constexpr const char* kBodyKinematic = "kinematic";
inline constexpr const char* kBodyCharacter = "character";
inline constexpr const char* kBodyVehicle = "vehicle";
// Every body type, as lists show them. The first is what an object with a collider and no body is.
inline constexpr const char* kBodyTypes[] = {kBodyStatic, kBodyDynamic, kBodyKinematic, kBodyCharacter, kBodyVehicle};
inline constexpr const char* kColliderBox = "box";
inline constexpr const char* kColliderSphere = "sphere";
inline constexpr const char* kColliderCapsule = "capsule";
inline constexpr const char* kColliderMesh = "mesh";
// Every collider, as lists show them. The first is what a body without a collider gets.
inline constexpr const char* kColliders[] = {kColliderBox, kColliderSphere, kColliderCapsule, kColliderMesh};

// --- Joints: what holds an object to another one, or to the world (the editor's Joint card) ---
// Its kind, one of kJointKinds (in the order of physics' JointKind).
inline constexpr const char* kJoint = "joint";
inline constexpr const char* kJointFixed = "fixed";
inline constexpr const char* kJointHinge = "hinge";
inline constexpr const char* kJointSlider = "slider";
inline constexpr const char* kJointPoint = "point";
inline constexpr const char* kJointDistance = "distance";
inline constexpr const char* kJointKinds[] = {kJointFixed, kJointHinge, kJointSlider, kJointPoint, kJointDistance};
// The stable id of the object at its other end; none: the world.
inline constexpr const char* kJointTo = "joint_to";
// Points in the object's own space (its scale stretches them): where it turns or is held, and for
// a distance joint the point it is kept from, in the other object's space (for the world, meters
// from the object along the world's axes). The axis a hinge turns around or a slider slides along,
// in the object's own space.
inline constexpr const char* kJointAnchor[] = {"joint_anchor_x", "joint_anchor_y", "joint_anchor_z"};
inline constexpr const char* kJointOtherAnchor[] = {"joint_other_anchor_x", "joint_other_anchor_y",
                                                    "joint_other_anchor_z"};
inline constexpr const char* kJointAxis[] = {"joint_axis_x", "joint_axis_y", "joint_axis_z"};
// Hinges, degrees from where it starts (low -180..0, high 0..180); sliders, meters. Both or none.
inline constexpr const char* kJointLow = "joint_low";
inline constexpr const char* kJointHigh = "joint_high";
// Hinges: degrees per second, and newton meters at most (0: no motor).
inline constexpr const char* kJointMotorSpeed = "joint_motor_speed";
inline constexpr const char* kJointMotorTorque = "joint_motor_torque";
// Distance joints: meters (max unsaid or 0: as far apart as the ends start), and a spring (hertz) with
// its damping (0 bounces on, 1 settles at once).
inline constexpr const char* kJointMin = "joint_min";
inline constexpr const char* kJointMax = "joint_max";
inline constexpr const char* kJointSpring = "joint_spring";
inline constexpr const char* kJointDamping = "joint_damping";
// Newtons (or newton meters) it takes to break it; 0: it never breaks.
inline constexpr const char* kJointBreakForce = "joint_break_force";
// Every property of a joint but its vectors' numbers, which kJointAnchor, kJointOtherAnchor and
// kJointAxis list.
inline constexpr const char* kJointScalars[] = {kJoint,           kJointTo,          kJointLow,       kJointHigh,
                                                kJointMotorSpeed, kJointMotorTorque, kJointMin,       kJointMax,
                                                kJointSpring,     kJointDamping,     kJointBreakForce};

// --- Environment: the look of a scene beyond its objects ---------------------------
// True on the object whose other properties describe the environment (see render/environment.hpp).
inline constexpr const char* kEnvironment = "environment";
namespace environment {
// Colors, as "#rrggbb".
inline constexpr const char* kSkyTop = "sky_top";
inline constexpr const char* kSkyHorizon = "sky_horizon";
inline constexpr const char* kGroundColor = "ground_color";
inline constexpr const char* kFogColor = "fog_color";
// Numbers.
inline constexpr const char* kFogDensity = "fog_density";
// Fog that lies low (experimental): the height it is fog_density thick at (meters, any sign), how
// fast it thins going up (per meter), and how much sunlight it throws toward the eye.
inline constexpr const char* kFogHeight = "fog_height";
inline constexpr const char* kFogFalloff = "fog_falloff";
inline constexpr const char* kFogSunScatter = "fog_sun_scatter";
// The thin air of long distances (experimental): per meter at height 0.
inline constexpr const char* kHaze = "haze";
// Where the air (fog, haze and the atmosphere's) starts: meters from the eye with none at all, and
// meters past that over which it comes in (both 0: from the eye).
inline constexpr const char* kFogStart = "fog_start";
inline constexpr const char* kFogRamp = "fog_ramp";
inline constexpr const char* kAmbient = "ambient";
inline constexpr const char* kExposure = "exposure";
inline constexpr const char* kBloom = "bloom";
inline constexpr const char* kVignette = "vignette";
inline constexpr const char* kSunGlow = "sun_glow";
inline constexpr const char* kWind = "wind";
inline constexpr const char* kShadows = "shadows";
inline constexpr const char* kAmbientOcclusion = "ambient_occlusion";
inline constexpr const char* kContrast = "contrast";
inline constexpr const char* kSaturation = "saturation";
inline constexpr const char* kGrain = "grain";
inline constexpr const char* kAberration = "aberration";
// The curve the light is shown through: kFilmicToneMapping, kAgxToneMapping, or the standard one
// (anything else).
inline constexpr const char* kToneMapping = "tone_mapping";
inline constexpr const char* kFilmicToneMapping = "filmic";
inline constexpr const char* kAgxToneMapping = "agx";
inline constexpr const char* kToneCurveChoices = "filmic|agx";  // the two above, as a setting's choices
// The sky as a picture of the game's images folder, which also lights the scene.
inline constexpr const char* kSkyImage = "sky_image";        // its name
inline constexpr const char* kSkyRotation = "sky_rotation";  // degrees it is turned around the vertical
inline constexpr const char* kSkyIntensity = "sky_intensity";
// Quality.
inline constexpr const char* kMsaa = "msaa";  // samples per pixel of the scene's picture
inline constexpr const char* kShadowCascades = "shadow_cascades";
inline constexpr const char* kShadowDistance = "shadow_distance";  // meters
inline constexpr const char* kShadowSoftness = "shadow_softness";  // degrees across the sun
// How many point and spot lights may cast shadows at once (those whose `cast_shadow` is on).
inline constexpr const char* kLocalShadows = "local_shadows";
// How edges are smoothed: kTemporalAntialias, or after the picture is drawn (anything else).
inline constexpr const char* kAntialias = "antialias";
inline constexpr const char* kTemporalAntialias =
    "temporal";  // with the frames before (Environment::temporal_antialias)
// The brightest glowing particles together make a pixel (see Environment::glow_limit).
inline constexpr const char* kGlowLimit = "glow_limit";
// Auto exposure (see render/auto_exposure.hpp): whether it is on, the darkest and brightest scene
// brightness it adapts to (EV), how fast per second when the scene got brighter and darker, and
// the EV the adapted picture is brightened by.
inline constexpr const char* kAutoExposure = "auto_exposure";
inline constexpr const char* kExposureMinEv = "exposure_min_ev";
inline constexpr const char* kExposureMaxEv = "exposure_max_ev";
inline constexpr const char* kExposureSpeedUp = "exposure_speed_up";
inline constexpr const char* kExposureSpeedDown = "exposure_speed_down";
inline constexpr const char* kExposureCompensation = "exposure_compensation";
// How much sunlight comes through leaves lit from behind (foliage materials), 0 to 1.
inline constexpr const char* kFoliageTranslucency = "foliage_translucency";
// How much a tree's leaves darken toward its crown's heart and underside, 0 (off) to 1: the sky and
// the light around them less, the sun's a little (see render/crown_shade.hpp).
inline constexpr const char* kFoliageOcclusion = "foliage_occlusion";
// The air (see render/atmosphere.hpp): whether the sky, its light, the sun's color and the haze on
// far things come from it; how hazy it is; how far the world's distances reach into it; and a
// layer of clouds, how much of the sky it covers (0 to 1) and how high (meters).
inline constexpr const char* kAtmosphere = "atmosphere";
inline constexpr const char* kAtmosphereHaze = "atmosphere_haze";
inline constexpr const char* kAerialPerspective = "aerial_perspective";
inline constexpr const char* kClouds = "clouds";
inline constexpr const char* kCloudHeight = "cloud_height";
}  // namespace environment

}  // namespace redgem::props
