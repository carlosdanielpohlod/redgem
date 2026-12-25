// Searching a game's assets and the templates by words, for assistants and the command line:
// what an asset is and is tagged, which matches come first, and what the filters and limits do.

#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "core/exit_codes.hpp"
#include "project/asset_search.hpp"
#include "project/mcp_tools.hpp"
#include "project/search_command.hpp"
#include "project/tool_commands.hpp"
#include "temp_dirs.hpp"

using namespace redgem;
using namespace redgem::tools;
namespace fs = std::filesystem;

namespace {

// The files of a small game, every kind of asset, some in folders and some hidden.
const std::vector<std::string> kGameFiles = {
    "scene.glb",      "models/enemies/orc.glb", "models/orc_boss.glb", "models/.hidden.glb",   "models/.git/x.glb",
    "images/orc.png", "images/ui/button.png",   "sounds/hit.wav",      "scripts/orc_brain.rb", "prefabs/door.glb",
    "notes/orc.txt",
};
constexpr std::size_t kListedAssets = 7;  // the files above in an asset folder, not hidden
constexpr std::size_t kOrcMatches = 4;
constexpr std::size_t kOne = 1;

// A game of those files, gone with the test.
class SmallGame {
 public:
  explicit SmallGame(const std::string& name) : dir_(redgem::test::temp_root() / ("redgem_asset_search_" + name)) {
    fs::remove_all(dir_);
    for (const std::string& file : kGameFiles) {
      fs::create_directories((dir_ / file).parent_path());
      std::ofstream(dir_ / file) << file;
    }
  }
  ~SmallGame() { fs::remove_all(dir_); }
  SmallGame(const SmallGame&) = delete;
  SmallGame& operator=(const SmallGame&) = delete;

  const fs::path& dir() const { return dir_; }

 private:
  fs::path dir_;
};

std::vector<std::string> paths(const SearchResult<AssetEntry>& result) {
  std::vector<std::string> found;
  for (const AssetEntry& asset : result.found) found.push_back(asset.path);
  return found;
}

const AssetEntry& asset_at(const std::vector<AssetEntry>& assets, const std::string& path) {
  for (const AssetEntry& asset : assets) {
    if (asset.path == path) return asset;
  }
  FAIL("no asset " << path);
  return assets.front();
}

ToolResult tool(std::vector<std::string> words) {
  const auto result = run_tool_command(words);
  REQUIRE(result.has_value());
  return *result;
}

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

void write(const SmallGame& game, const std::string& file, const std::string& text) {
  fs::create_directories((game.dir() / file).parent_path());
  std::ofstream(game.dir() / file) << text;
}

// A `.glb` file holding `json` as its JSON chunk (padded with spaces, as glTF pads it), and
// nothing after it: the names inside it are all a search reads of it.
void write_glb(const SmallGame& game, const std::string& file, std::string json) {
  while (json.size() % 4 != 0) json += ' ';
  const auto word = [](std::uint32_t value) {
    std::string bytes;
    for (int byte = 0; byte < 4; ++byte) bytes += static_cast<char>((value >> (byte * 8)) & 0xff);
    return bytes;
  };
  constexpr std::uint32_t kVersion = 2;
  constexpr std::size_t kHeaderBytes = 20;
  write(game, file,
        "glTF" + word(kVersion) + word(static_cast<std::uint32_t>(kHeaderBytes + json.size())) +
            word(static_cast<std::uint32_t>(json.size())) + "JSON" + json);
}

}  // namespace

TEST_CASE("a word scores best as the whole name, then its start, inside it, a tag, and the rest") {
  const SearchFields orc{"Orc", {"enemies"}, "models/enemies/orc.glb"};
  const SearchFields boss{"orc_boss", {}, "models/orc_boss.glb"};
  const SearchFields brute{"brute_orc", {}, "models/brute_orc.glb"};
  const SearchFields tagged{"grunt", {"Orc"}, "models/orc/grunt.glb"};
  const SearchFields pathed{"grunt", {}, "models/orcish/grunt.glb"};
  CHECK(match_score(orc, "orc") > match_score(boss, "orc"));
  CHECK(match_score(boss, "orc") > match_score(brute, "orc"));
  CHECK(match_score(brute, "orc") > match_score(tagged, "orc"));
  CHECK(match_score(tagged, "orc") > match_score(pathed, "orc"));
  CHECK(match_score(pathed, "orc") > 0);
}

