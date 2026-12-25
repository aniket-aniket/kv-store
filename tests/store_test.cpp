#include "kv/store.h"

#include <string>
#include <thread>
#include <vector>

#include "check.h"

namespace {

void missing_key_returns_nothing() {
  kv::Store store;
  CHECK(!store.get("missing"));
  CHECK(!store.del("missing"));
  CHECK(store.size() == 0);
}

void set_replaces_the_old_value() {
  kv::Store store;
  store.set("name", "first");
  store.set("name", "second");
  CHECK(store.get("name") == "second");
  CHECK(store.size() == 1);
}

void deleted_key_is_gone() {
  kv::Store store;
  store.set("name", "value");
  CHECK(store.del("name"));
  CHECK(!store.get("name"));
  CHECK(store.size() == 0);
}

void keys_and_values_can_hold_any_bytes() {
  kv::Store store;
  const std::string key("a\0b", 3);
  const std::string value("\r\n\0", 3);
  store.set(key, value);
  store.set("", "");
  CHECK(store.get(key) == value);
  CHECK(!store.get("a"));
  CHECK(store.get("") == "");
}

void concurrent_writers_and_readers_lose_nothing() {
  constexpr int kThreads = 8;
  constexpr int kKeysPerThread = 1000;
  kv::Store store;
  std::vector<std::thread> threads;
  for (int t = 0; t < kThreads; ++t) {
    threads.emplace_back([&store, t] {
      for (int i = 0; i < kKeysPerThread; ++i) {
        const std::string key = std::to_string(t) + ":" + std::to_string(i);
        store.set(key, std::to_string(i));
        CHECK(store.get(key) == std::to_string(i));
        store.set("shared", key);
        CHECK(store.get("shared"));
      }
    });
  }
  for (auto& thread : threads) thread.join();
  CHECK(store.size() == kThreads * kKeysPerThread + 1);
}

}  // namespace

int main() {
  missing_key_returns_nothing();
  set_replaces_the_old_value();
  deleted_key_is_gone();
  keys_and_values_can_hold_any_bytes();
  concurrent_writers_and_readers_lose_nothing();
  std::cout << "store_test: all checks passed\n";
}
