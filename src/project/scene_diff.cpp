#include "project/scene_diff.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "core/safe_path.hpp"
#include "core/short_text.hpp"
#include "core/translations.hpp"
#include "project/scene_snapshot.hpp"
#include "project/scene_text.hpp"
#include "scene/scene_ids.hpp"
#include "scene/gltf/gltf_loader.hpp"

namespace redgem::tools {
namespace {

using snapshot::Fields;
using snapshot::Json;
using snapshot::SceneView;
using Index = std::map<std::string, int>;
constexpr std::size_t kMaxLabelBytes = 96;
constexpr std::size_t kMaxValueBytes = 256;
constexpr std::size_t kQuaternionFields = 4;
constexpr int kDiffDecimals = 6;
// A Git LFS pointer file, as Git LFS writes it: its version line first, then one `key value`
// line each for the object's `oid` and `size` (and any `ext-` extension lines), and nothing
// else. It is a small text file, never a scene's size.
constexpr std::string_view kLfsVersionLine = "version https://git-lfs.github.com/spec/v1";
constexpr std::string_view kLfsOidKey = "oid";
constexpr std::string_view kLfsSizeKey = "size";
constexpr std::string_view kLfsOidPrefix = "sha256:";
constexpr std::string_view kLfsExtensionPrefix = "ext-";
constexpr std::string_view kHexLetters = "0123456789abcdef";
constexpr std::string_view kDigits = "0123456789";
constexpr std::string_view kExtensionNameLetters = "abcdefghijklmnopqrstuvwxyz0123456789-_";
constexpr std::string_view kValueBreaks = " \t\r";
constexpr char kKeyValueSpace = ' ';
constexpr char kExtensionDash = '-';
constexpr char kLineEnd = '\n';
constexpr char kCarriageReturn = '\r';
constexpr char kLeadingZero = '0';
constexpr std::size_t kSha256HexLetters = 64;
constexpr std::size_t kLeastLfsPointerLines = 3;  // the version, the oid and the size
constexpr std::uintmax_t kMostLfsPointerBytes = 1024;

struct FieldChange {
  std::string field;
  const Json* before = nullptr;
  const Json* after = nullptr;
};
using Changes = std::vector<FieldChange>;

std::string short_text(std::string_view text, std::size_t limit) {
  const auto prefix = utf8_prefix(text, limit);
  return printable(prefix) + (prefix.size() < text.size() ? "..." : "");
}

Index object_index(const SceneDesc& scene) {
  Index ids;
  for (int i = 0; i < static_cast<int>(scene.nodes.size()); ++i) {
    if (!ids.emplace(scene_node_id(scene, i), i).second)
      throw std::invalid_argument("scene has duplicate object identities");
  }
  return ids;
}

std::string header(const char* mark, const SceneDesc& scene, int index) {
  return std::string(mark) + " " + object_id(scene, index) + " " + short_text(scene.nodes[index].name, kMaxLabelBytes);
}

std::set<std::string> field_names(const Json& a, const Json& b) {
  std::set<std::string> names;
  for (const auto& item : a.items()) names.insert(item.key());
  for (const auto& item : b.items()) names.insert(item.key());
  return names;
}

const Json* member(const Json& value, const std::string& name) {
  const auto found = value.find(name);
  return found == value.end() ? nullptr : &*found;
}

bool numeric_vector(const Json& value) {
  return std::all_of(value.begin(), value.end(), [](const Json& component) { return component.is_number(); });
}

void collect_field(const std::string& field, const Json* a, const Json* b, Changes& changes);

void collect_object(const std::string& field, const Json& a, const Json& b, Changes& changes) {
  for (const auto& name : field_names(a, b)) {
    std::string nested = field;
    nested += ".";
    nested += name;
    collect_field(nested, member(a, name), member(b, name), changes);
  }
}

void collect_array(const std::string& field, const Json& a, const Json& b, Changes& changes) {
  for (std::size_t i = 0; i < std::max(a.size(), b.size()); ++i) {
    collect_field(field + "[" + std::to_string(i) + "]", i < a.size() ? &a[i] : nullptr, i < b.size() ? &b[i] : nullptr,
                  changes);
  }
}

enum class Structure { Leaf, Object, Array };

Structure structure_of(const Json* a, const Json* b) {
  if (a == nullptr || b == nullptr) return Structure::Leaf;
  if (a->is_object() && b->is_object()) return Structure::Object;
  if (!a->is_array() || !b->is_array()) return Structure::Leaf;
  const bool numbers = numeric_vector(*a) && numeric_vector(*b);
  return numbers ? Structure::Leaf : Structure::Array;
}

void collect_field(const std::string& field, const Json* a, const Json* b, Changes& changes) {
  if (a != nullptr && b != nullptr && snapshot::same_field(field, *a, *b)) return;
  switch (structure_of(a, b)) {
    case Structure::Object:
      return collect_object(field, *a, *b, changes);
    case Structure::Array:
      return collect_array(field, *a, *b, changes);
    case Structure::Leaf:
      changes.push_back({field, a, b});
  }
}

Changes changes_between(const Fields& before, const Fields& after) {
  std::set<std::string> names;
  for (const auto& item : before) names.insert(item.first);
  for (const auto& item : after) names.insert(item.first);
  Changes changes;
  for (const auto& name : names) {
    const auto a = before.find(name), b = after.find(name);
    collect_field(name, a == before.end() ? nullptr : &a->second, b == after.end() ? nullptr : &b->second, changes);
  }
  return changes;
}

std::string rotation_text(const Json& value) {
  const auto [x, y, z, w] = value.get<std::array<float, kQuaternionFields>>();
  const Quat rotation{x, y, z, w};
  return vector_text(quat_to_euler_degrees(rotation), kDetailDecimals);
}

std::string numeric_array(const Json& value) {
  std::string text = "[";
  for (const auto& component : value) {
    if (text.size() > 1) text += ",";
    text += number_text(component.get<double>(), kDiffDecimals);
  }
  return text + "]";
}

std::string display_value(const std::string& field, const Json& value) {
  if (!snapshot::property_field(field)) {
    if (value.is_number_float()) return number_text(value.get<double>(), kDiffDecimals);
    if (value.is_array() && numeric_vector(value)) return numeric_array(value);
  }
  return value.dump(-1, ' ', false, Json::error_handler_t::replace);
}

std::string field_text(const std::string& field, const Json* value) {
  if (value == nullptr) return tr("project.scene.diff_absent");
  const bool rotation = field == "rotation" && value->is_array() && value->size() == kQuaternionFields;
  if (rotation) return rotation_text(*value);
  return short_text(display_value(field, *value), kMaxValueBytes);
}

class Lines {
 public:
  explicit Lines(std::size_t limit) : limit_(limit) {}
  void add(const std::string& line) {
    if (limit_ != 0 && shown_ == limit_) {
      ++omitted_;
      return;
    }
    text_ += line + "\n";
    ++shown_;
  }
  std::string text() const {
    if (omitted_ == 0) return text_;
    return text_ + tr("project.scene.diff_more", {{"count", std::to_string(omitted_)}}) + "\n";
  }

