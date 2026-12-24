#pragma once

// What the GLSL and the renderer have to agree on: the names of the uniforms and the sizes of
// the arrays.

namespace redgem::shaders {

// Uniform names shared between the GLSL below and the renderer.
inline constexpr const char* kSunDirection = "sunDirection";
inline constexpr const char* kSunColor = "sunColor";
inline constexpr const char* kAmbientStrength = "ambientStrength";
inline constexpr const char* kPointLightCount = "pointLightCount";
inline constexpr const char* kPointLightPositions = "pointLightPositions";
inline constexpr const char* kPointLightColors = "pointLightColors";
inline constexpr const char* kPointLightRanges = "pointLightRanges";
// Per light: a spot's axis times its cone's scale, and the cone's offset (see SpotCone).
inline constexpr const char* kPointLightSpots = "pointLightSpots";
// Shadows of point and spot lights (see local_shadows.hpp).
inline constexpr const char* kLocalShadowMap = "localShadowMap";
inline constexpr const char* kLocalShadowCount = "localShadowCount";
inline constexpr const char* kLocalShadows = "localShadows";
inline constexpr const char* kFogColor = "fogColor";
inline constexpr const char* kFogDensity = "fogDensity";
// Fog that lies low, lit by the sun, and haze far away (see lit_air.hpp).
inline constexpr const char* kFogHeight = "fogHeight";
inline constexpr const char* kFogFalloff = "fogFalloff";
inline constexpr const char* kFogSunScatter = "fogSunScatter";
inline constexpr const char* kHazeDensity = "hazeDensity";
inline constexpr const char* kFogStart = "fogStart";
inline constexpr const char* kFogRamp = "fogRamp";
inline constexpr const char* kFogLight = "fogLight";  // the sky dome's (sky.hpp's kSkyFog)
inline constexpr const char* kViewPosition = "viewPos";
inline constexpr const char* kLevelScale = "levelScale";
// A blade mesh's look (see grass_blades.hpp).
inline constexpr const char* kBladeCount = "bladeCount";
inline constexpr const char* kBladeSegments = "bladeSegments";
inline constexpr const char* kBladeLevels = "bladeLevels";
inline constexpr const char* kBladeTufts = "bladeTufts";
inline constexpr const char* kBladeStems = "bladeStems";
inline constexpr const char* kBladeTones = "bladeTones";
inline constexpr const char* kBladeHeads = "bladeHeads";
inline constexpr const char* kBladeHeadTint = "bladeHeadTint";
inline constexpr const char* kBladeDryTint = "bladeDryTint";
inline constexpr const char* kBladeShape = "bladeShape";
inline constexpr const char* kBladeBend = "bladeBend";
inline constexpr const char* kBladeColumns = "bladeColumns";
inline constexpr const char* kBladeColumnCount = "bladeColumnCount";
inline constexpr const char* kBladeCards = "bladeCards";
inline constexpr const char* kBladeCardLooks = "bladeCardLooks";
inline constexpr const char* kLevelRange = "levelRange";
inline constexpr const char* kSizeAngle = "sizeAngle";
inline constexpr const char* kMeshSphere = "meshSphere";
inline constexpr const char* kMetallic = "metallic";
inline constexpr const char* kRoughness = "roughness";
inline constexpr const char* kEmissive = "emissive";
inline constexpr const char* kEmissiveMap = "emissiveMap";
inline constexpr const char* kHasEmissiveMap = "hasEmissiveMap";
inline constexpr const char* kNormalMap = "normalMap";
inline constexpr const char* kHasNormalMap = "hasNormalMap";
inline constexpr const char* kNormalScale = "normalScale";
inline constexpr const char* kSurfaceMap = "surfaceMap";
inline constexpr const char* kHasSurfaceMap = "hasSurfaceMap";
inline constexpr const char* kOcclusionMap = "occlusionMap";
inline constexpr const char* kOcclusionStrength = "occlusionStrength";
inline constexpr const char* kShadowMap = "shadowMap";
inline constexpr const char* kLightViewProjection = "lightViewProjection";
inline constexpr const char* kShadowStrength = "shadowStrength";
inline constexpr const char* kShadowAnchor = "shadowAnchor";
inline constexpr const char* kViewModelShadowMap = "viewModelShadowMap";
inline constexpr const char* kViewModelLight = "viewModelLight";
inline constexpr const char* kViewModelShadowOn = "viewModelShadowOn";
inline constexpr const char* kViewModelShadowTexel = "viewModelShadowTexel";
inline constexpr const char* kViewModelDepthRange = "viewModelDepthRange";
inline constexpr const char* kShadowTexel = "shadowTexel";
inline constexpr const char* kShadowDepthRange = "shadowDepthRange";
inline constexpr const char* kFrameTexels = "frameTexels";
// The vertex attribute a copy of a mesh finds its record by (see instance_records.hpp).
inline constexpr const char* kInstanceSlot = "instanceSlot";
inline constexpr const char* kSkinned = "skinned";
// A mesh part's shape keys (see morph_shapes.hpp): the texture of every part's deltas, where the
// part's start in it, and how many vertices the part has.
inline constexpr const char* kMorphTexels = "morphTexels";
inline constexpr const char* kMorphFirst = "morphFirst";
inline constexpr const char* kMorphVertices = "morphVertices";
inline constexpr const char* kReflectionMap = "reflectionMap";
inline constexpr const char* kReflectionStrength = "reflectionStrength";
inline constexpr const char* kFaceForward = "faceForward";
inline constexpr const char* kFaceRight = "faceRight";
inline constexpr const char* kFaceUp = "faceUp";
inline constexpr const char* kTargetSize = "targetSize";
inline constexpr const char* kAlphaCutoff = "alphaCutoff";
inline constexpr const char* kAlphaCeiling = "alphaCeiling";
inline constexpr const char* kAlphaDithered = "alphaDithered";
inline constexpr const char* kAlphaMixed = "alphaMixed";
inline constexpr const char* kWindAmount = "windAmount";
inline constexpr const char* kTime = "time";
inline constexpr const char* kSkyTop = "skyTop";
inline constexpr const char* kSkyHorizon = "skyHorizon";
inline constexpr const char* kGroundColor = "groundColor";
inline constexpr const char* kSunGlow = "sunGlow";
inline constexpr const char* kAlphaToCoverage = "alphaToCoverage";
inline constexpr const char* kDepthOnly = "depthOnly";
// How the pixels' fine pattern (fading copies, dithered surfaces) is shifted this frame.
inline constexpr const char* kNoiseShift = "noiseShift";
// The sky as a picture.
inline constexpr const char* kSkyLight = "skyLight";
inline constexpr const char* kSkyIrradiance = "skyIrradiance";
inline constexpr const char* kSkyReflections = "skyReflections";
inline constexpr const char* kSkyReflectance = "skyReflectance";
inline constexpr const char* kSkyTurn = "skyTurn";
inline constexpr const char* kSkyIntensity = "skyIntensity";
// Shadow cascades.
inline constexpr const char* kShadowTiles = "shadowTiles";
inline constexpr const char* kShadowScales = "shadowScales";
inline constexpr const char* kShadowCascades = "shadowCascades";
inline constexpr const char* kFirstShadowCascade = "firstShadowCascade";
inline constexpr const char* kSunSize = "sunSize";
inline constexpr const char* kWaterEnabled = "waterEnabled";
inline constexpr const char* kWaterWaveParameters = "waterWaves";
inline constexpr const char* kWaterClock = "waterClock";
inline constexpr const char* kWaterReady = "waterReady";
inline constexpr const char* kWaterAbsorption = "waterAbsorption";
inline constexpr const char* kWaterSurface = "waterSurface";
inline constexpr const char* kWaterFlow = "waterFlow";
inline constexpr const char* kWaterRopes = "waterRopes";
inline constexpr const char* kWaterPlanes = "waterPlanes";
inline constexpr const char* kWaterBackground = "waterBackground";
inline constexpr const char* kWaterFront = "waterFront";
inline constexpr const char* kBelowWater = "belowWater";
inline constexpr const char* kWaterRippleCount = "waterRippleCount";
inline constexpr const char* kWaterRipples = "waterRipples";
inline constexpr const char* kWaterRadii = "waterRadii";
inline constexpr const char* kPreviousWaterRippleCount = "previousWaterRippleCount";
inline constexpr const char* kPreviousWaterRipples = "previousWaterRipples";
inline constexpr const char* kPreviousWaterRadii = "previousWaterRadii";
inline constexpr const char* kWaterDepth = "waterDepth";
inline constexpr const char* kWaterField = "waterField";
inline constexpr const char* kWaterFieldFrame = "waterFieldFrame";
inline constexpr const char* kWetZones = "wetZones";
inline constexpr const char* kWetZoneCount = "wetZoneCount";
inline constexpr const char* kCoatFactor = "coatFactor";
inline constexpr const char* kCoatRoughness = "coatRoughness";
inline constexpr const char* kHasCoatFactorMap = "hasCoatFactorMap";
inline constexpr const char* kHasCoatRoughnessMap = "hasCoatRoughnessMap";
inline constexpr const char* kHasCoatNormalMap = "hasCoatNormalMap";
inline constexpr const char* kCoatNormalScale = "coatNormalScale";
inline constexpr const char* kCoatFactorMap = "coatFactorMap";
inline constexpr const char* kCoatRoughnessMap = "coatRoughnessMap";
inline constexpr const char* kCoatNormalMap = "coatNormalMap";
inline constexpr const char* kSpecularF0 = "specularF0";
inline constexpr const char* kSpecularWeight = "specularWeight";
inline constexpr const char* kHasSpecularMap = "hasSpecularMap";
inline constexpr const char* kHasSpecularColorMap = "hasSpecularColorMap";
inline constexpr const char* kSpecularMap = "specularMap";
inline constexpr const char* kSpecularColorMap = "specularColorMap";
inline constexpr const char* kBaseColorSet = "baseColorSet";
inline constexpr const char* kUvTurn = "uvTurn";
inline constexpr const char* kUvOffset = "uvOffset";
inline constexpr const char* kUvSets = "uvSets";
// Post-processing.
inline constexpr const char* kThreshold = "threshold";
inline constexpr const char* kSkyThreshold = "skyThreshold";
inline constexpr const char* kBlurStep = "blurStep";
inline constexpr const char* kBloomTexture = "bloomTexture";
inline constexpr const char* kBloomStrength = "bloomStrength";
inline constexpr const char* kExposure = "exposure";
inline constexpr const char* kVignette = "vignette";
inline constexpr const char* kTexelSize = "texelSize";
inline constexpr const char* kTanHalfFov = "tanHalfFov";
inline constexpr const char* kAspect = "aspect";
inline constexpr const char* kNearPlane = "nearPlane";
inline constexpr const char* kFarPlane = "farPlane";
inline constexpr const char* kScreenShade = "screenShade";
inline constexpr const char* kScreenShadeAmount = "screenShadeAmount";
inline constexpr const char* kToSunView = "toSunView";
inline constexpr const char* kViewModelDepths = "viewModelDepths";
inline constexpr const char* kViewModelTanHalfFov = "viewModelTanHalfFov";
inline constexpr const char* kScreenShadeTexel = "screenShadeTexel";
inline constexpr const char* kScreenShadeView = "screenShadeView";
inline constexpr const char* kContrast = "contrast";
inline constexpr const char* kToneCurve = "toneCurve";
inline constexpr const char* kSaturation = "saturation";
inline constexpr const char* kGrain = "grain";
inline constexpr const char* kAberration = "aberration";
inline constexpr const char* kMotionBlur = "motionBlur";
inline constexpr const char* kBackdropBlur = "backdropBlur";
// Auto exposure (see shaders/exposure.hpp).
inline constexpr const char* kCellSize = "cellSize";
inline constexpr const char* kLuminanceTexture = "luminanceTexture";
inline constexpr const char* kLuminanceSide = "luminanceSide";
inline constexpr const char* kMinEv = "minEv";
inline constexpr const char* kMaxEv = "maxEv";
inline constexpr const char* kSpeedUp = "speedUp";
inline constexpr const char* kSpeedDown = "speedDown";
inline constexpr const char* kAdaptSeconds = "adaptSeconds";
inline constexpr const char* kStartAnew = "startAnew";
inline constexpr const char* kExposureTexture = "exposureTexture";
inline constexpr const char* kAutoExposure = "autoExposure";
inline constexpr const char* kExposureCompensation = "exposureCompensation";
// Sunlight through leaves lit from behind (lit_foliage.hpp).
inline constexpr const char* kFoliageTranslucency = "foliageTranslucency";
inline constexpr const char* kHasTranslucencyMap = "hasTranslucencyMap";
inline constexpr const char* kTranslucencyChannel = "translucencyChannel";
inline constexpr const char* kTranslucencyColor = "translucencyColor";
// A material's own mask: where it is skin, or where its leaves let light through (lit_fragment.hpp).
inline constexpr const char* kMaterialMask = "materialMask";
// Materials lit as skin (lit_skin.hpp).
inline constexpr const char* kSkin = "skin";
inline constexpr const char* kSkinScatter = "skinScatter";
inline constexpr const char* kSkinScatterColor = "skinScatterColor";
inline constexpr const char* kHasSkinMask = "hasSkinMask";
// How much of the sky a surface sees (lit_sky_occlusion.hpp).
inline constexpr const char* kSkyOcclusionMap = "skyOcclusionMap";
inline constexpr const char* kSkyViews = "skyViews";
inline constexpr const char* kSkyOcclusionOn = "skyOcclusionOn";
inline constexpr const char* kSkyOcclusionBias = "skyOcclusionBias";
inline constexpr const char* kViewToWorld = "viewToWorld";
inline constexpr const char* kUnderwater = "underwater";
inline constexpr const char* kUnderwaterAbsorption = "underwaterAbsorption";
inline constexpr const char* kDepthTexture = "depthTexture";
inline constexpr const char* kGradeTime = kTime;  // the tone mapping shader names its clock the same

// The most point lights that light a surface at once: MAX_POINT_LIGHTS in the shaders, defined
// for every shader when it is compiled (see shader_source.hpp).
inline constexpr int kMaxPointLights = 16;

}  // namespace redgem::shaders
