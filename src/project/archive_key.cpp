#include "project/archive_key.hpp"

#include <cctype>
#include <cstdio>
#include <system_error>

#include "core/files.hpp"
#include "core/game_archive.hpp"

namespace redgem {
namespace {

constexpr std::size_t kKeyDigits = 16;  // hex digits of a 64-bit key
constexpr int kHexBase = 16;

bool all_hex(const std::string& text) {
  for (const char letter : text) {
    if (std::isxdigit(static_cast<unsigned char>(letter)) == 0) return false;
  }
  return true;
}

// The key a file's text writes, without the line's end; nothing for any other text.
std::optional<std::uint64_t> key_in(std::string text) {
  while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())) != 0) text.pop_back();
  if (text.size() != kKeyDigits || !all_hex(text)) return std::nullopt;
  const std::uint64_t key = std::stoull(text, nullptr, kHexBase);
  if (key == kPlainArchiveKey) return std::nullopt;
  return key;
}

std::string hex_of(std::uint64_t key) {
  char digits[kKeyDigits + 1] = {};
  std::snprintf(digits, sizeof(digits), "%016llx", static_cast<unsigned long long>(key));
  return digits;
}

std::optional<std::uint64_t> new_key_in(const std::filesystem::path& file, std::string& error) {
  const std::uint64_t key = new_archive_key();
  if (!write_text_file(file, hex_of(key) + "\n", error)) return std::nullopt;
  return key;
}

}  // namespace

std::optional<std::uint64_t> game_archive_key(const std::filesystem::path& game_dir, std::string& error) {
  const std::filesystem::path file = game_dir / kArchiveKeyFile;
  std::error_code fs_error;
  if (!std::filesystem::exists(file, fs_error)) return new_key_in(file, error);
  const auto text = read_text_file(file, error);
  if (!text) return std::nullopt;
  const auto key = key_in(*text);
  if (!key) error = file.string() + " holds no archive key (16 hex digits, not all zero): fix it or remove it";
  return key;
}

}  // namespace redgem