 private:
  std::size_t limit_;
  std::size_t shown_ = 0;
  std::size_t omitted_ = 0;
  std::string text_;
};

class Difference {
 public:
  Difference(const SceneDesc& before, const SceneDesc& after, std::string name, std::size_t limit)
      : before_(before),
        after_(after),
        before_ids_(object_index(before)),
        after_ids_(object_index(after)),
        before_view_(before),
        after_view_(after),
        name_(std::move(name)),
        lines_(limit) {}

  std::string run() {
    remove_missing();
    add_or_compare();
    const auto summary = tr("project.scene.diff_summary", {{"scene", name_},
                                                           {"added", std::to_string(added_)},
                                                           {"removed", std::to_string(removed_)},
                                                           {"changed", std::to_string(changed_)}});
    const bool unchanged = added_ == 0 && removed_ == 0 && changed_ == 0;
    return summary + "\n" + (unchanged ? std::string(tr("project.scene.diff_none")) + "\n" : lines_.text());
  }

 private:
  void remove_missing() {
    for (const auto& [id, index] : before_ids_) {
      if (after_ids_.count(id) != 0) continue;
      ++removed_;
      lines_.add(header("-", before_, index));
    }
  }
  void add_or_compare() {
    for (const auto& [id, index] : after_ids_) {
      const auto before = before_ids_.find(id);
      if (before != before_ids_.end()) {
        compare(before->second, index);
      } else {
        ++added_;
        lines_.add(header("+", after_, index));
      }
    }
  }
  void compare(int before, int after) {
    const Fields a = before_view_.fields(before), b = after_view_.fields(after);
    const Changes changes = changes_between(a, b);
    if (changes.empty()) return;
    ++changed_;
    lines_.add(header("~", after_, after));
    for (const FieldChange& change : changes) {
      lines_.add("  " + short_text(change.field, kMaxLabelBytes) + ": " + field_text(change.field, change.before) +
                 " -> " + field_text(change.field, change.after));
    }
  }

