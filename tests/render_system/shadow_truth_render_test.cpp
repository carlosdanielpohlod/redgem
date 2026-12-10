// System test: the sun's shadows are where the casters put them, wherever the camera looks.
// A flat ground under a low sun, with boxes and balls standing on it near and far (each cascade of
// the shadow map has some), is drawn twice from each view: with the sun's shadows and without. What
// the first lets through of the second is the shadow at each pixel. Points of the ground are checked
// against the shadow worked out here (a ray toward the sun against the shapes): right in every
// cascade and at their splits, the same whichever way the camera turns, and no darker in full sun.
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "render/render_config.hpp"
#include "render/shadow_cascades.hpp"
#include "render_system/render_stage.hpp"
#include "scene/props.hpp"
#include "scene/shapes/primitives.hpp"

using namespace redgem;
using redgem::test::Picture;
using redgem::test::RenderStage;

namespace {

constexpr int kWidth = 480;
constexpr int kHeight = 270;
constexpr float kAspect = static_cast<float>(kWidth) / static_cast<float>(kHeight);
constexpr float kFovDegrees = 60.0f;
constexpr float kDegree = 0.017453292f;         // radians
constexpr Vec3 kToSunRaw{0.55f, 0.32f, -0.5f};  // (not unit length): low, ahead and to the right
constexpr Vec3 kEye{0.0f, 6.0f, 0.0f};          // high enough that far ground is not seen edge-on
constexpr float kGroundScale = 600.0f;          // meters across
constexpr int kCascades = 4;
constexpr float kShadowDistance = 120.0f;  // meters
constexpr float kSlicesFrom = 0.1f;        // meters: where the cascades' slices start (as near as they go)
constexpr double kSunDegrees = 0.5;        // across: soft edges in the near cascades, a little
constexpr int kPatch = 1;                  // pixels each way around a point that are averaged
constexpr int kPatchPixels = (kPatch + 1 + kPatch) * (kPatch + 1 + kPatch);
constexpr int kEdgePixels = 4;  // points nearer the picture's edge than this are not read
constexpr int kLeastLit = 60;   // the sum of a lit pixel's channels without shadows, at least
// How far from a shape's outline a point is taken as unsure: the filter's and the sun's width, as wide
// as a far cascade's texels are (meters, and meters more for each meter from the eye).
constexpr float kFar = 1e9f;  // meters: farther than anything
constexpr float kUnsureMeters = 0.35f;
constexpr float kUnsurePerMeter = 0.008f;
constexpr float kShadowed = 0.35f;         // a shadow lets through less than this of the sun
constexpr float kLit = 0.8f;               // and full sun more than this
constexpr float kSameShadow = 0.2f;        // a point's shadow from view to view, within this
constexpr float kLeastRight = 0.99f;       // of the sure points, the share whose shadow must be right
constexpr std::size_t kLeastPoints = 150;  // sure points the views must check, at least
constexpr int kSettleFrames = 4;           // frames a still camera is held before its picture is read
// Degrees the camera turns from one frame to the next: slowly, and as a quick flick of the mouse.
constexpr std::array<float, 2> kTurnSteps{4.0f, 15.0f};
constexpr int kTurnFrames = 12;
// A point the turn has just brought into view borrows the shade of the picture's edge beside it
// for that frame: within this of a still camera's (its own spot of the picture showed something
// else, often far darker).
constexpr int kBorrowedShade = 100;
constexpr int kSameShade = 45;  // the sum of a point's channels (of 3 x 3 pixels' mean), within this

Vec3 to_sun() { return normalize(kToSunRaw); }

// A box or a ball standing on the ground (a box's size; a ball's radius in size.x).
struct Shape {
  bool ball = false;
  Vec3 center;
  Vec3 size;
};

// Shapes in every cascade's reach, to both sides of the way the camera looks first (-Z).
std::vector<Shape> shapes() {
  return {{false, {-2.0f, 2.0f, -6.0f}, {1.0f, 4.0f, 1.0f}},    {true, {3.0f, 1.2f, -9.0f}, {1.2f, 0.0f, 0.0f}},
          {false, {-6.0f, 3.0f, -15.0f}, {2.0f, 6.0f, 2.0f}},   {false, {5.0f, 2.5f, -19.0f}, {6.0f, 5.0f, 1.0f}},
          {true, {-9.0f, 2.5f, -30.0f}, {2.5f, 0.0f, 0.0f}},    {false, {8.0f, 4.0f, -38.0f}, {3.0f, 8.0f, 3.0f}},
          {false, {-14.0f, 5.0f, -55.0f}, {8.0f, 10.0f, 2.0f}}, {false, {18.0f, 6.0f, -75.0f}, {4.0f, 12.0f, 4.0f}},
          {true, {-20.0f, 5.0f, -95.0f}, {5.0f, 0.0f, 0.0f}},   {false, {-25.0f, 4.0f, -10.0f}, {3.0f, 8.0f, 3.0f}},
          {false, {22.0f, 4.0f, -28.0f}, {3.0f, 8.0f, 3.0f}}};
}

// The stretch of a ray (meters along it) inside all the slabs met so far.
struct Span {
  float near = 0.0f;
  float far = kFar;
};
constexpr int kAxes = 3;
constexpr float kAlongSlab = 1e-6f;  // a ray turned less than this toward an axis runs along its slab

// `span` cut down to where the ray, `o` meters from a slab's middle and moving `d` a meter, lies
// within `h` meters of that middle.
Span within_slab(Span span, float o, float d, float h) {
  if (std::fabs(d) < kAlongSlab) return std::fabs(o) > h ? Span{kFar, 0.0f} : span;
  const float a = (-h - o) / d;
  const float b = (h - o) / d;
  return {std::max(span.near, std::min(a, b)), std::min(span.far, std::max(a, b))};
}

// Where a ray from `from` along `way` (unit) enters a box grown by `grow` meters each way, if it does.
std::optional<float> box_hit(const Shape& box, Vec3 from, Vec3 way, float grow) {
  const Vec3 half = box.size * kHalf + Vec3::one() * grow;
  if (std::min({half.x, half.y, half.z}) <= 0.0f) return std::nullopt;  // (shrunk to nothing)
  Span span;
  for (int axis = 0; axis < kAxes; ++axis) {
    const float o = (&from.x)[axis] - (&box.center.x)[axis];
    span = within_slab(span, o, (&way.x)[axis], (&half.x)[axis]);
  }
  if (span.near > span.far) return std::nullopt;
  return span.near;
}

std::optional<float> ball_hit(const Shape& ball, Vec3 from, Vec3 way, float grow) {
  const Vec3 o = from - ball.center;
  const float radius = ball.size.x + grow;
  if (radius <= 0.0f) return std::nullopt;  // (shrunk to nothing)
  const float b = dot(o, way);
  const float c = dot(o, o) - radius * radius;
  const float d = b * b - c;
  if (d < 0.0f || -b + std::sqrt(d) < 0.0f) return std::nullopt;
  return std::max(-b - std::sqrt(d), 0.0f);
}

std::optional<float> hit(const Shape& shape, Vec3 from, Vec3 way, float grow) {
  return shape.ball ? ball_hit(shape, from, way, grow) : box_hit(shape, from, way, grow);
}

// Whether any shape, grown by `grow` (shrunk, when it is less than 0), lies on the ray.
bool blocked(Vec3 from, Vec3 way, float grow, float reach = kFar) {
  const std::vector<Shape> all = shapes();
  return std::any_of(all.begin(), all.end(), [&](const Shape& shape) {
    const std::optional<float> at = hit(shape, from, way, grow);
    return at && *at < reach;
  });
}

// What the sun does at a point of the ground: lit, shadowed, or too near a shadow's edge to say.
enum class Truth { Lit, Shadowed, Unsure };

// Meters of ground a pixel spans at a point `from_eye` meters off, seen from kEye's height: what the
// patch read round the point reaches over, along the view.
float pixel_ground(float from_eye) {
  const float pixel = kFovDegrees * kDegree / static_cast<float>(kHeight);
  return from_eye * from_eye * pixel / kEye.y;
}

Truth truth_at(Vec3 point, float from_eye) {
  const float patch = pixel_ground(from_eye) * static_cast<float>(kPatch + 1);
  const float unsure = kUnsureMeters + kUnsurePerMeter * from_eye + patch;
  const bool surely = blocked(point, to_sun(), -unsure);
  const bool maybe = blocked(point, to_sun(), unsure);
  if (surely) return Truth::Shadowed;
  return maybe ? Truth::Unsure : Truth::Lit;
}

// A camera at `eye` looking along `forward`.
struct View {
  Vec3 eye;
  Vec3 forward;
};

// The way the camera looks: `yaw` degrees left of -Z (turning toward -X), `pitch` down.
Vec3 look_of(float yaw, float pitch) {
  const float y = yaw * kDegree;
  const float p = pitch * kDegree;
  return normalize(Vec3{-std::sin(y) * std::cos(p), -std::sin(p), -std::cos(y) * std::cos(p)});
}

// Where a point shows on the picture (0 to 1 across and down), when in front of the camera.
std::optional<std::array<float, 2>> shown_at(Vec3 point, const View& view) {
  const Vec3 right = normalize(cross(view.forward, Vec3::up()));
  const Vec3 up = cross(right, view.forward);
  const Vec3 from_eye = point - view.eye;
  const float ahead = dot(from_eye, view.forward);
  if (ahead <= 0.0f) return std::nullopt;
  const float spread = std::tan(kFovDegrees * kDegree * kHalf) * ahead;
  return std::array<float, 2>{(dot(from_eye, right) / (spread * kAspect) + 1.0f) * kHalf,
                              (1.0f - dot(from_eye, up) / spread) * kHalf};
}

bool well_inside(const std::array<float, 2>& at) {
  const float x = static_cast<float>(kEdgePixels) / static_cast<float>(kWidth);
  const float y = static_cast<float>(kEdgePixels) / static_cast<float>(kHeight);
  return at[0] > x && at[0] < 1.0f - x && at[1] > y && at[1] < 1.0f - y;
}

// Whether the camera sees a point of the ground: on the picture and not behind a shape.
bool seen(Vec3 point, const View& view) {
  const std::optional<std::array<float, 2>> at = shown_at(point, view);
  if (!at || !well_inside(*at)) return false;
  const Vec3 to_eye = view.eye - point;
  return !blocked(point, normalize(to_eye), kUnsureMeters, length(to_eye));
}

int luma(::Color c) { return c.r + c.g + c.b; }

int patch_at(const Picture& picture, const std::array<float, 2>& at) {
  int sum = 0;
  for (int dx = -kPatch; dx <= kPatch; ++dx) {
    for (int dy = -kPatch; dy <= kPatch; ++dy) {
      const float x = at[0] + static_cast<float>(dx) / static_cast<float>(kWidth);
      const float y = at[1] + static_cast<float>(dy) / static_cast<float>(kHeight);
      sum += luma(picture.at(x, y));
    }
  }
  return sum;
}

NodeDesc camera_node(const View& view) {
  NodeDesc camera = test::camera_at(view.eye);
  camera.camera->fov_y_radians = kFovDegrees * kDegree;
  camera.local.rotation = quat_look_rotation(view.forward, Vec3::up());
  return camera;
}

NodeDesc sun_node() {
  NodeDesc sun;
  sun.name = "Sun";
  sun.light = LightDesc{};
  sun.light->intensity = config::kDefaultSunIntensity / config::kSunStrengthScale;
  sun.local.rotation = quat_look_rotation(-to_sun(), Vec3::up());
  return sun;
}

// How a scene is set: how wide its sun is (degrees), how much the camera's occlusion (and its
// contact shadows) darkens, and what stands on the ground: the shapes or nothing, and the ground
// tilted (degrees about X, rising away from the camera, and about Z).
struct Setting {
  double sun_degrees = kSunDegrees;
  double occlusion = 0.0;
  bool shapes = true;
  float rise = 0.0f;
  float lean = 0.0f;
  bool temporal = false;  // edges smoothed with the frames before
};
// As a forest game sets it: a wide sun, and the camera's occlusion with its contact shadows on.
constexpr double kForestSun = 1.6;
constexpr double kForestOcclusion = 1.0;
Setting forest(Setting setting) {
  setting.sun_degrees = kForestSun;
  setting.occlusion = kForestOcclusion;
  return setting;
}

// The sun alone lights the scene, nothing else darkens it: a shadow is black, its edge grey.
NodeDesc environment_node(bool shadows, const Setting& setting) {
  NodeDesc node;
  node.name = "Environment";
  node.props = {{props::environment::kShadowCascades, static_cast<double>(kCascades)},
                {props::environment::kShadowDistance, static_cast<double>(kShadowDistance)},
                {props::environment::kShadowSoftness, setting.sun_degrees},
                {props::environment::kShadows, shadows ? 1.0 : 0.0},
                {props::environment::kAmbient, 0.0},
                {props::environment::kAmbientOcclusion, setting.occlusion},
                {props::environment::kBloom, 0.0},
                {props::environment::kFogDensity, 0.0},
                {props::environment::kAtmosphere, false}};
  node.props[props::environment::kAntialias] =
      std::string(setting.temporal ? props::environment::kTemporalAntialias : "");
  node.props[props::kEnvironment] = true;
  return node;
}

NodeDesc shape_node(const Shape& shape, int index) {
  NodeDesc node;
  node.name = "Shape" + std::to_string(index);
  node.mesh = shape.ball ? 2 : 1;
  node.local.position = shape.center;
  node.local.scale = shape.ball ? Vec3::one() * (shape.size.x * kTwo) : shape.size;  // (the meshes are a meter across)
  return node;
}

NodeDesc ground_node(const Setting& setting) {
  NodeDesc ground;
  ground.name = "Ground";
  ground.mesh = 0;
  ground.local.scale = Vec3::one() * kGroundScale;
  ground.local.rotation = quat_from_axis_angle(Vec3::right(), setting.rise * kDegree) *
                          quat_from_axis_angle(Vec3{0.0f, 0.0f, 1.0f}, setting.lean * kDegree);
  return ground;
}

SceneDesc scene_of(const View& view, bool shadows, const Setting& setting) {
  SceneDesc desc;
  desc.materials = {MaterialDesc{}};
  desc.meshes = {test::shape_mesh(PrimitiveShape::Plane, 0), test::shape_mesh(PrimitiveShape::Cube, 0),
                 test::shape_mesh(PrimitiveShape::Sphere, 0)};
  desc.nodes = {camera_node(view), ground_node(setting), sun_node(), environment_node(shadows, setting)};
  if (!setting.shapes) return desc;
  const std::vector<Shape> all = shapes();
  for (std::size_t i = 0; i < all.size(); ++i) desc.nodes.push_back(shape_node(all[i], static_cast<int>(i)));
  return desc;
}

// The share of the sun's light let through at points of the ground, as one view shows them.
class ShadowViews {
 public:
  explicit ShadowViews(const Setting& setting) : stage_(kWidth, kHeight), setting_(setting) {
    stage_.upload(scene_of({kEye, look_of(0.0f, 0.0f)}, true, setting_));
  }

