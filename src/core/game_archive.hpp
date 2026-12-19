#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/game_archive_layout.hpp"

// A built game's files packed into one file (game.rgpak): its scripts, scenes, pictures, sounds,
// fonts and texts, read-only. The format (all numbers little-endian):
//
//   header   (40 bytes)
//     magic         8 bytes   "RGPAK", 0x1A, '\n', 0
//     version       u32       kArchiveVersion
//     entry count   u32
//     table offset  u64       where the table starts (right after the header)
//     table size    u64       its bytes
//     key           u64       the game's obfuscation key; 0: nothing after the header is masked
//   table    (one record per file, in the order they were written)
//     name length   u16       bytes of the name that follows
//     method        u8        0 stored as it is, 1 raw deflate
//     reserved      u8        0
//     crc32         u32       of the file's own bytes (uncompressed)
//     offset        u64       where its data starts, from the start of the archive
//     size          u64       the file's own bytes
//     stored size   u64       the bytes its data takes in the archive (deflated: never more than size;
//                             a file deflate cannot shrink is stored)
//     name          UTF-8, '/' between folders, relative to the game's folder ("scripts/player.rb")
//   data     every file's data, one after another
//
// Obfuscation: with a key, every byte after the header is XORed with a stream: the table's with a
// stream of the key and the byte's place in the archive (archive_layout::mask), each file's data
// with a stream of the key and the file's name, counted from the file's first byte
// (archive_layout::mask_entry). A file that did not change keeps the same bytes from one build to
// the next, so a store's delta patch sends only what changed. The key is in the header, so this is
// no encryption, and a reader who knows the format can undo it: it keeps casual extraction out (an
// archive tool or a hex viewer sees noise), which store and asset licences ask of a shipped game.
// A game keeps one key for all its builds (project/archive_key.hpp; new_archive_key makes it).
//
// What an archive says is never trusted: every size is bounded, every name must be one a game may
// name (see safe_archive_name), and every file's bytes are checked against its CRC32 when the
// archive opens (in pieces, so no file is held whole for the check) and again when read. An
// archive that breaks any rule is refused whole, with a reason naming the damaged file.
namespace redgem {

inline constexpr std::size_t kArchiveMagicBytes = 8;
inline constexpr std::uint8_t kArchiveMagic[kArchiveMagicBytes] = {'R', 'G', 'P', 'A', 'K', 0x1A, '\n', 0};
inline constexpr std::uint32_t kArchiveVersion = 3;
inline constexpr std::uint64_t kArchiveHeaderBytes = 40;
// The key of an archive whose bytes are not masked (see the format above).
inline constexpr std::uint64_t kPlainArchiveKey = archive_layout::kNoMask;
inline constexpr std::uint64_t kArchiveRecordBytes = 32;  // a table record without its name
// The bounds every archive is held to.
inline constexpr std::uint32_t kMaxArchiveEntries = 100000;
inline constexpr std::size_t kMaxArchiveNameBytes = 1024;
inline constexpr std::uint64_t kMaxArchiveTableBytes = 64ull * 1024ull * 1024ull;
inline constexpr std::uint64_t kMaxArchiveEntryBytes = 1024ull * 1024ull * 1024ull;  // fits zlib's 32-bit counts
// Deflate packs at most this many bytes into one (its longest match in its shortest code): an
// entry that claims more is refused before anything is allocated for it.
inline constexpr std::uint64_t kMaxDeflateRatio = 1032;
// The file a built game's files are packed into, beside its executable (see app/bundled_game.hpp).
inline constexpr const char* kArchiveFileName = "game.rgpak";
// An archive is written as <file><kArchivePartialSuffix> beside it, then renamed over it.
inline constexpr const char* kArchivePartialSuffix = ".partial";

enum class ArchiveMethod : std::uint8_t { Stored = 0, Deflate = 1 };

struct ArchiveEntry {
  std::string name;
  std::uint64_t offset = 0;
  std::uint64_t size = 0;
  std::uint64_t stored_size = 0;
  ArchiveMethod method = ArchiveMethod::Stored;
  std::uint32_t crc = 0;  // the CRC32 of the file's own bytes (zlib names a macro crc32)
};

// Whether `name` may name a file in an archive: a name a game may give (core/safe_path.hpp: not
// absolute, no "..", no backslash, no ':'), with no empty or "." step, at most
// kMaxArchiveNameBytes long.
bool safe_archive_name(std::string_view name);

// The CRC32 (zlib's) of some bytes.
std::uint32_t archive_crc32(const std::uint8_t* bytes, std::size_t size);

// Where an archive's bytes come from: a file on disk, or memory (tests, fuzzing).
class ArchiveBytes {
 public:
  virtual ~ArchiveBytes() = default;
  virtual std::uint64_t size() const = 0;
  // Exactly `count` bytes from `offset` into `out`; false when they cannot be read.
  virtual bool read_at(std::uint64_t offset, std::size_t count, std::uint8_t* out) const = 0;
};

class GameArchive {
 public:
  // An archive file, its table read and every file's CRC32 checked; nullopt with `error` saying
  // why (and naming the damaged file) when it is not one.
  static std::optional<GameArchive> open(const std::filesystem::path& file, std::string& error);
  // The same, for an archive held in memory.
  static std::optional<GameArchive> from_bytes(std::vector<std::uint8_t> bytes, std::string& error);

