#include "project/lod_bake_command.hpp"

#include <system_error>
#include <variant>

#include "core/config.hpp"
#include "core/import_settings.hpp"
#include "core/safe_path.hpp"
#include "core/translations.hpp"
#include "editor/document/scene_document.hpp"
#include "editor/lod_levels.hpp"
#include "editor/model_import_settings.hpp"
#include "project/asset_settings_command.hpp"

namespace redgem::tools {
namespace {

namespace fs = std::filesystem;
using import_settings::ModelSettings;

constexpr const char* kGlbExtension = ".glb";

ToolResult refused(const std::string& model, const std::string& error) {
  return failed(tr("project.assets.bake.refused", {{"model", model}, {"error", error}}));
}

std::string default_out(const std::string& model) {
  return std::string(config::kPrefabsDirName) + "/" + fs::path(model).stem().string() + kGlbExtension;
}

bool is_glb(const std::string& name) { return fs::path(name).extension() == kGlbExtension; }

// Whether the game can be given a file at `out`: a safe name inside it, a .glb, reached through no link.
bool writable_out(const fs::path& game_dir, const std::string& out) {
  return safe_asset_name(out) && is_glb(out) && !through_link(game_dir, out);
}

// The model's settings with the line's fields set on them; nothing (with `error`) for a file that
// is no model, a broken sidecar or a field that cannot be set.
std::optional<ModelSettings> bake_settings(const fs::path& file, const std::vector<std::string>& assignments,
                                           std::string& error) {
  auto settings = import_settings::read_checked(file, error);
  if (!settings) return std::nullopt;
  if (!std::holds_alternative<ModelSettings>(*settings)) {
    error = tr("project.assets.bake.not_model");
    return std::nullopt;
  }
  if (!assign_all(*settings, assignments, error)) return std::nullopt;
  return std::get<ModelSettings>(*settings);
}

// The model alone in a file at `out`, its settings applied and its levels made; the triangle
// counts of each mesh's levels, or nothing with `error`.
std::optional<std::vector<lod_levels::LevelCounts>> bake(const fs::path& model, const fs::path& out,
                                                         const ModelSettings& settings, std::string& error) {
  SceneDocument document = SceneDocument::create_empty(out);
  const int root = document.import_model(model, error);
  if (root == kNoIndex) return std::nullopt;
  model_settings::apply(document, root, settings);
  auto counts = lod_levels::make_levels(document, root, settings);
  std::error_code made;
  fs::create_directories(out.parent_path(), made);
  if (!document.save(error)) return std::nullopt;
  return counts;
}

std::string baked_text(const std::string& out, const std::vector<lod_levels::LevelCounts>& counts) {
  if (counts.empty()) return tr("project.assets.bake.no_levels", {{"file", out}}) + "\n";
  return lod_levels::counts_text(counts) + tr("project.assets.bake.wrote", {{"file", out}}) + "\n";
}

}  // namespace

ToolResult bake_model(const fs::path& game_dir, const std::string& model, const std::optional<std::string>& out,
                      const std::vector<std::string>& assignments) {
  const auto file = file_inside(game_dir, model);
  if (!file) return failed(tr("project.assets.settings.not_found", {{"asset", model}}));
  const std::string target = out.value_or(default_out(model));
  if (!writable_out(game_dir, target)) return refused(model, tr("project.assets.bake.bad_out", {{"file", target}}));
  std::string error;
  const auto settings = bake_settings(*file, assignments, error);
  if (!settings) return refused(model, error);
  const auto counts = bake(*file, game_dir / target, *settings, error);
  if (!counts) return refused(model, error);
  return {kExitSuccess, baked_text(target, *counts), {}};
}

}  // namespace redgem::tools
