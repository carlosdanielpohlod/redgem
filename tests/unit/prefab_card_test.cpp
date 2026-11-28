// What the Inspector's Prefab card asks of the editor session: list a placement's overrides,
// revert them, apply them to the file and unpack, each an undo step, refused outside editing.

#include <doctest/doctest.h>

#include <filesystem>
#include <memory>
#include <nlohmann/json.hpp>

#include "editor/document/glb_file.hpp"
#include "editor/editor_session.hpp"
#include "editor/prefab_instances.hpp"
#include "scene/props.hpp"
#include "scene/scene_ids.hpp"
#include "temp_dirs.hpp"
#include "test_support.hpp"

using namespace redgem;

namespace {

constexpr const char* kCrate = "prefabs/crate.glb";
constexpr const char* kLid = "lid";
constexpr float kFileHeight = 1.0f;  // where the crate file has its lid
constexpr float kMovedHeight = 3.0f;
constexpr double kHealth = 5.0;  // a property the placement gives itself

nlohmann::json node(const std::string& id, const nlohmann::json& extra) {
  nlohmann::json out = extra;
  out["name"] = id;
  out["extensions"] = {{kSceneIdExtension, {{kSceneIdMember, id}}}};
  return out;
}

// A game whose scene holds "Existing" (a plain object) and "First", a placement of the crate.
struct Game {
  std::filesystem::path dir = redgem::test::temp_root() / ("redgem-prefab-card-" + make_scene_id());
  Game() {
    std::filesystem::create_directories(dir / "prefabs");
    write(kCrate, {0}, {node("crate", {{"children", {1}}}), node(kLid, {{"translation", {0, kFileHeight, 0}}})});
    write("scene.glb", {0, 1}, {node("Existing", {}), node("First", {{"extras", {{props::kPrefabFile, kCrate}}}})});
  }
  ~Game() {
    std::error_code error;
    std::filesystem::remove_all(dir, error);
  }
  Game(const Game&) = delete;
  Game& operator=(const Game&) = delete;
  void write(const std::string& name, const nlohmann::json& roots, const nlohmann::json& nodes) const {
    GlbFile file;
    file.json = {{"asset", {{"version", "2.0"}}}, {"scene", 0}, {"scenes", {{{"nodes", roots}}}}, {"nodes", nodes}};
    std::string error;
    REQUIRE_MESSAGE(write_glb(dir / name, file, error), error);
  }
  std::unique_ptr<EditorSession> session() const {
    auto opened = EditorSession::open(dir);
    if (const auto* error = std::get_if<std::string>(&opened)) FAIL(*error);
    return std::move(std::get<std::unique_ptr<EditorSession>>(opened));
  }
};

int find(const SceneDocument& document, const std::string& name) { return document.desc().find_node(name); }

// How high the editor's view shows the lid now.
float shown_lid_height(const EditorSession& session) {
  for (const NodeDesc& part : session.preview_desc().nodes) {
    if (part.name == kLid) return part.local.position.y;
  }
  FAIL("the preview shows no lid");
  return 0.0f;
}

void move_lid(EditorSession& session, int placement) {
  prefabs::PartOverride change;
  change.position = Vec3{0, kMovedHeight, 0};
  std::string error;
  REQUIRE_MESSAGE(prefab_instances::set_override(session.document(), placement, kLid, change, error), error);
  session.refresh_preview();
}

}  // namespace

TEST_CASE("the Prefab card lists a placement's overrides and reverts one or all, with undo") {
  Game game;
  auto session = game.session();
  const int first = find(session->document(), "First");
  REQUIRE(session->is_placement(first));
  CHECK_FALSE(session->is_placement(find(session->document(), "Existing")));
  std::string error;
  CHECK(session->prefab_fields(first, error).empty());
  move_lid(*session, first);
  session->document().set_prop(first, "health", kHealth);
  REQUIRE(session->prefab_fields(first, error).size() == 2);
  CHECK(shown_lid_height(*session) == doctest::Approx(kMovedHeight));
  REQUIRE_MESSAGE(session->revert_prefab_field(first, kLid, "position", error), error);
  CHECK(session->prefab_fields(first, error).size() == 1);
  CHECK(shown_lid_height(*session) == doctest::Approx(kFileHeight));
  session->undo();
  CHECK(session->prefab_fields(first, error).size() == 2);
  REQUIRE_MESSAGE(session->revert_prefab_field(first, "", "", error), error);
  CHECK(session->prefab_fields(first, error).empty());
  session->undo();
  CHECK(session->prefab_fields(first, error).size() == 2);
  CHECK(error.empty());
}

TEST_CASE("the Prefab card applies overrides to the file and unpacks into a selected plain object") {
  Game game;
  auto session = game.session();
  const int first = find(session->document(), "First");
  move_lid(*session, first);
  std::string error;
  REQUIRE_MESSAGE(session->apply_prefab(first, error), error);
  CHECK(session->prefab_fields(first, error).empty());
  CHECK(shown_lid_height(*session) == doctest::Approx(kMovedHeight));  // (now from the file)
  const ObjectId root = session->unpack_prefab(first, error);
  REQUIRE_MESSAGE(root != kNoObject, error);
  CHECK(session->selection() == root);
  CHECK_FALSE(session->is_placement(root));
  CHECK(find(session->document(), kLid) != kNoIndex);
  session->undo();
  CHECK(session->is_placement(find(session->document(), "First")));
}

TEST_CASE("the Prefab card changes nothing on a plain object or while the game runs") {
  Game game;
  auto session = game.session();
  const int existing = find(session->document(), "Existing");
  const int first = find(session->document(), "First");
  std::string error;
  CHECK_FALSE(session->revert_prefab_field(existing, "", "", error));
  CHECK_FALSE(error.empty());
  CHECK(session->unpack_prefab(existing, error) == kNoObject);
  ScriptedInputSource input;
  REQUIRE_MESSAGE(session->play({input}, error), error);
  error.clear();
  CHECK_FALSE(session->apply_prefab(first, error));
  CHECK_FALSE(error.empty());
  CHECK(session->unpack_prefab(first, error) == kNoObject);
  session->stop();
  CHECK(session->is_placement(first));
}