  const std::vector<ArchiveEntry>& entries() const { return entries_; }
  // The entry of a file; nullptr when the archive has none of that name.
  const ArchiveEntry* find(const std::string& name) const;
  // Whether some file of the archive is inside the folder `name` ("scripts").
  bool has_folder(const std::string& name) const;
  // The names of the files right inside the folder `name` (not in its subfolders), sorted.
  std::vector<std::string> files_in(const std::string& name) const;
  // A file's bytes, inflated and checked against its CRC32; nullopt with `error` saying why when
  // it is larger than `max_bytes`, cannot be read, or does not match.
  std::optional<std::vector<std::uint8_t>> read(const ArchiveEntry& entry, std::uint64_t max_bytes,
                                                std::string& error) const;

 private:
  static std::optional<GameArchive> from_source(std::shared_ptr<const ArchiveBytes> source, std::string& error);
  GameArchive(std::shared_ptr<const ArchiveBytes> source, std::uint64_t key) : source_(std::move(source)), key_(key) {}
  bool index(const std::vector<std::uint8_t>& table, std::uint32_t count, std::uint64_t data_start, std::string& error);
  bool add(ArchiveEntry entry, std::uint64_t data_start, std::string& error);
  bool no_file_named_as_folder(std::string& error) const;
  // Whether every file's bytes match its CRC32, read and inflated in pieces.
  bool every_file_whole(std::string& error) const;
  bool file_whole(const ArchiveEntry& entry, std::string& error) const;
  std::optional<std::vector<std::uint8_t>> stored_data(const ArchiveEntry& entry, std::string& error) const;

  std::shared_ptr<const ArchiveBytes> source_;
  std::uint64_t key_ = kPlainArchiveKey;
  std::vector<ArchiveEntry> entries_;
  std::map<std::string, std::size_t> by_name_;
};

// What goes into an archive: a file's name in it, and how its bytes are got (read from disk when
// it is written, one file at a time). nullopt from `bytes` fails the archive.
struct ArchiveInput {
  std::string name;
  std::function<std::optional<std::vector<std::uint8_t>>()> bytes;
};
ArchiveInput archive_input_from_file(const std::string& name, const std::filesystem::path& file);
ArchiveInput archive_input_from_bytes(const std::string& name, std::vector<std::uint8_t> bytes);

// Whether files are compressed: each one that deflate makes smaller is, the others are stored.
enum class ArchiveCompression { None, Deflate };

// Writes `inputs` into the archive `file` (replaced). False, with `error` saying why, for a name an
// archive may not hold, a name given twice, a file too large or unreadable, or a file that cannot
// be written.
// With `key` (not kPlainArchiveKey), everything after the header is masked with it.
bool write_game_archive(const std::filesystem::path& file, const std::vector<ArchiveInput>& inputs,
                        ArchiveCompression compression, std::string& error, std::uint64_t key = kPlainArchiveKey);

// A new key for a game's archives: random, never kPlainArchiveKey.
std::uint64_t new_archive_key();

}  // namespace redgem
