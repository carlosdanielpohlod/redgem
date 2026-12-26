// Switching cameras in a headless game: Camera.main = and Camera.cut_to, at once, through black,
// dissolving and wiping, back again, while paused, and what a new scene starts with.

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include "app/presenter.hpp"
#include "physics_game.hpp"
#include "storage/save_file.hpp"
#include "test_support.hpp"

using namespace redgem;
using namespace redgem::test::physics_game;

namespace {

constexpr const char* kGame = R"({"title": "Camera switch"})";
constexpr SurfaceSize kScreen{800, 600};
constexpr int kBeforeHalfway = 29;  // frames of a one-second fade before it is half done
constexpr int kAfterHalfway = 33;   // and a few after
constexpr int kQuarterWay = 15;     // a quarter of a one-second fade
constexpr int kPastTheEnd = 64;     // a one-second fade, and a few frames more
constexpr int kFewFrames = 4;
constexpr float kChannelTop = 255.0f;  // a color channel at its brightest, in a byte
constexpr const char* kSecurityPlace = "Vector3.new(10, 4, 0)";

// The scene's own camera first (the main one), then a security camera, and a hero.
SceneDesc two_camera_scene() {
  NodeDesc security;
  security.name = "Security";
  security.camera = CameraDesc{};
  security.local.position = {10.0f, 4.0f, 0.0f};
  NodeDesc hero;
  hero.name = "Hero";
  return scene_with({security, hero});
}

std::unique_ptr<Engine> game_on(const TempGame& game, const SceneDesc& scene, Presenter& presenter) {
  EngineOptions options;
  options.game_dir = game.dir;
  options.fixed_step = true;
  options.scene = &scene;
  options.presenter = &presenter;
  options.save_file = game.dir / "save.json";
  auto created = Engine::create(options);
  if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  auto engine = std::move(std::get<std::unique_ptr<Engine>>(created));
  // A unit of the interface is a pixel here, whatever the screen: these tests are about the camera
  // (tests/integration/ui_scale_test.cpp is about the interface's units).
  engine->script_context().ui_reference = UiReference{};
  return engine;
}

// A screen that keeps what the UI drew over the last frame.
class HudPresenter final : public Presenter {
 public:
  SurfaceSize surface_size() const override { return kScreen; }
  int text_width(const std::string& text, int) const override { return static_cast<int>(text.size()); }
  void capture_cursor(bool) override {}
  void present(const FrameView& view) override { seen = view.hud; }
  bool open() const override { return true; }
  float frame_seconds() const override { return config::kDefaultFixedDeltaSeconds; }
  std::vector<HudItem> seen;
};

bool says(Engine& engine, const std::string& code) { return ruby(engine, code) == "true"; }

// Whether the game is seen through the object of that name.
bool seen_through(Engine& engine, const std::string& name) {
  return says(engine, "Camera.main == Scene.find('" + name + "')");
}

}  // namespace

TEST_CASE("Camera.main = makes another camera the one the game is seen through, and back") {
  TempGame game(kGame);
  NullPresenter screen(kScreen);
  auto engine = game_on(game, two_camera_scene(), screen);
  REQUIRE(seen_through(*engine, "Camera"));

  ruby(*engine, "Camera.main = Scene.find('Security')");
  frames(*engine, 1);
  CHECK(seen_through(*engine, "Security"));
  // What the natives see from is that camera: a ray through the screen leaves from it.
  CHECK(says(*engine, std::string("Camera.screen_ray(400, 300)[0].approx?(") + kSecurityPlace + ", 1e-4)"));

  ruby(*engine, "Camera.main = Scene.find('Camera')");
  frames(*engine, 1);
  CHECK(seen_through(*engine, "Camera"));
  ruby(*engine, "Camera.main = Scene.find('Security'); Camera.main = nil");  // nil: the scene's first
  CHECK(seen_through(*engine, "Camera"));
  CHECK(engine->scripts().error_count() == 0);
}