  // The view drawn without the sun's shadows and with them (the second time each: the camera's
  // occlusion is read from the frame before).
  struct Pair {
    Picture lit;
    Picture shaded;
  };
  Pair draw(const View& view, const std::string& name) {
    const Scene lit = Scene::from_desc(scene_of(view, false, setting_));
    const Scene shaded = Scene::from_desc(scene_of(view, true, setting_));
    stage_.draw(lit, name + "_sun");
    Picture first = stage_.draw(lit, name + "_sun");
    stage_.draw(shaded, name);
    return {std::move(first), stage_.draw(shaded, name)};
  }

  // One frame of the view with the sun's shadows, as it comes after the frame before, whatever that was.
  Picture frame(const View& view, const std::string& name) {
    return stage_.draw(Scene::from_desc(scene_of(view, true, setting_)), name);
  }

  // The view with the sun's shadows as a camera held still there shows it.
  Picture still(const View& view, const std::string& name) {
    for (int i = 0; i < kSettleFrames; ++i) frame(view, name);
    return frame(view, name);
  }

  // The sun let through at `point` (0 to 1), or none where the view does not show it well.
  std::vector<std::optional<float>> through(const View& view, const std::vector<Vec3>& points,
                                            const std::string& name) {
    const Pair pair = draw(view, name);
    std::vector<std::optional<float>> out;
    out.reserve(points.size());
    for (const Vec3& point : points) out.push_back(through_at(pair.lit, pair.shaded, point, view));
    return out;
  }

