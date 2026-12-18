#include "server/key_locks.hpp"

#include "storage/save_store.hpp"

namespace redgem::server {

namespace {

constexpr const char* kBusyStart = "Save key '";
constexpr const char* kBusyEnd =
    "' is being changed by another room for too long to be written from inside a Save.update block";
constexpr const char* kClearBusy =
    "the save is being changed by another room for too long to be cleared from inside a Save.update block";

}  // namespace

int& KeyLocks::keys_held() {
  thread_local int held = 0;  // of every save, on this thread
  return held;
}

KeyLocks::Hold::~Hold() {
  if (owner_ != nullptr) owner_->release(entry_, slot_);
}

KeyLocks::ClearHold::~ClearHold() {
  if (owner_ != nullptr) owner_->release_clear(slot_);
}

KeyLocks::Hold KeyLocks::hold(const std::string& slot, const std::string& key) {
  std::unique_lock<std::mutex> table(table_lock_);
  const Entries::iterator entry = entries_.try_emplace({slot, key}).first;
  const Slots::iterator state = slots_.try_emplace(slot).first;
  ++entry->second.users;
  ++state->second.users;
  if (acquired(table, slot, entry, state)) return Hold(this, entry, state);
  table.unlock();
  leave(entry);
  leave_slot(state);
  throw SaveKeyBusy(kBusyStart + key + kBusyEnd);
}

KeyLocks::ClearHold KeyLocks::hold_for_clear(const std::string& slot) {
  std::unique_lock<std::mutex> table(table_lock_);
  const Slots::iterator state = slots_.try_emplace(slot).first;
  ++state->second.users;
  ++state->second.clear_waiters;
  if (waited(table, [&] { return may_clear(slot, state->second); })) return clear_taken(state);
  clear_refused(table, state);
}

KeyLocks::ClearHold KeyLocks::clear_taken(Slots::iterator state) {
  --state->second.clear_waiters;
  state->second.clearing = std::this_thread::get_id();
  ++state->second.clear_depth;
  return ClearHold(this, state);
}

void KeyLocks::clear_refused(std::unique_lock<std::mutex>& table, Slots::iterator state) {
  --state->second.clear_waiters;  // writers queued behind this clear may go on
  table.unlock();
  changed_.notify_all();
  leave_slot(state);
  throw SaveKeyBusy(kClearBusy);
}

// Whether the calling thread holds some key of `slot`.
bool KeyLocks::holds_in(const std::string& slot) const {
  const std::thread::id me = std::this_thread::get_id();
  for (const auto& [name, entry] : entries_) {
    if (name.first == slot && entry.depth > 0 && entry.owner == me) return true;
  }
  return false;
}

bool KeyLocks::others_hold_in(const std::string& slot) const {
  const std::thread::id me = std::this_thread::get_id();
  for (const auto& [name, entry] : entries_) {
    if (name.first == slot && entry.depth > 0 && entry.owner != me) return true;
  }
  return false;
}

bool KeyLocks::may_write(const std::string& slot, const Slot& state) const {
  const bool clearing = state.clear_depth > 0 && state.clearing != std::this_thread::get_id();
  if (!clearing && state.clear_waiters == 0) return true;
  return holds_in(slot);  // an update already running in the slot writes on, ahead of the clear
}

bool KeyLocks::may_clear(const std::string& slot, const Slot& state) const {
  const bool clearing = state.clear_depth > 0 && state.clearing != std::this_thread::get_id();
  return !clearing && !others_hold_in(slot);
}

// Waiting for as long as it takes when the thread holds no other key, else at most kNestedKeyWait.
bool KeyLocks::acquired(std::unique_lock<std::mutex>& table, const std::string& slot, Entries::iterator entry,
                        Slots::iterator state) {
  const std::thread::id me = std::this_thread::get_id();
  const auto ready = [&] {
    const bool free = entry->second.depth == 0 || entry->second.owner == me;
    return free && may_write(slot, state->second);
  };
  if (!waited(table, ready)) return false;
  entry->second.owner = me;
  ++entry->second.depth;
  ++keys_held();
  return true;
}

void KeyLocks::release(Entries::iterator entry, Slots::iterator slot) {
  {
    const std::lock_guard<std::mutex> table(table_lock_);
    --entry->second.depth;
    --keys_held();
  }
  changed_.notify_all();
  leave(entry);
  leave_slot(slot);
}

void KeyLocks::release_clear(Slots::iterator slot) {
  {
    const std::lock_guard<std::mutex> table(table_lock_);
    --slot->second.clear_depth;
  }
  changed_.notify_all();
  leave_slot(slot);
}

std::size_t KeyLocks::size() {
  const std::lock_guard<std::mutex> hold(table_lock_);
  return entries_.size();
}

// (Map entries stay where they are while others come and go: the iterator stays good.)
void KeyLocks::leave(Entries::iterator entry) {
  const std::lock_guard<std::mutex> hold(table_lock_);
  if (--entry->second.users == 0) entries_.erase(entry);
}

void KeyLocks::leave_slot(Slots::iterator slot) {
  const std::lock_guard<std::mutex> hold(table_lock_);
  if (--slot->second.users == 0) slots_.erase(slot);
}

}  // namespace redgem::server