TEST_CASE("Camera.main = refuses what the game cannot be seen through") {
  TempGame game(kGame);
  NullPresenter screen(kScreen);
  auto engine = game_on(game, two_camera_scene(), screen);
  CHECK(error_of(*engine, "Camera.main = Scene.find('Hero')").find("holds no camera") != std::string::npos);
  CHECK(error_of(*engine, "Camera.main = 7").find("expects a GameObject") != std::string::npos);
  CHECK(error_of(*engine, "Camera.cut_to(Scene.find('Hero'), fade: 1)").find("holds no camera") != std::string::npos);
  CHECK(error_of(*engine, "Camera.cut_to(Scene.find('Security'), fade: -1)").find("fade") != std::string::npos);
  CHECK(seen_through(*engine, "Camera"));
}

TEST_CASE("a chosen camera that is destroyed hands the game back to the scene's first camera") {
  TempGame game(kGame);
  NullPresenter screen(kScreen);
  auto engine = game_on(game, two_camera_scene(), screen);
  ruby(*engine, "Camera.main = Scene.find('Security')");
  ruby(*engine, "Scene.find('Security').destroy");
  frames(*engine, 1);
  CHECK(seen_through(*engine, "Camera"));
}

TEST_CASE("Camera.cut_to without a fade cuts at once") {
  TempGame game(kGame);
  NullPresenter screen(kScreen);
  auto engine = game_on(game, two_camera_scene(), screen);
  CHECK(says(*engine, "Camera.cut_to(Scene.find('Security')) == Scene.find('Security')"));
  CHECK(seen_through(*engine, "Security"));
  CHECK(says(*engine, "!Camera.cutting?"));
}

TEST_CASE("a cut with a fade goes to black, cuts at its darkest, comes back, and cuts back") {
  TempGame game(kGame);
  NullPresenter screen(kScreen);
  auto engine = game_on(game, two_camera_scene(), screen);
  ruby(*engine, "$cut = Camera.cut_to(Scene.find('Security'), fade: 1.0).get_component(Camera::Cut)");
  CHECK(says(*engine, "Camera.cutting?"));

  frames(*engine, kQuarterWay);
  CHECK(seen_through(*engine, "Camera"));
  CHECK(says(*engine, "$cut.darkness.between?(0.4, 0.6)"));
  frames(*engine, kBeforeHalfway - kQuarterWay);
  CHECK(seen_through(*engine, "Camera"));
  frames(*engine, kAfterHalfway - kBeforeHalfway);
  CHECK(seen_through(*engine, "Security"));
  CHECK(says(*engine, "$cut.darkness > 0.8"));
  CHECK(says(*engine, "Camera.cutting?"));

  frames(*engine, kPastTheEnd - kAfterHalfway);
  CHECK(says(*engine, "!Camera.cutting? && $cut.darkness < 0.01"));
  CHECK(seen_through(*engine, "Security"));

  ruby(*engine, "Camera.cut_to(Scene.find('Camera'), fade: 1.0)");  // and back again
  frames(*engine, kPastTheEnd);
  CHECK(seen_through(*engine, "Camera"));
  CHECK(says(*engine, "!Camera.cutting?"));
  CHECK(engine->scripts().error_count() == 0);
}

TEST_CASE("a cut plays while the game is paused") {
  TempGame game(kGame);
  NullPresenter screen(kScreen);
  auto engine = game_on(game, two_camera_scene(), screen);
  ruby(*engine, "Time.scale = 0; Camera.cut_to(Scene.find('Security'), fade: 0.5)");
  frames(*engine, kOneSecond);
  CHECK(seen_through(*engine, "Security"));
  CHECK(says(*engine, "!Camera.cutting?"));
}

TEST_CASE("the newest cut wins, and Camera.main = stops a cut at once") {
  TempGame game(kGame);
  NullPresenter screen(kScreen);
  auto engine = game_on(game, two_camera_scene(), screen);
  ruby(*engine, "$first = Camera.cut_to(Scene.find('Security'), fade: 1.0).get_component(Camera::Cut)");
  frames(*engine, kFewFrames);
  ruby(*engine, "$dark = $first.darkness; Camera.cut_to(Scene.find('Camera'), fade: 1.0)");  // already seen through
  // The newer cut darkens on from where the older one had the picture: no flash of light.
  CHECK(says(*engine, "$dark > 0 && Camera.__cut.darkness == $dark"));
  frames(*engine, 1);
  CHECK(says(*engine, "Camera.__cut.darkness > $dark"));
  frames(*engine, kPastTheEnd);
  CHECK(seen_through(*engine, "Camera"));  // the older cut never switched
  CHECK(says(*engine, "!$first.playing?"));

  ruby(*engine, "Camera.cut_to(Scene.find('Security'), fade: 1.0)");
  frames(*engine, kFewFrames);
  error_of(*engine, "Camera.main = Scene.find('Hero')");  // refused: the cut plays on
  CHECK(says(*engine, "Camera.cutting?"));
  ruby(*engine, "Camera.main = Scene.find('Camera')");
  CHECK(says(*engine, "!Camera.cutting?"));
  frames(*engine, kPastTheEnd);
  CHECK(seen_through(*engine, "Camera"));
}