 private:
  static std::optional<float> through_at(const Picture& lit, const Picture& shaded, Vec3 point, const View& view) {
    if (!seen(point, view)) return std::nullopt;
    const std::array<float, 2> at = *shown_at(point, view);
    const int full = patch_at(lit, at);
    if (full < kLeastLit * kPatchPixels) return std::nullopt;
    return static_cast<float>(patch_at(shaded, at)) / static_cast<float>(full);
  }

  RenderStage stage_;
  Setting setting_;
};

// How many pixels lit without the sun's shadows let through less than kLit of it with them.
std::size_t darkened(const ShadowViews::Pair& pair) {
  std::size_t count = 0;
  for (std::size_t i = 0; i < pair.lit.pixels.size(); ++i) {
    const int full = luma(pair.lit.pixels[i]);
    if (full >= kLeastLit && static_cast<float>(luma(pair.shaded.pixels[i])) < kLit * static_cast<float>(full)) ++count;
  }
  return count;
}

// Points of the ground on rays out from under the eye, at even steps, out to past the shadows' reach.
std::vector<Vec3> ground_points(float first_yaw, float last_yaw, int rays, float step) {
  std::vector<Vec3> points;
  for (int ray = 0; ray < rays; ++ray) {
    const float yaw = first_yaw + (last_yaw - first_yaw) * static_cast<float>(ray) / static_cast<float>(rays - 1);
    const Vec3 way = look_of(yaw, 0.0f);
    for (int i = 1; static_cast<float>(i) * step < kShadowDistance; ++i) {
      const float out = static_cast<float>(i) * step;
      points.push_back({way.x * out, 0.0f, way.z * out});
    }
  }
  return points;
}

// Points near the cascades' splits (as far out on the ground as each slice ends), on a few rays.
std::vector<Vec3> split_points() {
  const render_math::CascadeEnds ends = render_math::cascade_ends(kCascades, kSlicesFrom, kShadowDistance);
  std::vector<Vec3> points;
  for (const float yaw : {-25.0f, -8.0f, 8.0f, 25.0f}) {
    const Vec3 way = look_of(yaw, 0.0f);
    for (int i = 0; i + 1 < kCascades; ++i) points.push_back(way * ends[static_cast<std::size_t>(i)]);
  }
  for (Vec3& point : points) point.y = 0.0f;
  return points;
}

float distance_from_eye(Vec3 point) { return length(point - kEye); }

// How many of the sure points a view shows right, and how many it checks.
struct Score {
  std::size_t right = 0;
  std::size_t checked = 0;
};

// Whether the sun let through at a point (`through`) is what its truth says.
bool shows_truth(Truth truth, float through) { return truth == Truth::Shadowed ? through < kShadowed : through > kLit; }

void score(Score& total, const std::vector<Vec3>& points, const std::vector<std::optional<float>>& through) {
  for (std::size_t i = 0; i < points.size(); ++i) {
    const Truth truth = truth_at(points[i], distance_from_eye(points[i]));
    if (!through[i] || truth == Truth::Unsure) continue;
    ++total.checked;
    const bool right = shows_truth(truth, *through[i]);
    total.right += right ? 1 : 0;
    if (!right) MESSAGE("wrong at ", points[i].x, ", ", points[i].z, ": ", *through[i]);
  }
}

constexpr std::array<float, 12> kYaws{-60.0f, -50.0f, -40.0f, -30.0f, -20.0f, -10.0f,
                                      0.0f,   10.0f,  20.0f,  30.0f,  40.0f,  50.0f};
constexpr std::array<float, 3> kPitches{4.0f, 12.0f, 25.0f};  // degrees down

}  // namespace

