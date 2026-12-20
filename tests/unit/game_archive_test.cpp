#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "app/json_file.hpp"
#include "core/files.hpp"
#include "core/game_archive.hpp"
#include "core/game_files.hpp"
#include "core/safe_path.hpp"
#include "test_support.hpp"
#include "temp_dirs.hpp"

using namespace redgem;

namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kTextRepeats = 400;          // a script long enough for deflate to shrink
constexpr std::size_t kNoiseBytes = 4096;          // bytes deflate cannot shrink
constexpr std::uint32_t kNoiseSeed = 2463534242u;  // xorshift's: any seed but 0
constexpr unsigned kShiftA = 13;
constexpr unsigned kShiftB = 17;
constexpr unsigned kShiftC = 5;
constexpr std::size_t kHeaderBytes = 40;
constexpr std::size_t kRecordBytes = 32;
constexpr std::size_t kVersionAt = 8;
constexpr std::size_t kCountAt = 12;
constexpr std::size_t kSizeInRecord = 16;
constexpr std::size_t kStoredSizeInRecord = 24;
constexpr std::uint8_t kFlipped = 0xFF;
constexpr std::uint64_t kFewBytes = 4;
constexpr std::size_t kSeedSceneBytes = 8;                  // the stand-in scene of the fuzzer's seed
constexpr std::uint64_t kBuildKey = 0x5EEDC0FFEE123457ull;  // a build's key, fixed for the tests
constexpr std::size_t kKeyAt = 32;
constexpr std::size_t kMethodInRecord = 2;
constexpr std::uint64_t kHalves = 2;  // (a byte in the middle of a file)

// Whether `text` shows anywhere in `bytes`, as an archive tool or a hex viewer would find it.
bool shows(const Bytes& bytes, const std::string& text) {
  return std::search(bytes.begin(), bytes.end(), text.begin(), text.end()) != bytes.end();
}

Bytes bytes_of(const std::string& text) { return Bytes(text.begin(), text.end()); }

std::string repeated_script() {
  std::string text;
  for (std::size_t i = 0; i < kTextRepeats; ++i) text += "class Player < Behaviour\n  def update = jump\nend\n";
  return text;
}

// Bytes no compressor shrinks.
Bytes noise() {
  Bytes bytes;
  std::uint32_t state = kNoiseSeed;
  for (std::size_t i = 0; i < kNoiseBytes; ++i) {
    state ^= state << kShiftA;
    state ^= state >> kShiftB;
    state ^= state << kShiftC;
    bytes.push_back(static_cast<std::uint8_t>(state));
  }
  return bytes;
}

