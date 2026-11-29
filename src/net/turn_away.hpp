#pragma once

// Why a machine is turned away from a game that has no place left for it, in the language of
// the machine hosting the game (see core/translations.hpp; its program adds the core texts). The
// host, a relay and a dedicated server send it as their refusal's reason before they hang up.

#include <string>

namespace redgem::net {

// A game, or a room of one, that holds `players` machines and has them all.
std::string game_full_reason(int players);
// A dedicated server whose `rooms` rooms of `players` each are all full, with none left to open.
std::string server_full_reason(int rooms, int players);

}  // namespace redgem::net