TEST_CASE("the sun's shadows fall where the shapes put them, in every cascade and at their splits") {
  for (const Setting& setting : {Setting{}, forest(Setting{})}) {
    CAPTURE(setting.sun_degrees);
    ShadowViews views(setting);
    std::vector<Vec3> points = ground_points(-40.0f, 40.0f, 17, 1.5f);
    const std::vector<Vec3> splits = split_points();
    points.insert(points.end(), splits.begin(), splits.end());
    Score total;
    for (const float pitch : kPitches) {
      const View view{kEye, look_of(0.0f, pitch)};
      score(total, points, views.through(view, points, "shadow_truth_" + std::to_string(static_cast<int>(pitch))));
    }
    REQUIRE(total.checked >= kLeastPoints);
    CHECK(static_cast<float>(total.right) >= kLeastRight * static_cast<float>(total.checked));
  }
}

// The least and most sun each point let through over the views.
struct Spread {
  std::vector<float> least;
  std::vector<float> most;
};

// Steps aside the camera takes as it turns: across (to the left, none, to the right), and back.
constexpr float kStepAcross = 0.15f;  // meters
constexpr float kStepBack = 0.1f;
constexpr int kAcrossSteps = 3;
constexpr int kBackSteps = 2;

// The view at the `step`th of the turns, looking `yaw` degrees round, a little aside.
View turned_view(int step, float yaw) {
  const Vec3 aside{kStepAcross * static_cast<float>(step % kAcrossSteps - 1), 0.0f,
                   kStepBack * static_cast<float>(step % kBackSteps)};
  return {kEye + aside, look_of(yaw, kPitches[static_cast<std::size_t>(step) % kPitches.size()])};
}

