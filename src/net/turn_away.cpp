#include "net/turn_away.hpp"

#include <string>

#include "core/translations.hpp"

namespace redgem::net {

std::string game_full_reason(int players) { return tr("core.net.game_full", {{"players", std::to_string(players)}}); }

std::string server_full_reason(int rooms, int players) {
  return tr("core.net.server_full", {{"rooms", std::to_string(rooms)}, {"players", std::to_string(players)}});
}

}  // namespace redgem::net