TEST_CASE("every word of a search must match, in any case, and no words match everything") {
  const SearchFields boss{"orc_boss", {"enemies"}, "models/enemies/orc_boss.glb"};
  CHECK(match_score(boss, "ORC Enemies") > match_score(boss, "orc"));
  CHECK(match_score(boss, "orc dragon") == 0);
  CHECK(match_score(boss, "") > 0);
  CHECK(match_score(boss, "   ") == match_score(boss, ""));
}

TEST_CASE("a game's assets are the files of its asset folders, kind by folder and tagged by subfolder") {
  const SmallGame game("listing");
  const std::vector<AssetEntry> assets = game_assets(game.dir()).entries;
  CHECK(assets.size() == kListedAssets);
  const AssetEntry orc = asset_at(assets, "models/enemies/orc.glb");
  CHECK(orc.kind == AssetKind::Model);
  CHECK(orc.tags == std::vector<std::string>{"enemies"});
  CHECK(asset_at(assets, "images/ui/button.png").kind == AssetKind::Texture);
  CHECK(asset_at(assets, "sounds/hit.wav").kind == AssetKind::Sound);
  CHECK(asset_at(assets, "scripts/orc_brain.rb").kind == AssetKind::Script);
  CHECK(asset_at(assets, "prefabs/door.glb").kind == AssetKind::Prefab);
  CHECK(asset_at(assets, "models/orc_boss.glb").tags.empty());
}

TEST_CASE("asset searches rank the best match first, then by path, and filter by kind and tag") {
  const SmallGame game("ranking");
  const std::vector<AssetEntry> assets = game_assets(game.dir()).entries;
  const auto orc = search_assets(assets, {"orc", std::nullopt, std::nullopt, kNoSearchLimit});
  CHECK(paths(orc) == std::vector<std::string>{"images/orc.png", "models/enemies/orc.glb", "models/orc_boss.glb",
                                               "scripts/orc_brain.rb"});
  CHECK(orc.matched == kOrcMatches);
  const auto models = search_assets(assets, {"orc", AssetKind::Model, std::nullopt, kNoSearchLimit});
  CHECK(paths(models) == std::vector<std::string>{"models/enemies/orc.glb", "models/orc_boss.glb"});
  const auto tagged = search_assets(assets, {"", std::nullopt, std::string("ENEMIES"), kNoSearchLimit});
  CHECK(paths(tagged) == std::vector<std::string>{"models/enemies/orc.glb"});
  const auto limited = search_assets(assets, {"orc", std::nullopt, std::nullopt, kOne});
  CHECK(limited.found.size() == kOne);
  CHECK(limited.matched == kOrcMatches);
}

TEST_CASE("a script is found by the class and module names it defines") {
  const SmallGame game("defined");
  write(game, "scripts/enemies/brain.rb",
        "# class Ghost\n"
        "module Enemies\n"
        "  class OrcBrain < Behaviour\n"
        "    class << self\n"
        "    end\n"
        "  end\n"
        "end\n"
        "=begin\n"
        "class Buried\n"
        "=end\n"
        "Helper = Class.new\n"
        "__END__\n"
        "class AfterEnd\n");
  write(game, "scripts/items.rb", "module Game::Items\nend\nclass Game::Items::Sword\nend\n");
  const std::vector<AssetEntry> assets = game_assets(game.dir()).entries;
  CHECK(asset_at(assets, "scripts/enemies/brain.rb").inside ==
        std::vector<std::string>{"Enemies", "OrcBrain", "Helper"});
  CHECK(asset_at(assets, "scripts/items.rb").inside == std::vector<std::string>{"Game::Items", "Game::Items::Sword"});
  CHECK(asset_at(assets, "models/enemies/orc.glb").inside.empty());
  const auto by_class = search_assets(assets, {"OrcBrain", std::nullopt, std::nullopt, kNoSearchLimit});
  CHECK(paths(by_class) == std::vector<std::string>{"scripts/enemies/brain.rb"});
  const auto by_words = search_assets(assets, {"enemies orcbrain", AssetKind::Script, std::nullopt, kNoSearchLimit});
  CHECK(paths(by_words) == std::vector<std::string>{"scripts/enemies/brain.rb"});
  const auto by_path = search_assets(assets, {"Game::Items::Sword", std::nullopt, std::nullopt, kNoSearchLimit});
  CHECK(paths(by_path) == std::vector<std::string>{"scripts/items.rb"});
  CHECK(paths(search_assets(assets, {"sword", std::nullopt, std::nullopt, kNoSearchLimit})) ==
        std::vector<std::string>{"scripts/items.rb"});
  for (const char* not_defined : {"Ghost", "Buried", "AfterEnd"}) {
    CHECK(search_assets(assets, {not_defined, std::nullopt, std::nullopt, kNoSearchLimit}).found.empty());
  }
  const ToolResult found = tool({kAssetsCommand, game.dir().string(), "OrcBrain"});
  CHECK(found.out == "script scripts/enemies/brain.rb\n");
}

