// The sound listener goes where the main camera is, every frame, until a game places it itself
// (Audio.listener) or says so (Audio.follow_camera = false).

#include <doctest/doctest.h>

#include <filesystem>
#include <memory>
#include <string>

#include "physics_game.hpp"
#include "storage/save_file.hpp"
#include "test_support.hpp"
#include "testing/recording_audio.hpp"

using namespace redgem;
using namespace redgem::test::physics_game;

namespace {

constexpr const char* kGame = R"({"title": "Ears"})";
constexpr float kFarAway = 1000.0f;  // meters along X
constexpr const char* kBeepAside = "$beep = Audio.play_at(:beep, Vector3.new(10, 0, 0), loop: true)";
constexpr const char* kCameraPastIt = "Scene.find('Camera').transform.position = Vector3.new(20, 0, 0)";
constexpr const char* kCameraBack = "Scene.find('Camera').transform.position = Vector3.new(0, 0, 0)";

// A camera far off: a cut to it is no move of the ears.
NodeDesc far_camera() {
  NodeDesc far;
  far.name = "Far";
  far.camera = CameraDesc{};
  far.local.position = {kFarAway, 0.0f, 0.0f};
  return far;
}

// A game whose sounds are kept, not played: the scene's camera at the origin, facing -Z, and one far
// off.
struct Listening {
  TempGame game{kGame};
  SceneDesc scene = scene_with({far_camera()});
  testing::RecordingAudio audio;
  std::unique_ptr<Engine> engine;

  Listening() {
    std::filesystem::create_directories(game.dir / config::kSoundsDirName);
    std::filesystem::copy_file(test::fixture("games/sandbox/sounds/beep.wav"),
                               game.dir / config::kSoundsDirName / "beep.wav");
    EngineOptions options;
    options.game_dir = game.dir;
    options.fixed_step = true;
    options.scene = &scene;
    options.audio = &audio;
    options.save_file = game.dir / "save.json";
    auto created = Engine::create(options);
    if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
    engine = std::move(std::get<std::unique_ptr<Engine>>(created));
    frames(*engine, 1);
    ruby(*engine, kBeepAside);
  }

  float pitch() {
    REQUIRE_FALSE(audio.voices().empty());
    return audio.voices().begin()->second.sound.pitch;
  }

  // Where the beep is heard: -1 all left, +1 all right.
  float pan() {
    REQUIRE_FALSE(audio.voices().empty());
    return audio.voices().begin()->second.mix.pan;
  }
};

}  // namespace

TEST_CASE("the listener follows the main camera, so a sound beside it moves across as it passes") {
  Listening game;
  frames(*game.engine, 1);
  CHECK(game.pan() > 0.0f);  // to the camera's right
  ruby(*game.engine, kCameraPastIt);
  frames(*game.engine, 1);
  CHECK(game.pan() < 0.0f);  // now to its left
  CHECK(ruby(*game.engine, "Audio.follow_camera") == "true");
}

TEST_CASE("a game that places the listener itself takes it over, until it gives it back") {
  Listening game;
  ruby(*game.engine, kCameraPastIt);
  ruby(*game.engine, "Audio.listener(Vector3.new(0, 0, 0), Vector3.new(0, 0, -1), Vector3.new(0, 1, 0))");
  frames(*game.engine, 1);
  CHECK(game.pan() > 0.0f);  // where the game put the ears, not where the camera is
  CHECK(ruby(*game.engine, "Audio.follow_camera") == "false");
  ruby(*game.engine, "Audio.follow_camera = true");
  frames(*game.engine, 1);
  CHECK(game.pan() < 0.0f);
  ruby(*game.engine, "Audio.follow_camera = false");
  ruby(*game.engine, kCameraBack);
  frames(*game.engine, 1);
  CHECK(game.pan() < 0.0f);  // left where the camera last took it
  CHECK(error_of(*game.engine, "Audio.follow_camera = 1").find("true or false") != std::string::npos);
}

TEST_CASE("the ears shake with the camera, without hearing the shake as a rush") {
  Listening game;
  frames(*game.engine, 1);
  CHECK(game.pan() > 0.0f);  // the beep is to the camera's right
  // The shake the renderer is given, past the beep: the ears go with it, so it is heard to the left.
  ruby(*game.engine, "Camera.__shake_by(Scene.find('Camera'), Vector3.new(20, 0, 0), Vector3.zero)");
  frames(*game.engine, 1);
  CHECK(game.pan() < 0.0f);
  CHECK(game.pitch() == doctest::Approx(kAsRecorded));  // the camera itself did not move: no Doppler
}

TEST_CASE("a cut to another camera moves the ears there at once, with no rush heard on the way") {
  Listening game;
  frames(*game.engine, 1);
  ruby(*game.engine, "Camera.main = Scene.find('Far')");
  frames(*game.engine, 1);
  CHECK(game.pan() < 0.0f);                             // heard from the far camera, off to its left
  CHECK(game.pitch() == doctest::Approx(kAsRecorded));  // and no Doppler shift from the cut
}

TEST_CASE("a new scene gives the ears back to its camera") {
  SaveFile save;
  EngineOptions options;
  options.game_dir = test::fixture("games/sandbox");
  options.save = &save;
  options.fixed_step = true;
  auto made = Engine::create(options);
  REQUIRE(std::holds_alternative<std::unique_ptr<Engine>>(made));
  Engine& engine = *std::get<std::unique_ptr<Engine>>(made);
  ruby(engine, "Audio.listener(Vector3.new(0, 0, 0), Vector3.new(0, 0, -1), Vector3.new(0, 1, 0))");
  CHECK(ruby(engine, "Audio.follow_camera") == "false");
  ruby(engine, "Game.load_scene('level2')");
  frames(engine, 1);
  CHECK(ruby(engine, "Audio.follow_camera") == "true");
}
