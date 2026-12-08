// What the engine keeps of its scene's pictures once the graphics card has them: their files'
// bytes go, the pictures it does not hold yet stay, and assets added later join the scene where it
// is instead of sending it all again.
#include <doctest/doctest.h>

#include <filesystem>
#include <string>
#include <vector>

#include "app/engine.hpp"
#include "core/config.hpp"
#include "editor/document/scene_document.hpp"
#include "scene/props.hpp"
#include "temp_dirs.hpp"
#include "test_support.hpp"

using namespace redgem;

namespace {

constexpr std::size_t kPictures = 3;
constexpr std::size_t kPicturesOnCard = 2;
constexpr std::size_t kPictureBytes = 64;
constexpr int kSurfaceSide = 64;
constexpr float kFrameSeconds = 0.25f;
constexpr const char* kExtension = ".png";
constexpr std::uint8_t kFiller = 7;

// Holds the first `on_card` pictures of whatever scene it is shown, and remembers each frame's
// scene generation and meshes.
class CardPresenter final : public Presenter {
 public:
  SurfaceSize surface_size() const override { return {kSurfaceSide, kSurfaceSide}; }
  int text_width(const std::string& text, int) const override { return static_cast<int>(text.size()); }
  void capture_cursor(bool) override {}
  void present(const FrameView& view) override {
    generations.push_back(view.scene_generation);
    meshes = view.scene_desc.meshes.size();
  }
  bool open() const override { return true; }
  float frame_seconds() const override { return kFrameSeconds; }
  std::size_t pictures_on_card(int) const override { return on_card; }

  std::size_t on_card = 0;
  std::vector<int> generations;
  std::size_t meshes = 0;
};

ImageData picture_file() { return ImageData{std::vector<std::uint8_t>(kPictureBytes, kFiller), kExtension}; }

SceneDesc scene_with_pictures() {
  SceneDesc desc;
  NodeDesc camera;
  camera.name = "Camera";
  camera.camera = CameraDesc{};
  desc.nodes = {camera};
  desc.images.assign(kPictures, picture_file());
  return desc;
}

std::unique_ptr<Engine> engine_for(const SceneDesc& scene, const std::filesystem::path& game, Presenter& presenter) {
  EngineOptions options;
  options.game_dir = game;
  options.scene = &scene;
  options.presenter = &presenter;
  options.fixed_step = true;
  auto created = Engine::create(options);
  if (auto* error = std::get_if<std::string>(&created)) FAIL(*error);
  return std::move(std::get<std::unique_ptr<Engine>>(created));
}

void frame(Engine& engine) { engine.frame(config::kDefaultFixedDeltaSeconds); }

std::size_t released_pictures(const std::vector<ImageData>& images) {
  std::size_t released = 0;
  for (const ImageData& image : images) released += image.released ? 1 : 0;
  return released;
}

// A game folder with prefabs/crate.glb, a cube.
void write_crate_prefab(const std::filesystem::path& game) {
  const auto folder = game / config::kPrefabsDirName;
  std::filesystem::create_directories(folder);
  auto prefab = SceneDocument::create_empty(folder / "crate.glb");
  prefab.add_primitive(PrimitiveShape::Cube, "Crate", {});
  std::string error;
  REQUIRE_MESSAGE(prefab.save(error), error);
}

}  // namespace

TEST_CASE("letting go of pictures' files frees their bytes and keeps what they are and how many") {
  std::vector<ImageData> images(kPictures, picture_file());
  const std::size_t freed = release_picture_files(images, kPicturesOnCard);
  CHECK(freed >= kPicturesOnCard * kPictureBytes);
  REQUIRE(images.size() == kPictures);
  CHECK(images[0].released);
  CHECK(images[1].released);
  CHECK(images[0].encoded.capacity() == 0);
  CHECK(images[0].file_extension == kExtension);
  CHECK_FALSE(images[2].released);
  CHECK(release_picture_files(images, kPictures + 1) >= kPictureBytes);  // (more than there are)
  CHECK(released_pictures(images) == kPictures);
  CHECK_FALSE(ImageData{}.released);  // (a picture with no bytes to begin with was not let go)
}

TEST_CASE("once a frame is shown, the scene keeps no file bytes of the pictures on the card") {
  const auto game = test::unique_temp_dir("picture-memory");
  const SceneDesc scene = scene_with_pictures();
  CardPresenter presenter;
  presenter.on_card = kPicturesOnCard;
  auto engine = engine_for(scene, game, presenter);
  REQUIRE(released_pictures(engine->scene_desc().images) == 0);
  frame(*engine);
  const auto& images = engine->scene_desc().images;
  REQUIRE(images.size() == kPictures);
  CHECK(images[0].released);
  CHECK(images[1].released);
  CHECK_FALSE(images[2].released);  // (not on the card yet: it is still to be sent)
  CHECK(images[2].encoded.size() == kPictureBytes);
  presenter.on_card = kPictures;
  frame(*engine);
  CHECK(released_pictures(engine->scene_desc().images) == kPictures);
}

TEST_CASE("a presenter that holds no pictures leaves the scene's files' bytes as they are") {
  const auto game = test::unique_temp_dir("picture-memory-none");
  const SceneDesc scene = scene_with_pictures();
  NullPresenter presenter({kSurfaceSide, kSurfaceSide});
  auto engine = engine_for(scene, game, presenter);
  frame(*engine);
  CHECK(released_pictures(engine->scene_desc().images) == 0);
}

TEST_CASE("a spawned prefab joins the scene shown, without sending the scene's assets again") {
  const auto game = test::unique_temp_dir("picture-memory-prefab");
  write_crate_prefab(game);
  const SceneDesc scene = scene_with_pictures();
  CardPresenter presenter;
  presenter.on_card = kPictures;
  auto engine = engine_for(scene, game, presenter);
  frame(*engine);
  const std::size_t meshes = presenter.meshes;
  const auto spawned = engine->scripts().eval("Scene.spawn_prefab('crate.glb', physics: false)", "test.rb");
  REQUIRE_MESSAGE(spawned.ok, spawned.error);
  frame(*engine);
  CHECK(presenter.meshes > meshes);
  CHECK(presenter.generations.back() == kFirstSceneGeneration);  // the same scene, with more in it
}
