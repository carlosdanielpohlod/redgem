// Part of EditorSession: the scene script's scenery on the edited scene (app/scenery_run.hpp).

#include <chrono>

#include "app/game_settings.hpp"
#include "core/log.hpp"
#include "editor/editor_session.hpp"

namespace redgem {
namespace {

using Seconds = std::chrono::duration<double>;

void report_scenery(const Scattered& scenery, Seconds took) {
  if (scenery.sets().empty()) return;
  log::info("scenery: " + std::to_string(scenery.copies()) + " copies laid in " + std::to_string(took.count()) + " s");
}

}  // namespace

void EditorSession::lay_scenery() {
  scenery_scripts_ = scripts_stamp(game_dir_);
  scenery_numbering_ = preview_numbering();
  scenery_stale_ = false;
  const GameManifest manifest = read_game_manifest(game_dir_);
  const auto start = std::chrono::steady_clock::now();
  preview_.scattered() = run_scenery({game_dir_, scene_name_, preview_desc(), manifest.settings});
  report_scenery(preview_.scattered(), std::chrono::steady_clock::now() - start);
  show_pose();  // (the posed copy of the preview shows them too)
}

bool EditorSession::lay_scenery_if_stale() {
  if (!editing()) return false;
  if (!scenery_stale_ && scripts_stamp(game_dir_) == scenery_scripts_) return false;
  lay_scenery();
  return true;
}

void EditorSession::lay_scenery_left() {
  if (editing() && scenery_stale_) lay_scenery();
}

std::pair<std::size_t, std::size_t> EditorSession::preview_numbering() const {
  return {preview_desc().meshes.size(), preview_desc().nodes.size()};
}

void EditorSession::keep_scenery(Scattered scenery) {
  if (preview_numbering() == scenery_numbering_) {
    preview_.scattered() = std::move(scenery);
  } else {
    // Laid again before the next picture. (An edit before that finds none to keep: still to be laid.)
    scenery_stale_ = scenery_stale_ || !scenery.sets().empty();
  }
}

}  // namespace redgem