TEST_CASE("a script is found by constants it assigns from Class.new, Struct.new and Module.new") {
  const SmallGame game("assigned");
  write(game, "scripts/made.rb",
        "module Game\n"
        "  OrcBrain = Class.new(Behaviour) do\n"
        "  end\n"
        "  Point = Struct.new(:x, :y)\n"
        "  Items = Module.new\n"
        "  Game::Sword = ::Class.new\n"
        "  ::TopHelper = Struct.new :name\n"
        "  Lazy ||= Class.new\n"
        "  Twin = Pair = Class.new\n"
        "  Frozen = Class.new.freeze\n"
        "end\n"
        "# Ghost = Class.new\n"
        "helper = Class.new\n"
        "Instance = Behaviour.new\n"
        "Compared == Class.new\n"
        "Namespaced = Foo::Class.new\n"
        "Newer = Class.newer\n"
        "Quoted = \"Class.new\"\n"
        "=begin\n"
        "Buried = Class.new\n"
        "=end\n"
        "__END__\n"
        "AfterEnd = Class.new\n");
  const std::vector<AssetEntry> assets = game_assets(game.dir()).entries;
  CHECK(asset_at(assets, "scripts/made.rb").inside == std::vector<std::string>{"Game", "OrcBrain", "Point", "Items",
                                                                               "Game::Sword", "TopHelper", "Lazy",
                                                                               "Twin", "Pair", "Frozen"});
  for (const char* assigned : {"OrcBrain", "Point", "Items", "TopHelper", "Lazy", "Pair"}) {
    CHECK(paths(search_assets(assets, {assigned, AssetKind::Script, std::nullopt, kNoSearchLimit})) ==
          std::vector<std::string>{"scripts/made.rb"});
  }
  for (const char* not_defined :
       {"Ghost", "Instance", "Compared", "Namespaced", "Newer", "Quoted", "Buried", "AfterEnd"}) {
    CHECK(search_assets(assets, {not_defined, std::nullopt, std::nullopt, kNoSearchLimit}).found.empty());
  }
  const ToolResult found = tool({kAssetsCommand, game.dir().string(), "Point"});
  CHECK(found.out == "script scripts/made.rb\n");
}

TEST_CASE("a script is found by constants it aliases from another constant on one line") {
  const SmallGame game("aliases");
  write(game, "scripts/aliases.rb",
        "Helper = OrcBrain\n"
        "Game::SwordHelper = Game::Items::Sword\n"
        "::TopHelper = ::OrcBrain\n"
        "Lazy ||= OrcBrain\n"
        "Twin = Pair = OrcBrain\n"
        "Noted = OrcBrain # the brain\n"
        "Ended = OrcBrain; Helper\n"
        "# Ghost = OrcBrain\n"
        "Instance = OrcBrain.new\n"
        "Frozen = OrcBrain.freeze\n"
        "Fallback = OrcBrain || OtherBrain\n"
        "Chosen = OrcBrain ? OrcBrain : OtherBrain\n"
        "NamespacedCall = Game::Items::Sword.new\n"
        "ChainTwin = ChainPair = OrcBrain.new\n"
        "lower = OrcBrain\n"
        "Quoted = \"OrcBrain\"\n"
        "Split =\n"
        "  OrcBrain\n"
        "Compared == OrcBrain\n"
        "=begin\n"
        "Buried = OrcBrain\n"
        "=end\n"
        "__END__\n"
        "AfterEnd = OrcBrain\n");
  const std::vector<AssetEntry> assets = game_assets(game.dir()).entries;
  CHECK(asset_at(assets, "scripts/aliases.rb").inside ==
        std::vector<std::string>{"Helper", "Game::SwordHelper", "TopHelper", "Lazy", "Twin", "Pair", "Noted", "Ended"});
  for (const char* aliased : {"Helper", "SwordHelper", "TopHelper", "Lazy", "Pair", "Noted", "Ended"}) {
    CHECK(paths(search_assets(assets, {aliased, AssetKind::Script, std::nullopt, kNoSearchLimit})) ==
          std::vector<std::string>{"scripts/aliases.rb"});
  }
  for (const char* not_defined : {"Ghost", "Instance", "Frozen", "Fallback", "Chosen", "NamespacedCall", "ChainTwin",
                                  "ChainPair", "Quoted", "Split", "Compared", "Buried", "AfterEnd"}) {
    CHECK(search_assets(assets, {not_defined, std::nullopt, std::nullopt, kNoSearchLimit}).found.empty());
  }
  const ToolResult found = tool({kAssetsCommand, game.dir().string(), "Helper"});
  CHECK(found.out == "script scripts/aliases.rb\n");
}

