#pragma once

// The lit fragment shader's main (see lit_fragment.hpp): a surface's material, then each light on
// it, then the air on the way to the eye.

namespace redgem::shaders {

inline constexpr const char* kLitMain = R"GLSL(
const float MIN_OCCLUSION = 0.0;

void main() {
  noteBladeEdge();
  if (fadedAway(fragCopy)) discard;
#ifdef WATER
  if (waterEnabled > SWITCH_ON) {
    if (alphaMixed < SWITCH_ON || waterReady < SWITCH_ON) discard;
    finalColor = vec4(waterColor(), 1.0);
    return;
  }
#endif
  vec4 texel = texture(texture0, fragTexCoord);
  float opacity = colDiffuse.a * texel.a * fragColor.a;
  float alpha = opacity;
  bool covering = alphaToCoverage > SWITCH_ON;
  if (covering) alpha = coverage(alpha);
  if (covering ? alpha < EPSILON : leftOut(alpha)) discard;
  if (depthOnly > SWITCH_ON) {  // only its depth, of the samples its alpha covers
    finalColor = vec4(vec3(0.0), alpha);
    motionColor = vec4(0.0);
    return;
  }
  vec3 albedo = pow(texel.rgb, vec3(GAMMA)) * colDiffuse.rgb * fragColor.rgb * fragTint;
  float rough = roughness;
  float metal = metallic;
  if (hasSurfaceMap > SWITCH_ON) {
    vec3 surface = texture(surfaceMap, uvOf(uvSets.x)).rgb;
    rough *= surface.g;
    metal *= surface.b;
  }
  rough = clamp(rough, MIN_ROUGHNESS, 1.0);
  metal = clamp(metal, 0.0, 1.0);
  vec3 n = normalize(fragNormal);
  if (!gl_FrontFacing) n = -n;  // double-sided surfaces (leaves) are lit on both sides
  if (fragCopy.z > 0.0) n = normalize(mix(n, fragUp, fragCopy.z));  // grass lit as the meadow it stands in
  vec3 flatNormal = n;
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
#ifdef CLEARCOAT
  prepareCoat(flatNormal);
#endif
  rough = skinRoughness(rough);
  metal = skinMetal(metal);
  vec3 v = normalize(viewPos - fragPosition);
  dielectricWeight = specularStrengthHere();
  vec3 f0 = skinF0(mix(dielectricF0Here(), albedo, metal));

  vec3 toSun = normalize(-sunDirection);
  vec2 screen = screenShadeHere();
  vec3 sunFacing = shadowSide(sunSide(flatNormal, toSun), toSun);
  float sunLit = sunVisibility(fragPosition, sunFacing, toSun) * heldShadow(fragPosition, sunFacing, toSun) * screen.y * sunInCrease(screen.x, dot(n, toSun));
#ifdef ATMOSPHERE
  sunLit *= cloudShadow(mix(fragPosition, shadowAnchor.xyz, shadowAnchor.w), toSun);
#endif
  vec3 color = (lightSurface(n, v, toSun, sunColor * PI, albedo, f0, rough, metal) + throughLeaf(flatNormal, v, toSun, albedo)) * throughShadow(sunLit);
  for (int i = 0; i < pointLightCount; ++i) {
    vec3 toLight = pointLightPositions[i] - fragPosition;
    float distance = length(toLight);
    // Inverse-square falloff that reaches exactly zero at the light's range.
    float window = clamp(1.0 - distance / pointLightRanges[i], 0.0, 1.0);
    float falloff = window * window / (distance * distance + LIGHT_FALLOFF_BIAS);
    vec3 l = toLight / distance;
    float cone = localCone(i, fragPosition);
    if (cone <= 0.0) continue;
    float shadow = localShadow(i, fragPosition, shadowSide(flatNormal, l));
    color += lightSurface(n, v, l, pointLightColors[i] * falloff * cone * PI, albedo, f0, rough, metal) * throughShadow(shadow);
  }

  float occlusion = mix(1.0, max(texture(occlusionMap, uvOf(uvSets.z)).r, MIN_OCCLUSION), occlusionStrength);
#ifdef TERRAIN
  occlusion *= groundOcclusion;
#endif
  occlusion *= screen.x;
  color += ambientOf(n, v, albedo, f0, rough, metal, occlusion) * ambientStrength;
  color += aroundThroughLeaf(flatNormal, albedo) * ambientStrength * occlusion;

  vec3 glow = emissive;
  if (hasEmissiveMap > SWITCH_ON) glow *= pow(texture(emissiveMap, uvOf(uvSets.w)).rgb, vec3(GAMMA));
#ifdef CLEARCOAT
  if (coatWeight > 0.0) glow *= 1.0 - coatBlend(v);
#endif
  color += glow;

  color = throughAir(color, fragPosition);
  bool shown = covering || alphaMixed > SWITCH_ON;  // its alpha says how much of the pixel it covers
  finalColor = vec4(color, shown ? min(alpha, 1.0) : 1.0);
  motionColor = writesMotion > SWITCH_ON ? movedFrom(opacity) : vec4(0.0);
}
)GLSL";

}  // namespace redgem::shaders
