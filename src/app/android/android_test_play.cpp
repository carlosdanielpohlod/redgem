// The test runtime's way to play (see app/android/android_play.hpp): the system test asked for in
// the app's shared files folder (testing/device_test.hpp), or the game when none is.

#include <android_native_app_glue.h>

#include <filesystem>
#include <optional>
#include <string>

#include "app/android/android_play.hpp"
#include "app/game_texts.hpp"
#include "core/exit_codes.hpp"
#include "core/log.hpp"
#include "testing/device_test.hpp"
#include "testing/testing_texts.hpp"

namespace redgem::android {
namespace {

// Where adb asks for a test: the app's own folder of the shared storage. Empty when the device
// gives the app none.
std::filesystem::path test_folder(const android_app* app) {
  const char* shared = app->activity->externalDataPath;
  if (shared == nullptr) return {};
  return std::filesystem::path(shared) / testing::kDeviceTestFolder;
}

// A request that names no test it can play fails the run, with the reason in the log and the result.
int refuse(const std::filesystem::path& folder, const std::string& problem) {
  log::error("redgem-test: " + problem);
  std::string error;
  if (!testing::write_device_test_result(folder, kExitFailure, error)) log::error(error);
  return kExitFailure;
}

}  // namespace

int play_game(android_app* app, const std::filesystem::path& game) {
  const std::filesystem::path folder = test_folder(app);
  std::string problem;
  const auto request =
      folder.empty() ? std::optional<testing::DeviceTestRequest>{} : testing::read_device_test_request(folder, problem);
  if (!problem.empty()) return refuse(folder, problem);
  if (!request) return play_reporting_crashes(app, game);
  add_game_texts();
  testing::add_testing_texts();
  return testing::run_device_test(game, folder, *request);
}

}  // namespace redgem::android