TEST_CASE("a scene loaded anew is seen through its own first camera, and no cut carries over") {
  SaveFile save;
  EngineOptions options;
  options.game_dir = test::fixture("games/sandbox");
  options.save = &save;
  options.fixed_step = true;
  auto made = Engine::create(options);
  REQUIRE(std::holds_alternative<std::unique_ptr<Engine>>(made));
  Engine& engine = *std::get<std::unique_ptr<Engine>>(made);
  ruby(engine, "$copy = Scene.spawn(Camera.main, physics: false); Camera.main = $copy");
  ruby(engine, "Camera.cut_to($copy, fade: 5)");
  frames(engine, 1);
  REQUIRE(says(engine, "Camera.main == $copy && Camera.cutting?"));
  ruby(engine, "Game.load_scene('level2')");
  frames(engine, 1);
  CHECK(says(engine, "!$copy.alive? && Camera.main.alive?"));
  CHECK(says(engine, "!Camera.cutting?"));
}

TEST_CASE("the black of a cut goes under all the UI of the frame") {
  constexpr int kMarkSize = 5;
  TempGame game(kGame);
  HudPresenter screen;
  auto engine = game_on(game, two_camera_scene(), screen);
  // A HUD that updates before the cut, so it draws first.
  ruby(*engine, "class Mark < Behaviour; def update(_dt) = UI.rect(x: 1, y: 1, width: 5, height: 5); end");
  ruby(*engine, "Scene.find('Hero').add_component(Mark)");
  frames(*engine, 1);
  ruby(*engine, "Camera.cut_to(Scene.find('Security'), fade: 1.0)");
  frames(*engine, kBeforeHalfway);
  REQUIRE(screen.seen.size() >= 2);
  const HudItem& cover = screen.seen.front();
  CHECK(cover.kind == HudItem::Kind::Rect);
  CHECK(cover.width == kScreen.width);
  CHECK(cover.height == kScreen.height);
  CHECK(cover.color.r == 0.0f);
  CHECK(cover.color.a > 0.8f);
  CHECK(screen.seen.back().width == kMarkSize);
}

// The items of a kind in what the UI drew over the last frame.
std::size_t count_of(const std::vector<HudItem>& hud, HudItem::Kind kind) {
  return static_cast<std::size_t>(
      std::count_if(hud.begin(), hud.end(), [kind](const HudItem& item) { return item.kind == kind; }));
}

TEST_CASE("a dissolve keeps the old view, sees through the new camera from the next frame, and fades it out") {
  constexpr float kNearlyWhole = 0.95f;
  constexpr float kQuarterGoneLow = 0.65f;
  constexpr float kQuarterGoneHigh = 0.85f;
  TempGame game(kGame);
  HudPresenter screen;
  auto engine = game_on(game, two_camera_scene(), screen);
  ruby(*engine, "Camera.cut_to(Scene.find('Security'), dissolve: 1.0)");
  CHECK(says(*engine, "Camera.cutting? && Camera.__darkness == 0.0"));
  frames(*engine, 1);  // the frame that keeps the old view: still drawn through it
  CHECK(seen_through(*engine, "Camera"));
  REQUIRE(screen.seen.size() >= 2);
  CHECK(screen.seen[0].kind == HudItem::Kind::Hold);
  CHECK(screen.seen[1].kind == HudItem::Kind::Held);
  CHECK(screen.seen[1].width == kScreen.width);
  CHECK(screen.seen[1].color.a == 1.0f);

  frames(*engine, 1);
  CHECK(seen_through(*engine, "Security"));
  REQUIRE_FALSE(screen.seen.empty());
  CHECK(count_of(screen.seen, HudItem::Kind::Hold) == 0);
  CHECK(screen.seen.front().kind == HudItem::Kind::Held);
  CHECK(screen.seen.front().color.a > kNearlyWhole);
  frames(*engine, kQuarterWay);
  CHECK(screen.seen.front().color.a > kQuarterGoneLow);
  CHECK(screen.seen.front().color.a < kQuarterGoneHigh);

  frames(*engine, kPastTheEnd);
  CHECK(says(*engine, "!Camera.cutting?"));
  CHECK(count_of(screen.seen, HudItem::Kind::Held) == 0);
  CHECK(seen_through(*engine, "Security"));
  CHECK(engine->scripts().error_count() == 0);
}

