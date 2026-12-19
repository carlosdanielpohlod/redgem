#include <doctest/doctest.h>

#include <string>

#include "core/string_helpers.hpp"

using redgem::ends_with;
using redgem::lowered;
using redgem::starts_with;

TEST_CASE("lowered puts ASCII letters in small case and leaves the rest") {
  CHECK(lowered("Main Camera") == "main camera");
  CHECK(lowered("ABC xyz 123 .PNG") == "abc xyz 123 .png");
  CHECK(lowered("") == "");
  CHECK(lowered("already small") == "already small");
}

TEST_CASE("starts_with and ends_with, empty and longer parts included") {
  CHECK(starts_with("key:space", "key:"));
  CHECK(starts_with("key:space", ""));
  CHECK(starts_with("", ""));
  CHECK_FALSE(starts_with("key:space", "mouse:"));
  CHECK_FALSE(starts_with("key", "key:space"));
  CHECK(ends_with("hero.rb", ".rb"));
  CHECK(ends_with("hero.rb", ""));
  CHECK(ends_with("", ""));
  CHECK_FALSE(ends_with("hero.rb", ".png"));
  CHECK_FALSE(ends_with(".rb", "hero.rb"));
}
