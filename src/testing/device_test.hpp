#pragma once

// A system test played inside a game's own app, on a phone or an emulator
// (tools/android/run_system_test.sh): the app built with the test runtime looks in a folder adb
// can write to for the test it is asked to play, plays it instead of the game, and leaves its
// result there. Without a test asked for, it plays the game.

#include <filesystem>
#include <optional>
#include <string>

namespace redgem::testing {

// The folder of the app's own files on the device's shared storage the test is asked in
// (Android: /sdcard/Android/data/<app id>/files/redgem-test).
inline constexpr const char* kDeviceTestFolder = "redgem-test";
// Its one line names the test file, which is beside it.
inline constexpr const char* kDeviceTestRequestFile = "run.txt";
// Written once the test ends: "exit=<code>" (0 when it passed).
inline constexpr const char* kDeviceTestResultFile = "result.txt";

struct DeviceTestRequest {
  std::filesystem::path test_file;
};

// The test <folder>/run.txt asks for. None when there is no such file. None with `error` set when
// it names no test that can be played: an empty line, a name with a folder in it, a file that is
// not a Ruby file or is not there.
std::optional<DeviceTestRequest> read_device_test_request(const std::filesystem::path& folder, std::string& error);
// Writes <folder>/result.txt whole (through a file beside it, so that it is never read half
// written).
bool write_device_test_result(const std::filesystem::path& folder, int exit_code, std::string& error);
// Plays the test asked for on the game, writes its result and returns its exit code.
int run_device_test(const std::filesystem::path& game, const std::filesystem::path& folder,
                    const DeviceTestRequest& request);

}  // namespace redgem::testing
