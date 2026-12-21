#include "project/mcp_material_tool.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <optional>
#include <stdexcept>
#include <vector>

#include "core/config.hpp"
#include "core/import_settings.hpp"
#include "core/safe_path.hpp"
#include "editor/document/material_textures.hpp"
#include "editor/editor_logic.hpp"
#include "project/closest_words.hpp"
#include "project/material_fields.hpp"
#include "project/scene_lookup.hpp"

namespace redgem::tools {
namespace {

using material_textures::Slot;
using mcp::Json;

constexpr const char* kListAction = "list";
constexpr char kNumberMark = '#';
constexpr int kDefaultLimit = 32;
constexpr std::size_t kNearestNames = 3;
constexpr std::size_t kMostDigits = 6;  // of a material's number

// The texture slots, by the names the tool gives them (the Inspector's, in its order).
struct SlotName {
  Slot slot;
  const char* key;
};
constexpr std::array<SlotName, material_textures::kSlots.size()> kSlotNames = {{
    {Slot::BaseColor, "base_color"},
    {Slot::MetallicRoughness, "metallic_roughness"},
    {Slot::Normal, "normal"},
    {Slot::Occlusion, "occlusion"},
    {Slot::Emissive, "emission"},
}};

std::string material_id(int index) { return kNumberMark + std::to_string(index); }

// The objects drawn with the material, in any part of their mesh.
int users_of(const SceneDocument& document, int material) {
  int users = 0;
  for (int node = 0; node < document.node_count(); ++node) {
    const int mesh = document.node(node).mesh;
    if (mesh == kNoIndex) continue;
    const std::vector<int> shown = editor_logic::materials_of(document.desc().meshes[mesh]);
    users += std::find(shown.begin(), shown.end(), material) != shown.end() ? 1 : 0;
  }
  return users;
}

// "#3 bark (shown by 2 objects)".
std::string material_title(const SceneDocument& document, int index) {
  const std::string& name = document.material(index).name;
  const int users = users_of(document, index);
  return material_id(index) + " " + (name.empty() ? "(no name)" : name) + " (shown by " + std::to_string(users) +
         (users == 1 ? " object)" : " objects)");
}

std::string image_text(const SceneDocument& document, int image) {
  const std::string name = document.image_name(image);
  return name.empty() ? "picture " + material_id(image) : name;
}

std::string textures_text(const SceneDocument& document, const MaterialDesc& material) {
  std::vector<std::string> shown;
  for (const SlotName& named : kSlotNames) {
    const int image = material_textures::image_in(material, named.slot);
    if (image != kNoIndex) shown.push_back(std::string(named.key) + " = " + image_text(document, image));
  }
  return shown.empty() ? "none" : joined(shown);
}

std::string material_text(const SceneDocument& document, int index) {
  const MaterialDesc& material = document.material(index);
  return material_title(document, index) + ": " + joined(material_field_lines(material)) +
         "; textures: " + textures_text(document, material) + "\n";
}

std::vector<std::string> material_names(const SceneDocument& document) {
  std::vector<std::string> names;
  names.reserve(static_cast<std::size_t>(document.material_count()));
  for (int index = 0; index < document.material_count(); ++index) names.push_back(document.material(index).name);
  return names;
}

bool is_short_number(const std::string& digits) {
  const auto is_digit = [](char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; };
  const bool short_enough = !digits.empty() && digits.size() <= kMostDigits;
  return short_enough && std::all_of(digits.begin(), digits.end(), is_digit);
}

// The number after the mark of "#12"; nothing when it is not one.
std::optional<int> number_after_mark(const std::string& reference) {
  const std::string digits = reference.substr(1);
  if (!is_short_number(digits)) return std::nullopt;
  return std::stoi(digits);
}

int material_numbered(const SceneDocument& document, const std::string& reference) {
  const std::optional<int> index = number_after_mark(reference);
  const bool in_scene = index && *index < document.material_count();
  if (!in_scene) throw std::invalid_argument("the scene has no material " + reference + " (list shows their numbers)");
  return *index;
}

std::vector<int> materials_called(const SceneDocument& document, const std::string& name) {
  std::vector<int> found;
  for (int index = 0; index < document.material_count(); ++index)
    if (document.material(index).name == name) found.push_back(index);
  return found;
}

std::string ids_text(const std::vector<int>& indices) {
  std::vector<std::string> ids;
  ids.reserve(indices.size());
  for (const int index : indices) ids.push_back(material_id(index));
  return joined(ids);
}

int material_named(const SceneDocument& document, const std::string& reference) {
  if (!reference.empty() && reference.front() == kNumberMark) return material_numbered(document, reference);
  const std::vector<int> found = materials_called(document, reference);
  if (found.size() == 1) return found.front();
  if (found.size() > 1)
    throw std::invalid_argument("several materials are called " + reference + ": " + ids_text(found) +
                                "; name one by its number");
  const auto near = closest_words(reference, material_names(document), kNearestNames);
  const std::string hint = near.empty() ? "; list shows them" : "; did you mean " + joined(near) + "?";
  throw std::invalid_argument("the scene has no material called " + reference + hint);
}

std::vector<int> object_materials(const SceneDocument& document, const std::string& reference) {
  const FoundObject found = find_object(document.desc(), reference);
  if (found.index == kNoIndex) throw std::invalid_argument(found.error);
  const int mesh = document.node(found.index).mesh;
  if (mesh == kNoIndex) throw std::invalid_argument(reference + " has no mesh, so no material");
  return editor_logic::materials_of(document.desc().meshes[mesh]);
}

int only_material(const SceneDocument& document, const std::string& object) {
  const std::vector<int> materials = object_materials(document, object);
  if (materials.size() == 1) return materials.front();
  if (materials.empty()) throw std::invalid_argument(object + " is drawn with no material");
  throw std::invalid_argument(object + " is drawn with several materials (" + ids_text(materials) +
                              "); name one with material");
}

// The material a set changes: the one named, which must be one `object` shows when both are given.
int chosen_material(const SceneDocument& document, const Json& args) {
  if (!args.contains("material")) {
    if (!args.contains("object")) throw std::invalid_argument("set needs material (its name or #number) or object");
    return only_material(document, args["object"]);
  }
  const int index = material_named(document, args["material"]);
  if (!args.contains("object")) return index;
  const std::vector<int> shown = object_materials(document, args["object"]);
  if (std::find(shown.begin(), shown.end(), index) == shown.end())
    throw std::invalid_argument(args["object"].get<std::string>() + " is not drawn with material " +
                                material_id(index));
  return index;
}

Slot slot_named(const std::string& key) {
  const auto found =
      std::find_if(kSlotNames.begin(), kSlotNames.end(), [&key](const SlotName& named) { return named.key == key; });
  if (found != kSlotNames.end()) return found->slot;
  throw std::invalid_argument("a material has no texture slot " + key +
                              "; they are base_color, metallic_roughness, normal, occlusion and emission");
}

// What the picture's import settings say against the slot it went in (it goes in all the same).
std::string misfit_note(const std::filesystem::path& picture, const std::string& key, Slot slot) {
  const auto fit = material_textures::slot_fit(slot, import_settings::texture_settings(picture));
  const std::string file = picture.filename().string();
  if (fit == material_textures::SlotFit::NormalMapElsewhere)
    return "note: " + file + "'s import settings say it is a normal map, and it went in " + key + "\n";
  if (fit == material_textures::SlotFit::OtherColorSpace)
    return "note: " + file + "'s import settings give it a color space " + key + " does not read it in\n";
  return {};
}

// The picture a slot is given: a file of the game's images/ folder, as the Inspector offers
// (its pictures go into the scene's file, so one kept elsewhere in the game would be carried
// there unnamed by any folder the editor shows). Named from the game, "images/bark.png" (a
// subfolder of images/ is fine); anything else, or a name that would leave images/ ("../x"),
// is refused before anything is set.
std::filesystem::path picture_file(const std::filesystem::path& game_dir, const std::string& key, const Json& value) {
  const std::string named = value.is_string() ? value.get<std::string>() : std::string();
  const std::string folder = std::string(config::kImagesDirName) + "/";
  const bool in_images = named.rfind(folder, 0) == 0;
  const auto file =
      in_images ? file_inside(game_dir / config::kImagesDirName, named.substr(folder.size())) : std::nullopt;
  if (!file)
    throw std::invalid_argument(key +
                                " takes a picture file in the game's images/ folder, as \"images/bark.png\" "
                                "(null takes it off), not " +
                                value.dump());
  return *file;
}

// One slot of the call, checked: the picture for it (none: taken off).
struct TextureChange {
  std::string key;
  Slot slot = Slot::BaseColor;
  std::optional<std::filesystem::path> picture;
};

// Every slot and picture file is checked before any picture goes into the scene.
std::vector<TextureChange> checked_textures(const std::filesystem::path& game_dir, const Json& textures) {
  std::vector<TextureChange> changes;
  for (const auto& [key, value] : textures.items()) {
    const Slot slot = slot_named(key);
    changes.push_back({key, slot, value.is_null() ? std::nullopt : std::optional(picture_file(game_dir, key, value))});
  }
  return changes;
}

bool glows(const MaterialDesc& material) {
  return std::max({material.emissive.x, material.emissive.y, material.emissive.z}) > 0.0f;
}

// A glow picture is multiplied by the glow: with none, it shows nothing.
bool shows_unlit_glow(const MaterialDesc& edited, const TextureChange& change) {
  return change.slot == Slot::Emissive && change.picture && !glows(edited);
}

std::string unlit_glow_note(const MaterialDesc& edited, const TextureChange& change) {
  return shows_unlit_glow(edited, change)
             ? "note: the emission picture shows only with a glow: give emission \"#ffffff\" too\n"
             : "";
}

// Puts the change's picture in its slot of `edited`; a note when it does not suit it.
std::string set_texture(SceneDocument& document, MaterialDesc& edited, const TextureChange& change) {
  int& image = material_textures::image_in(edited, change.slot);
  if (!change.picture) {
    image = kNoIndex;
    return {};
  }
  std::string error;
  image = document.add_image(*change.picture, error);
  if (image == kNoIndex) throw std::invalid_argument("cannot use " + change.picture->string() + ": " + error);
  return misfit_note(*change.picture, change.key, change.slot) + unlit_glow_note(edited, change);
}

// A cutoff given to a material that is not masked, which saving would not keep.
bool unkept_cutoff(const MaterialDesc& edited, const Json& fields) {
  return fields.contains("alpha_cutoff") && edited.alpha_mode != AlphaMode::Mask;
}

// Dithered see-through given to a material that is not blended, which is drawn whole or cut out
// instead: only a blended material's texels can be left out by their alpha. Turning it off is
// always taken, whatever the mode.
bool dithered_without_blend(const MaterialDesc& edited, const Json& fields) {
  return fields.contains("dithered") && edited.dithered && edited.alpha_mode != AlphaMode::Blend;
}

// A new name another material has already.
bool taken_name(const SceneDocument& document, int index, const MaterialDesc& edited, const Json& fields) {
  const std::vector<int> called = materials_called(document, edited.name);
  const bool by_another = std::any_of(called.begin(), called.end(), [index](int other) { return other != index; });
  return fields.contains("name") && by_another;
}

// Whether a slot holds a picture once the call's texture changes are in.
bool slot_has_picture(const MaterialDesc& edited, const std::vector<TextureChange>& changes, Slot slot) {
  for (const TextureChange& change : changes)
    if (change.slot == slot) return change.picture.has_value();
  return material_textures::image_in(edited, slot) != kNoIndex;
}

// A strength given for a slot with no picture, which saving would not keep (it lives in the
// picture's texture object in the file).
void check_strengths(const MaterialDesc& edited, const Json& fields, const std::vector<TextureChange>& changes) {
  if (fields.contains("normal_scale") && !slot_has_picture(edited, changes, Slot::Normal))
    throw std::invalid_argument(
        "normal_scale is kept only with a picture in the normal slot: give textures "
        "{\"normal\": \"images/normal.png\"} too");
  if (fields.contains("occlusion_strength") && !slot_has_picture(edited, changes, Slot::Occlusion))
    throw std::invalid_argument(
        "occlusion_strength is kept only with a picture in the occlusion slot: give textures "
        "{\"occlusion\": \"images/occlusion.png\"} too");
}

// Water's tuning given to a material that is not water: nothing would be drawn with it, and a
// material that never was water would not even keep it in the file. Turning water off alone is
// always taken, and its tuning stays in the file for when it is turned back on.
void check_water(const MaterialDesc& edited, const Json& fields) {
  if (edited.water.enabled) return;
  constexpr std::array<const char*, 9> kWaterFields = {"wave_height",    "wavelength",       "wave_speed",
                                                       "absorption_red", "absorption_green", "absorption_blue",
                                                       "foam_width",     "refraction",       "whitecaps"};
  for (const char* key : kWaterFields)
    if (fields.contains(key)) throw std::invalid_argument(std::string(key) + " is for water: give water true too");
}

// What the fields leave that the material cannot be saved with.
void check_result(const SceneDocument& document, int index, const MaterialDesc& edited, const Json& fields,
                  const std::vector<TextureChange>& changes) {
  if (unkept_cutoff(edited, fields))
    throw std::invalid_argument("alpha_cutoff is for alpha_mode mask: give alpha_mode \"mask\" too");
  if (dithered_without_blend(edited, fields))
    throw std::invalid_argument("dithered is for alpha_mode blend: give alpha_mode \"blend\" too");
  check_water(edited, fields);
  check_strengths(edited, fields, changes);
  if (taken_name(document, index, edited, fields))
    throw std::invalid_argument("another material is called " + edited.name + ": give it a name of its own");
}

// The material with the call's fields and pictures, every one checked; notes on the pictures.
MaterialDesc edited_material(SceneDocument& document, int index, const std::filesystem::path& game_dir,
                             const Json& fields, const Json& textures, std::string& notes) {
  const std::vector<TextureChange> changes = checked_textures(game_dir, textures);
  MaterialDesc edited = document.material(index);
  for (const auto& [key, value] : fields.items()) set_material_field(edited, key, value);
  check_result(document, index, edited, fields, changes);
  for (const TextureChange& change : changes) notes += set_texture(document, edited, change);
  return edited;
}

MaterialOutcome set_fields(SceneDocument& document, const std::filesystem::path& game_dir, const Json& args) {
  const int index = chosen_material(document, args);
  const Json fields = args.value("fields", Json::object());
  const Json textures = args.value("textures", Json::object());
  if (fields.empty() && textures.empty())
    throw std::invalid_argument(
        "set needs fields, as {\"roughness\": 0.4}, or textures, as {\"normal\": \"images/n.png\"}");
  std::string notes;
  document.set_material(index, edited_material(document, index, game_dir, fields, textures, notes));
  const std::size_t count = fields.size() + textures.size();
  return {index, "set " + std::to_string(count) + " on " + material_text(document, index) + notes};
}

std::vector<int> listed(const SceneDocument& document, const Json& args) {
  if (args.contains("object")) return object_materials(document, args["object"]);
  std::vector<int> all(static_cast<std::size_t>(document.material_count()));
  for (std::size_t at = 0; at < all.size(); ++at) all[at] = static_cast<int>(at);
  return all;
}

MaterialOutcome list_materials(const SceneDocument& document, const Json& args) {
  const std::vector<int> materials = listed(document, args);
  const std::size_t limit = args.value("limit", kDefaultLimit);
  std::string text = std::to_string(materials.size()) + (materials.size() == 1 ? " material\n" : " materials\n");
  for (std::size_t at = 0; at < materials.size() && at < limit; ++at) text += material_text(document, materials[at]);
  if (materials.size() > limit)
    text += "and " + std::to_string(materials.size() - limit) + " more (limit shows more)\n";
  return {kNoIndex, text};
}

}  // namespace

bool reads_materials(const std::string& action) { return action == kListAction; }

MaterialOutcome edit_materials(SceneDocument& document, const std::filesystem::path& game_dir, const Json& args) {
  if (reads_materials(args.at("action"))) return list_materials(document, args);
  return set_fields(document, game_dir, args);
}

}  // namespace redgem::tools

namespace redgem::tools::mcp {

Json material_tool(const Options& options, const Json& args) {
  SceneDocument document = saved_scene(options, args);
  const MaterialOutcome outcome = edit_materials(document, game_folder(options), args);
  std::string error;
  if (!reads_materials(args.at("action")) && !document.save(error)) return tool_result(error, true);
  return tool_result(outcome.text);
}

}  // namespace redgem::tools::mcp