TEST_CASE(
    "a model is found by the names inside it: meshes, materials, nodes, animations, images, skins, cameras "
    "and punctual lights") {
  const SmallGame game("meshes");
  write_glb(game, "models/enemies/orc.glb",
            R"({"meshes":[{"name":"OrcBody"},{"name":"OrcAxe"},{"name":"OrcBody"},{}],)"
            R"("materials":[{"name":"OrcSkin"},{"name":"OrcBody"},{"name":""}],)"
            R"("nodes":[{"name":"OrcRoot"},{}],"animations":[{"name":"OrcRoar"},{"name":"OrcSkin"}],)"
            R"("images":[{"name":"OrcFace"},{}],"skins":[{"name":"OrcSkeleton"}],)"
            R"("cameras":[{"name":"OrcCam"}],"textures":[{"name":"OrcTexture"}],)"
            R"("extensions":{"KHR_lights_punctual":{"lights":[{"name":"OrcTorch"},{"name":"OrcSkin"},{}]}}})");
  write(game, "models/tower.gltf",
        R"({"meshes":[{"name":"TowerTop"}],"materials":[{"name":"TowerStone"}],)"
        R"("nodes":[{"name":"TowerRoot"}],"animations":[{"name":"BellSwing"}],)"
        R"("images":[{"name":"TowerFlag"}],"skins":[{"name":"TowerRig"}],)"
        R"("cameras":[{"name":"TowerCam"}],)"
        R"("extensions":{"KHR_lights_punctual":{"lights":[{"name":"BellLamp"}]}}})");
  write(game, "models/statue.gltf",
        R"({"materials":[{"name":"Marble"}],"extensions":{"KHR_lights_punctual":{"lights":"StatueLamp"}}})");
  write_glb(game, "prefabs/door.glb", R"({"meshes":[{"name":"DoorLeaf"}],"animations":[{"name":"DoorCreak"}]})");
  write(game, "models/broken.glb", "not a model at all");
  const std::vector<AssetEntry> assets = game_assets(game.dir()).entries;
  CHECK(asset_at(assets, "models/enemies/orc.glb").inside ==
        std::vector<std::string>{"OrcBody", "OrcAxe", "OrcSkin", "OrcRoot", "OrcRoar", "OrcFace", "OrcSkeleton",
                                 "OrcCam", "OrcTorch"});
  CHECK(asset_at(assets, "models/tower.gltf").inside == std::vector<std::string>{"TowerTop", "TowerStone", "TowerRoot",
                                                                                 "BellSwing", "TowerFlag", "TowerRig",
                                                                                 "TowerCam", "BellLamp"});
  CHECK(asset_at(assets, "models/statue.gltf").inside == std::vector<std::string>{"Marble"});
  CHECK(asset_at(assets, "prefabs/door.glb").inside == std::vector<std::string>{"DoorLeaf", "DoorCreak"});
  CHECK(asset_at(assets, "models/broken.glb").inside.empty());
  for (const char* inside :
       {"OrcAxe", "OrcSkin", "OrcRoot", "OrcRoar", "OrcFace", "OrcSkeleton", "OrcCam", "OrcTorch"}) {
    CHECK(paths(search_assets(assets, {inside, std::nullopt, std::nullopt, kNoSearchLimit})) ==
          std::vector<std::string>{"models/enemies/orc.glb"});
  }
  CHECK(paths(search_assets(assets, {"tower top", std::nullopt, std::nullopt, kNoSearchLimit})) ==
        std::vector<std::string>{"models/tower.gltf"});
  CHECK(paths(search_assets(assets, {"TowerTop", AssetKind::Model, std::nullopt, kNoSearchLimit})) ==
        std::vector<std::string>{"models/tower.gltf"});
  for (const char* inside : {"TowerStone", "TowerRoot", "BellSwing", "TowerFlag", "TowerRig", "TowerCam", "BellLamp"}) {
    CHECK(paths(search_assets(assets, {inside, AssetKind::Model, std::nullopt, kNoSearchLimit})) ==
          std::vector<std::string>{"models/tower.gltf"});
  }
  CHECK(paths(search_assets(assets, {"Marble", std::nullopt, std::nullopt, kNoSearchLimit})) ==
        std::vector<std::string>{"models/statue.gltf"});
  // What else is inside a model is not searched: its textures, say, and a malformed
  // punctual-lights extension gives no light names.
  CHECK(search_assets(assets, {"OrcTexture", std::nullopt, std::nullopt, kNoSearchLimit}).found.empty());
  CHECK(search_assets(assets, {"StatueLamp", std::nullopt, std::nullopt, kNoSearchLimit}).found.empty());
  const ToolResult found = tool({kAssetsCommand, game.dir().string(), "DoorCreak"});
  CHECK(found.out == "prefab prefabs/door.glb\n");
}