TEST_CASE("a dissolve plays while paused, and a cut through black or Camera.main = stops it") {
  TempGame game(kGame);
  NullPresenter screen(kScreen);
  auto engine = game_on(game, two_camera_scene(), screen);
  ruby(*engine, "Time.scale = 0; Camera.cut_to(Scene.find('Security'), dissolve: 0.5)");
  frames(*engine, kOneSecond);
  CHECK(seen_through(*engine, "Security"));
  CHECK(says(*engine, "!Camera.cutting?"));

  ruby(*engine, "$dissolve = Camera.cut_to(Scene.find('Camera'), dissolve: 1.0).get_component(Camera::Dissolve)");
  frames(*engine, kFewFrames);
  ruby(*engine, "Camera.cut_to(Scene.find('Security'), fade: 1.0)");  // from no darkness at all
  CHECK(says(*engine, "!$dissolve.playing? && Camera.__darkness == 0.0"));
  frames(*engine, kPastTheEnd);
  CHECK(seen_through(*engine, "Security"));

  ruby(*engine, "Camera.cut_to(Scene.find('Camera'), dissolve: 1.0)");
  frames(*engine, kFewFrames);
  ruby(*engine, "Camera.main = Scene.find('Security')");
  CHECK(says(*engine, "!Camera.cutting?"));
  frames(*engine, kFewFrames);
  CHECK(seen_through(*engine, "Security"));
  CHECK(engine->scripts().error_count() == 0);
}

TEST_CASE("a dissolve started during a fade keeps the picture as dark as the fade had it") {
  TempGame game(kGame);
  HudPresenter screen;
  auto engine = game_on(game, two_camera_scene(), screen);
  ruby(*engine, "Camera.cut_to(Scene.find('Security'), fade: 1.0)");
  frames(*engine, kQuarterWay);
  ruby(*engine, "$dark = Camera.__darkness; Camera.cut_to(Scene.find('Camera'), dissolve: 1.0)");
  frames(*engine, 1);  // the frame that keeps the picture: the black drawn before the hold
  REQUIRE(screen.seen.size() >= 3);
  CHECK(screen.seen[0].kind == HudItem::Kind::Rect);
  CHECK(screen.seen[0].color.a > 0.0f);
  CHECK(says(*engine, "($dark * 255).round == " + std::to_string(std::lround(screen.seen[0].color.a * kChannelTop))));
  CHECK(screen.seen[1].kind == HudItem::Kind::Hold);
  CHECK(screen.seen[2].kind == HudItem::Kind::Held);
  frames(*engine, 1);
  CHECK(count_of(screen.seen, HudItem::Kind::Rect) == 0);  // the darkness is in the kept picture now
  CHECK(says(*engine, "Camera.__darkness == 0.0"));
  CHECK(engine->scripts().error_count() == 0);
}

TEST_CASE("a dissolve started during a dissolve keeps the old view as faded as it was") {
  TempGame game(kGame);
  HudPresenter screen;
  auto engine = game_on(game, two_camera_scene(), screen);
  ruby(*engine, "Camera.cut_to(Scene.find('Security'), dissolve: 1.0)");
  frames(*engine, kQuarterWay);
  const long long first = screen.seen.front().kept_frame;
  ruby(*engine, "$held = Camera.__held; Camera.cut_to(Scene.find('Camera'), dissolve: 1.0)");
  CHECK(says(*engine, "$held.alpha.between?(1, 254) && $held.frame == " + std::to_string(first)));
  frames(*engine, 1);
  REQUIRE(screen.seen.size() >= 3);
  CHECK(screen.seen[0].kind == HudItem::Kind::Held);  // the old view, drawn before the new hold
  CHECK(screen.seen[0].kept_frame == first);
  CHECK(says(*engine, "$held.alpha == " + std::to_string(std::lround(screen.seen[0].color.a * kChannelTop))));
  CHECK(screen.seen[1].kind == HudItem::Kind::Hold);
  CHECK(screen.seen[1].kept_frame > first);
  CHECK(screen.seen[2].kept_frame == screen.seen[1].kept_frame);
  CHECK(engine->scripts().error_count() == 0);
}

