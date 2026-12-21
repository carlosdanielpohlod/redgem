#pragma once

// The lit fragment shader's main (see lit_fragment.hpp): a surface's material, then each light on
// it, then the air on the way to the eye. An impostor's surface is where its pictures say, off its
// quad (impostor.hpp).

namespace redgem::shaders {

inline constexpr const char* kLitMain = R"GLSL(
const float MIN_OCCLUSION = 0.0;

// A light's light on the surface: on a mesh, by its normal `n` (lit through by `flatNormal`); on an
// impostor, on the leaves its averaged normal stands for (impostor.hpp).
vec3 litBy(vec3 n, vec3 flatNormal, vec3 v, vec3 l, vec3 light, vec3 albedo, vec3 f0, float rough, float metal) {
  if (drawsImpostor()) return leavesLit(n, v, l, light, albedo, f0, rough, metal);
  return lightSurface(n, v, l, light * PI, albedo, f0, rough, metal) + throughLeaf(flatNormal, v, l, light, albedo);
}

void main() {
  noteBladeEdge();
  noteShrinking(fragTexCoord);
  bool faded = fadedAway(fragCopy);  // (left out once its texels are read: see copy_fade.hpp)
#ifdef WATER
  if (waterEnabled > SWITCH_ON) {
    if (alphaMixed < SWITCH_ON) discard;
    if (depthOnly > SWITCH_ON) {  // only where its surface is (see draw_water_front)
      if (faded) discard;
      finalColor = vec4(0.0);
      motionColor = vec4(0.0);
      return;
    }
    if (waterReady < SWITCH_ON) discard;
    vec4 water = waterPixel();
    if (faded) discard;
    finalColor = water;
    return;
  }
#endif
  // (Before any pixel of the quad is discarded: its derivatives. Skin is never an impostor.)
  if (isSkin()) noteSkin(surfaceNormal(), fragPosition);
  vec4 texel = baseTexel(fragTexCoord);
  float opacity = colDiffuse.a * texel.a * fragColor.a;
  float alpha = opacity;
  bool covering = alphaToCoverage > SWITCH_ON;
  if (covering && !drawsImpostor()) alpha = coverage(alpha);  // (an impostor's says how much it covers)
  if (faded || (covering ? alpha < EPSILON : leftOut(alpha))) discard;
#ifdef WATER
  if (belowWater > SWITCH_ON && !underWaterFront()) discard;
#endif
  if (depthOnly > SWITCH_ON) {  // only its depth, of the samples its alpha covers
    finalColor = vec4(vec3(0.0), alpha);
    motionColor = vec4(0.0);
    return;
  }
  vec3 albedo = baseLinear(texel.rgb) * colDiffuse.rgb * fragColor.rgb * fragTint;
  if (!drawsImpostor()) noteLeaf();
  float rough = roughness;
  float metal = metallic;
  if (hasSurfaceMap > SWITCH_ON) {
    vec3 surface = texture(surfaceMap, uvOf(uvSets.x)).rgb;
    rough *= surface.g;
    metal *= surface.b;
  }
  rough = clamp(rough, MIN_ROUGHNESS, 1.0);
  metal = clamp(metal, 0.0, 1.0);
  vec3 n = surfaceNormal();
  vec3 flatNormal = n;
  vec3 here = surfacePosition();
  if (hasNormalMap > SWITCH_ON) n = mappedNormal(n, fragPosition, uvOf(uvSets.y));
#ifdef TERRAIN
  float groundOcclusion = 1.0;
  if (terrainLayers > 0) {
    Ground ground = groundAt(flatNormal);
    albedo = ground.albedo * mix(fragColor.rgb * fragTint, vec3(1.0), ground.covered);
    rough = clamp(ground.roughness, MIN_ROUGHNESS, 1.0);
    metal = 0.0;
    n = ground.normal;
    groundOcclusion = ground.occlusion;
  }
#endif
#ifdef WATER
  if (wetZoneCount > 0) {  // spray darkens what it wets and leaves a film of water on it
    float wet = wetness(here) * (1.0 - metal) * (1.0 - shadowAnchor.w);
    albedo *= mix(1.0, WET_DARKENING, wet);
    rough = min(rough, mix(rough, WET_FILM_ROUGHNESS, wet));
  }
#endif
#ifdef CLEARCOAT
  prepareCoat(flatNormal);
#endif
  rough = skinRoughness(rough);
  metal = skinMetal(metal);
  vec3 v = normalize(viewPos - here);
  dielectricWeight = specularStrengthHere();
  vec3 f0 = skinF0(mix(dielectricF0Here(), albedo, metal));

  vec3 toSun = normalize(-sunDirection);
  vec2 screen = screenShadeHere();
  noteSkyOpenness(here);
  float crown = crownShade();  // (a leaf deep in its crown, or under it, sees less of the sky)
  vec3 sunFacing = shadowSide(litSide(flatNormal, toSun), toSun);
  float sunShadow = sunVisibility(here, sunFacing, toSun);
  float clouds = 1.0;
#ifdef ATMOSPHERE
  clouds = cloudShadow(mix(here, shadowAnchor.xyz, shadowAnchor.w), toSun);
#endif
  // What dims the sun besides its shadow map: the view model's shadow, contact shade, a crown, clouds.
  float sunShade = heldShadow(here, sunFacing, toSun) * screen.y * crownSunShade(crown) * clouds;
  float sunLit = sunShade * sunInCrease(screen.x, dot(n, toSun));
  vec3 color = litBy(n, flatNormal, v, toSun, sunColor, albedo, f0, rough, metal) * sunShadow * sunLit;
  color += sunThroughSkin(here, toSun, albedo) * sunColor * sunShade;
  for (int i = 0; i < pointLightCount; ++i) {
    vec3 toLight = pointLightPositions[i] - here;
    float distance = length(toLight);
    // Inverse-square falloff that reaches exactly zero at the light's range.
    float window = clamp(1.0 - distance / pointLightRanges[i], 0.0, 1.0);
    float falloff = window * window / (distance * distance + LIGHT_FALLOFF_BIAS);
    vec3 l = toLight / distance;
    float cone = localCone(i, here);
    if (cone <= 0.0) continue;
    float shadow = localShadow(i, here, shadowSide(litSide(flatNormal, l), l));
    vec3 light = pointLightColors[i] * falloff * cone;
    color += litBy(n, flatNormal, v, l, light, albedo, f0, rough, metal) * shadow;
  }

  float occlusion = mix(1.0, max(texture(occlusionMap, uvOf(uvSets.z)).r, MIN_OCCLUSION), occlusionStrength);
#ifdef TERRAIN
  occlusion *= groundOcclusion;
#endif
  float cover = skyUnderCover(length(viewPos - here), castShadow(sunShadow, dot(flatNormal, toSun)), toSun.y);
  occlusion *= screen.x * beyondSky(cover * crown);
  color += ambientSurface(n, v, albedo, f0, rough, metal) * occlusion * ambientStrength;
  color += aroundThroughLeaf(flatNormal, albedo) * ambientStrength * occlusion;

  vec3 glow = emissive * fragGlow;
  if (hasEmissiveMap > SWITCH_ON) glow *= linearFromSrgb(texture(emissiveMap, uvOf(uvSets.w)).rgb);
#ifdef CLEARCOAT
  if (coatWeight > 0.0) glow *= 1.0 - coatBlend(v);
#endif
  color += glow;

  color = throughAir(color, here);
  bool shown = covering || alphaMixed > SWITCH_ON;  // its alpha says how much of the pixel it covers
  finalColor = vec4(color, shown ? min(alpha, 1.0) : 1.0);
  motionColor = writesMotion > SWITCH_ON ? movedFrom(opacity) : vec4(0.0);
}
)GLSL";

}  // namespace redgem::shaders