TEST_CASE("a name inside scores below a file name and above a tag") {
  const SearchFields starts{"orc_boss", {}, "models/orc_boss.glb"};
  const SearchFields inside{"brain", {}, "scripts/brain.rb", {"Orc"}};
  const SearchFields holds{"brute_orc", {}, "models/brute_orc.glb"};
  const SearchFields inside_starts{"brain", {}, "scripts/brain.rb", {"OrcBrain"}};
  const SearchFields tagged{"grunt", {"Orc"}, "models/orc/grunt.glb"};
  const SearchFields inside_holds{"brain", {}, "scripts/brain.rb", {"BruteOrc"}};
  const SearchFields pathed{"grunt", {}, "models/orcish/grunt.glb"};
  CHECK(match_score(starts, "orc") > match_score(inside, "orc"));
  CHECK(match_score(inside, "orc") > match_score(holds, "orc"));
  CHECK(match_score(holds, "orc") > match_score(inside_starts, "orc"));
  CHECK(match_score(inside_starts, "orc") > match_score(tagged, "orc"));
  CHECK(match_score(tagged, "orc") > match_score(inside_holds, "orc"));
  CHECK(match_score(inside_holds, "orc") > match_score(pathed, "orc"));
}

TEST_CASE("only the first part of a long script is read for the names it defines") {
  const SmallGame game("long-script");
  write(game, "scripts/big.rb", "class EarlyBird\n" + std::string(kMostScriptBytesRead, '#') + "\nclass LateBird\n");
  const std::vector<AssetEntry> assets = game_assets(game.dir()).entries;
  CHECK(asset_at(assets, "scripts/big.rb").inside == std::vector<std::string>{"EarlyBird"});
  CHECK(paths(search_assets(assets, {"EarlyBird", std::nullopt, std::nullopt, kNoSearchLimit})) ==
        std::vector<std::string>{"scripts/big.rb"});
  CHECK(search_assets(assets, {"LateBird", std::nullopt, std::nullopt, kNoSearchLimit}).found.empty());
}

TEST_CASE("a kind's folder with more files than are read says so, and keeps as many as are read") {
  const SmallGame game("cut-short");
  const GameAssets all = game_assets(game.dir());
  CHECK(all.cut_short.empty());
  const GameAssets one_each = game_assets(game.dir(), kOne);
  CHECK(one_each.cut_short == std::vector<AssetKind>{AssetKind::Model, AssetKind::Texture});
  const auto models = std::count_if(one_each.entries.begin(), one_each.entries.end(),
                                    [](const AssetEntry& asset) { return asset.kind == AssetKind::Model; });
  CHECK(models == static_cast<std::ptrdiff_t>(kOne));
  CHECK(std::string(kind_folder(AssetKind::Texture)) == "images");
}

