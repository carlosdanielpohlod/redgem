#pragma once

// Sky pictures kept on the graphics card after another sky takes their place, so swapping back
// to one (day to night and back, a cut between scenes) neither reads its file again nor works
// its light out again. The renderer holds the sky being drawn apart; this holds the ones not
// being drawn, least recently put away first out, under a budget of bytes and of pictures. The
// most recently put away is always kept, however large: one 8K sky is some 268 MB of half
// floats, and the swap back to it is the one this exists for.
//
// A picture is known by the folder and name the environment asked for, the width it was loaded
// at most at (a quality's share), and what its file was when it was loaded (SkyPictureStamp):
// a file changed on disk since is not the picture kept, and the kept one is handed back to be
// let go. What is let go is always handed back, never freed here, so this needs no graphics
// card and can be tested with stand-in entries.

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "render/sky_picture.hpp"

namespace redgem::render_detail {

// What the renderer keeps of skies not being drawn: a few pictures (day, night, an interior's),
// and at most this many bytes of them on the card besides the one being drawn. The most
// recently put away is kept even over the budget (see above), so this bounds the rest.
inline constexpr std::size_t kSkyCacheByteBudget = 256u * 1024u * 1024u;
inline constexpr std::size_t kSkyCacheMostEntries = 4;

// What a sky picture was loaded as: the folder and name asked for, the most pixels across it
// was loaded at, and its file as it then was (nothing: no file was there, or the name was
// refused). Two keys name the same kept picture only when all of it matches.
struct SkyCacheKey {
  std::filesystem::path folder;
  std::string name;
  std::uint32_t widest = 0;
  std::optional<SkyPictureStamp> stamp;

  bool operator==(const SkyCacheKey& other) const {
    return folder == other.folder && name == other.name && widest == other.widest && stamp == other.stamp;
  }
  // The same picture asked for, whatever its file has become since.
  bool same_picture(const SkyCacheKey& other) const {
    return folder == other.folder && name == other.name && widest == other.widest;
  }
};

template <typename Entry>
class SkyCache {
 public:
  SkyCache(std::size_t byte_budget, std::size_t most_entries)
      : byte_budget_(byte_budget), most_entries_(most_entries) {}

  // The kept picture `key` names, taken out to be drawn; nothing when none is kept, or the one
  // kept was loaded from a file that has since changed (then it is put in `stale`, to be let go,
  // and the picture must be loaded anew).
  std::optional<Entry> take(const SkyCacheKey& key, std::vector<Entry>& stale) {
    for (auto held = held_.begin(); held != held_.end(); ++held) {
      if (!held->key.same_picture(key)) continue;
      std::optional<Entry> taken;
      if (held->key == key)
        taken = std::move(held->entry);
      else
        stale.push_back(std::move(held->entry));
      bytes_ -= held->bytes;
      held_.erase(held);
      return taken;
    }
    return std::nullopt;
  }

  // Keeps a picture put away for `key`, of `bytes` on the card, as the most recently put away.
  // What no longer fits (the least recently put away, over the budget or the count, but never
  // the one just put away), and any older keeping of the same picture, comes back to be let go.
  std::vector<Entry> put(SkyCacheKey key, Entry entry, std::size_t bytes) {
    std::vector<Entry> let_go;
    forget(key, let_go);
    held_.push_back(Held{std::move(key), std::move(entry), bytes});
    bytes_ += bytes;
    evict(let_go);
    return let_go;
  }

  // Everything kept, to be let go (the game's folder changed, or the window is closing).
  std::vector<Entry> clear() {
    std::vector<Entry> let_go;
    let_go.reserve(held_.size());
    for (Held& held : held_) let_go.push_back(std::move(held.entry));
    held_.clear();
    bytes_ = 0;
    return let_go;
  }

  std::size_t entries() const { return held_.size(); }
  std::size_t bytes() const { return bytes_; }

 private:
  // Any older keeping of the same picture, into `let_go`: a picture is kept at most once.
  void forget(const SkyCacheKey& key, std::vector<Entry>& let_go) {
    for (auto held = held_.begin(); held != held_.end();) {
      if (!held->key.same_picture(key)) {
        ++held;
        continue;
      }
      let_go.push_back(std::move(held->entry));
      bytes_ -= held->bytes;
      held = held_.erase(held);
    }
  }

  // The least recently put away, into `let_go`, while too much is kept; never the newest.
  void evict(std::vector<Entry>& let_go) {
    while (held_.size() > 1 && (held_.size() > most_entries_ || bytes_ > byte_budget_)) {
      let_go.push_back(std::move(held_.front().entry));
      bytes_ -= held_.front().bytes;
      held_.erase(held_.begin());
    }
  }

  struct Held {
    SkyCacheKey key;
    Entry entry;
    std::size_t bytes = 0;
  };

  std::size_t byte_budget_;
  std::size_t most_entries_;
  std::vector<Held> held_;  // least recently put away first
  std::size_t bytes_ = 0;
};

}  // namespace redgem::render_detail
