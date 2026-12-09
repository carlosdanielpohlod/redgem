#pragma once

// Secret text (a private key in PEM text): read, written and freed so that no copy of it is left
// in memory unwiped, as far as the program's own buffers go.

#include <filesystem>
#include <string>
#include <utility>

namespace redgem::net {

// Overwrites every byte of `text` with zeros (writes the compiler keeps), leaving it as long.
void wipe(std::string& text);

// A text that is wiped as it is freed. Moves only: a copy would be another to wipe.
class SecretText {
 public:
  SecretText() = default;
  explicit SecretText(std::string text) : text_(std::move(text)) {}
  ~SecretText() { wipe(text_); }
  SecretText(SecretText&& other) noexcept : text_(std::move(other.text_)) {}
  SecretText& operator=(SecretText&& other) noexcept;
  SecretText(const SecretText&) = delete;
  SecretText& operator=(const SecretText&) = delete;

  const std::string& text() const { return text_; }
  std::string& text() { return text_; }

 private:
  std::string text_;
};

// Reads a whole file into `into` with no buffer of the stream's own between: false, with
// `error`, when it cannot be read.
bool read_secret_file(const std::filesystem::path& file, SecretText& into, std::string& error);

// Writes a file only its owner may read (made so before anything is in it), with no buffer of the
// stream's own between.
bool write_secret_file(const std::filesystem::path& file, const std::string& text, std::string& error);

}  // namespace redgem::net