void widen(Spread& spread, const std::vector<std::optional<float>>& through) {
  for (std::size_t i = 0; i < through.size(); ++i) {
    if (!through[i]) continue;
    spread.least[i] = std::min(spread.least[i], *through[i]);
    spread.most[i] = std::max(spread.most[i], *through[i]);
  }
}

Spread turned_through(const Setting& setting, const std::vector<Vec3>& points) {
  ShadowViews views(setting);
  Spread spread{std::vector<float>(points.size(), kFar), std::vector<float>(points.size(), -kFar)};
  int step = 0;
  for (const float yaw : kYaws) {
    const View view = turned_view(step, yaw);
    widen(spread, views.through(view, points, "shadow_turn_in_place_" + std::to_string(step++)));
  }
  return spread;
}

TEST_CASE("a point's shadow is the same whichever way the camera turns, and as it steps aside") {
  const std::vector<Vec3> points = ground_points(-90.0f, 90.0f, 25, 2.0f);
  for (const Setting& setting : {Setting{}, forest(Setting{})}) {
    CAPTURE(setting.sun_degrees);
    const Spread spread = turned_through(setting, points);
    std::size_t compared = 0;
    for (std::size_t i = 0; i < points.size(); ++i) {
      if (spread.most[i] < spread.least[i] || truth_at(points[i], distance_from_eye(points[i])) == Truth::Unsure)
        continue;
      ++compared;
      CAPTURE(points[i].x);
      CAPTURE(points[i].z);
      CHECK(spread.most[i] - spread.least[i] <= kSameShadow);
    }
    CHECK(compared >= kLeastPoints);
  }
}

