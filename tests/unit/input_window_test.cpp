#include <doctest/doctest.h>

#include <cstdint>

#include "net/input_window.hpp"

using redgem::net::InputWindow;
using redgem::net::kInputWindow;

namespace {

constexpr std::int64_t kFirst = 1;
constexpr std::int64_t kNewer = 4;

}  // namespace

TEST_CASE("an input command is new once, however it came") {
  InputWindow window;
  CHECK(window.take(kFirst));
  CHECK_FALSE(window.take(kFirst));
  CHECK(window.take(kNewer));
  CHECK_FALSE(window.take(kNewer));
}

TEST_CASE("an older command that never came is still new after newer ones") {
  // (The oldest of a burst goes over TCP while the newer ones go over datagrams, and comes last.)
  InputWindow window;
  CHECK(window.take(kNewer));
  CHECK(window.take(kNewer - 1));
  CHECK(window.take(kFirst));
  CHECK_FALSE(window.take(kNewer - 1));
}

TEST_CASE("a command too far behind the newest counts as a repeat, and one with no number always comes in") {
  InputWindow window;
  CHECK(window.take(kFirst + kInputWindow));
  CHECK_FALSE(window.take(kFirst));
  CHECK(window.take(kFirst + 1));  // just inside the window
  CHECK(window.take(0));
  CHECK(window.take(0));
}

TEST_CASE("a jump past the whole window forgets what came before it") {
  InputWindow window;
  CHECK(window.take(kFirst));
  CHECK(window.take(kFirst + 2 * kInputWindow));
  CHECK(window.take(kFirst + kInputWindow + 1));
  CHECK_FALSE(window.take(kFirst + kInputWindow + 1));
}
