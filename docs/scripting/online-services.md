---
description: "Web requests, connection approval and saving on a server."
---

# Online services

What a game played online needs besides the game itself: talking to web services (`HTTP`),
letting in only the players who logged in (connection approval) and keeping their progress
(`Save` on a [dedicated server](../dedicated-server.md), or a database behind a web service).
No service is built into the engine and none is required: below are two ways to do it, a hosted
service (Supabase) and a backend of your own.

A game that makes web requests says `"network": true` in its `game.json` (a build of one that
says nothing guesses it from its scripts, and warns; `"network": false` keeps its Android app off
the network; see [Building and sharing](../shipping.md#icon-version-and-splash-picture)).

The player's password only ever goes from their device to the service, over HTTPS. The game
connection carries the token the service gave, then gameplay.

## HTTP

```ruby
HTTP.get("https://api.example.com/news") { |response| @news = response.json if response.ok? }

HTTP.post("https://api.example.com/scores", json: { player: id, points: 120 },
          headers: { "Authorization" => "Bearer #{token}" }) do |response|
  next Debug.warn("scores: #{response.error || response.status}") unless response.ok?

  show_ranking(response.json[:top])
end
```

- `HTTP.get`, `post`, `put`, `patch`, `delete(url, json:, body:, headers:, cookies:, timeout:)`.
  `json:` sends a hash or an array as JSON (with its `Content-Type`); `body:` sends a text as it
  is; `cookies:` sends cookies (below).
- The block gets the `response` a moment later, on the game's own thread: the frame never waits.
  `ok?` (a 2xx status), `status` (0 when no answer came), `headers` (names in lower case), `body`,
  `json` (nil when the body is not JSON), `error` (why no answer came), `url` (the address the
  answer came from, once redirects were followed) and `set_cookies` (below).
- `response.json` gives hash keys as symbols when your scripts use that symbol, as strings
  otherwise (as messages do).
- Addresses are `https://`, checked against the certificates the system trusts, or `http://` to
  this machine or the local network only (a backend you run beside the game): 127.x, 10.x,
  172.16.x to 172.31.x, 192.168.x and 169.254.x. No request goes to a cloud's metadata address
  (169.254.169.254, 100.100.100.200), over `http://` or `https://`. Over `https://`, an answer
  whose end only the connection's end marks must end with the server's TLS goodbye
  (close_notify), or it is taken as cut short.
- An answer is at most 8 MB; 16 requests may be on their way at once; each gives up after 15
  seconds unless `timeout:` says otherwise (at most 120), its redirects included. Interim (1xx)
  answers before the real one are passed over, up to 64 KiB of them together: more is an error.
- **Redirects** (301, 302, 303, 307, 308) are followed, up to 10 of them: the next one is an
  error. `redirects:` says how many to follow instead, a whole number up to 50 (`redirects: 20`
  for a longer chain, `redirects: 2` to stop sooner); anything else is refused at once. A
  relative `Location` is read against the address that sent it. A 303, and a 301 or 302
  to a POST, go on as a GET without the body (as browsers do); a 307 or 308 keeps the method and
  the body. A redirect from `https://` to `http://` is not followed, and every address a redirect
  leads to is checked as the first one was (`http://` only to this machine or network, never a
  metadata address). When a redirect leaves the origin (another scheme, machine or port), the
  request goes on with only the standard headers that tell of its body and of the answer it wants
  (`Accept` and its kind, `Cache-Control`, `Content-Type` and its kind, `Range`, the `If-` ones,
  `User-Agent`): credentials and your own headers (an `X-Api-Key`) stay with the origin you sent
  them to. A `Location` with spaces or letters beyond ASCII is percent-encoded.
  `redirects: false` (or `redirects: 0`) gives the block the redirect itself (its `status` and
  its `location` header), for a login flow that reads it.
- **Cookies**: `cookies: { "session" => "7" }` sends those cookies with the request (a name that
  is not one word, or a value holding `;` or a line break, is refused at once; give `cookies:` or
  a `Cookie` header of your own, not both). `response.set_cookies` is each `Set-Cookie` the answer
  carried, as its own text with its attributes (`"session=7; Path=/; HttpOnly"`), in order, a
  redirect's own before the final answer's (`headers["set-cookie"]` joins the final answer's
  into one text, where the comma of an `Expires` date leaves the boundary between two cookies to
  guesswork). Within one request, a cookie a redirect sets travels on to where the redirect
  sends it, as a browser sends it, heeding its `Path`, `Domain`, `Secure` and expiry (a login
  that answers with a redirect reaches the page it sends the game to signed in). Like a
  `Cookie` header, `cookies:` stays with the origin it was given to when a redirect leaves it.
- **The cookie jar**: a request with `keep_cookies: true` goes with the game's cookie jar, as a
  browser's would. The cookies the jar holds for its address travel with it (beside `cookies:`,
  one of the same name replacing the game's), and the cookies its answers set, a redirect's
  included, are kept for the next request that keeps cookies, by the same rules (`Domain`,
  `Path`, `Secure`, `Max-Age` and `Expires`; one already over takes its namesake away). They are
  in the jar when the request's block runs. `HTTP.cookies_for(url)` is what would go to an
  address now (a Hash of names to values), and `HTTP.forget_cookies` empties the jar (signing
  out). The jar lasts while the game runs, through level loads, holds at most 64 cookies (the
  oldest gives way to a new one), sends at most 8 KB of them (the most particular first), and is
  never written to disk. Without `keep_cookies:`, a request neither reads nor fills it: keep a
  cookie's `name=value` part yourself and pass it in `cookies:`.

  ```ruby
  HTTP.post("https://api.example.com/login", json: { name: name, pass: pass }, keep_cookies: true) do |r|
    HTTP.get("https://api.example.com/me", keep_cookies: true) { |me| @profile = me.json } if r.ok?
  end
  ```
- **Compressed answers**: requests say `Accept-Encoding: gzip, deflate` (unless your headers name
  one of their own), and a gzip or deflate answer reaches the block decompressed, without its
  `content-encoding` and `content-length` headers. The 8 MB limit holds for the decompressed
  body too, so a small answer that would inflate past it is refused; a corrupt or cut compressed
  body is an `error` (the answer's `status` and `headers` stay, its `body` is empty). An answer of
  several gzip members one after the other is read whole.
- When a level is loaded, the blocks of requests still on their way are not called (the requests
  still go out). When the game ends (or Play is stopped in the editor) they are given up.

## Letting players in

The joining machine sends a hash with its join, usually the token it got when logging in. The
game that hosts (on a dedicated server, the server's game) decides:

```ruby
# on the device, after logging in
Network.join("play.example.com", auth: { token: session_token })

# on the server
Network.authenticate do |peer, auth, decide|
  HTTP.get("https://auth.example.com/user",
           headers: { "Authorization" => "Bearer #{auth[:token]}" }) do |response|
    next decide.deny("not logged in") unless response.ok?

    decide.accept(identity: response.json[:id], name: response.json[:name])
  end
end

Network.on_join { |peer| greet(Network.identity(peer), Network.player_name(peer)) }
```

- The block gets the newcomer's id, what its join carried (a hash, empty when nothing) and the
  decision to make: `decide.accept(identity:, name:)` or `decide.deny(reason)`, now or later.
- Until then the newcomer waits: `on_join` fires once it is accepted. One not decided on within 10
  seconds is turned away. A player turned away gets `on_fail { |reason| }` with the reason.
- `Network.identity(peer)` and `Network.player_name(peer)` say who a player is, on the machine
  that accepted it, until after its `on_leave`.
- Without `authenticate` everyone is let in, as before. `Network.authenticate` with no block turns
  it off. The handler stays when a level is loaded.
- What a join carries is at most 4 KB once written as JSON. It is untrusted: check it with the
  service that issued it.
- It works with a player hosting too, and in a room on a relay, where the game of whoever opened the
  room decides: the relay decides nothing, it passes each join on and the decision back.

## Saving on a server

`Save` on a dedicated server is written to the server's data folder (`--data`, see
[Dedicated server](../dedicated-server.md)), shared by all its rooms, and survives restarts.
`Save` keeps numbers, texts, true/false, `Vector3`, and arrays and hashes of those (hashes come
back with string keys), so each player's data can be kept under their identity:

```ruby
Network.on_leave do |peer|
  Save.update("players", {}) do |players|
    players.merge(Network.identity(peer) => { "level" => @level, "coins" => @coins })
  end
end
```

The server's rooms run at the same time, each on a thread of its own, and share its `Save`. Reading
a value and writing it back (`players = Save["players"]; ...; Save["players"] = players`) can lose
what another room wrote in between: change a value that more than one room may change with
`Save.update`, whose block gets the value as it is and returns the new one, with no other room
writing that key meanwhile. Rooms writing other keys go on: only writes of the same key wait for
the block, so keep it short. A block that writes a second key while another room is updating that
one waits for it at most a quarter of a second, then raises an error instead of writing it.
`Save.clear` waits for the updates running in its slot, and writes starting meanwhile wait for the
clear, so no update writes its key back after everything was cleared; a clear inside a block waits
at most a quarter of a second for other rooms' updates, then raises instead of clearing.

The server keeps its saves in a database, one row per key, each written as soon as it changes:
a hash of every player is rewritten whole when one player changes, so with many players keep a
key per player instead (`Save["player:#{Network.identity(peer)}"]`). For queries such as a
ranking, send the data to a backend with `HTTP`.

**Secrets of the server** (the key a backend lets only the server write with) go in the server's
own save, written with the `sqlite3` tool while the server is stopped (each value is stored as
JSON, so a text is in double quotes):

```bash
sqlite3 /srv/platformer-data/save.sqlite3 \
  "CREATE TABLE IF NOT EXISTS saves (key TEXT PRIMARY KEY NOT NULL, value TEXT NOT NULL) WITHOUT ROWID;
   INSERT OR REPLACE INTO saves VALUES ('backend_key', '\"some-long-secret\"');"
```

The server's game reads them with `Save["backend_key"]`; players' machines never see a server's
saves.

## With a hosted service: Supabase

[Supabase](https://supabase.com) has a free tier with accounts and a database reached over HTTPS.

1. Create a project. Its settings give the project's address (`https://<ref>.supabase.co`), the
   public **anon** key (for the game) and the secret **service_role** key (for the server only).
2. In the SQL editor, create a table for each player's progress that anyone may read:

```sql
create table progress (player_id uuid primary key references auth.users, name text, coins int not null default 0);
alter table progress enable row level security;
create policy "anyone reads the ranking" on progress for select using (true);
```

On the device (`SUPABASE` is the project's address, `ANON_KEY` its anon key):

```ruby
# Sign up once (Supabase may ask the player to confirm their email first)
HTTP.post("#{SUPABASE}/auth/v1/signup", json: { email: email, password: password },
          headers: { "apikey" => ANON_KEY }) { |response| ... }

# Log in: the answer holds the session token
HTTP.post("#{SUPABASE}/auth/v1/token?grant_type=password", json: { email: email, password: password },
          headers: { "apikey" => ANON_KEY }) do |response|
  next show_error("could not log in (#{response.error || response.status})") unless response.ok?

  Network.join(SERVER, auth: { token: response.json[:access_token] })
end

# The ranking
HTTP.get("#{SUPABASE}/rest/v1/progress?select=name,coins&order=coins.desc&limit=10",
         headers: { "apikey" => ANON_KEY }) { |response| @ranking = response.json if response.ok? }
```

On the server, the token is checked with Supabase, and each player's coins (kept in the
server's save, as above) are written with the service_role key, kept in the server's save too:

```ruby
Network.authenticate do |_peer, auth, decide|
  HTTP.get("#{SUPABASE}/auth/v1/user",
           headers: { "apikey" => ANON_KEY, "Authorization" => "Bearer #{auth[:token]}" }) do |response|
    next decide.deny("not logged in") unless response.ok?

    decide.accept(identity: response.json[:id], name: response.json[:email])
  end
end

Network.on_leave do |peer|
  key = Save["supabase_service_key"]
  coins = Save["players"][Network.identity(peer)]["coins"]
  HTTP.post("#{SUPABASE}/rest/v1/progress",
            json: { player_id: Network.identity(peer), name: Network.player_name(peer), coins: coins },
            headers: { "apikey" => key, "Authorization" => "Bearer #{key}",
                       "Prefer" => "resolution=merge-duplicates" }) { |response| ... }
end
```

## With a backend of your own

A backend of your own needs only a few calls. The essentials, in Ruby with Sinatra and SQLite (a
`players` table with `id`, `name`, `salt`, `digest` and `coins`, and a `sessions` table that ties
tokens to players; signing up inserts a player with a random salt and the digest of its password):

```ruby
DB = SQLite3::Database.new("accounts.sqlite3", results_as_hash: true)

def digest(password, salt) = OpenSSL::KDF.pbkdf2_hmac(password, salt: salt, iterations: 100_000,
                                                                 length: 32, hash: "sha256").unpack1("H*")

post "/login" do
  name, password = JSON.parse(request.body.read).values_at("name", "password")
  player = DB.get_first_row("SELECT * FROM players WHERE name = ?", [name.to_s])
  correct = player && Rack::Utils.secure_compare(player["digest"], digest(password.to_s, player["salt"]))
  halt 401, { error: "wrong name or password" }.to_json unless correct
  token = SecureRandom.hex(32)
  DB.execute("INSERT INTO sessions (token, player_id) VALUES (?, ?)", [token, player["id"]])
  { token: token, id: player["id"], name: player["name"] }.to_json
end

get "/me" do   # who a token is: what the game server asks
  token = request.env["HTTP_AUTHORIZATION"].to_s.delete_prefix("Bearer ").dup.force_encoding("UTF-8")
  player = DB.get_first_row("SELECT players.* FROM sessions JOIN players ON players.id = player_id " \
                            "WHERE token = ?", [token])
  halt 401, { error: "not logged in" }.to_json unless player
  { id: player["id"], name: player["name"] }.to_json
end

post "/progress" do   # only the game server, which holds the key
  halt 403 unless Rack::Utils.secure_compare(request.env["HTTP_X_SERVER_KEY"].to_s, ENV.fetch("SERVER_KEY"))
  player, coins = JSON.parse(request.body.read).values_at("player", "coins")
  DB.execute("UPDATE players SET coins = coins + ? WHERE id = ?", [coins.to_i, player.to_i])
  halt 204
end
```

| Call | Sends | Answers |
|------|-------|---------|
| `POST /login` | `{name, password}` | 200 `{token, id, name}`, 401 `{error}` |
| `GET /me` | `Authorization: Bearer <token>` | 200 `{id, name}`, 401 |
| `POST /progress` | `{player, coins}` and `X-Server-Key` | 204, 403 without the key |

Sinatra listens on this machine only (`-o 0.0.0.0` lets the local network in). On the internet,
put it behind HTTPS (a reverse proxy in front of it): games reach other machines over `https://`
only.

### The platformer with it

The platformer demo logs in when its `ACCOUNTS` constant is set (`scripts/main_scene.rb`), next to
`SERVER`:

```ruby
SERVER = "127.0.0.1".freeze
ACCOUNTS = "http://127.0.0.1:4567".freeze
```

The multiplayer menu then offers **Log in** (a name, then a password) before **Play online**,
which joins with the token. The server checks it with `GET /me`, lets the player in as
`user-<id>`, and when the player leaves keeps their coins in its save and, given the backend's
key, in the backend too:

```bash
mkdir -p /srv/platformer-data      # once: the backend's key, in the server's own save (see above)
redgem-server games/platformer --data /srv/platformer-data
```

With `ACCOUNTS` empty (as it ships), players join as guests, each under an id their machine keeps,
and the server keeps their coins all the same. See `scripts/accounts.rb` and
`scripts/server_gate.rb`.
