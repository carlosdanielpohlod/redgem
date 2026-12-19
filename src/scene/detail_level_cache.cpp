#include "scene/detail_level_cache.hpp"

#include <cmath>
#include <algorithm>
#include <chrono>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <sstream>
#include <system_error>
#include <thread>

#include "core/platform.hpp"
#include "scene/scene_config.hpp"

namespace redgem::detail_level_cache {
namespace {

namespace fs = std::filesystem;
using detail_levels::Level;

// FNV-1a, 64 bits.
constexpr std::uint64_t kHashStart = 14695981039346656037ULL;
constexpr std::uint64_t kHashPrime = 1099511628211ULL;
// Changes whenever the files or the way levels are made change (detail_levels.cpp's weights,
// gains and simplifiers too: the key holds only the public settings), so older files are not read.
constexpr std::uint32_t kFormat = 2;
constexpr std::uint32_t kMagic = 0x444F4C52;  // "RLOD"
constexpr std::size_t kPerTriangle = config::kVerticesPerTriangle;
constexpr std::size_t kPerPosition = config::kFloatsPerPosition;
constexpr int kHexDigits = 16;
constexpr const char* kPartialMark = ".partial-";

void hash_bytes(std::uint64_t& hash, const void* data, std::size_t size) {
  const auto* bytes = static_cast<const unsigned char*>(data);
  for (std::size_t at = 0; at < size; ++at) hash = (hash ^ bytes[at]) * kHashPrime;
}

template <typename T>
void hash_value(std::uint64_t& hash, const T& value) {
  hash_bytes(hash, &value, sizeof(T));
}

template <typename T>
void hash_list(std::uint64_t& hash, const std::vector<T>& values) {
  hash_value(hash, static_cast<std::uint64_t>(values.size()));  // (the same width on every machine)
  hash_bytes(hash, values.data(), values.size() * sizeof(T));
}

// How levels are made: what they are asked for and what they must meet.
void hash_making(std::uint64_t& hash) {
  hash_value(hash, kFormat);
  for (const float share : detail_levels::kLevelShares) hash_value(hash, share);
  hash_value(hash, detail_levels::kMostError);
  hash_value(hash, detail_levels::kLeastArea);
  hash_value(hash, detail_levels::kLeastTriangles);
}

// --- Writing --------------------------------------------------------------------------------------

template <typename T>
void put(std::string& out, const T& value) {
  out.append(reinterpret_cast<const char*>(&value), sizeof(T));
}

void put_level(std::string& out, const Level& level) {
  put(out, level.error);
  put(out, static_cast<std::uint32_t>(level.parts.size()));
  for (const std::vector<std::uint32_t>& part : level.parts) {
    put(out, static_cast<std::uint32_t>(part.size()));
    out.append(reinterpret_cast<const char*>(part.data()), part.size() * sizeof(std::uint32_t));
  }
}

std::string bytes_of(std::uint64_t key, const std::vector<Level>& levels) {
  std::string out;
  put(out, kMagic);
  put(out, kFormat);
  put(out, key);
  put(out, static_cast<std::uint32_t>(levels.size()));
  for (const Level& level : levels) put_level(out, level);
  return out;
}

// A name for the file while it is written, no other writer's (two games may load the same mesh).
fs::path partial_of(const fs::path& file) {
  std::ostringstream name;
  name << file.filename().string() << kPartialMark << std::this_thread::get_id() << '-'
       << std::chrono::steady_clock::now().time_since_epoch().count();
  return file.parent_path() / name.str();
}

bool write_whole(const fs::path& file, const std::string& bytes) {
  std::ofstream out(file, std::ios::binary | std::ios::trunc);
  out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
  return static_cast<bool>(out.flush());
}

// --- Reading --------------------------------------------------------------------------------------

// The bytes of a file, read in order; `ok` turns false once one is asked past its end.
struct Reader {
  // cppcheck-suppress uninitMemberVarNoCtor ; a reference: whoever makes one has to give it
  const std::string& bytes;
  std::size_t at = 0;
  bool ok = true;

