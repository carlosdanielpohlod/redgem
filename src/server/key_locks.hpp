#pragma once

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

namespace redgem::server {

// How long a thread that already holds a key's lock waits for another key's before it gives up.
// Only such a nested wait is bounded: two rooms each holding one key and waiting for the other's
// would otherwise wait for ever.
inline constexpr std::chrono::milliseconds kNestedKeyWait{250};

// One lock per key of a save, so that changes to different keys (each room's own player, say) run
// side by side, and changes to the same key one after another. A key's lock exists while some
// thread holds or waits for it, and is gone after. The same thread may take a key it holds again.
// A thread holding no key waits for as long as it takes; one already holding a key waits at most
// kNestedKeyWait for another, then is refused with SaveKeyBusy: a cycle of rooms waiting for each
// other can only form among such nested waits, so it always breaks. (The wait is bounded whether or
// not there is a cycle: a nested write of a key another room holds for longer is refused too.)
//
// Clearing a slot takes the whole slot instead (hold_for_clear): it waits for the keys other
// threads hold there, and writes of that slot starting meanwhile wait for the clear, so an update
// whose block runs while another room clears cannot write its key back afterwards, and a write
// that had not begun is made after the clear rather than wiped by it. A thread already holding a
// key of the slot writes on (its update began first); a clear from inside an update block waits
// at most kNestedKeyWait for other rooms' keys, like any nested write, then is refused.
class KeyLocks {
  using Name = std::pair<std::string, std::string>;  // the slot (empty for the save itself), the key
  // (Kept by hand under table_lock_, not in a timed mutex of its own: ThreadSanitizer does not
  // follow every way a timed mutex is locked, and would see unlocks of mutexes never locked.)
  struct Entry {
    std::thread::id owner;  // the thread holding it, while depth > 0
    int depth = 0;          // how many times its owner holds it
    int users = 0;          // threads holding or waiting for it
  };
  using Entries = std::map<Name, Entry>;
  // A slot while some thread writes, waits to write or clears it: who is clearing it, and how
  // many clears wait to (writers starting meanwhile queue behind those too, so a clear is not
  // held up for ever by writes arriving one after another).
  struct Slot {
    std::thread::id clearing;  // the thread clearing it, while clear_depth > 0
    int clear_depth = 0;       // how many times its clearer holds it
    int clear_waiters = 0;     // threads waiting to clear it
    int users = 0;             // threads writing, waiting to write or clearing it
  };
  using Slots = std::map<std::string, Slot>;

 public:
  // A key held until it is destroyed (on the thread that took it).
  class Hold {
   public:
    Hold(KeyLocks* owner, Entries::iterator entry, Slots::iterator slot) : owner_(owner), entry_(entry), slot_(slot) {}
    Hold(Hold&& other) noexcept
        : owner_(std::exchange(other.owner_, nullptr)), entry_(other.entry_), slot_(other.slot_) {}
    Hold(const Hold&) = delete;
    Hold& operator=(const Hold&) = delete;
    Hold& operator=(Hold&&) = delete;
    ~Hold();

   private:
    KeyLocks* owner_ = nullptr;
    Entries::iterator entry_;
    Slots::iterator slot_;
  };

  // A whole slot held against its writers until it is destroyed (on the thread that took it).
  class ClearHold {
   public:
    ClearHold(KeyLocks* owner, Slots::iterator slot) : owner_(owner), slot_(slot) {}
    ClearHold(ClearHold&& other) noexcept : owner_(std::exchange(other.owner_, nullptr)), slot_(other.slot_) {}
    ClearHold(const ClearHold&) = delete;
    ClearHold& operator=(const ClearHold&) = delete;
    ClearHold& operator=(ClearHold&&) = delete;
    ~ClearHold();

   private:
    KeyLocks* owner_ = nullptr;
    Slots::iterator slot_;
  };

  KeyLocks() = default;
  KeyLocks(const KeyLocks&) = delete;
  KeyLocks& operator=(const KeyLocks&) = delete;

  // Throws SaveKeyBusy when a nested wait ran out.
  Hold hold(const std::string& slot, const std::string& key);
  // The slot against its writers, for clearing it. Throws SaveKeyBusy when a nested wait ran out.
  ClearHold hold_for_clear(const std::string& slot);
  // How many keys have a lock now (for the tests: none once nobody holds one).
  std::size_t size();

 private:
  // Waits until `ready`, as KeyLocks says: for as long as it takes holding no key, else at most
  // kNestedKeyWait. False when a nested wait ran out.
  template <typename Ready>
  bool waited(std::unique_lock<std::mutex>& table, const Ready& ready) {
    if (keys_held() == 0) {
      changed_.wait(table, ready);
      return true;
    }
    return changed_.wait_for(table, kNestedKeyWait, ready);
  }
  // How many key locks the calling thread holds, of every save.
  static int& keys_held();
  // Whether the calling thread holds a key of `slot`, and whether another thread does.
  bool holds_in(const std::string& slot) const;
  bool others_hold_in(const std::string& slot) const;
  // Whether a write of `slot` may begin: no clear of it running or waiting ahead of a thread
  // that holds none of its keys yet.
  bool may_write(const std::string& slot, const Slot& state) const;
  // Whether a clear of `slot` may begin: no other clear running, and no other thread holding a
  // key of it.
  bool may_clear(const std::string& slot, const Slot& state) const;
  // Takes the entry for this thread, waiting as KeyLocks says; false when a nested wait ran out.
  bool acquired(std::unique_lock<std::mutex>& table, const std::string& slot, Entries::iterator entry,
                Slots::iterator state);
  // The clear's two ends, both with table_lock_ held and this thread counted a clear waiter:
  // taken for this thread, or refused after a nested wait ran out (writers queued behind the
  // clear are woken, and SaveKeyBusy is thrown).
  ClearHold clear_taken(Slots::iterator state);
  [[noreturn]] void clear_refused(std::unique_lock<std::mutex>& table, Slots::iterator state);
  // Gives a hold back, and forgets what nobody holds or waits for any more.
  void release(Entries::iterator entry, Slots::iterator slot);
  void release_clear(Slots::iterator slot);
  void leave(Entries::iterator entry);
  void leave_slot(Slots::iterator slot);

  std::mutex table_lock_;            // guards entries_, slots_ and everything in them; let go of while waiting
  std::condition_variable changed_;  // some key or slot was given back, or a clear gave up waiting
  Entries entries_;
  Slots slots_;
};

}  // namespace redgem::server