TEST_CASE("kinds are named by one word each") {
  CHECK(kind_named("Texture") == AssetKind::Texture);
  CHECK_FALSE(kind_named("mesh").has_value());
  CHECK(std::string(kind_word(AssetKind::Prefab)) == "prefab");
  CHECK(kind_words("|") == "model|texture|sound|script|prefab");
}

TEST_CASE("template searches rank names before descriptions") {
  const std::vector<GameTemplate> templates = {
      {"racer", "Drive a car around a track", "car"},
      {"car-park", "Park between the lines", "car"},
      {"puzzle", "Slide tiles; no car", "grid"},
  };
  const auto found = search_templates(templates, "car", kNoSearchLimit);
  REQUIRE(found.found.size() == templates.size());
  CHECK(found.found[0].name == "car-park");
  CHECK(found.found[1].name == "puzzle");
  CHECK(found.found[2].name == "racer");
  CHECK(search_templates(templates, "boat", kNoSearchLimit).found.empty());
}

TEST_CASE("redgem assets and redgem templates answer a line per match") {
  const SmallGame game("command");
  const ToolResult models = tool({kAssetsCommand, game.dir().string(), "orc", "--kind", "model"});
  CHECK_MESSAGE(models.exit_code == kExitSuccess, models.err);
  CHECK(models.out == "model models/enemies/orc.glb\nmodel models/orc_boss.glb\n");
  const ToolResult limited = tool({kAssetsCommand, game.dir().string(), "orc", "--limit", "1"});
  CHECK(has(limited.out, "+3 more not shown"));
  CHECK(has(tool({kAssetsCommand, game.dir().string(), "dragon"}).out, "no asset matches"));
  CHECK(tool({kAssetsCommand, game.dir().string(), "--kind", "mesh"}).exit_code == kExitUsage);
  CHECK(tool({kAssetsCommand, game.dir().string(), "--limit", "1.5"}).exit_code == kExitUsage);
  CHECK(tool({kAssetsCommand, (game.dir() / "models").string()}).exit_code == kExitFailure);
  CHECK(tool({kAssetsCommand}).exit_code == kExitUsage);
  const ToolResult platformer = tool({kTemplatesCommand, "platformer"});
  CHECK(platformer.out.rfind("platformer: ", 0) == 0);
  CHECK(has(tool({kTemplatesCommand, "zzzz"}).out, "the templates are: "));
}

TEST_CASE("redgem assets says which folder held more files than it searched") {
  const SmallGame game("crowded");
  for (std::size_t index = 0; index <= kMostAssetsOfAKind; ++index) {
    std::ofstream(game.dir() / "sounds" / ("step_" + std::to_string(index) + ".wav")).close();
  }
  const ToolResult crowded = tool({kAssetsCommand, game.dir().string(), "orc"});
  CHECK_MESSAGE(crowded.exit_code == kExitSuccess, crowded.err);
  CHECK(has(crowded.out, "sounds/ holds more than " + std::to_string(kMostAssetsOfAKind) + " files"));
  CHECK_FALSE(has(crowded.out, "models/ holds more"));
}

TEST_CASE("MCP asset_search and template_search answer from the game and the templates") {
  const SmallGame game("mcp");
  mcp::Options options;
  options.game = game.dir();
  options.read_only = true;
  const mcp::Json assets = mcp::invoke(options, "asset_search", {{"query", "door"}, {"kind", "prefab"}});
  CHECK_FALSE(assets["isError"].get<bool>());
  CHECK(assets["content"][0]["text"] == "prefab prefabs/door.glb\n");
  write(game, "scripts/orc_brain.rb", "class OrcBrain < Behaviour\nend\n");
  const mcp::Json by_class = mcp::invoke(options, "asset_search", {{"query", "OrcBrain"}, {"kind", "script"}});
  CHECK(by_class["content"][0]["text"] == "script scripts/orc_brain.rb\n");
  const mcp::Json templates = mcp::invoke(options, "template_search", {{"query", "platformer"}});
  CHECK(templates["content"][0]["text"].get<std::string>().rfind("platformer: ", 0) == 0);
  CHECK_THROWS_AS(mcp::invoke(options, "asset_search", {{"kind", "mesh"}}), std::invalid_argument);
}
