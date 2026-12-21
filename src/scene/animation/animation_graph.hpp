#pragma once

#include <array>
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "scene/scene_desc.hpp"

namespace redgem {

using AnimationParameter = std::variant<bool, float>;
using AnimationParameters = std::map<std::string, AnimationParameter>;

struct AnimationBlendPoint {
  float threshold = 0.0f;
  std::string clip;
  float second_threshold = 0.0f;
};

// An empty parameter denotes a clip; a second parameter a two-dimensional blend: a rectangular grid
// of points, or points laid out any other way (blended by the triangles between them).
struct AnimationGraphState {
  std::string name;
  std::string parameter;
  std::vector<AnimationBlendPoint> points;
  bool loop = true;
  float speed = 1.0f;
  std::string second_parameter{};
};

enum class AnimationComparison { Equal, Above, Below };

struct AnimationGraphTransition {
  std::string from;
  std::string to;
  std::string parameter;
  AnimationComparison comparison = AnimationComparison::Equal;
  AnimationParameter value = false;
  float fade = 0.0f;
};

struct AnimationGraphDefinition {
  std::string initial;
  AnimationParameters parameters;
  std::vector<AnimationGraphState> states;
  std::vector<AnimationGraphTransition> transitions;  // first matching transition wins
};

struct AnimationGraphPoint {
  float threshold = 0.0f;
  std::size_t clip = 0;
  float duration = 0.0f;
  float second_threshold = 0.0f;
};

// Three points of a two-dimensional blend off a grid (indices into its points, lowest first).
inline constexpr std::size_t kBlendCorners = 3;
using BlendTriangle = std::array<std::size_t, kBlendCorners>;
// An edge round the outside of those triangles, from its lower point to its higher.
struct BlendEdge {
  std::size_t from = 0;
  std::size_t to = 0;
};

struct CompiledAnimationState {
  std::string name;
  std::string parameter;
  std::vector<AnimationGraphPoint> points;
  bool loop = true;
  float speed = 1.0f;
  std::string second_parameter{};
  std::vector<float> first_axis{};  // a grid's: empty off a grid
  std::vector<float> second_axis{};
  std::vector<BlendTriangle> triangles{};  // off a grid: the triangles between its points (Delaunay)
  std::vector<BlendEdge> outline{};        // ... and the edges round them
};

struct CompiledAnimationTransition {
  std::size_t from = 0;
  std::size_t to = 0;
  AnimationGraphTransition condition;
};

// Owns all its data. Clip indices refer to the clip list used during compilation.
struct AnimationGraph {
  std::size_t initial = 0;
  AnimationParameters parameters;
  std::vector<CompiledAnimationState> states;
  std::vector<CompiledAnimationTransition> transitions;
};

struct AnimationGraphCompilation {
  std::optional<AnimationGraph> graph;
  std::string error;
};

// Failure returns no graph, including when an invalid entry follows valid entries.
AnimationGraphCompilation compile_animation_graph(const AnimationGraphDefinition& definition,
                                                  const std::vector<AnimationDesc>& clips);

}  // namespace redgem
