#include <doctest/doctest.h>

#include <filesystem>
#include <string>
#include <type_traits>
#include <utility>

#include "net/secure/secret_text.hpp"
#include "temp_dirs.hpp"

using redgem::net::read_secret_file;
using redgem::net::SecretText;
using redgem::net::wipe;
using redgem::net::write_secret_file;

namespace {

const std::string kSecret = "-----BEGIN EC PRIVATE KEY-----\nnot a real key, but long enough\n";

bool all_zeros(const std::string& text) { return text.find_first_not_of('\0') == std::string::npos; }

}  // namespace

TEST_CASE("wiping a text zeroes every byte and keeps its length") {
  std::string text = kSecret;
  wipe(text);
  CHECK(text.size() == kSecret.size());
  CHECK(all_zeros(text));
}

TEST_CASE("a secret text moves its bytes and is never copied") {
  SecretText first(kSecret);
  SecretText second;
  second = std::move(first);
  CHECK(second.text() == kSecret);
  SecretText third(std::move(second));
  CHECK(third.text() == kSecret);
  static_assert(!std::is_copy_constructible_v<SecretText>);
}

TEST_CASE("a secret file is written for its owner alone and read back whole") {
  const std::filesystem::path folder = redgem::test::temp_root() / "redgem-secret-text-test";
  std::filesystem::remove_all(folder);
  std::filesystem::create_directories(folder);
  std::string error;
  REQUIRE_MESSAGE(write_secret_file(folder / "key.pem", kSecret, error), error);
  SecretText read;
  REQUIRE_MESSAGE(read_secret_file(folder / "key.pem", read, error), error);
  CHECK(read.text() == kSecret);
#ifndef _WIN32
  const auto others = std::filesystem::perms::group_all | std::filesystem::perms::others_all;
  CHECK((std::filesystem::status(folder / "key.pem").permissions() & others) == std::filesystem::perms::none);
#endif
  std::filesystem::remove_all(folder);
}

TEST_CASE("a secret file that is not there reads as nothing, saying which") {
  const std::filesystem::path missing = redgem::test::temp_root() / "redgem-secret-text-missing" / "key.pem";
  SecretText read;
  std::string error;
  CHECK_FALSE(read_secret_file(missing, read, error));
  CHECK(read.text().empty());
  CHECK(error.find("key.pem") != std::string::npos);
}