  template <typename T>
  T take() {
    T value{};
    if (bytes.size() - at < sizeof(T)) ok = false;
    if (!ok) return value;
    std::memcpy(&value, bytes.data() + at, sizeof(T));
    at += sizeof(T);
    return value;
  }
};

std::vector<std::uint32_t> take_part(Reader& reader) {
  const auto count = reader.take<std::uint32_t>();
  const std::size_t room = (reader.bytes.size() - reader.at) / sizeof(std::uint32_t);
  if (!reader.ok || count > room) {
    reader.ok = false;
    return {};
  }
  std::vector<std::uint32_t> part(count);
  std::memcpy(part.data(), reader.bytes.data() + reader.at, count * sizeof(std::uint32_t));
  reader.at += count * sizeof(std::uint32_t);
  return part;
}

Level take_level(Reader& reader) {
  Level level;
  level.error = reader.take<float>();
  const auto parts = reader.take<std::uint32_t>();
  for (std::uint32_t part = 0; part < parts && reader.ok; ++part) level.parts.push_back(take_part(reader));
  return level;
}

bool part_fits(const std::vector<std::uint32_t>& part, const PrimitiveDesc& primitive) {
  const std::size_t vertices = primitive.positions.size() / kPerPosition;
  const bool whole_triangles = part.size() % kPerTriangle == 0;
  return whole_triangles && std::all_of(part.begin(), part.end(), [vertices](std::uint32_t v) { return v < vertices; });
}

// Whether a level read from a file is one of `mesh`'s: a part for each of its parts, each corner
// one of that part's vertices.
bool fits(const Level& level, const MeshDesc& mesh) {
  const bool sane_error = std::isfinite(level.error) && level.error >= 0.0f;
  if (!sane_error || level.parts.size() != mesh.primitives.size()) return false;
  for (std::size_t part = 0; part < level.parts.size(); ++part) {
    if (!part_fits(level.parts[part], mesh.primitives[part])) return false;
  }
  return true;
}

bool header_fits(Reader& reader, std::uint64_t key) {
  const bool magic = reader.take<std::uint32_t>() == kMagic;
  const bool format = reader.take<std::uint32_t>() == kFormat;
  return magic && format && reader.take<std::uint64_t>() == key && reader.ok;
}

std::optional<std::vector<Level>> levels_in(const std::string& bytes, std::uint64_t key, const MeshDesc& mesh) {
  Reader reader{bytes};
  if (!header_fits(reader, key)) return std::nullopt;
  const auto count = reader.take<std::uint32_t>();
  std::vector<Level> levels;
  for (std::uint32_t level = 0; level < count && reader.ok; ++level) levels.push_back(take_level(reader));
  const bool all_fit = std::all_of(levels.begin(), levels.end(), [&mesh](const Level& l) { return fits(l, mesh); });
  if (!reader.ok || reader.at != bytes.size() || !all_fit) return std::nullopt;
  return levels;
}

}  // namespace

std::uint64_t mesh_key(const MeshDesc& mesh) {
  std::uint64_t hash = kHashStart;
  hash_making(hash);
  hash_value(hash, mesh.primitives.size());
  for (const PrimitiveDesc& part : mesh.primitives) {
    hash_list(hash, part.positions);
    hash_list(hash, part.normals);
    hash_list(hash, part.texcoords);
    hash_list(hash, part.texcoords1);
    hash_list(hash, part.tangents);
    hash_list(hash, part.indices);
  }
  return hash;
}

fs::path file_of(const fs::path& folder, std::uint64_t key) {
  std::ostringstream name;
  name << std::hex << std::setw(kHexDigits) << std::setfill('0') << key << kFileExtension;
  return folder / name.str();
}

std::optional<std::vector<Level>> read(const fs::path& folder, std::uint64_t key, const MeshDesc& mesh) {
  std::ifstream in(file_of(folder, key), std::ios::binary);
  if (!in) return std::nullopt;
  const std::string bytes{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  return levels_in(bytes, key, mesh);
}

bool write(const fs::path& folder, std::uint64_t key, const std::vector<Level>& levels) {
  std::error_code problem;
  fs::create_directories(folder, problem);
  const fs::path file = file_of(folder, key);
  const fs::path partial = partial_of(file);
  bool kept = !problem && write_whole(partial, bytes_of(key, levels));
  if (kept) fs::rename(partial, file, problem);
  kept = kept && !problem;
  if (!kept) fs::remove(partial, problem);
  return kept;
}

fs::path default_folder() {
  const fs::path cache = platform::user_cache_dir();
  return cache.empty() ? cache : cache / kCacheFolder;
}

std::vector<Level> levels_of(const MeshDesc& mesh, const fs::path& folder) {
  const std::uint64_t key = mesh_key(mesh);
  if (!folder.empty()) {
    if (auto kept = read(folder, key, mesh)) return std::move(*kept);
  }
  std::vector<Level> levels = detail_levels::make_levels(mesh);
  if (!folder.empty()) write(folder, key, levels);
  return levels;
}

}  // namespace redgem::detail_level_cache