  const SceneDesc& before_;
  const SceneDesc& after_;
  Index before_ids_, after_ids_;
  SceneView before_view_, after_view_;
  std::string name_;
  Lines lines_;
  std::size_t added_ = 0, removed_ = 0, changed_ = 0;
};

namespace fs = std::filesystem;

bool only_letters(std::string_view text, std::string_view letters) {
  return std::all_of(text.begin(), text.end(),
                     [letters](char letter) { return letters.find(letter) != std::string_view::npos; });
}

bool starts_with(std::string_view text, std::string_view start) { return text.substr(0, start.size()) == start; }

// An `oid` value as Git LFS writes it: `sha256:` and the hash in small hex letters.
bool lfs_oid_value(std::string_view value) {
  if (!starts_with(value, kLfsOidPrefix)) return false;
  const std::string_view hash = value.substr(kLfsOidPrefix.size());
  return hash.size() == kSha256HexLetters && only_letters(hash, kHexLetters);
}

// A `size` value: the scene's bytes as a whole number, with no leading zero.
bool lfs_size_value(std::string_view value) {
  return !value.empty() && value.front() != kLeadingZero && only_letters(value, kDigits);
}

// An extension line's key: `ext-<priority>-<name>`, as in `ext-0-foo`.
bool lfs_extension_key(std::string_view key) {
  if (!starts_with(key, kLfsExtensionPrefix)) return false;
  const std::string_view rest = key.substr(kLfsExtensionPrefix.size());
  const std::size_t dash = rest.find(kExtensionDash);
  if (dash == std::string_view::npos || dash == 0) return false;
  const std::string_view name = rest.substr(dash + 1);
  return only_letters(rest.substr(0, dash), kDigits) && !name.empty() && only_letters(name, kExtensionNameLetters);
}

// What a pointer file has said so far: which of its two lines it has given, and every key seen
// (a key twice is no pointer file Git LFS wrote).
struct LfsPointer {
  bool oid = false;
  bool size = false;
  std::set<std::string_view> keys;
};

// The key and value of a pointer line, split at its space; nothing when the line holds neither
// cleanly (no space, an empty side, or a break in the value).
std::optional<std::pair<std::string_view, std::string_view>> lfs_key_value(std::string_view line) {
  const std::size_t space = line.find(kKeyValueSpace);
  if (space == std::string_view::npos || space == 0 || space + 1 == line.size()) return std::nullopt;
  const std::string_view value = line.substr(space + 1);
  if (value.find_first_of(kValueBreaks) != std::string_view::npos) return std::nullopt;
  return std::pair{line.substr(0, space), value};
}

// Whether `value` is what `key` asks of a pointer file, noted on `pointer` for its two lines.
bool lfs_value(std::string_view key, std::string_view value, LfsPointer& pointer) {
  if (key == kLfsOidKey) {
    pointer.oid = lfs_oid_value(value);
    return pointer.oid;
  }
  if (key == kLfsSizeKey) {
    pointer.size = lfs_size_value(value);
    return pointer.size;
  }
  return lfs_extension_key(key);
}

// One line after the version line; whether it is a line a pointer file holds.
bool lfs_line(std::string_view line, LfsPointer& pointer) {
  const auto key_value = lfs_key_value(line);
  if (!key_value) return false;
  if (!pointer.keys.insert(key_value->first).second) return false;
  return lfs_value(key_value->first, key_value->second, pointer);
}

// The lines of `text`, without their line ends (a `\r` before one goes with it).
std::vector<std::string_view> lines_of(std::string_view text) {
  std::vector<std::string_view> lines;
  while (!text.empty()) {
    const std::size_t end = text.find(kLineEnd);
    std::string_view line = text.substr(0, end);
    if (!line.empty() && line.back() == kCarriageReturn) line.remove_suffix(1);
    lines.push_back(line);
    if (end == std::string_view::npos) break;
    text = text.substr(end + 1);
  }
  return lines;
}

// What `file` holds, when it is small enough to be a pointer file; nothing when it is not there,
// cannot be read, or holds more than a pointer file ever does.
std::optional<std::string> pointer_sized_text(const fs::path& file) {
  std::error_code error;
  const std::uintmax_t bytes = fs::file_size(file, error);
  if (error || bytes == 0 || bytes > kMostLfsPointerBytes) return std::nullopt;
  std::ifstream in(file, std::ios::binary);
  std::string text(static_cast<std::size_t>(bytes), '\0');
  in.read(text.data(), static_cast<std::streamsize>(bytes));
  if (in.gcount() != static_cast<std::streamsize>(bytes)) return std::nullopt;
  return text;
}

}  // namespace

std::string scene_difference(const SceneDesc& before, const SceneDesc& after, const std::string& name,
                             std::size_t limit) {
  return Difference(before, after, name, limit).run();
}

bool is_git_lfs_pointer(const std::filesystem::path& file) {
  const std::optional<std::string> text = pointer_sized_text(file);
  if (!text) return false;
  const std::vector<std::string_view> lines = lines_of(*text);
  if (lines.size() < kLeastLfsPointerLines || lines.front() != kLfsVersionLine) return false;
  LfsPointer pointer;
  for (std::size_t line = 1; line < lines.size(); ++line) {
    if (!lfs_line(lines[line], pointer)) return false;
  }
  return pointer.oid && pointer.size;
}

ToolResult compare_scene_file(const SceneDesc& current, const std::string& name, const std::filesystem::path& baseline,
                              std::size_t limit) {
  if (is_git_lfs_pointer(baseline)) return failed(tr("project.scene.lfs_pointer_file", {{"file", baseline.string()}}));
  try {
    const LoadResult before = load_gltf_scene(baseline.string());
    if (!before.ok) return failed(before.error);
    ToolResult result;
    result.out = scene_difference(before.scene, current, name, limit);
    for (const auto& warning : before.warnings) result.err += "warning: " + printable(warning) + "\n";
    return result;
  } catch (const std::exception& problem) {
    return failed(tr("project.scene.diff_failed", {{"problem", problem.what()}}));
  }
}

}  // namespace redgem::tools
