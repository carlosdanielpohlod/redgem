#include "app/android/android_play.hpp"

namespace redgem::android {

int play_game(android_app* app, const std::filesystem::path& game) { return play_reporting_crashes(app, game); }

}  // namespace redgem::android