// Ground with nothing on it, flat or tilted toward the sun or across it, near and far.
constexpr std::array<std::array<float, 2>, 5> kTilts{
    {{0.0f, 0.0f}, {12.0f, 0.0f}, {-6.0f, 0.0f}, {0.0f, 20.0f}, {6.0f, -18.0f}}};

// No pixel of the ground, which nothing shades, is darkened by the sun's shadows, whichever way the camera looks.
void check_no_band(const Setting& setting) {
  CAPTURE(setting.sun_degrees);
  CAPTURE(setting.rise);
  CAPTURE(setting.lean);
  ShadowViews views(setting);
  for (const float yaw : {-30.0f, 0.0f, 35.0f}) {
    const std::string name = "shadow_band_" + std::to_string(static_cast<int>(yaw));
    CHECK(darkened(views.draw({kEye, look_of(yaw, kPitches.front())}, name)) == 0);
  }
}

TEST_CASE("in full sun no band darkens the ground, flat or sloping, across the cascades' splits") {
  for (const std::array<float, 2>& tilt : kTilts) {
    const Setting setting{kSunDegrees, 0.0, false, tilt[0], tilt[1]};
    check_no_band(setting);
    check_no_band(forest(setting));
  }
}

// The mean of the sums of the channels of the pixels round where a sure point of the ground shows.
std::optional<int> shade_at(const Picture& picture, Vec3 point, const View& view) {
  if (!seen(point, view) || truth_at(point, distance_from_eye(point)) == Truth::Unsure) return std::nullopt;
  return patch_at(picture, *shown_at(point, view)) / (kPatchPixels);
}

