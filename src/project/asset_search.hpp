#pragma once

// Finding things by a few words, for coding assistants and the command line: a game's assets
// (its models, textures, sounds, scripts and prefabs) and the templates new games start from.
//
// An asset's kind is the folder of the game it is in (models/, images/, sounds/, scripts/,
// prefabs/), and its tags are the names of the folders under that one it sits in
// (models/enemies/orc.glb is a model tagged "enemies"): a game has no other place to keep tags.
// A script is also known by the class and module names it defines, read from its `class` and
// `module` lines, its `Class.new`/`Struct.new`/`Module.new` assignments and its one-line
// aliases of another constant (`Helper = Other`) without running it, so a search for a class
// finds the script that defines it. A model (a prefab too) is also known by the names inside
// it (its meshes, materials, nodes, animations, images, skins, cameras and punctual lights),
// read from its glTF without loading it.
// Every word of a search must match; the best matches come first: a name that is the word, then
// one that starts with it, a name inside it that is it, a name that holds it, a name inside it
// that starts with it, a tag that is the word, a name inside it that holds it, and last the rest
// of the path (or a template's description) that holds it. Case does not matter.

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "project/game_templates.hpp"

namespace redgem::tools {

enum class AssetKind { Model, Texture, Sound, Script, Prefab };

// What a search shows when it is not told how many: the best twenty.
inline constexpr std::size_t kDefaultSearchLimit = 20;
// A search that lists everything it finds: its limit.
inline constexpr std::size_t kNoSearchLimit = 0;
// A kind's folder is read no further than this many files: a search answers, it does not walk a disk.
inline constexpr std::size_t kMostAssetsOfAKind = 10000;
// A script is read no further than this many bytes for the names it defines.
inline constexpr std::size_t kMostScriptBytesRead = 256 * 1024;
// A model's glTF is read no further than this many bytes for the names inside it: a `.gltf`
// file whole, or a `.glb` file's JSON chunk. One past that is known by its file name alone.
inline constexpr std::size_t kMostModelBytesRead = 8 * 1024 * 1024;

// An asset of a game.
struct AssetEntry {
  std::string path;  // inside the game, '/' between folders: "models/enemies/orc.glb"
  AssetKind kind = AssetKind::Model;
  std::vector<std::string> tags;  // the folders under its kind's folder, outermost first
  // The names inside it: a script's class and module names ("OrcBrain", "Game::Items"), a
  // model's (or prefab's) mesh, material, node, animation, image, skin, camera and punctual
  // light names, each once in the order its file holds them; empty for every other kind, and
  // for a file that could not be read as one.
  std::vector<std::string> inside = {};
};

// What to look for. Empty words find everything (of that kind and tag).
struct AssetQuery {
  std::string words;
  std::optional<AssetKind> kind;
  std::optional<std::string> tag;
  std::size_t limit = kDefaultSearchLimit;  // kNoSearchLimit: all of them
};

// What a search found, best first, and how many matched in all (before the limit).
template <typename Found>
struct SearchResult {
  std::vector<Found> found;
  std::size_t matched = 0;
};

// The word a kind is called by ("model", "texture", "sound", "script", "prefab"), and back.
const char* kind_word(AssetKind kind);
std::optional<AssetKind> kind_named(const std::string& word);
// The folder of a game a kind's assets are in ("models", "images"...).
const char* kind_folder(AssetKind kind);
// Every kind's word, between `separator`s: "model|texture|...".
std::string kind_words(const std::string& separator);

// A game's assets, by path, and the kinds whose folder held more than were read.
struct GameAssets {
  std::vector<AssetEntry> entries;
  std::vector<AssetKind> cut_short;
};

// Every asset of a game, at most `most_of_a_kind` of each kind (the rest of a kind's folder is
// left unread, and the kind is in `cut_short`). Links and hidden files (".name") are left out.
// A kept script (a `.rb` file under scripts/) is read, up to `kMostScriptBytesRead` bytes, for
// the class and module names it defines (a `class`/`module` line, a constant assigned from
// `Class.new`, `Struct.new` or `Module.new` on one line, or a constant aliased from another
// constant on one line); it is never run. A kept model or prefab (a `.glb` or `.gltf` file) is
// read, up to `kMostModelBytesRead` bytes of its glTF, for the names of its meshes, materials,
// nodes, animations, images, skins, cameras and punctual lights; it is never loaded.
GameAssets game_assets(const std::filesystem::path& game_dir, std::size_t most_of_a_kind = kMostAssetsOfAKind);

SearchResult<AssetEntry> search_assets(const std::vector<AssetEntry>& assets, const AssetQuery& query);
SearchResult<GameTemplate> search_templates(const std::vector<GameTemplate>& templates, const std::string& words,
                                            std::size_t limit);

// How well a name, its tags and the rest of its text match every one of `words`: 0 when one
// of them matches nothing. (Exposed for its tests.)
struct SearchFields {
  std::string name;
  std::vector<std::string> tags;
  std::string text;
  std::vector<std::string> inside = {};  // names inside it (a script's classes, a model's own), if any
};
int match_score(const SearchFields& fields, const std::string& words);

}  // namespace redgem::tools
