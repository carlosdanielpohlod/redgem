#include "project/lod_bake_command.hpp"

#include <algorithm>
#include <cctype>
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

// prefabs/ and the model's path under models/ (its name alone for one elsewhere), as a .glb.
std::string default_out(const std::string& model) {
  fs::path under = fs::path(model).lexically_relative(config::kModelsDirName);
  if (under.empty() || *under.begin() == "..") under = fs::path(model).filename();
  return (fs::path(config::kPrefabsDirName) / under.replace_extension(kGlbExtension)).generic_string();
}

bool is_glb(const std::string& name) {
  std::string extension = fs::path(name).extension().string();
  std::transform(extension.begin(), extension.end(), extension.begin(),
                 [](unsigned char letter) { return static_cast<char>(std::tolower(letter)); });
  return extension == kGlbExtension;
}

// Whether the game can be given a file at `out`: a safe name inside it, a .glb, reached through no link.
bool writable_out(const fs::path& game_dir, const std::string& out) {
  return safe_asset_name(out) && is_glb(out) && !through_link(game_dir, out);
}

bool same_file(const fs::path& one, const fs::path& other) {
  return one.lexically_normal() == other.lexically_normal();
}

// Why the bake may not write `out`; empty when it may.
std::string out_problem(const fs::path& game_dir, const BakeRequest& request, const std::string& out) {
  if (!writable_out(game_dir, out)) return tr("project.assets.bake.bad_out", {{"file", out}});
  const bool not_here = same_file(out, request.model) || same_file(out, config::kSceneFileName);
  if (not_here) return tr("project.assets.bake.not_here", {{"file", out}});
  std::error_code ignored;
  if (!request.replace && fs::exists(game_dir / out, ignored)) return tr("project.assets.bake.exists", {{"file", out}});
  return {};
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

// Writes the model's pictures into images/ when its settings ask for that, as an import does.
bool extract_if_asked(const fs::path& model, const fs::path& game_dir, const ModelSettings& settings,
                      std::string& error) {
  if (settings.materials != import_settings::Materials::Extract) return true;
  return model_settings::extract_pictures(model, game_dir / config::kImagesDirName, error) >= 0;
}

bool make_folder(const fs::path& folder, std::string& error) {
  std::error_code made;
  fs::create_directories(folder, made);
  if (made) error = made.message();
  return !made;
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
  if (!make_folder(out.parent_path(), error) || !document.save(error)) return std::nullopt;
  return counts;
}

std::string baked_text(const std::string& out, const std::vector<lod_levels::LevelCounts>& counts) {
  if (counts.empty()) return tr("project.assets.bake.no_levels", {{"file", out}}) + "\n";
  return lod_levels::counts_text(counts) + tr("project.assets.bake.wrote", {{"file", out}}) + "\n";
}

}  // namespace

ToolResult bake_model(const fs::path& game_dir, const BakeRequest& request) {
  const auto file = file_inside(game_dir, request.model);
  if (!file) return failed(tr("project.assets.settings.not_found", {{"asset", request.model}}));
  const std::string out = request.out.value_or(default_out(request.model));
  if (const std::string problem = out_problem(game_dir, request, out); !problem.empty())
    return refused(request.model, problem);
  std::string error;
  const auto settings = bake_settings(*file, request.assignments, error);
  if (!settings) return refused(request.model, error);
  const auto counts = bake(*file, game_dir / out, *settings, error);
  if (!counts || !extract_if_asked(*file, game_dir, *settings, error)) return refused(request.model, error);
  return {kExitSuccess, baked_text(out, *counts), {}};
}

}  // namespace redgem::tools
