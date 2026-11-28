#include "editor/vcs/repo_files.hpp"

#include <algorithm>
#include <cctype>
#include <iterator>
#include <set>
#include <sstream>

namespace redgem::vcs {
namespace {

constexpr const char* kHeading = "# Added by the RedGem editor";
constexpr const char* kLfsAttributes = " filter=lfs diff=lfs merge=binary -text";

// What the engine and its editor leave in a game's folder that is not the game.
constexpr const char* kIgnored[] = {
    "/build/",             // redgem build's output, when made inside the game
    "*-build/",            // its default folder, "<game>-build"
    ".redgem-build",       // the record a build leaves in its folder
    ".*.recovery",         // the editor's recovery copy of a scene (".scene.glb.recovery")
    ".*.recovery.lock",    // and the lock beside it while an editor has the scene open
    "*.tmp",               // a scene while it is saved
    "*.redgem-writing",    // a file while a coding agent's edit is written
    ".redgem-prefab-*/",   // a prefab while it is made
    ".redgem-apk-stage*",  // an Android build's staging folder and its lock
    ".cache/",             // caches
    "recordings/",         // play recordings
    "screenshots/",        // system tests' pictures
};

constexpr const char* kLfsExtensions[] = {"glb", "gltf", "bin", "png",  "jpg", "jpeg", "webp", "ktx2", "hdr", "exr",
                                          "tga", "wav",  "ogg", "mp3",  "flac", "ttf", "otf",  "mp4",  "webm"};

std::string lowercase(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(),
                 [](unsigned char letter) { return static_cast<char>(std::tolower(letter)); });
  return text;
}

std::set<std::string> lines_of(const std::string& text) {
  std::set<std::string> lines;
  std::istringstream stream(text);
  for (std::string line; std::getline(stream, line);) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    lines.insert(line);
  }
  return lines;
}

std::vector<std::string> missing_from(const std::string& existing, const std::vector<std::string>& wanted) {
  const std::set<std::string> present = lines_of(existing);
  std::vector<std::string> missing;
  std::copy_if(wanted.begin(), wanted.end(), std::back_inserter(missing),
               [&present](const std::string& line) { return present.count(line) == 0; });
  return missing;
}

bool ends_a_line(const std::string& text) { return text.empty() || text.back() == '\n'; }

}  // namespace

const std::vector<std::string>& lfs_extensions() {
  static const std::vector<std::string> extensions(std::begin(kLfsExtensions), std::end(kLfsExtensions));
  return extensions;
}

bool is_lfs_file(const std::filesystem::path& file) {
  const std::string extension = lowercase(file.extension().string());
  if (extension.empty()) return false;
  const std::vector<std::string>& listed = lfs_extensions();
  return std::find(listed.begin(), listed.end(), extension.substr(1)) != listed.end();
}

std::vector<std::string> ignore_lines() { return {std::begin(kIgnored), std::end(kIgnored)}; }

std::vector<std::string> attribute_lines() {
  std::vector<std::string> lines;
  for (const std::string& extension : lfs_extensions()) lines.push_back("*." + extension + kLfsAttributes);
  return lines;
}

std::string with_missing_lines(const std::string& existing, const std::vector<std::string>& wanted) {
  const std::vector<std::string> missing = missing_from(existing, wanted);
  if (missing.empty()) return existing;
  std::string text = existing;
  if (!ends_a_line(text)) text += '\n';
  if (!text.empty()) text += '\n';
  text += std::string(kHeading) + '\n';
  for (const std::string& line : missing) text += line + '\n';
  return text;
}

}  // namespace redgem::vcs
