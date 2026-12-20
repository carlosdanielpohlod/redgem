#!/bin/sh
# What the Flatpak runs (packed as /app/bin/redgem): the editor, with the arguments it was
# given. Named first, one of the other programs runs instead, as the AppImage's AppRun does:
#   flatpak run io.github.carlosdanielpohlod.redgem                    the project hub
#   flatpak run io.github.carlosdanielpohlod.redgem check my_game      any editor command
#   flatpak run io.github.carlosdanielpohlod.redgem redgem-server --help
# The programs sit in /app/redgem/bin as in the tarball, so a build finds the players beside
# the editor.
set -eu

case "${1:-}" in
  redgem-player | redgem-relay | redgem-server | redgem-test)
    program="$1"
    shift
    exec "/app/redgem/bin/${program}" "$@"
    ;;
esac
exec /app/redgem/bin/redgem "$@"
