#pragma once

#include <cstddef>
#include <optional>
#include <shared_mutex>
#include <string>
#include <unordered_map>

namespace kv {

// Thread-safe in-memory map from string keys to string values.
// Many readers can run at once; a writer has exclusive access.
class Store {
 public:
  // Returns a copy of the value, or nullopt if the key does not exist.
  std::optional<std::string> get(const std::string& key) const;

  // Inserts the key, or replaces its value if it already exists.
  void set(std::string key, std::string value);

  // Removes the key. Returns true if it existed.
  bool del(const std::string& key);

  std::size_t size() const;

 private:
  mutable std::shared_mutex mutex_;
  std::unordered_map<std::string, std::string> data_;
};

}  // namespace kv
