#pragma once

// The numbers of a scene's data: how its meshes are laid out in memory and what its objects
// default to. Whoever reads or writes that data (loader, physics, renderer, editor) shares them.

namespace redgem::config {

// --- Cameras --------------------------------------------------------------------
inline constexpr float kDefaultFovYDegrees = 45.0f;
// How far a camera sees, in meters, unless it says.
inline constexpr float kDefaultCameraFar = 1000.0f;
// The view model's (a first-person weapon's) field of view unless the game says.
inline constexpr float kDefaultViewModelFovYDegrees = 50.0f;
// The view model's own fill light, from the eye: how bright (0 is none) unless the game says, and
// the brightest a game may make it.
inline constexpr float kDefaultViewModelFill = 0.08f;
inline constexpr float kBrightestViewModelFill = 1.0f;

// --- Meshes ---------------------------------------------------------------------
// Skinning: joints and weights per vertex (glTF), and the most joints one skeleton may have (a
// character with fingers has about 65; the renderer holds any number of them).
inline constexpr int kJointsPerVertex = 4;
inline constexpr int kMaxSkinJoints = 1024;
inline constexpr int kFloatsPerPosition = 3;
inline constexpr int kFloatsPerNormal = 3;
inline constexpr int kFloatsPerTexcoord = 2;
inline constexpr int kFloatsPerTangent = 4;       // xyz and its handedness (glTF's TANGENT w: 1 or -1)
inline constexpr int kFloatsPerTangentDelta = 3;  // a shape key's tangent delta is xyz alone
inline constexpr int kChannelsPerColor = 4;
inline constexpr int kVerticesPerTriangle = 3;
inline constexpr unsigned char kMaxColorByte = 255;

}  // namespace redgem::config
