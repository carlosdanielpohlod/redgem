// Reading the system test a game's app is asked to play on a device, and writing how it went.

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <string>

#include "core/files.hpp"
#include "testing/device_test.hpp"
#include "temp_dirs.hpp"

using namespace redgem;
using namespace redgem::testing;

namespace {

constexpr int kFailedCode = 1;

// The folder adb asks a test in, removed when the test ends.
struct AskingFolder {
  std::filesystem::path dir = redgem::test::temp_root() / "redgem-device-test";
  AskingFolder() {
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
  }
  ~AskingFolder() { std::filesystem::remove_all(dir); }
  AskingFolder(const AskingFolder&) = delete;
  AskingFolder& operator=(const AskingFolder&) = delete;

  void write(const std::string& name, const std::string& text) const { std::ofstream(dir / name) << text; }
  void ask(const std::string& line) const { write(kDeviceTestRequestFile, line); }
};

// What reading the request says is wrong with it.
std::string problem_of(const AskingFolder& folder) {
  std::string error;
  CHECK_FALSE(read_device_test_request(folder.dir, error).has_value());
  return error;
}

}  // namespace

TEST_CASE("with no test asked for, the app plays the game") {
  const AskingFolder folder;
  std::string error;
  CHECK_FALSE(read_device_test_request(folder.dir, error).has_value());
  CHECK(error.empty());
  CHECK_FALSE(read_device_test_request(folder.dir / "missing", error).has_value());
  CHECK(error.empty());
}

TEST_CASE("the test asked for is the file beside the request that its line names") {
  const AskingFolder folder;
  folder.write("jump_test.rb", "SystemTest.define { |t| }\n");
  folder.ask("  jump_test.rb \r\nignored\n");
  std::string error;
  const auto request = read_device_test_request(folder.dir, error);
  REQUIRE_MESSAGE(request.has_value(), error);
  CHECK(request->test_file == folder.dir / "jump_test.rb");
}

TEST_CASE("a request that names no test the app can play is refused, saying why") {
  const AskingFolder folder;
  folder.write("notes.txt", "");
  folder.ask("\n");
  CHECK(problem_of(folder).find("names no test") != std::string::npos);
  folder.ask("../jump_test.rb");
  CHECK(problem_of(folder).find("beside") != std::string::npos);
  folder.ask("tests/jump_test.rb");
  CHECK(problem_of(folder).find("beside") != std::string::npos);
  folder.ask("notes.txt");
  CHECK(problem_of(folder).find("Ruby") != std::string::npos);
  folder.ask("missing_test.rb");
  CHECK(problem_of(folder).find("no test file") != std::string::npos);
}

TEST_CASE("a device test's result is written whole, its exit code on the first line") {
  const AskingFolder folder;
  std::string error;
  REQUIRE_MESSAGE(write_device_test_result(folder.dir, kFailedCode, error), error);
  const auto text = read_text_file(folder.dir / kDeviceTestResultFile, error);
  REQUIRE(text.has_value());
  CHECK(*text == "exit=" + std::to_string(kFailedCode) + "\n");
  CHECK_FALSE(std::filesystem::exists(folder.dir / (std::string(kDeviceTestResultFile) + ".part")));
  CHECK_FALSE(write_device_test_result(folder.dir / "missing", kFailedCode, error));
  CHECK_FALSE(error.empty());
}