// A frame of a turn: the view the frame before was seen from, and its own.
struct Turn {
  View before;
  View now;
};

// How far a point's shade may be from a still camera's: more where the turn has just brought it in.
int shade_tolerance(Vec3 point, const Turn& turn) {
  const std::optional<std::array<float, 2>> before = shown_at(point, turn.before);
  return before && well_inside(*before) ? kSameShade : kBorrowedShade;
}

// How many sure points of the ground a turning frame shows unlike a still camera there.
std::size_t unlike_still(ShadowViews& views, const Turn& turn, const Picture& turning, const std::vector<Vec3>& points,
                         std::size_t& compared) {
  const Picture held = views.still(turn.now, "shadow_turning_still");
  std::size_t unlike = 0;
  for (const Vec3& point : points) {
    const std::optional<int> moving = shade_at(turning, point, turn.now);
    const std::optional<int> resting = shade_at(held, point, turn.now);
    if (!moving || !resting) continue;
    ++compared;
    unlike += std::abs(*moving - *resting) > shade_tolerance(point, turn) ? 1 : 0;
  }
  return unlike;
}

// Turns the camera `step` degrees a frame, each frame checked against a camera held still there.
void check_turning(const Setting& setting, float step, const std::vector<Vec3>& points) {
  ShadowViews views(setting);
  std::size_t compared = 0;
  const float first = -static_cast<float>(kTurnFrames - 1) * step * kHalf;  // (the turn sweeps across the shapes)
  for (int frame = 0; frame < kTurnFrames; ++frame) {
    const float yaw = first + static_cast<float>(frame) * step;
    const Turn turn{{kEye, look_of(yaw - step, kPitches[1])}, {kEye, look_of(yaw, kPitches[1])}};
    views.still(turn.before, "shadow_turning_before");
    const Picture turning = views.frame(turn.now, "shadow_turning_" + std::to_string(frame));
    CAPTURE(frame);
    CHECK(unlike_still(views, turn, turning, points, compared) == 0);
  }
  CHECK(compared >= kLeastPoints);
}

TEST_CASE(
    "turning frame by frame, slowly or quickly, each frame's shadows are the ones a camera held still there shows") {
  const std::vector<Vec3> points = ground_points(-90.0f, 90.0f, 25, 2.0f);
  for (const bool temporal : {false, true}) {
    for (const float step : kTurnSteps) {
      CAPTURE(temporal);
      CAPTURE(step);
      Setting setting = forest(Setting{});
      setting.temporal = temporal;
      check_turning(setting, step, points);
    }
  }
}
