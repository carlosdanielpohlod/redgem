#pragma once

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace redgem {

// Thrown by a store whose writes of a key wait for each other (a dedicated server's) when a write
// (or a clear) made from inside an update of another key waited too long for this one: the script
// is told, never left to believe the value was written.
class SaveKeyBusy : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

// What a game keeps between runs (Save in Ruby): named values (numbers, texts, true/false, and
// arrays and hashes of them). Whole numbers come back as whole numbers, however they were written
// (a count of 3 is 3, not 3.0). A player's machine keeps them in a file (SaveFile), a dedicated
// server in a database (server/save_database.hpp).
class SaveStore {
 public:
  // What an update makes of a key's value (nullopt: it has none); null removes it.
  using Change = std::function<nlohmann::json(const std::optional<nlohmann::json>& current)>;
  // A whole store's values, by key.
  using Values = std::map<std::string, nlohmann::json>;

  SaveStore() = default;
  virtual ~SaveStore() = default;
  SaveStore(const SaveStore&) = delete;
  SaveStore& operator=(const SaveStore&) = delete;

  virtual std::optional<nlohmann::json> get(const std::string& key) = 0;
  // False when it could not be written. A null value is none: the key is removed.
  virtual bool set(const std::string& key, const nlohmann::json& value) = 0;
  virtual bool remove(const std::string& key) = 0;
  // Everything removed. On a dedicated server it waits for the updates running meanwhile (and
  // may throw SaveKeyBusy from inside an update block: see server/key_locks.hpp), so none of
  // them writes its key back afterwards.
  virtual bool clear() = 0;
  // In the order of their names.
  virtual std::vector<std::string> keys() = 0;
  // Reads a key, makes a new value of it and writes that, with nothing else read or written in
  // between: on a dedicated server, no other room's change to the key gets lost. What `change`
  // throws leaves the key as it was. False when it could not be written. A dedicated server's
  // set, remove, update and clear may throw SaveKeyBusy (see server/key_locks.hpp).
  virtual bool update(const std::string& key, const Change& change) = 0;
  // Puts `values` in place of everything the store holds (null values are none), whole and at once
  // where the backend can: a file in one write, a database in one transaction. This default clears
  // and sets key by key, for a backend that cannot. False when it could not be written.
  virtual bool replace(const Values& values) {
    bool written = clear();
    for (const auto& [key, value] : values) written = set(key, value) && written;
    return written;
  }
  // Where the values are kept, for what is said when they cannot be written.
  virtual std::string where() const = 0;
  // Named views borrow this store's backend and must be destroyed before it. A custom backend
  // may return nullptr to decline slots. The default namespace keeps its existing representation.
  virtual std::unique_ptr<SaveStore> open_slot(const std::string&) { return nullptr; }
  virtual std::vector<std::string> slot_names() { return {}; }
};

}  // namespace redgem
