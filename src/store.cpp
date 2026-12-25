#include "kv/store.h"

#include <mutex>
#include <utility>

namespace kv {

std::optional<std::string> Store::get(const std::string& key) const {
  std::shared_lock lock(mutex_);
  auto it = data_.find(key);
  if (it == data_.end()) return std::nullopt;
  return it->second;
}

void Store::set(std::string key, std::string value) {
  std::unique_lock lock(mutex_);
  data_.insert_or_assign(std::move(key), std::move(value));
}

bool Store::del(const std::string& key) {
  std::unique_lock lock(mutex_);
  return data_.erase(key) > 0;
}

std::size_t Store::size() const {
  std::shared_lock lock(mutex_);
  return data_.size();
}

}  // namespace kv
