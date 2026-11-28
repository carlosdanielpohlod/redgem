#pragma once

// The key a game's archives are obfuscated with (see core/game_archive.hpp). A game keeps one key
// for all its builds, so a file that did not change keeps the same bytes and a store's delta patch
// sends only what did. It is kept in the game's folder, in a hidden file builds never ship
// (.archive_key: 16 hex digits), made the first time the game is built packed. Keep it with the
// game (commit it): another machine then builds the same archive.

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

namespace redgem {

inline constexpr const char* kArchiveKeyFile = ".archive_key";

// The game's key: the one its folder keeps, or a new one written there. Nothing, with `error`,
// when the file holds no key (it is left as it is) or a new one cannot be written.
std::optional<std::uint64_t> game_archive_key(const std::filesystem::path& game_dir, std::string& error);

}  // namespace redgem