TEST_CASE("a fade started during a dissolve fades the held view out under the black by its darkest") {
  TempGame game(kGame);
  HudPresenter screen;
  auto engine = game_on(game, two_camera_scene(), screen);
  ruby(*engine, "Camera.cut_to(Scene.find('Security'), dissolve: 1.0)");
  frames(*engine, kQuarterWay);
  const long long kept = screen.seen.front().kept_frame;
  const float alpha = screen.seen.front().color.a;
  ruby(*engine, "Camera.cut_to(Scene.find('Camera'), fade: 1.0)");
  frames(*engine, 1);
  REQUIRE(screen.seen.size() >= 2);
  CHECK(screen.seen[0].kind == HudItem::Kind::Held);  // under the black
  CHECK(screen.seen[0].kept_frame == kept);
  CHECK(screen.seen[0].color.a > 0.0f);
  CHECK(screen.seen[0].color.a <= alpha);
  CHECK(screen.seen[1].kind == HudItem::Kind::Rect);
  frames(*engine, kAfterHalfway);
  CHECK(count_of(screen.seen, HudItem::Kind::Held) == 0);
  CHECK(seen_through(*engine, "Camera"));
  CHECK(engine->scripts().error_count() == 0);
}

TEST_CASE("a cut takes a fade, a dissolve or a wipe, not more than one, and none below none") {
  TempGame game(kGame);
  NullPresenter screen(kScreen);
  auto engine = game_on(game, two_camera_scene(), screen);
  CHECK(error_of(*engine, "Camera.cut_to(Scene.find('Security'), fade: 1, dissolve: 1)").find("not more than one") !=
        std::string::npos);
  CHECK(error_of(*engine, "Camera.cut_to(Scene.find('Security'), dissolve: 1, wipe: 1)").find("not more than one") !=
        std::string::npos);
  CHECK(error_of(*engine, "Camera.cut_to(Scene.find('Security'), fade: 1, wipe: 1)").find("not more than one") !=
        std::string::npos);
  CHECK(error_of(*engine, "Camera.cut_to(Scene.find('Security'), dissolve: -1)").find("dissolve") != std::string::npos);
  CHECK(error_of(*engine, "Camera.cut_to(Scene.find('Security'), wipe: -1)").find("wipe") != std::string::npos);
  CHECK(error_of(*engine, "Camera.cut_to(Scene.find('Hero'), dissolve: 1)").find("holds no camera") !=
        std::string::npos);
  CHECK(error_of(*engine, "Camera.cut_to(Scene.find('Hero'), wipe: 1)").find("holds no camera") != std::string::npos);
  CHECK(seen_through(*engine, "Camera"));
}

