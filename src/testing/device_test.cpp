#include "testing/device_test.hpp"

#include <system_error>

#include "core/exit_codes.hpp"
#include "core/files.hpp"
#include "core/log.hpp"
#include "testing/system_test.hpp"

namespace redgem::testing {
namespace {

constexpr const char* kRubyExtension = ".rb";
constexpr const char* kResultPrefix = "exit=";
constexpr const char* kPartSuffix = ".part";
constexpr const char* kShotsFolder = "shots";  // the test's t.screenshot pictures
constexpr const char* kWorkFolder = "work";    // its save, settings and notes
constexpr const char* kSpaces = " \t\r\n";

// The first line of a text, without the spaces around it.
std::string first_line(const std::string& text) {
  const std::string line = text.substr(0, text.find('\n'));
  const auto first = line.find_first_not_of(kSpaces);
  if (first == std::string::npos) return {};
  return line.substr(first, line.find_last_not_of(kSpaces) - first + 1);
}

// Whether a name is a file's own, with no folder in it (nor one above).
bool plain_file_name(const std::filesystem::path& name) {
  return !name.empty() && name == name.filename() && name != "." && name != "..";
}

// What is wrong with the test a request names; empty when nothing is.
std::string problem_with(const std::filesystem::path& folder, const std::filesystem::path& name) {
  if (name.empty()) return std::string(kDeviceTestRequestFile) + " names no test";
  if (!plain_file_name(name)) return "the test must be a file beside " + std::string(kDeviceTestRequestFile);
  if (name.extension() != kRubyExtension) return "the test must be a Ruby file: " + name.string();
  std::error_code ignored;
  if (!std::filesystem::is_regular_file(folder / name, ignored)) return "no test file " + (folder / name).string();
  return {};
}

}  // namespace

std::optional<DeviceTestRequest> read_device_test_request(const std::filesystem::path& folder, std::string& error) {
  const std::filesystem::path request = folder / kDeviceTestRequestFile;
  std::error_code ignored;
  if (!std::filesystem::exists(request, ignored)) return std::nullopt;
  const auto text = read_text_file(request, error);
  if (!text) return std::nullopt;
  const std::filesystem::path name = first_line(*text);
  error = problem_with(folder, name);
  if (!error.empty()) return std::nullopt;
  return DeviceTestRequest{folder / name};
}

bool write_device_test_result(const std::filesystem::path& folder, int exit_code, std::string& error) {
  const std::filesystem::path result = folder / kDeviceTestResultFile;
  const std::filesystem::path part = result.string() + kPartSuffix;
  if (!write_text_file(part, kResultPrefix + std::to_string(exit_code) + "\n", error)) return false;
  std::error_code renamed;
  std::filesystem::rename(part, result, renamed);
  if (renamed) error = "cannot write " + result.string() + ": " + renamed.message();
  return !renamed;
}

int run_device_test(const std::filesystem::path& game, const std::filesystem::path& folder,
                    const DeviceTestRequest& request) {
  SystemTestOptions options;
  options.game_dir = game;
  options.test_file = request.test_file;
  options.screenshot_dir = folder / kShotsFolder;
  options.work_dir = folder / kWorkFolder;
  const int code = run_system_test(options);
  std::string error;
  if (!write_device_test_result(folder, code, error)) log::error(error);
  log::info("redgem-test: " + request.test_file.filename().string() + (code == kExitSuccess ? " passed" : " failed"));
  return code;
}

}  // namespace redgem::testing
