// Where a program named by the user (an agent's command) is on this machine.

#include "editor/agent/program_search.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <future>
#include <iterator>
#include <sstream>
#include <system_error>

#include "core/platform.hpp"
#include "editor/agent/child_process.hpp"

namespace redgem::agent {
namespace {

namespace fs = std::filesystem;

constexpr const char* kPathVariable = "PATH";
constexpr const char* kHomeVariable = "HOME";
#ifdef _WIN32
constexpr const char* kExtensionsVariable = "PATHEXT";
constexpr const char* kDefaultExtensions = ".COM;.EXE;.BAT;.CMD";
// (Windows programs started from the Start menu get the PATH the user set: nothing more to search.)
constexpr bool kLooksBeyondPath = false;
#else
constexpr bool kLooksBeyondPath = true;
constexpr const char* kShellVariable = "SHELL";
// A login, interactive shell reads the files that set the user's PATH (.profile, .bashrc, .zshrc).
constexpr const char* kLoginShellArguments[] = {"-l", "-i", "-c"};
constexpr const char* kPathMarker = "REDGEM_LOGIN_PATH=";
constexpr auto kLoginShellWait = std::chrono::seconds(3);  // a shell slower to start is not waited for
constexpr std::size_t kReadChunk = 4096;
#endif

// Where nvm keeps each Node.js version (each with its bin folder), under the home folder.
constexpr const char* kNvmVersions = ".nvm/versions/node";
constexpr const char* kVersionBin = "bin";
// The other folders Node.js and its programs are installed into: under the home folder, then the
// system's.
constexpr const char* kHomeFolders[] = {".asdf/shims", ".volta/bin", ".local/share/fnm/aliases/default/bin",
                                        ".npm-global/bin"};
constexpr const char* kSystemFolders[] = {"/opt/homebrew/bin", "/usr/local/bin"};

std::vector<std::string> split(const std::string& text, char separator) {
  std::vector<std::string> parts;
  std::stringstream stream(text);
  std::string part;
  while (std::getline(stream, part, separator)) {
    if (!part.empty()) parts.push_back(part);
  }
  return parts;
}

std::string joined(const std::vector<std::string>& parts) {
  std::string text;
  for (const std::string& part : parts) {
    if (!text.empty()) text += kSearchPathSeparator;
    text += part;
  }
  return text;
}

// A name with a folder in it ("./agent", "/usr/bin/agent") is looked for there alone.
bool names_a_folder(const std::string& program) { return fs::path(program).has_parent_path(); }

// A bare name not on PATH may still be in the folders a terminal's PATH would have.
bool searched_beyond_path(const std::string& program) {
  return kLooksBeyondPath && !program.empty() && !names_a_folder(program);
}

bool not_a_digit(unsigned char letter) { return std::isdigit(letter) == 0; }

// "v20.11.0" as {20, 11, 0}.
std::vector<int> version_numbers(std::string name) {
  std::replace_if(name.begin(), name.end(), not_a_digit, ' ');
  std::istringstream numbers(name);
  return {std::istream_iterator<int>(numbers), std::istream_iterator<int>()};
}

void add_home_folders(std::vector<std::string>& folders, const fs::path& home, const FolderLister& subfolders) {
  if (home.empty()) return;
  const fs::path versions = home / kNvmVersions;
  for (const std::string& version : newest_first(subfolders(versions))) {
    folders.push_back((versions / version / kVersionBin).string());
  }
  for (const char* folder : kHomeFolders) folders.push_back((home / folder).string());
}

std::vector<std::string> subfolders_here(const fs::path& folder) {
  std::vector<std::string> names;
  std::error_code error;
  for (fs::directory_iterator entry(folder, error), end; !error && entry != end; entry.increment(error)) {
    if (entry->is_directory(error)) names.push_back(entry->path().filename().string());
  }
  return names;
}

// The first of `base` + each extension that can be started.
fs::path with_an_extension(const fs::path& base, const std::vector<std::string>& extensions,
                           const ProgramTest& runnable) {
  for (const std::string& extension : extensions) {
    fs::path candidate = base;
    candidate += extension;
    if (runnable(candidate)) return candidate;
  }
  return {};
}

#ifdef _WIN32
std::vector<std::string> this_systems_extensions() {
  const std::string listed = platform::environment(kExtensionsVariable);
  // (The name as given comes last: npm puts a shell script without an extension beside its .cmd,
  // which Windows cannot start.)
  std::vector<std::string> extensions = split(listed.empty() ? kDefaultExtensions : listed, kSearchPathSeparator);
  extensions.emplace_back("");
  return extensions;
}

bool runnable_here(const fs::path& file) {
  std::error_code error;
  return fs::is_regular_file(file, error);
}

std::string login_path() { return ""; }
#else
std::vector<std::string> this_systems_extensions() { return {""}; }

bool runnable_here(const fs::path& file) {
  std::error_code error;
  const fs::perms owner_runs = fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec;
  return fs::is_regular_file(file, error) && (fs::status(file, error).permissions() & owner_runs) != fs::perms::none;
}

ProgramCall login_shell_call(const std::string& shell) {
  ProgramCall call{shell, {std::begin(kLoginShellArguments), std::end(kLoginShellArguments)}, {}};
  call.arguments.push_back(std::string("printf '") + kPathMarker + "%s' \"$PATH\"");
  return call;
}

std::string all_output(ChildProcess& shell) {
  std::string text;
  std::array<char, kReadChunk> buffer{};
  for (std::size_t got = 0; (got = shell.read_output(buffer.data(), buffer.size())) > 0;)
    text.append(buffer.data(), got);
  return text;
}

// (What it says on its standard error is not needed, but a full pipe would stop it.)
void drain_errors(ChildProcess& shell) {
  std::array<char, kReadChunk> buffer{};
  while (shell.read_errors(buffer.data(), buffer.size()) > 0) {
  }
}

// The PATH the user's login shell sets up; empty when it cannot tell in time.
std::string login_shell_path() {
  const std::string shell = platform::environment(kShellVariable);
  if (!names_a_folder(shell)) return "";  // (a bare name would be looked for here again)
  std::string error;
  const std::unique_ptr<ChildProcess> child = ChildProcess::start(login_shell_call(shell), error);
  if (!child) return "";
  auto errors = std::async(std::launch::async, [&child] { drain_errors(*child); });
  auto output = std::async(std::launch::async, [&child] { return all_output(*child); });
  output.wait_for(kLoginShellWait);
  child->stop();  // (done, or too slow; what its start-up files left running goes with it)
  errors.wait();
  return text_after_marker(output.get(), kPathMarker);
}

// Asked of the shell once, the first time a program is not on PATH.
std::string login_path() {
  static const std::string path = login_shell_path();
  return path;
}
#endif

fs::path find_on(const std::string& program, const std::string& search_path) {
  return find_program_in(program, search_path, kSearchPathSeparator, this_systems_extensions(), runnable_here);
}

}  // namespace

std::vector<std::string> newest_first(std::vector<std::string> versions) {
  std::sort(versions.begin(), versions.end(),
            [](const std::string& a, const std::string& b) { return version_numbers(a) > version_numbers(b); });
  return versions;
}

std::string extra_search_path(const std::string& login_path, const fs::path& home, const FolderLister& subfolders) {
  std::vector<std::string> folders = split(login_path, kSearchPathSeparator);
  add_home_folders(folders, home, subfolders);
  folders.insert(folders.end(), std::begin(kSystemFolders), std::end(kSystemFolders));
  return joined(folders);
}

std::string text_after_marker(const std::string& output, const std::string& marker) {
  const std::size_t at = output.rfind(marker);
  if (at == std::string::npos) return "";
  const std::string after = output.substr(at + marker.size());
  return after.substr(0, after.find('\n'));
}

bool on_search_path(const fs::path& folder, const std::string& search_path) {
  const std::vector<std::string> folders = split(search_path, kSearchPathSeparator);
  return std::any_of(folders.begin(), folders.end(),
                     [&folder](const std::string& listed) { return fs::path(listed) == folder; });
}

std::string search_path_with(const fs::path& folder, const std::string& search_path) {
  std::vector<std::string> folders{folder.string()};
  const std::vector<std::string> rest = split(search_path, kSearchPathSeparator);
  folders.insert(folders.end(), rest.begin(), rest.end());
  return joined(folders);
}

fs::path find_program_in(const std::string& program, const std::string& search_path, char separator,
                         const std::vector<std::string>& extensions, const ProgramTest& runnable) {
  if (program.empty()) return {};
  if (names_a_folder(program)) return with_an_extension(program, extensions, runnable);
  for (const std::string& folder : split(search_path, separator)) {
    fs::path found = with_an_extension(fs::path(folder) / program, extensions, runnable);
    if (!found.empty()) return found;
  }
  return {};
}

fs::path find_program(const std::string& program) {
  fs::path found = find_on(program, platform::environment(kPathVariable));
  if (!found.empty() || !searched_beyond_path(program)) return found;
  return find_on(program, extra_search_path(login_path(), platform::environment(kHomeVariable), subfolders_here));
}

}  // namespace redgem::agent
