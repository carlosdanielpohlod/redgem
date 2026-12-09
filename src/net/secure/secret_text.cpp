// Secret text: wiped before it is freed, and read and written past the streams' own buffers.

#include "net/secure/secret_text.hpp"

#include <mbedtls/platform_util.h>

#include <cstdint>
#include <fstream>
#include <system_error>

namespace redgem::net {

namespace {

// Opens a stream with no buffer of its own (set before it opens, as libstdc++ and libc++ ask: the
// engine's builds use one or the other, MinGW's for Windows too).
template <typename Stream>
void open_unbuffered(Stream& stream, const std::filesystem::path& file, std::ios::openmode mode) {
  stream.rdbuf()->pubsetbuf(nullptr, 0);
  stream.open(file, mode);
}

// (What `into` held is wiped and let go first: a larger assign would free it unwiped.)
bool read_whole(std::ifstream& in, std::string& into, std::uintmax_t size) {
  wipe(into);
  into.clear();
  into.shrink_to_fit();
  into.assign(static_cast<std::size_t>(size), '\0');
  in.read(into.data(), static_cast<std::streamsize>(into.size()));
  return in.gcount() == static_cast<std::streamsize>(into.size());
}

}  // namespace

void wipe(std::string& text) { mbedtls_platform_zeroize(text.data(), text.size()); }

SecretText& SecretText::operator=(SecretText&& other) noexcept {
  if (this == &other) return *this;
  wipe(text_);
  text_ = std::move(other.text_);
  return *this;
}

bool read_secret_file(const std::filesystem::path& file, SecretText& into, std::string& error) {
  std::error_code size_error;
  const std::uintmax_t size = std::filesystem::file_size(file, size_error);
  std::ifstream in;
  if (!size_error) open_unbuffered(in, file, std::ios::binary);
  if (!size_error && in && read_whole(in, into.text(), size)) return true;
  wipe(into.text());
  error = "cannot read " + file.string() + (size_error ? ": " + size_error.message() : "");
  return false;
}

bool write_secret_file(const std::filesystem::path& file, const std::string& text, std::string& error) {
  std::ofstream(file).close();
  std::error_code ignored;  // (where the system has no such permissions, the file is as the folder makes it)
  std::filesystem::permissions(file, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
                               std::filesystem::perm_options::replace, ignored);
  std::ofstream out;
  open_unbuffered(out, file, std::ios::binary | std::ios::trunc);
  if (out) out.write(text.data(), static_cast<std::streamsize>(text.size()));
  out.close();
  if (out) return true;
  error = "cannot write " + file.string();
  return false;
}

}  // namespace redgem::net