TEST_CASE("a wipe keeps the old view, sees through the new camera from the next frame, and takes it away") {
  constexpr float kBarelyWiped = 0.1f;  // a frame or two into a one-second wipe
  constexpr float kQuarterLow = 0.15f;  // a quarter of the way through it, and then some
  constexpr float kQuarterHigh = 0.4f;
  TempGame game(kGame);
  HudPresenter screen;
  auto engine = game_on(game, two_camera_scene(), screen);
  ruby(*engine, "Camera.cut_to(Scene.find('Security'), wipe: 1.0)");
  CHECK(says(*engine, "Camera.cutting? && Camera.__darkness == 0.0"));
  frames(*engine, 1);  // the frame that keeps the old view: still drawn through it, whole
  CHECK(seen_through(*engine, "Camera"));
  REQUIRE(screen.seen.size() >= 2);
  CHECK(screen.seen[0].kind == HudItem::Kind::Hold);
  CHECK(screen.seen[1].kind == HudItem::Kind::Held);
  CHECK(screen.seen[1].width == kScreen.width);
  CHECK(screen.seen[1].color.a == 1.0f);
  CHECK(screen.seen[1].wiped == 0.0f);

  frames(*engine, 1);
  CHECK(seen_through(*engine, "Security"));
  REQUIRE_FALSE(screen.seen.empty());
  CHECK(count_of(screen.seen, HudItem::Kind::Hold) == 0);
  CHECK(screen.seen.front().kind == HudItem::Kind::Held);
  CHECK(screen.seen.front().color.a == 1.0f);  // taken away, not faded
  CHECK(screen.seen.front().wiped > 0.0f);
  CHECK(screen.seen.front().wiped < kBarelyWiped);
  frames(*engine, kQuarterWay);
  CHECK(screen.seen.front().color.a == 1.0f);
  CHECK(screen.seen.front().wiped > kQuarterLow);
  CHECK(screen.seen.front().wiped < kQuarterHigh);

  frames(*engine, kPastTheEnd);
  CHECK(says(*engine, "!Camera.cutting?"));
  CHECK(count_of(screen.seen, HudItem::Kind::Held) == 0);
  CHECK(seen_through(*engine, "Security"));
  CHECK(engine->scripts().error_count() == 0);
}

TEST_CASE("a wipe plays while paused, and Camera.main = stops it") {
  TempGame game(kGame);
  NullPresenter screen(kScreen);
  auto engine = game_on(game, two_camera_scene(), screen);
  ruby(*engine, "Time.scale = 0; Camera.cut_to(Scene.find('Security'), wipe: 0.5)");
  frames(*engine, kOneSecond);
  CHECK(seen_through(*engine, "Security"));
  CHECK(says(*engine, "!Camera.cutting?"));

  ruby(*engine, "$wipe = Camera.cut_to(Scene.find('Camera'), wipe: 1.0).get_component(Camera::Wipe)");
  frames(*engine, kFewFrames);
  ruby(*engine, "Camera.main = Scene.find('Security')");
  CHECK(says(*engine, "!Camera.cutting? && !$wipe.playing?"));
  frames(*engine, kFewFrames);
  CHECK(seen_through(*engine, "Security"));
  CHECK(engine->scripts().error_count() == 0);
}

TEST_CASE("a cut started during a wipe goes on from the picture as wiped as it was") {
  TempGame game(kGame);
  HudPresenter screen;
  auto engine = game_on(game, two_camera_scene(), screen);
  ruby(*engine, "Camera.cut_to(Scene.find('Security'), wipe: 1.0)");
  frames(*engine, kQuarterWay);
  const long long kept = screen.seen.front().kept_frame;
  const float wiped = screen.seen.front().wiped;
  REQUIRE(wiped > 0.0f);
  ruby(*engine, "$held = Camera.__held; Camera.cut_to(Scene.find('Camera'), fade: 1.0)");
  CHECK(says(*engine, "$held.alpha == 255 && $held.frame == " + std::to_string(kept)));
  CHECK(says(*engine, "($held.wiped - " + std::to_string(wiped) + ").abs < 0.001"));
  frames(*engine, 1);
  REQUIRE(screen.seen.size() >= 2);
  CHECK(screen.seen[0].kind == HudItem::Kind::Held);  // under the black, still wiped: no jump back
  CHECK(screen.seen[0].kept_frame == kept);
  CHECK(screen.seen[0].wiped == wiped);
  CHECK(screen.seen[1].kind == HudItem::Kind::Rect);
  frames(*engine, kAfterHalfway);
  CHECK(count_of(screen.seen, HudItem::Kind::Held) == 0);
  CHECK(seen_through(*engine, "Camera"));
  CHECK(engine->scripts().error_count() == 0);
}

