---
description: "Running a game on a server with no window for players to join."
---

# Dedicated server

With a dedicated server nobody has to host: the game runs on a machine on the internet, with no
window and no player, and everyone joins it, phones included. A small rented Linux server (a VPS)
is enough. It needs no display and no graphics card.

The server is a program of its own, `redgem-server`. One server holds several **rooms**. Each room
is a match of its own, with the whole game running in it. Players join by the server's address and
get the first room with a free place, or a new room when every room is full. A friend can follow
them into the same room with its code (`Network.room`). A room closes when its match ends: the game
calls `Game.quit`, or everyone left. The next players get a new room, with a new game.

Nobody runs a server for you: each game runs its own, on a machine its players can reach, as
below. The same goes for a [relay](scripting/multiplayer.md#over-the-internet-rooms).

## Run it

```bash
./build/src/redgem-server games/platformer      # listens on port 7777
./build/src/redgem-server games/platformer --port 9000 --max-players 4 --rooms 16 --data /srv/platformer
```

| Option | Default | What it is |
|--------|---------|------------|
| `--port` | 7777 | The TCP port players connect to (0 picks a free one), and the UDP port of the same number that poses and input commands go over |
| `--max-players` | The game's `network.max_players` (16) | Players in one room, up to 63 |
| `--rooms` | 8 | Rooms open at once, up to 64 |
| `--threads` | The machine's cores | Threads the rooms run on, up to 64: each room has one of its own while there are no more rooms than threads |
| `--per-address` | 24 | Machines one address may connect, up to 1024: raise it when many players share one address (a campus, some mobile networks) |
| `--data` | `<game>-data` beside the game's folder | Where the game's `Save` (`save.sqlite3`) and the server's TLS identity are kept, for every room and every run |
| `--fingerprint` | | Prints the server's fingerprint (making its identity in `--data` if there is none yet) and exits |
| `--status-port` | None | A port that answers how busy the server is, as JSON (see [Status](#status)); 0 picks a free one |
| `--status-bind` | `127.0.0.1` | The address the status port listens on, in numbers: IPv4 or IPv6 (`::1` for this machine over IPv6, `::` for every address) |
| `--status-log` | None | Writes the status to the log every so many seconds |

It writes what happens to its output (rooms opened and closed, how many players) and stops
cleanly on Ctrl+C or `SIGTERM`: every room is closed and its players are told. How many TLS
handshakes one address may start is limited too: a burst of twice `--per-address` (at least
48), then an eighth of it a second (at least 8), and connections past that are hung up on
before their handshake, so a flood from one address cannot make the server spend a key
exchange and a signature on each.

Every connection is encrypted. The first time it starts, the server makes a TLS identity of its own
in its data folder (`tls-certificate.pem`, and `tls-private-key.pem`, readable by its owner only)
and prints its **fingerprint** each time it starts. Put that fingerprint in the game (`"servers"`
in `game.json`, or `Network.join(address, fingerprint: "...")`, see
[Multiplayer](scripting/multiplayer.md#encrypted-connections)), so that players connect to this
server and to no other. Keep the data folder: a new identity is a new fingerprint, and games that
pinned the old one refuse the server until they are updated. A certificate of your own may be put
there instead (both files, PEM, the key unencrypted).

A room is light (a platformer room takes 1 to 2 MB of memory and a few percent of one core), but
every room runs the whole game, so `--rooms` is what sizes the machine. Each room runs on a thread
of its own, so the rooms use all the machine's cores, and a room loading a level (when its first
player arrives, or when its game loads another) holds up no other room. Players connect and are
placed in rooms on the server's main thread meanwhile. With more rooms open than `--threads`, the
rooms share the threads there are: a level loading in one then holds up the others on its thread
for that moment.

## Status

To know when to raise `--rooms` (or rent a bigger machine), give the server a status port:

```bash
./build/src/redgem-server games/platformer --status-port 7778
curl -s http://127.0.0.1:7778/            # an HTTP GET, any path
curl -s http://127.0.0.1:7778/metrics     # the same status as Prometheus metrics
nc 127.0.0.1 7778                         # or a bare connection: the same document, then it closes
```

Both answer one JSON document:

```json
{
  "engine_version": "1.0.0",
  "uptime_seconds": 3600.5,
  "rooms": {"open": 2, "opened_total": 12, "peak_open": 3, "limit": 8, "list": [
    {"players": 3, "frame_ms": {"average": 0.84, "worst": 2.1},
     "inputs_dropped": {"old": 0, "overflow": 0, "caught_up": 4, "oversized": 0}},
    {"players": 1, "frame_ms": {"average": 0.52, "worst": 1.3},
     "inputs_dropped": {"old": 0, "overflow": 0, "caught_up": 0, "oversized": 0}}
  ]},
  "players": {"total": 4, "joined_total": 40, "peak_total": 7, "limit_per_room": 8},
  "turned_away_total": 3,
  "frame_ms": {"average": 0.76, "worst": 2.1, "budget": 16.667},
  "bytes_per_second": {"in": 5210.0, "out": 18034.0},
  "threads": {"running": 2, "limit": 4}
}
```

- `rooms.open` near `rooms.limit` most of the time: players are being turned away, raise `--rooms`.
- `opened_total`, `joined_total` and `turned_away_total` count since the server started (with
  `uptime_seconds`), and `peak_open` and `peak_total` are the most rooms open and players in them
  at once since then, so one document read after a busy evening still says how busy it got.
  `joined_total` counts new players handed to a room (coming back to a held place after a drop is
  no new join), and `turned_away_total` the newcomers refused a full room or server, or a room
  code nobody has — not the connections the lobby itself hangs up on, as too many from one
  address. A `turned_away_total` that keeps rising is the sign to raise `--rooms`.
- `frame_ms.worst` near `frame_ms.budget` (one frame: a fixed step of the game, 16.667 ms at the
  default 60 Hz, 7.8125 ms for a game whose `game.json` sets `"tick_hz": 128`): rooms are
  falling behind: raise `--threads` (up to the machine's cores) or get a bigger machine. A room's
  frame time is the turn of the thread it runs on, every room of that thread one after the
  other, over its last 300 frames (five seconds at 60 Hz, about 2.3 at 128 Hz). Loading a new room's game is left out.
- `inputs_dropped` counts the input commands (`Network.input`) a room's game dropped since it
  opened: repeats and old ones, ones past the half second it keeps a player, ones it skipped to
  catch up when too many waited, and ones longer than 512 bytes. A `caught_up` that keeps rising
  means players' commands arrive in bursts (a slow or lossy network).
- `bytes_per_second` is everything the server's game connections received and sent over the last
  ten seconds.

A Prometheus server scrapes `/metrics` on the same port: the same counts and times as metrics
text (`redgem_rooms_open`, `redgem_players`, `redgem_frame_seconds{stat="worst"}`,
`redgem_turned_away_total` and their kind, gauges for the moment and counters since the server
started, no label naming a room or a player), so its history and alerts come from Prometheus
itself. Point a scrape job at the status port; nothing else to turn on.

The port listens on `127.0.0.1` only: it is for whoever is logged in to the machine (or a
monitoring agent on it). `--status-bind ::1` keeps it to this machine over IPv6 instead
(`curl -g http://[::1]:7778/`), and any other address of the machine in numbers, IPv4 or IPv6,
may be given. `--status-bind 0.0.0.0` or `--status-bind ::` opens it to the network (`::` takes
IPv4 connections too where the system allows); keep it behind a firewall then. The document
holds counts and times only: no room codes, addresses or anything of the game or its players. It is served on the server's main loop without ever waiting: at most
8 connections at a time, a request of at most 4 KB, arriving within 2 seconds; anything else is
closed unanswered, and so is a connection that closes without a word (a check that the port is
open). `HEAD` gets the headers alone, other methods `405`. `--status-bind` without
`--status-port` is refused.

Without a port, `--status-log 60` writes the same summary to the log every minute, and on Linux
and macOS `kill -USR1 <pid>` (or `systemctl kill -s USR1 <unit>`, `docker kill -s USR1
<container>`) writes it once:

```text
status: 2/8 rooms, 4 players, frame 0.8 ms average, 2.1 ms worst (of 16.7), 5210.0 B/s in, 18034.0 B/s out, up 3600.5 s, since start 12 rooms opened (peak 3), 40 players joined (peak 7), 3 turned away
```

## Tick rate

The server takes its turns at the game's tick: 60 a second, or what its `game.json` sets with
`tick_hz` (30 to 128, see [Tick rate](scripting/gameplay.md#tick-rate)). Each turn, the lobby
hears newcomers and every room plays one frame of its game, which is one fixed step. The log
says the rate as the server starts (`its rooms at 128 Hz`). At 128 Hz each room has half the time
for its frame that it has at 60, so a machine holds about half as many busy rooms: watch
`frame_ms.worst` against `frame_ms.budget`.

## Run it with Docker

`Dockerfile.server` builds an image holding the server and one game, nothing else:

```bash
docker build -f Dockerfile.server --build-arg GAME=games/platformer -t my-game-server .
docker run -d --restart unless-stopped -p 7777:7777 -p 7777:7777/udp -v my-game-data:/data my-game-server --rooms 4
```

`GAME` is the game's folder, relative to the repository. `docker compose up server` does the same
for the platformer (`GAME=path/to/game docker compose up server` for another). The container runs
as an unprivileged user and writes only to `/data`, where the game's saves and its TLS identity are
kept (a volume, so that they outlive the container; `docker run --rm -v my-game-data:/data
my-game-server --fingerprint` shows the fingerprint).

## Put it on the internet

1. Rent any small Linux server with a public address, and install Docker on it (or build RedGem
   there, see [Install](install.md)).
2. Copy the repository and your game there, then build and run the image as above.
3. Open the port: allow TCP and UDP 7777 in the server's firewall and in the provider's control panel
   (without UDP the game still works, everything over TCP).
4. Point the game at it. In the platformer demo, set `SERVER` in `scripts/main_scene.rb`; in a game
   made from the platformer template, set `SERVER` in `scripts/online.rb`:

```ruby
SERVER = "play.example.com".freeze      # or "203.0.113.7", or "play.example.com:9000"
```

The game's menus then offer **Play online**. In your own game, it is one line:

```ruby
Network.join("play.example.com")                  # any room with a free place
Network.join("play.example.com", room: "K7QM3P")  # the room a friend is in
```

## Make the game work on a server

The server runs the same scripts as the players, with `Network.server?` true. It has no player of
its own, so whatever a script does for "my player" is skipped there:

```ruby
Network.on_connect do
  spawn_my_hero unless Network.server?                # the server plays nobody
  Network.players.each { |peer| show_hero_of(peer) }  # the others who play, never the server
end
```

`Network.host?` is true on the server: it hosts the game and owns the level's own objects, so
what the host decides (scores, a door opening, the end of a match) is decided there. Menus never
open on a server. Call `Game.quit` on the server when a match is over to give its room to the next
players.

A room can hold the place of a player whose connection drops for a moment (a phone changing
networks): `Network.reconnect_window = 20` in a script the server runs (a manager's `start`)
keeps the player's place and id for 20 seconds, and the player's game calls back by itself, even
into a full room (see [Reconnecting after a drop](scripting/multiplayer.md#reconnecting-after-a-drop)).
A room whose last player dropped stays open for that long too.

`Save` on the server is the server's own: a SQLite database in its data folder (`--data`),
shared by all its rooms and kept across restarts. Each key is a row of its own, written as soon as
it changes, in a transaction (a crash keeps every change made before it, never half of one), and
only what a script asks for is read into memory. Rooms write one at a time, and change a value
that several rooms may change with `Save.update`, which reads and writes it with no other room's
save in between. Arrays and hashes
saved there may hold any number of things (only their nesting is limited, to 16 levels). Keep
each player's data under their identity, as
[Online services](scripting/online-services.md#saving-on-a-server) shows; with many players,
a key per player (`Save["player:#{identity}"]`) reads and writes one player instead of all of
them.

A copy of the database for a backup is taken with `sqlite3 save.sqlite3 ".backup copy.sqlite3"`,
or by copying the folder while the server is stopped.

The server faces the internet. It keeps every limit a hosted game and the relay have (message
sizes, how much each player may send, connections per address, spawned objects), lets go of
machines that stay silent and of players who say nothing to the game for five minutes (a game
left paused counts), and keeps out addresses that guess at room codes. Its connections are
encrypted, and a handshake not over in 3 seconds is let go.
Players are let in without asking unless the game decides who plays: see
[Online services](scripting/online-services.md#letting-players-in). The players' machines say where their
objects are; game.json's `"movement_validation"` makes each room refuse moves faster or further
than the game allows, and let go of players caught too often: see
[Multiplayer](scripting/multiplayer.md#movement-validation).
