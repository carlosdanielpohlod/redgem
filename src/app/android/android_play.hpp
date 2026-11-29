#pragma once

// How the Android player plays the game it unpacked (app/android/android_main.cpp): as a shipped
// game (android_play.cpp), or, in the test runtime only, a system test when one is asked for
// (android_test_play.cpp, see testing/device_test.hpp). Which one is linked in is the build's
// choice (REDGEM_ANDROID_TEST_RUNTIME in src/CMakeLists.txt).

#include <filesystem>

struct android_app;

namespace redgem::android {

// Plays the unpacked game; returns the exit code.
int play_game(android_app* app, const std::filesystem::path& game);
// Plays it with the crash handling a shipped game has: a crash writes its report in the game's
// folder of the app's storage (crashes/, beside its save) and in the system's log, and the next run
// says in the log that the one before crashed (see app/crash_report.hpp).
int play_reporting_crashes(android_app* app, const std::filesystem::path& game);

}  // namespace redgem::android