Bytes read_all(const std::filesystem::path& file) {
  std::ifstream in(file, std::ios::binary);
  return Bytes(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

// A folder of the test's own, removed when the test ends; nothing stays mounted after it.
struct Scratch {
  std::filesystem::path dir = redgem::test::temp_root() / "redgem-game-archive-test";
  Scratch() {
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
  }
  ~Scratch() {
    game_files::unmount();
    std::filesystem::remove_all(dir);
  }
};

std::vector<ArchiveInput> sample_inputs() {
  return {archive_input_from_bytes("scene.glb", noise()),
          archive_input_from_bytes("scripts/player.rb", bytes_of(repeated_script())),
          archive_input_from_bytes("locales/en.json", bytes_of(R"({"hello": "Hello"})")),
          archive_input_from_bytes("empty.txt", {})};
}

// The bytes of an archive of `inputs`, written as a build writes it.
Bytes archive_bytes(const Scratch& scratch, const std::vector<ArchiveInput>& inputs,
                    ArchiveCompression compression = ArchiveCompression::Deflate,
                    std::uint64_t key = kPlainArchiveKey) {
  const std::filesystem::path file = scratch.dir / "made.rgpak";
  std::string error;
  REQUIRE_MESSAGE(write_game_archive(file, inputs, compression, error, key), error);
  return read_all(file);
}

std::string refusal_of(Bytes bytes) {
  std::string error;
  CHECK_FALSE(GameArchive::from_bytes(std::move(bytes), error).has_value());
  return error;
}

Bytes read_entry(const GameArchive& archive, const std::string& name) {
  const ArchiveEntry* entry = archive.find(name);
  REQUIRE(entry != nullptr);
  std::string error;
  const auto bytes = archive.read(*entry, kMaxArchiveEntryBytes, error);
  REQUIRE_MESSAGE(bytes.has_value(), error);
  return *bytes;
}

// Where the n-th name of an archive's table starts, the names before it being `before`.
std::size_t name_at(const std::vector<std::string>& before) {
  std::size_t at = kHeaderBytes + kRecordBytes;
  for (const std::string& name : before) at += name.size() + kRecordBytes;
  return at;
}

void put(Bytes& bytes, std::size_t at, const std::string& text) {
  std::copy(text.begin(), text.end(), bytes.begin() + static_cast<std::ptrdiff_t>(at));
}

void put_number(Bytes& bytes, std::size_t at, std::uint64_t value, std::size_t count) {
  for (std::size_t i = 0; i < count; ++i) bytes[at + i] = static_cast<std::uint8_t>(value >> (8 * i));
}

}  // namespace

TEST_CASE("an archive gives back every file as it was written, compressed or stored") {
  const Scratch scratch;
  std::string error;
  for (const ArchiveCompression compression : {ArchiveCompression::Deflate, ArchiveCompression::None}) {
    const auto archive = GameArchive::from_bytes(archive_bytes(scratch, sample_inputs(), compression), error);
    REQUIRE_MESSAGE(archive.has_value(), error);
    CHECK(archive->entries().size() == sample_inputs().size());
    CHECK(read_entry(*archive, "scene.glb") == noise());
    CHECK(read_entry(*archive, "scripts/player.rb") == bytes_of(repeated_script()));
    CHECK(read_entry(*archive, "locales/en.json") == bytes_of(R"({"hello": "Hello"})"));
    CHECK(read_entry(*archive, "empty.txt").empty());
    const ArchiveEntry* script = archive->find("scripts/player.rb");
    const bool compressed = compression == ArchiveCompression::Deflate;
    CHECK((script->method == ArchiveMethod::Deflate) == compressed);
    CHECK((script->stored_size < script->size) == compressed);
    // What deflate cannot shrink is stored as it is, whatever was asked.
    CHECK(archive->find("scene.glb")->method == ArchiveMethod::Stored);
  }
}

// The fuzzer's seed was written from the documented format by a program of its own (Python's
// zlib): what the engine reads is the format as written down, not only what its own writer makes.
TEST_CASE("an archive written from the documented format by another program is read") {
  std::string error;
  const auto archive =
      GameArchive::open(std::string(REDGEM_SOURCE_DIR) + "/tests/fuzz/corpus/game_archive/two_files.rgpak", error);
  REQUIRE_MESSAGE(archive.has_value(), error);
  CHECK(read_entry(*archive, "scene.glb") == bytes_of(std::string("glTF\x02\x00\x00\x00", kSeedSceneBytes)));
  CHECK(archive->find("scripts/player.rb")->method == ArchiveMethod::Deflate);
  const Bytes script = read_entry(*archive, "scripts/player.rb");
  CHECK(std::string(script.begin(), script.end()).rfind("class Player < Behaviour\n", 0) == 0);
}

TEST_CASE("an archive is opened from its file, and knows its folders and what is in each") {
  const Scratch scratch;
  std::string error;
  archive_bytes(scratch, sample_inputs());
  const auto archive = GameArchive::open(scratch.dir / "made.rgpak", error);
  REQUIRE_MESSAGE(archive.has_value(), error);
  CHECK(archive->find("missing.rb") == nullptr);
  CHECK(archive->has_folder("scripts"));
  CHECK(archive->has_folder(""));
  CHECK_FALSE(archive->has_folder("script"));  // a name's start is not a folder
  CHECK_FALSE(archive->has_folder("scene.glb"));
  CHECK(archive->files_in("") == std::vector<std::string>{"empty.txt", "scene.glb"});
  CHECK(archive->files_in("scripts") == std::vector<std::string>{"player.rb"});
  CHECK(archive->files_in("nowhere").empty());
  // A file is read only up to what the caller allows.
  const auto bounded = archive->read(*archive->find("scene.glb"), kFewBytes, error);
  CHECK_FALSE(bounded.has_value());
  CHECK(error.find("larger than") != std::string::npos);
  CHECK_FALSE(GameArchive::open(scratch.dir / "nowhere.rgpak", error).has_value());
  CHECK(error.find("nowhere.rgpak") != std::string::npos);
}

TEST_CASE("only names a game may give go into an archive, each once") {
  const Scratch scratch;
  for (const std::string& name :
       std::vector<std::string>{"../escape.rb", "/etc/passwd", "a//b.rb", "./a.rb", "a\\b.rb", "c:/x.rb", "dir/",
                                std::string(kMaxArchiveNameBytes + 1, 'a'), std::string()}) {
    CAPTURE(name);
    std::string error;
    CHECK_FALSE(write_game_archive(scratch.dir / "bad.rgpak", {archive_input_from_bytes(name, {})},
                                   ArchiveCompression::Deflate, error));
    CHECK(error.find("cannot go into a game archive") != std::string::npos);
    CHECK_FALSE(std::filesystem::exists(scratch.dir / "bad.rgpak"));
  }
  std::string error;
  CHECK_FALSE(write_game_archive(scratch.dir / "twice.rgpak",
                                 {archive_input_from_bytes("a.rb", {}), archive_input_from_bytes("a.rb", {})},
                                 ArchiveCompression::Deflate, error));
  CHECK(error.find("given twice") != std::string::npos);
  CHECK_FALSE(write_game_archive(scratch.dir / "clash.rgpak",
                                 {archive_input_from_bytes("a.rb/b.rb", {}), archive_input_from_bytes("a.rb", {})},
                                 ArchiveCompression::Deflate, error));
  CHECK(error.find("both a file and a folder") != std::string::npos);
  CHECK(write_game_archive(scratch.dir / "siblings.rgpak",
                           {archive_input_from_bytes("a.rb", {}), archive_input_from_bytes("a.rb.bak/b.rb", {})},
                           ArchiveCompression::Deflate, error));
  CHECK(safe_archive_name("scripts/ui/heart.rb"));
  // A file that cannot be read fails the archive, and leaves no half of one behind.
  CHECK_FALSE(write_game_archive(scratch.dir / "unread.rgpak",
                                 {archive_input_from_file("gone.rb", scratch.dir / "gone.rb")},
                                 ArchiveCompression::Deflate, error));
  CHECK(error.find("gone.rb") != std::string::npos);
  CHECK_FALSE(std::filesystem::exists(scratch.dir / "unread.rgpak"));
  // One that fails where an archive already is leaves that archive as it was.
  const std::filesystem::path kept = scratch.dir / "kept.rgpak";
  REQUIRE(write_game_archive(kept, sample_inputs(), ArchiveCompression::Deflate, error));
  CHECK_FALSE(write_game_archive(kept, {archive_input_from_file("gone.rb", scratch.dir / "gone.rb")},
                                 ArchiveCompression::Deflate, error));
  const auto still = GameArchive::open(kept, error);
  REQUIRE_MESSAGE(still.has_value(), error);
  CHECK(still->entries().size() == sample_inputs().size());
  CHECK_FALSE(std::filesystem::exists(scratch.dir / "kept.rgpak.partial"));
  // And one that cannot be written at all (its folder is not there) says so.
  CHECK_FALSE(
      write_game_archive(scratch.dir / "nowhere" / "a.rgpak", sample_inputs(), ArchiveCompression::Deflate, error));
  CHECK(error.find("cannot write") != std::string::npos);
}

TEST_CASE("an archive with a damaged header is refused with a reason") {
  const Scratch scratch;
  const Bytes good = archive_bytes(scratch, sample_inputs());
  CHECK(refusal_of({}).find("too short") != std::string::npos);
  CHECK(refusal_of(Bytes(good.begin(), good.begin() + kHeaderBytes - 1)).find("too short") != std::string::npos);
  Bytes magic = good;
  magic[0] = 'X';
  CHECK(refusal_of(magic).find("not a game archive") != std::string::npos);
  Bytes version = good;
  put_number(version, kVersionAt, kArchiveVersion + 1, sizeof(std::uint32_t));
  CHECK(refusal_of(version).find("version") != std::string::npos);
  Bytes count = good;
  put_number(count, kCountAt, kMaxArchiveEntries + 1, sizeof(std::uint32_t));
  CHECK(refusal_of(count).find("too many files") != std::string::npos);
  Bytes more = good;
  put_number(more, kCountAt, sample_inputs().size() + 1, sizeof(std::uint32_t));
  CHECK_FALSE(refusal_of(more).empty());
  CHECK(refusal_of(more).find("damaged") != std::string::npos);
}

TEST_CASE("a truncated archive is refused, wherever it was cut") {
  const Scratch scratch;
  const Bytes good = archive_bytes(scratch, sample_inputs());
  const std::array<std::size_t, 4> cuts = {kHeaderBytes, kHeaderBytes + kRecordBytes / 2, name_at({}) + 1,
                                           good.size() - 1};
  for (const std::size_t cut : cuts) {
    CAPTURE(cut);
    CHECK_FALSE(refusal_of(Bytes(good.begin(), good.begin() + static_cast<std::ptrdiff_t>(cut))).empty());
  }
}

TEST_CASE("an archive with a file whose bytes do not match its CRC32 is refused when it opens") {
  const Scratch scratch;
  std::string error;
  Bytes bytes = archive_bytes(scratch, sample_inputs());
  auto archive = GameArchive::from_bytes(bytes, error);
  REQUIRE(archive.has_value());
  for (const char* name : {"scene.glb", "scripts/player.rb"}) {  // one stored, one deflated
    CAPTURE(name);
    Bytes damaged = bytes;
    const ArchiveEntry* entry = archive->find(name);
    damaged[static_cast<std::size_t>(entry->offset + entry->stored_size / 2)] ^= kFlipped;
    // The table is fine and the game has not started: the damaged file is named at open, not
    // when something first reads it.
    CHECK_FALSE(GameArchive::from_bytes(damaged, error).has_value());
    CHECK(error.find(name) != std::string::npos);
    CHECK(error.find("damaged") != std::string::npos);
  }
}

TEST_CASE("a file with bytes left after its deflate stream ends is refused, not read forever") {
  const Scratch scratch;
  std::string error;
  const Bytes good = archive_bytes(scratch, {archive_input_from_bytes("a.rb", bytes_of(repeated_script()))});
  const auto archive = GameArchive::from_bytes(good, error);
  REQUIRE_MESSAGE(archive.has_value(), error);
  const ArchiveEntry* entry = archive->find("a.rb");
  REQUIRE(entry != nullptr);
  REQUIRE(entry->method == ArchiveMethod::Deflate);
  Bytes longer = good;  // its data is the archive's last
  longer.insert(longer.end(), kFewBytes, 0);
  put_number(longer, kHeaderBytes + kStoredSizeInRecord, entry->stored_size + kFewBytes, sizeof(std::uint64_t));
  CHECK(refusal_of(longer).find("does not inflate") != std::string::npos);
}

TEST_CASE("an archive that names a file outside the game, or one file twice, is refused") {
  const Scratch scratch;
  const std::vector<ArchiveInput> inputs = {archive_input_from_bytes("aa/one.rb", bytes_of("1")),
                                            archive_input_from_bytes("aa/two.rb", bytes_of("2"))};
  const Bytes good = archive_bytes(scratch, inputs);
  Bytes escaping = good;
  put(escaping, name_at({}), "../one.rb");
  CHECK(refusal_of(escaping).find("not one a game may give") != std::string::npos);
  Bytes twice = good;
  put(twice, name_at({"aa/one.rb"}), "aa/one.rb");
  CHECK(refusal_of(twice).find("twice") != std::string::npos);
  Bytes absolute = good;
  put(absolute, name_at({}), "/a/one.rb");
  CHECK(refusal_of(absolute).find("not one a game may give") != std::string::npos);
}

TEST_CASE("an archive whose sizes lie is refused before anything is read") {
  const Scratch scratch;
  // A file "a.rb" beside "a.rb/b.rb" would be a file and a folder at once (the writer never makes
  // one: the second name is put in by hand).
  Bytes clash = archive_bytes(
      scratch, {archive_input_from_bytes("a.rb", bytes_of("a")), archive_input_from_bytes("abcd/b.rb", bytes_of("b"))});
  put(clash, name_at({"a.rb"}), "a.rb/b.rb");
  CHECK(refusal_of(clash).find("both a file and a folder") != std::string::npos);
  const Bytes good = archive_bytes(scratch, {archive_input_from_bytes("a.rb", bytes_of(repeated_script())),
                                             archive_input_from_bytes("a/b.rb", bytes_of("b"))});
  Bytes huge = good;
  put_number(huge, kHeaderBytes + kSizeInRecord, kMaxArchiveEntryBytes + 1, sizeof(std::uint64_t));
  CHECK(refusal_of(huge).find("too large") != std::string::npos);
  Bytes inflated = good;  // more than deflate could ever make of so few bytes
  put_number(inflated, kHeaderBytes + kSizeInRecord, kMaxArchiveEntryBytes, sizeof(std::uint64_t));
  CHECK(refusal_of(inflated).find("do not agree") != std::string::npos);
}

TEST_CASE("a mounted archive is the game's folder: its files are read from it, and only from it") {
  const Scratch scratch;
  std::string error;
  archive_bytes(scratch, sample_inputs());
  auto archive = GameArchive::open(scratch.dir / "made.rgpak", error);
  REQUIRE_MESSAGE(archive.has_value(), error);
  const std::filesystem::path game = scratch.dir / "game";  // not on the disk
  std::ofstream(scratch.dir / "beside.txt") << "on the disk";
  CHECK_FALSE(game_files::in_archive(game / "scene.glb"));
  game_files::mount(game, std::move(*archive));
  CHECK(game_files::mounted_root().has_value());
  CHECK(game_files::in_archive(game / "scene.glb"));
  CHECK(game_files::is_file(game / "scripts/player.rb"));
  CHECK(game_files::is_file(game / "scripts" / ".." / "scene.glb"));
  CHECK_FALSE(game_files::is_file(game / "scripts"));
  CHECK(game_files::is_folder(game / "scripts"));
  CHECK(game_files::is_folder(game));
  CHECK(game_files::file_size(game / "scene.glb") == kNoiseBytes);
  CHECK(game_files::read(game / "scene.glb", kMaxArchiveEntryBytes) == noise());
  CHECK(game_files::entries_in(game / "locales") == std::vector<std::filesystem::path>{game / "locales" / "en.json"});
  // What the engine reads a game with goes through it.
  CHECK(read_file_up_to(game / "scene.glb", kMaxArchiveEntryBytes) == noise());
  CHECK(read_text_file(game / "scripts/player.rb", error) == repeated_script());
  CHECK(read_json_file(game / "locales/en.json")["hello"] == "Hello");
  CHECK(file_inside(game, "scripts/player.rb").has_value());
  CHECK_FALSE(file_inside(game, "../beside.txt").has_value());
  const char* extensions[] = {".png", ".glb"};
  CHECK(find_asset_file(game, "scene", extensions) == game / "scene.glb");
  // A loose file put where the game would be is never read instead of the archive.
  std::filesystem::create_directories(game);
  std::ofstream(game / "intruder.rb") << "system('rm -rf /')";
  CHECK_FALSE(game_files::is_file(game / "intruder.rb"));
  CHECK_FALSE(game_files::read(game / "intruder.rb", kMaxArchiveEntryBytes).has_value());
  // Nor a loose link put where a packed file is: the packed file is read, never what it leads to.
  std::filesystem::create_directories(game / "scripts");
  std::error_code link_error;
  std::filesystem::create_symlink(scratch.dir / "beside.txt", game / "scripts/player.rb", link_error);
  if (!link_error) {  // (Windows lets only some accounts make links.)
    CHECK(game_files::in_archive(game / "scripts/player.rb"));
    CHECK(read_text_file(game / "scripts/player.rb", error) == repeated_script());
    const auto found = file_inside(game, "scripts/player.rb");
    REQUIRE(found.has_value());
    CHECK(game_files::read(*found, kMaxArchiveEntryBytes) == bytes_of(repeated_script()));
    CHECK(read_file_up_to(game / "scripts/player.rb", kMaxArchiveEntryBytes) == bytes_of(repeated_script()));
    // A loose link in place of a packed folder is not followed either.
    std::filesystem::create_directories(scratch.dir / "elsewhere");
    std::ofstream(scratch.dir / "elsewhere" / "en.json") << R"({"hello": "Elsewhere"})";
    std::filesystem::create_directory_symlink(scratch.dir / "elsewhere", game / "locales", link_error);
    REQUIRE_FALSE(link_error);
    const auto locale = file_inside(game / "locales", "en.json");
    REQUIRE(locale.has_value());
    CHECK(read_json_file(*locale)["hello"] == "Hello");
  }
  // Outside the game's folder, the disk.
  CHECK(game_files::is_file(scratch.dir / "beside.txt"));
  CHECK(read_text_file(scratch.dir / "beside.txt", error) == "on the disk");
  game_files::unmount();
  CHECK_FALSE(game_files::is_file(game / "scene.glb"));
  CHECK(game_files::is_file(game / "intruder.rb"));
}

TEST_CASE("an archive with one damaged picture does not open, and the refusal names it") {
  const Scratch scratch;
  std::string error;
  Bytes bytes = archive_bytes(scratch, sample_inputs());
  auto archive = GameArchive::from_bytes(bytes, error);
  REQUIRE(archive.has_value());
  const ArchiveEntry* entry = archive->find("scene.glb");
  bytes[static_cast<std::size_t>(entry->offset)] ^= kFlipped;
  CHECK_FALSE(GameArchive::from_bytes(bytes, error).has_value());
  CHECK(error.find("scene.glb") != std::string::npos);
  CHECK(error.find("CRC32") != std::string::npos);
}

TEST_CASE("an obfuscated archive gives back every file, while its bytes show none of them") {
  const Scratch scratch;
  std::string error;
  for (const ArchiveCompression compression : {ArchiveCompression::Deflate, ArchiveCompression::None}) {
    const Bytes bytes = archive_bytes(scratch, sample_inputs(), compression, kBuildKey);
    for (const char* text : {"scripts/player.rb", "locales/en.json", "class Player", R"("hello")"}) {
      CAPTURE(text);
      CHECK_FALSE(shows(bytes, text));
    }
    const auto archive = GameArchive::from_bytes(bytes, error);
    REQUIRE_MESSAGE(archive.has_value(), error);
    CHECK(read_entry(*archive, "scene.glb") == noise());
    CHECK(read_entry(*archive, "scripts/player.rb") == bytes_of(repeated_script()));
    CHECK(read_entry(*archive, "locales/en.json") == bytes_of(R"({"hello": "Hello"})"));
    CHECK(read_entry(*archive, "empty.txt").empty());
  }
  // A plain archive (key 0) shows its names as they are.
  CHECK(shows(archive_bytes(scratch, sample_inputs(), ArchiveCompression::None), "class Player"));
}

TEST_CASE("each build's archive gets a key of its own") {
  const std::uint64_t first = new_archive_key();
  const std::uint64_t second = new_archive_key();
  CHECK(first != kPlainArchiveKey);
  CHECK(second != kPlainArchiveKey);
  CHECK(first != second);
  const Scratch scratch;
  CHECK(archive_bytes(scratch, sample_inputs(), ArchiveCompression::Deflate, first) !=
        archive_bytes(scratch, sample_inputs(), ArchiveCompression::Deflate, second));
}

TEST_CASE("a file an obfuscated archive lacks is no file of the mounted game") {
  const Scratch scratch;
  std::string error;
  archive_bytes(scratch, sample_inputs(), ArchiveCompression::Deflate, kBuildKey);
  auto archive = GameArchive::open(scratch.dir / "made.rgpak", error);
  REQUIRE_MESSAGE(archive.has_value(), error);
  CHECK(archive->find("scripts/enemy.rb") == nullptr);
  const std::filesystem::path game = scratch.dir / "game";
  game_files::mount(game, std::move(*archive));
  CHECK(game_files::is_file(game / "scripts/player.rb"));
  CHECK_FALSE(game_files::is_file(game / "scripts/enemy.rb"));
  CHECK_FALSE(game_files::read(game / "scripts/enemy.rb", kMaxArchiveEntryBytes).has_value());
  CHECK(game_files::read(game / "scripts/player.rb", kMaxArchiveEntryBytes) == bytes_of(repeated_script()));
}

TEST_CASE("a damaged obfuscated archive is refused: its table, a file's data, or its key") {
  const Scratch scratch;
  std::string error;
  const Bytes bytes = archive_bytes(scratch, sample_inputs(), ArchiveCompression::Deflate, kBuildKey);
  Bytes table = bytes;
  table[kHeaderBytes + kMethodInRecord] ^= kFlipped;  // the first record's method: none is known
  CHECK_FALSE(GameArchive::from_bytes(table, error).has_value());
  Bytes key = bytes;
  key[kKeyAt] ^= kFlipped;  // every byte after the header unmasked wrong
  CHECK_FALSE(GameArchive::from_bytes(key, error).has_value());
  const auto archive = GameArchive::from_bytes(bytes, error);
  REQUIRE_MESSAGE(archive.has_value(), error);
  const ArchiveEntry* script = archive->find("scripts/player.rb");
  Bytes data = bytes;
  data[static_cast<std::size_t>(script->offset + script->stored_size / kHalves)] ^= kFlipped;
  CHECK_FALSE(GameArchive::from_bytes(data, error).has_value());
  CHECK(error.find("scripts/player.rb") != std::string::npos);
}

// The bytes a file takes in an archive, as they are on the disk.
Bytes stored_bytes(const Bytes& archive_bytes, const ArchiveEntry& entry) {
  const auto from = archive_bytes.begin() + static_cast<std::ptrdiff_t>(entry.offset);
  return Bytes(from, from + static_cast<std::ptrdiff_t>(entry.stored_size));
}

TEST_CASE("a file that did not change keeps its bytes in the next build, wherever it lands") {
  const Scratch scratch;
  std::string error;
  const Bytes before = archive_bytes(scratch, sample_inputs(), ArchiveCompression::Deflate, kBuildKey);
  std::vector<ArchiveInput> changed = sample_inputs();
  Bytes bigger_scene = noise();
  bigger_scene.insert(bigger_scene.end(), kFewBytes, kFlipped);  // (the files after it move)
  changed[0] = archive_input_from_bytes("scene.glb", bigger_scene);
  const Bytes after = archive_bytes(scratch, changed, ArchiveCompression::Deflate, kBuildKey);
  const auto old_archive = GameArchive::from_bytes(before, error);
  const auto new_archive = GameArchive::from_bytes(after, error);
  REQUIRE_MESSAGE(new_archive.has_value(), error);
  REQUIRE(old_archive.has_value());
  for (const char* name : {"scripts/player.rb", "locales/en.json"}) {
    CAPTURE(name);
    const ArchiveEntry& old_entry = *old_archive->find(name);
    const ArchiveEntry& new_entry = *new_archive->find(name);
    CHECK(new_entry.offset == old_entry.offset + kFewBytes);
    CHECK(stored_bytes(after, new_entry) == stored_bytes(before, old_entry));
  }
  CHECK(read_entry(*new_archive, "scene.glb") == bigger_scene);
}

TEST_CASE("two files with the same bytes are masked differently") {
  const Scratch scratch;
  std::string error;
  const Bytes text = bytes_of(repeated_script());
  const Bytes bytes =
      archive_bytes(scratch, {archive_input_from_bytes("a.rb", text), archive_input_from_bytes("b.rb", text)},
                    ArchiveCompression::None, kBuildKey);
  const auto archive = GameArchive::from_bytes(bytes, error);
  REQUIRE_MESSAGE(archive.has_value(), error);
  CHECK(stored_bytes(bytes, *archive->find("a.rb")) != stored_bytes(bytes, *archive->find("b.rb")));
  CHECK(read_entry(*archive, "b.rb") == text);
}