TEST_CASE("a dissolve to a camera a wipe cut to before dissolves, and a wipe after it wipes") {
  TempGame game(kGame);
  HudPresenter screen;
  auto engine = game_on(game, two_camera_scene(), screen);
  ruby(*engine, "Camera.cut_to(Scene.find('Security'), wipe: 0.5)");
  frames(*engine, kOneSecond);
  REQUIRE(says(*engine, "!Camera.cutting?"));
  ruby(*engine, "Camera.cut_to(Scene.find('Camera'), wipe: 0.5)");
  frames(*engine, kOneSecond);
  REQUIRE(says(*engine, "!Camera.cutting?"));

  // Security carries the Wipe from the first cut: a dissolve to it must not wipe again.
  ruby(*engine, "Camera.cut_to(Scene.find('Security'), dissolve: 1.0)");
  frames(*engine, kQuarterWay);
  REQUIRE_FALSE(screen.seen.empty());
  CHECK(screen.seen.front().kind == HudItem::Kind::Held);
  CHECK(screen.seen.front().wiped == 0.0f);
  CHECK(screen.seen.front().color.a < 1.0f);
  frames(*engine, kPastTheEnd);
  CHECK(seen_through(*engine, "Security"));

  ruby(*engine, "Camera.cut_to(Scene.find('Camera'), dissolve: 0.5)");
  frames(*engine, kOneSecond);
  ruby(*engine, "Camera.cut_to(Scene.find('Security'), wipe: 1.0)");
  frames(*engine, kQuarterWay);
  REQUIRE_FALSE(screen.seen.empty());
  CHECK(screen.seen.front().kind == HudItem::Kind::Held);
  CHECK(screen.seen.front().color.a == 1.0f);
  CHECK(screen.seen.front().wiped > 0.0f);
  CHECK(engine->scripts().error_count() == 0);
}

TEST_CASE("a wipe started during a fade keeps the picture as dark as the fade had it") {
  TempGame game(kGame);
  HudPresenter screen;
  auto engine = game_on(game, two_camera_scene(), screen);
  ruby(*engine, "Camera.cut_to(Scene.find('Security'), fade: 1.0)");
  frames(*engine, kQuarterWay);
  ruby(*engine, "$dark = Camera.__darkness; Camera.cut_to(Scene.find('Camera'), wipe: 1.0)");
  frames(*engine, 1);  // the frame that keeps the picture: the black drawn before the hold
  REQUIRE(screen.seen.size() >= 3);
  CHECK(screen.seen[0].kind == HudItem::Kind::Rect);
  CHECK(screen.seen[0].color.a > 0.0f);
  CHECK(says(*engine, "($dark * 255).round == " + std::to_string(std::lround(screen.seen[0].color.a * kChannelTop))));
  CHECK(screen.seen[1].kind == HudItem::Kind::Hold);
  CHECK(screen.seen[2].kind == HudItem::Kind::Held);
  CHECK(screen.seen[2].wiped == 0.0f);
  frames(*engine, kQuarterWay);
  CHECK(count_of(screen.seen, HudItem::Kind::Rect) == 0);  // the darkness is in the kept picture now
  CHECK(screen.seen.front().wiped > 0.0f);
  CHECK(says(*engine, "Camera.__darkness == 0.0"));
  CHECK(engine->scripts().error_count() == 0);
}

TEST_CASE("the helpers move the camera the game is seen through, and wait on the one it left") {
  TempGame game(kGame);
  NullPresenter screen(kScreen);
  auto engine = game_on(game, two_camera_scene(), screen);
  ruby(*engine, "Camera.follow(Scene.find('Hero'), offset: Vector3.new(0, 3, 6), smoothing: 0)");
  frames(*engine, 1);
  ruby(*engine, "$left = Scene.find('Camera').transform.position; Camera.main = Scene.find('Security')");
  frames(*engine, 1);
  CHECK(says(*engine, "!Camera.following?"));
  ruby(*engine, "Camera.follow(Scene.find('Hero'), offset: Vector3.new(0, 5, 5), smoothing: 0)");
  ruby(*engine, "Scene.find('Hero').transform.position = Vector3.new(2, 0, 0)");
  frames(*engine, kFewFrames);
  CHECK(says(*engine, "Scene.find('Security').transform.position.approx?(Vector3.new(2, 5, 5), 0.001)"));
  CHECK(says(*engine, "Scene.find('Camera').transform.position == $left"));

  ruby(*engine, "Camera.main = Scene.find('Camera')");  // back: it takes up its follow again
  frames(*engine, kFewFrames);
  CHECK(says(*engine, "Camera.following?"));
  CHECK(says(*engine, "Scene.find('Camera').transform.position.approx?(Vector3.new(2, 3, 6), 0.001)"));
  CHECK(says(*engine, "Scene.find('Security').transform.position.approx?(Vector3.new(2, 5, 5), 0.001)"));
  CHECK(engine->scripts().error_count() == 0);
}
