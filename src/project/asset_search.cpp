#include "project/asset_search.hpp"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string_view>
#include <system_error>
#include <utility>

#include <nlohmann/json.hpp>

#include "core/config.hpp"
#include "core/import_settings.hpp"
#include "core/string_helpers.hpp"
#include "project/closest_words.hpp"

namespace redgem::tools {
namespace {

namespace fs = std::filesystem;

// How much each way a word can match adds to a score.
constexpr int kNameIsWord = 100;
constexpr int kNameStartsWithWord = 60;
constexpr int kInsideIsWord = 45;
constexpr int kNameHoldsWord = 30;
constexpr int kInsideStartsWithWord = 25;
constexpr int kTagIsWord = 20;
constexpr int kInsideHoldsWord = 15;
constexpr int kTextHoldsWord = 10;
// An asset keeps at most this many names inside it: a search answers, it does not index a book.
constexpr std::size_t kMostInsideNames = 512;
constexpr int kNoMatch = 0;
// The score of everything when no word is asked for: all match, none better.
constexpr int kEveryMatch = 1;
constexpr char kHiddenMark = '.';

struct KindFolder {
  AssetKind kind;
  const char* word;
  const char* folder;
};
constexpr KindFolder kKindFolders[] = {
    {AssetKind::Model, "model", config::kModelsDirName},    {AssetKind::Texture, "texture", config::kImagesDirName},
    {AssetKind::Sound, "sound", config::kSoundsDirName},    {AssetKind::Script, "script", config::kScriptsDirName},
    {AssetKind::Prefab, "prefab", config::kPrefabsDirName},
};

std::vector<std::string> split_words(const std::string& text) {
  std::istringstream stream(lowered(text));
  return std::vector<std::string>(std::istream_iterator<std::string>(stream), std::istream_iterator<std::string>());
}

bool holds(const std::string& text, const std::string& word) { return text.find(word) != std::string::npos; }

bool has_tag(const std::vector<std::string>& tags, const std::string& word) {
  return std::find(tags.begin(), tags.end(), word) != tags.end();
}

// What one (lowercase) word adds for the (lowercase) names inside an asset.
int inside_score(const std::vector<std::string>& inside, const std::string& word) {
  int best = kNoMatch;
  for (const std::string& name : inside) {
    if (name == word) return kInsideIsWord;
    if (name.rfind(word, 0) == 0) best = std::max(best, kInsideStartsWithWord);
    if (holds(name, word)) best = std::max(best, kInsideHoldsWord);
  }
  return best;
}

// The score a match earns, or no match.
int when(bool matches, int score) { return matches ? score : kNoMatch; }

// What one (lowercase) word adds to the score of lowercase fields: the best way it matches.
int word_score(const SearchFields& fields, const std::string& word) {
  int best = inside_score(fields.inside, word);
  best = std::max(best, when(fields.name == word, kNameIsWord));
  best = std::max(best, when(fields.name.rfind(word, 0) == 0, kNameStartsWithWord));
  best = std::max(best, when(holds(fields.name, word), kNameHoldsWord));
  best = std::max(best, when(has_tag(fields.tags, word), kTagIsWord));
  return std::max(best, when(holds(fields.text, word), kTextHoldsWord));
}

std::vector<std::string> lowered_all(const std::vector<std::string>& texts) {
  std::vector<std::string> low;
  low.reserve(texts.size());
  for (const std::string& text : texts) low.push_back(lowered(text));
  return low;
}

SearchFields lowered_fields(const SearchFields& fields) {
  return {lowered(fields.name), lowered_all(fields.tags), lowered(fields.text), lowered_all(fields.inside)};
}

bool hidden(const fs::path& file) {
  const std::string name = file.filename().string();
  return !name.empty() && name.front() == kHiddenMark;
}

// An asset the game may use: a plain file (no link), and not an asset's import settings.
bool listed_file(const fs::directory_entry& entry) {
  std::error_code error;
  const bool plain = entry.is_regular_file(error) && !entry.is_symlink(error);
  return plain && !import_settings::is_sidecar(entry.path());
}

std::vector<std::string> folder_tags(const fs::path& relative) {
  std::vector<std::string> tags;
  for (const fs::path& part : relative.parent_path()) tags.push_back(part.string());
  return tags;
}

AssetEntry entry_of(const KindFolder& kind, const fs::path& folder, const fs::path& file) {
  const fs::path relative = file.lexically_relative(folder);
  return {(fs::path(kind.folder) / relative).generic_string(), kind.kind, folder_tags(relative)};
}

// Whether a walk of a folder goes on: it did not fail, has files left, and has not yet found one
// more than it keeps (which tells it the folder held more).
bool keeps_reading(const fs::recursive_directory_iterator& files, const std::error_code& error, std::size_t found,
                   std::size_t most) {
  return !error && files != fs::recursive_directory_iterator() && found <= most;
}

// Takes the file a walk is at as an asset; a hidden one is left out, and so is what a hidden folder holds.
void visit(fs::recursive_directory_iterator& files, const KindFolder& kind, const fs::path& folder,
           std::vector<AssetEntry>& assets) {
  if (hidden(files->path())) {
    files.disable_recursion_pending();
    return;
  }
  if (listed_file(*files)) assets.push_back(entry_of(kind, folder, files->path()));
}

// Adds a kind's assets, at most `most` of them: true when its folder held more.
bool add_kind(const fs::path& game_dir, const KindFolder& kind, std::size_t most, std::vector<AssetEntry>& assets) {
  const fs::path folder = game_dir / kind.folder;
  std::error_code error;
  if (fs::is_symlink(folder, error)) return false;
  fs::recursive_directory_iterator files(folder, fs::directory_options::skip_permission_denied, error);
  const std::size_t before = assets.size();
  for (; keeps_reading(files, error, assets.size() - before, most); files.increment(error))
    visit(files, kind, folder, assets);
  if (assets.size() - before <= most) return false;
  assets.pop_back();
  return true;
}

bool blank(char letter) { return letter == ' ' || letter == '\t'; }
bool capital(char letter) { return letter >= 'A' && letter <= 'Z'; }
bool name_letter(char letter) {
  return capital(letter) || (letter >= 'a' && letter <= 'z') || (letter >= '0' && letter <= '9') || letter == '_';
}

// The constant path at the start of `text` ("Game::Items"), or nothing when it does not start
// with one: a segment starts with a capital, as a class or module name must.
// Takes one segment of a constant path at `taken`: false when none starts there, a segment
// starting with a capital as a class or module name must.
bool take_segment(std::string_view text, std::size_t& taken) {
  if (taken >= text.size() || !capital(text[taken])) return false;
  while (taken < text.size() && name_letter(text[taken])) ++taken;
  return true;
}

// The constant path at the start of `text`, advancing `taken` past it, or nothing when none
// starts there. A leading `::` is taken but not kept ("::Game::Items" is "Game::Items").
std::optional<std::string> take_constant_path(std::string_view text, std::size_t& taken) {
  constexpr std::string_view kScope = "::";
  std::size_t at = text.rfind(kScope, 0) == 0 ? kScope.size() : 0;
  const std::size_t start = at;
  bool segment = take_segment(text, at);
  while (segment && text.substr(at, kScope.size()) == kScope) {
    at += kScope.size();
    segment = take_segment(text, at);
  }
  if (!segment) return std::nullopt;
  taken = at;
  return std::string(text.substr(start, at - start));
}

std::optional<std::string> constant_path(std::string_view text) {
  std::size_t taken = 0;
  return take_constant_path(text, taken);
}

std::string_view skip_blanks(std::string_view text) {
  while (!text.empty() && blank(text.front())) text.remove_prefix(1);
  return text;
}

// What follows a maker of classes at the start of `text` ("Class", "::Struct", "Module"),
// or nothing when none starts there.
std::optional<std::string_view> after_maker(std::string_view text) {
  constexpr std::string_view kMakers[] = {"Class", "Struct", "Module"};
  constexpr std::string_view kScope = "::";
  text = skip_blanks(text);
  if (text.rfind(kScope, 0) == 0) text.remove_prefix(kScope.size());
  for (const std::string_view maker : kMakers) {
    if (text.rfind(maker, 0) == 0) return skip_blanks(text.substr(maker.size()));
  }
  return std::nullopt;
}

// Whether `rest`, what followed a maker, calls its `new` (".new", "::new(...)"): `Class.newer`
// and `Class.new?` are other calls; what follows `new` here is its arguments, a block, a chain
// (`.freeze`), a comment, or the line's end.
bool calls_new(std::string_view rest) {
  constexpr std::string_view kScope = "::";
  constexpr std::string_view kNew = "new";
  if (!rest.empty() && rest.front() == '.') {
    rest.remove_prefix(1);
  } else if (rest.rfind(kScope, 0) == 0) {
    rest.remove_prefix(kScope.size());
  } else {
    return false;
  }
  rest = skip_blanks(rest);
  if (rest.rfind(kNew, 0) != 0) return false;
  rest.remove_prefix(kNew.size());
  return rest.empty() || (!name_letter(rest.front()) && rest.front() != '?' && rest.front() != '!');
}

// Whether `text` starts by making a class, struct or module: `Class.new`, `Struct.new(:x)`,
// `::Module.new` and the like. Another constant's `new` (`Foo::Class.new`, `Behaviour.new`)
// makes an instance for all this reader knows, so it is not one.
bool makes_a_class(std::string_view text) {
  const std::optional<std::string_view> rest = after_maker(text);
  return rest && calls_new(*rest);
}

// Takes an assignment's `=` (or `||=`) off the front of `rest`: false when what is there only
// compares (`==`, `=~`) or matches (`=>`), which defines nothing.
bool take_assignment(std::string_view& rest) {
  constexpr std::string_view kOrAssign = "||=";
  rest = skip_blanks(rest);
  if (rest.rfind(kOrAssign, 0) == 0) {
    rest.remove_prefix(kOrAssign.size());
    return true;
  }
  const bool plain = !rest.empty() && rest.front() == '=' &&
                     (rest.size() == 1 || (rest[1] != '=' && rest[1] != '~' && rest[1] != '>'));
  if (plain) rest.remove_prefix(1);
  return plain;
}

// Whether what is left of a line ends the statement on it: nothing, a comment, or a `;`
// (what follows that is another statement, not part of this one).
bool ends_statement(std::string_view rest) {
  rest = skip_blanks(rest);
  return rest.empty() || rest.front() == '#' || rest.front() == ';';
}

// Whether `text` is a bare constant path and nothing else of the statement ("Other",
// "Game::Items::Sword", "::TopHelper", each maybe with a comment after it): an alias, so the
// name assigned it is defined here. A call on it (`Other.new`, `Other.freeze`), an operator
// (`Other || Fallback`) or anything else after it makes something else, for all this reader
// knows, so it is not one.
bool aliases_a_constant(std::string_view text) {
  text = skip_blanks(text);
  std::size_t taken = 0;
  return take_constant_path(text, taken).has_value() && ends_statement(text.substr(taken));
}

// The names one line assigns from a maker above ("Helper = Class.new(Super) do",
// "Game::Point = Struct.new(:x, :y)", "Lazy ||= Module.new") or by aliasing another constant
// ("Helper = Other", "Game::Helper = Ns::Other"), a chain of them included
// ("Twin = Pair = Class.new", "Twin = Pair = Other"): empty when the line assigns a constant
// anything else.
std::vector<std::string> assigned_on_line(std::string_view line) {
  std::vector<std::string> names;
  std::string_view rest = skip_blanks(line);
  while (true) {
    std::size_t taken = 0;
    const std::optional<std::string> name = take_constant_path(rest, taken);
    if (!name) return {};
    rest = rest.substr(taken);
    if (!take_assignment(rest)) return {};
    names.push_back(*name);
    if (makes_a_class(rest) || aliases_a_constant(rest)) return names;
    rest = skip_blanks(rest);  // a chain's next constant, or nothing this reader knows
  }
}

// The names one line of a script defines ("class OrcBrain < Behaviour", "module Game::Items",
// "Helper = Class.new", "Helper = Other"), or none: `class << self`, a comment and a name made
// another way define none here.
std::vector<std::string> defined_on_line(std::string_view line) {
  constexpr std::string_view kWords[] = {"class", "module"};
  line = skip_blanks(line);
  for (const std::string_view word : kWords) {
    if (line.rfind(word, 0) != 0) continue;
    const std::string_view rest = line.substr(word.size());
    if (rest.empty() || !blank(rest.front())) return {};
    const std::optional<std::string> name = constant_path(skip_blanks(rest));
    return name ? std::vector<std::string>{*name} : std::vector<std::string>{};
  }
  return assigned_on_line(line);
}

// Whether a line is a Ruby block comment's edge ("=begin", "=end") at the start of the line.
bool block_comment_edge(std::string_view line, std::string_view edge) {
  return line.rfind(edge, 0) == 0 && (line.size() == edge.size() || blank(line[edge.size()]));
}

// The next line of `text`, taken off its front.
std::string_view take_line(std::string_view& text) {
  const std::size_t end = text.find('\n');
  std::string_view line = text.substr(0, end);
  text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
  if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
  return line;
}

// Keeps the names a line defines, each once, while there is room for them.
void keep_defined(std::vector<std::string>& names, std::string_view line) {
  for (const std::string& name : defined_on_line(line)) {
    if (names.size() < kMostInsideNames && std::find(names.begin(), names.end(), name) == names.end())
      names.push_back(name);
  }
}

// Reads one line of a script for the name it defines: false at `__END__`, where Ruby stops.
// A line inside a block comment defines nothing, as Ruby reads it.
bool read_line(std::vector<std::string>& names, bool& commented, std::string_view line) {
  if (commented) {
    commented = !block_comment_edge(line, "=end");
  } else if (line == "__END__") {
    return false;
  } else if (block_comment_edge(line, "=begin")) {
    commented = true;
  } else {
    keep_defined(names, line);
  }
  return true;
}

// The class and module names a script's text defines, each once, in order. Nothing is run.
std::vector<std::string> defined_names(std::string_view text) {
  std::vector<std::string> names;
  bool commented = false;
  while (!text.empty() && names.size() < kMostInsideNames && read_line(names, commented, take_line(text))) {
  }
  return names;
}

// The names a script file defines, from at most `kMostScriptBytesRead` bytes of it: a longer
// file's last line read may be cut in half, so it is left out rather than half-read.
std::vector<std::string> script_defined_names(const fs::path& file) {
  if (lowered(file.extension().string()) != ".rb") return {};
  std::ifstream script(file, std::ios::binary);
  if (!script) return {};
  std::string text(kMostScriptBytesRead, '\0');
  script.read(text.data(), static_cast<std::streamsize>(text.size()));
  text.resize(static_cast<std::size_t>(script.gcount()));
  char past = '\0';
  if (script.get(past)) {
    const std::size_t whole = text.rfind('\n');
    text.resize(whole == std::string::npos ? 0 : whole + 1);
  }
  return defined_names(text);
}

// Reads `bytes` of `file` from where it stands, or nothing when it holds fewer.
std::optional<std::string> read_bytes(std::ifstream& file, std::size_t bytes) {
  std::string text(bytes, '\0');
  file.read(text.data(), static_cast<std::streamsize>(text.size()));
  if (static_cast<std::size_t>(file.gcount()) != bytes) return std::nullopt;
  return text;
}

// A little-endian word of a `.glb` header, at `at` in it.
std::uint32_t glb_word(const std::string& header, std::size_t at) {
  constexpr std::size_t kBitsPerByte = 8;
  std::uint32_t word = 0;
  for (std::size_t byte = 0; byte < sizeof(word); ++byte)
    word |= static_cast<std::uint32_t>(static_cast<unsigned char>(header[at + byte])) << (byte * kBitsPerByte);
  return word;
}

// A `.gltf` file whole, or nothing when it is past `kMostModelBytesRead` bytes: a search does
// not load a model.
std::optional<std::string> gltf_json(std::ifstream& model) {
  model.seekg(0, std::ios::end);
  const std::streamoff size = model.tellg();
  if (size < 0 || static_cast<std::size_t>(size) > kMostModelBytesRead) return std::nullopt;
  model.seekg(0);
  return read_bytes(model, static_cast<std::size_t>(size));
}

// A `.glb` file's first chunk when that chunk is its JSON, or nothing when it is not, or is
// past `kMostModelBytesRead` bytes.
std::optional<std::string> glb_json(std::ifstream& model) {
  // Magic, version and length, then its first chunk's length and kind.
  constexpr std::size_t kHeaderBytes = 20;
  constexpr std::size_t kChunkLengthAt = 12;
  constexpr std::size_t kChunkKindAt = 16;
  constexpr std::size_t kWordBytes = 4;
  const std::optional<std::string> header = read_bytes(model, kHeaderBytes);
  if (!header || header->compare(0, kWordBytes, "glTF") != 0 || header->compare(kChunkKindAt, kWordBytes, "JSON") != 0)
    return std::nullopt;
  const std::uint32_t chunk = glb_word(*header, kChunkLengthAt);
  if (chunk > kMostModelBytesRead) return std::nullopt;
  return read_bytes(model, chunk);
}

// The glTF JSON of a model file, or nothing when it is not one this reader takes.
std::optional<std::string> model_json(const fs::path& file) {
  const std::string extension = lowered(file.extension().string());
  if (extension != ".glb" && extension != ".gltf") return std::nullopt;
  std::ifstream model(file, std::ios::binary);
  if (!model) return std::nullopt;
  return extension == ".gltf" ? gltf_json(model) : glb_json(model);
}

// A named thing's name in its glTF (a mesh, a material, a node, an animation, an image, a
// skin, a camera, a punctual light), or nothing when it has none worth listing.
std::optional<std::string> gltf_name(const nlohmann::json& thing) {
  if (!thing.is_object() || !thing.contains("name") || !thing["name"].is_string()) return std::nullopt;
  std::string name = thing["name"].get<std::string>();
  if (name.empty()) return std::nullopt;
  return name;
}

// Keeps the names of the things in one glTF array, each once, while there is room for them.
void keep_names_of(std::vector<std::string>& names, const nlohmann::json& things) {
  if (!things.is_array()) return;
  for (const nlohmann::json& thing : things) {
    if (names.size() >= kMostInsideNames) break;
    const std::optional<std::string> name = gltf_name(thing);
    if (name && std::find(names.begin(), names.end(), *name) == names.end()) names.push_back(*name);
  }
}

// Keeps the names of one kind of thing in a glTF (`meshes`, `materials`, `nodes`,
// `animations`, `images`, `skins`, `cameras`).
void keep_gltf_names(std::vector<std::string>& names, const nlohmann::json& gltf, const char* kind) {
  if (gltf.contains(kind)) keep_names_of(names, gltf[kind]);
}

// The punctual lights a glTF holds, under its `KHR_lights_punctual` extension, or nothing
// when it holds none this reader takes.
const nlohmann::json* punctual_lights(const nlohmann::json& gltf) {
  if (!gltf.contains("extensions") || !gltf["extensions"].is_object()) return nullptr;
  const nlohmann::json& extensions = gltf["extensions"];
  if (!extensions.contains("KHR_lights_punctual") || !extensions["KHR_lights_punctual"].is_object()) return nullptr;
  const nlohmann::json& punctual = extensions["KHR_lights_punctual"];
  return punctual.contains("lights") ? &punctual["lights"] : nullptr;
}

// The names inside a glTF: its meshes', its materials', its nodes', its animations', its
// images', its skins', its cameras' and its punctual lights', each once, in that order and
// the order it holds them.
std::vector<std::string> model_names_of(const nlohmann::json& gltf) {
  std::vector<std::string> names;
  for (const char* kind : {"meshes", "materials", "nodes", "animations", "images", "skins", "cameras"})
    keep_gltf_names(names, gltf, kind);
  if (const nlohmann::json* lights = punctual_lights(gltf)) keep_names_of(names, *lights);
  return names;
}

// The names inside a model file: a file that is no glTF this reader takes gives none.
std::vector<std::string> model_inside_names(const fs::path& file) {
  const std::optional<std::string> text = model_json(file);
  if (!text) return {};
  const nlohmann::json gltf = nlohmann::json::parse(*text, nullptr, false);
  if (!gltf.is_object()) return {};
  return model_names_of(gltf);
}

// The names inside an asset that has them: a script's definitions, a model's own names.
void fill_inside_names(const fs::path& game_dir, AssetEntry& asset) {
  if (asset.kind == AssetKind::Script) asset.inside = script_defined_names(game_dir / asset.path);
  if (asset.kind == AssetKind::Model || asset.kind == AssetKind::Prefab)
    asset.inside = model_inside_names(game_dir / asset.path);
}

SearchFields asset_fields(const AssetEntry& asset) {
  return {fs::path(asset.path).stem().string(), asset.tags, asset.path, asset.inside};
}

bool of_asked_kind(const AssetEntry& asset, const AssetQuery& query) {
  return !query.kind || asset.kind == *query.kind;
}

// A query's words and tag in small letters, the words apart: made once for a whole search.
struct PreparedQuery {
  std::vector<std::string> words;
  std::optional<std::string> tag;
};

PreparedQuery prepared(const AssetQuery& query) {
  PreparedQuery ready{split_words(query.words), std::nullopt};
  if (query.tag) ready.tag = lowered(*query.tag);
  return ready;
}

bool has_asked_tag(const SearchFields& low, const PreparedQuery& query) {
  return !query.tag || has_tag(low.tags, *query.tag);
}

// How well every (lowercase) word matches lowercase fields: 0 when one of them matches nothing.
int words_score(const SearchFields& low, const std::vector<std::string>& words) {
  if (words.empty()) return kEveryMatch;
  int score = 0;
  for (const std::string& word : words) {
    const int added = word_score(low, word);
    if (added == kNoMatch) return kNoMatch;
    score += added;
  }
  return score;
}

int asset_score(const AssetEntry& asset, const AssetQuery& query, const PreparedQuery& ready) {
  if (!of_asked_kind(asset, query)) return kNoMatch;
  const SearchFields low = lowered_fields(asset_fields(asset));
  return has_asked_tag(low, ready) ? words_score(low, ready.words) : kNoMatch;
}

template <typename Found>
struct Scored {
  int score = kNoMatch;
  std::string key;  // what ties are ordered by
  const Found* found = nullptr;
};

template <typename Found>
bool better(const Scored<Found>& a, const Scored<Found>& b) {
  if (a.score != b.score) return a.score > b.score;
  return a.key < b.key;
}

template <typename Found>
SearchResult<Found> ranked(std::vector<Scored<Found>> scored, std::size_t limit) {
  std::sort(scored.begin(), scored.end(), better<Found>);
  SearchResult<Found> result;
  result.matched = scored.size();
  const std::size_t shown = limit == kNoSearchLimit ? scored.size() : std::min(limit, scored.size());
  for (std::size_t index = 0; index < shown; ++index) result.found.push_back(*scored[index].found);
  return result;
}

}  // namespace

const char* kind_word(AssetKind kind) {
  for (const KindFolder& known : kKindFolders) {
    if (known.kind == kind) return known.word;
  }
  return kKindFolders[0].word;
}

std::optional<AssetKind> kind_named(const std::string& word) {
  for (const KindFolder& known : kKindFolders) {
    if (lowered(word) == known.word) return known.kind;
  }
  return std::nullopt;
}

std::string kind_words(const std::string& separator) {
  std::string words;
  for (const KindFolder& known : kKindFolders) words += (words.empty() ? "" : separator) + known.word;
  return words;
}

GameAssets game_assets(const fs::path& game_dir, std::size_t most_of_a_kind) {
  GameAssets assets;
  for (const KindFolder& kind : kKindFolders) {
    if (add_kind(game_dir, kind, most_of_a_kind, assets.entries)) assets.cut_short.push_back(kind.kind);
  }
  for (AssetEntry& asset : assets.entries) fill_inside_names(game_dir, asset);
  std::sort(assets.entries.begin(), assets.entries.end(),
            [](const AssetEntry& a, const AssetEntry& b) { return a.path < b.path; });
  return assets;
}

const char* kind_folder(AssetKind kind) {
  for (const KindFolder& known : kKindFolders) {
    if (known.kind == kind) return known.folder;
  }
  return kKindFolders[0].folder;
}

int match_score(const SearchFields& fields, const std::string& words) {
  return words_score(lowered_fields(fields), split_words(words));
}

SearchResult<AssetEntry> search_assets(const std::vector<AssetEntry>& assets, const AssetQuery& query) {
  const PreparedQuery ready = prepared(query);
  std::vector<Scored<AssetEntry>> scored;
  for (const AssetEntry& asset : assets) {
    const int score = asset_score(asset, query, ready);
    if (score != kNoMatch) scored.push_back({score, asset.path, &asset});
  }
  return ranked(std::move(scored), query.limit);
}

SearchResult<GameTemplate> search_templates(const std::vector<GameTemplate>& templates, const std::string& words,
                                            std::size_t limit) {
  const std::vector<std::string> wanted = split_words(words);
  std::vector<Scored<GameTemplate>> scored;
  for (const GameTemplate& made : templates) {
    const int score = words_score(lowered_fields({made.name, {}, made.description}), wanted);
    if (score != kNoMatch) scored.push_back({score, made.name, &made});
  }
  return ranked(std::move(scored), limit);
}

}  // namespace redgem::tools
