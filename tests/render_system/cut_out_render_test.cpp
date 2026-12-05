// System test: cut-out surfaces as the camera's opaque pass draws them, read back as pixels, with
// one sample a pixel and with several (their depth first, then their colors where that depth was
// drawn): a kept cut-out hides what is behind it, one cut away shows it, whichever the scene lists
// first, an opaque surface in front of a cut-out still hides it, and a cut-out lying on a wall
// shows the wall where it is cut away.
#include <doctest/doctest.h>

#include <cstddef>
#include <string>

#include "render_system/render_stage.hpp"

using namespace redgem;
using redgem::test::RenderStage;

namespace {

constexpr Vec3 kCameraAt{0.0f, 0.0f, 10.0f};
constexpr float kMiddle = 0.5f;
constexpr float kGlow = 1.0f;
constexpr Vec3 kCardSize{4.0f, 4.0f, 0.02f};  // meters: thin, facing the camera
constexpr float kNear = 2.0f;                 // meters along z
constexpr float kFar = 0.0f;
constexpr float kKept = 0.9f;     // alpha: above the cutoff, so drawn
constexpr float kCutAway = 0.2f;  // alpha: below it, so left out
constexpr float kCutoff = 0.5f;
constexpr double kOneSample = 0.0;  // msaa off
constexpr double kSamples = 4.0;
constexpr redgem::Color kGreen{0.0f, 1.0f, 0.0f, 1.0f};
constexpr redgem::Color kRed{1.0f, 0.0f, 0.0f, 1.0f};
constexpr std::size_t kLastCard = 2;  // of two_cards' nodes: after the camera and the first card

bool greener_than_red(::Color c) { return c.g > c.r; }
bool redder_than_green(::Color c) { return c.r > c.g; }

MaterialDesc cut_out(float alpha) {
  MaterialDesc material = test::glowing_material({kGreen.r, kGreen.g, kGreen.b, alpha}, kGlow);
  material.alpha_mode = AlphaMode::Mask;
  material.alpha_cutoff = kCutoff;
  return material;
}

MaterialDesc opaque(redgem::Color color) { return test::glowing_material(color, kGlow); }

NodeDesc card(const std::string& name, int mesh, float z) {
  NodeDesc node;
  node.name = name;
  node.mesh = mesh;
  node.local.position = {0.0f, 0.0f, z};
  node.local.scale = kCardSize;
  return node;
}

NodeDesc environment(double samples) {
  NodeDesc node;
  node.name = "Environment";
  node.props["environment"] = true;
  node.props["msaa"] = samples;
  return node;
}

// A camera, a near card and a far one, each of its own material; the near one listed first when
// `near_first`.
SceneDesc two_cards(const MaterialDesc& near, const MaterialDesc& far, bool near_first, double samples) {
  SceneDesc desc;
  desc.materials = {near, far};
  desc.meshes = {test::cube_mesh(0), test::cube_mesh(1)};
  const NodeDesc near_card = card("Near", 0, kNear);
  const NodeDesc far_card = card("Far", 1, kFar);
  desc.nodes = {test::camera_at(kCameraAt), near_first ? near_card : far_card, near_first ? far_card : near_card,
                environment(samples)};
  return desc;
}

::Color middle_of(const SceneDesc& desc, const std::string& name) {
  RenderStage stage;
  stage.upload(desc);
  return stage.draw(Scene::from_desc(desc), name).at(kMiddle, kMiddle);
}

std::string named(const char* what, bool near_first, double samples) {
  return std::string("cut_out_") + what + (near_first ? "_near_first_" : "_far_first_") +
         std::to_string(static_cast<int>(samples));
}

}  // namespace

TEST_CASE("a kept cut-out hides what is behind it, one cut away shows it, with one sample a pixel or several") {
  for (const double samples : {kOneSample, kSamples}) {
    for (const bool near_first : {true, false}) {
      CAPTURE(samples);
      CAPTURE(near_first);
      const ::Color kept =
          middle_of(two_cards(cut_out(kKept), opaque(kRed), near_first, samples), named("kept", near_first, samples));
      CHECK(greener_than_red(kept));
      const ::Color cut = middle_of(two_cards(cut_out(kCutAway), opaque(kRed), near_first, samples),
                                    named("cut_away", near_first, samples));
      CHECK(redder_than_green(cut));
    }
  }
}

TEST_CASE("an opaque surface in front of a cut-out hides it, whichever is listed first") {
  for (const double samples : {kOneSample, kSamples}) {
    for (const bool near_first : {true, false}) {
      CAPTURE(samples);
      CAPTURE(near_first);
      const ::Color seen = middle_of(two_cards(opaque(kRed), cut_out(kKept), near_first, samples),
                                     named("behind_opaque", near_first, samples));
      CHECK(redder_than_green(seen));
    }
  }
}

TEST_CASE("a cut-out lying on a wall, in the same plane, shows the wall where it is cut away") {
  for (const double samples : {kOneSample, kSamples}) {
    CAPTURE(samples);
    SceneDesc desc = two_cards(cut_out(kCutAway), opaque(kRed), false, samples);  // the wall drawn first
    desc.nodes[kLastCard].local.position.z = kFar;
    CHECK(redder_than_green(middle_of(desc, named("on_a_wall", false, samples))));
  }
}
