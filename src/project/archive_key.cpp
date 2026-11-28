#include "project/archive_key.hpp"

#include <cctype>
#include <cstdio>
#include <system_error>

#include "core/files.hpp"
#include "core/log.hpp"
#include "core/game_archive.hpp"

namespace redgem {
namespace {

constexpr std::size_t kKeyDigits = 16;  // hex digits of a 64-bit key
constexpr int kHexBase = 16;
constexpr const char* kPartialSuffix = ".partial-";  // (and a random number: each build its own)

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

// Writes a new key as `file`, unless another build wrote one there first (then that one counts):
// written beside it, then linked into place, which never replaces a file. Where the disk has no
// links, it is moved into place. Why it could not be written, in `error`.
void write_new_key(const std::filesystem::path& file, std::string& error) {
  std::filesystem::path partial = file;
  partial += kPartialSuffix + hex_of(new_archive_key());
  if (!write_text_file(partial, hex_of(new_archive_key()) + "\n", error)) return;
  std::error_code fs_error;
  std::filesystem::create_hard_link(partial, file, fs_error);
  if (fs_error && !std::filesystem::exists(file)) std::filesystem::rename(partial, file, fs_error);
  std::filesystem::remove(partial, fs_error);
}

// The key `file` holds; nothing, with `error`, when it holds none.
std::optional<std::uint64_t> key_from(const std::filesystem::path& file, std::string& error) {
  const auto text = read_text_file(file, error);
  if (!text) return std::nullopt;
  const auto key = key_in(*text);
  if (!key) error = file.string() + " holds no archive key (16 hex digits, not all zero): fix it or remove it";
  return key;
}

// A key for this build alone, when the game's folder cannot keep one: the build works, but its
// archive differs in every byte from the next one.
std::uint64_t one_off_key(const std::filesystem::path& file, const std::string& why) {
  log::warning("cannot keep the archive key in " + file.string() + " (" + why +
               "): this build uses a key of its own, so a store's delta patch sends the whole archive");
  return new_archive_key();
}

}  // namespace

std::optional<std::uint64_t> game_archive_key(const std::filesystem::path& game_dir, std::string& error) {
  const std::filesystem::path file = game_dir / kArchiveKeyFile;
  std::error_code fs_error;
  const bool there = std::filesystem::exists(file, fs_error);
  if (fs_error) {
    error = "cannot look for " + file.string() + ": " + fs_error.message();
    return std::nullopt;
  }
  std::string written;
  if (!there) write_new_key(file, written);
  if (!std::filesystem::exists(file, fs_error)) return one_off_key(file, written);
  return key_from(file, error);
}

}  // namespace redgem
