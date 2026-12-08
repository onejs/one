#ifndef PEACH_WORKER_STORAGE_H_
#define PEACH_WORKER_STORAGE_H_
#include "service_map.h"
#include "service_future.h"
#include <optional>
#include <functional>
namespace peach::services {
class WorkerStorage {
  OrderedMap<std::string> entries_;
  std::optional<std::vector<std::string>> keys_;
  std::string name_;
  std::function<std::optional<std::string>(Value)> changed_;
 public:
  WorkerStorage(const Value& entries, std::string name, std::function<std::optional<std::string>(Value)> changed) : name_(std::move(name)), changed_(std::move(changed)) {
    for (const auto& pair : entries.items) entries_.set(pair.items[0].text, pair.items[1].text);
  }
  Value get(const std::string& key) const { const auto value = entries_.get(key); return value ? Value(*value) : Value::null(); }
  Value key(double index);
  double length() const { return entries_.size(); }
  Reply apply(Value message, bool incoming);
};
}

namespace peach::services {
class StorageSync {
  struct Listener { uint64_t identity, sequence; std::function<void(const Value&)> callback; };
  OrderedMap<Listener> listeners_;
  uint64_t sequence_ = 0;
 public:
  void subscribe(uint64_t identity, std::function<void(const Value&)> callback) { const auto key = std::to_string(identity); if (!listeners_.get(key)) listeners_.set(key, {identity, ++sequence_, std::move(callback)}); }
  void unsubscribe(uint64_t identity) { listeners_.erase(std::to_string(identity)); }
  Reply apply(WorkerStorage* storage, std::function<Reply(Value)> host, Value message);
};
}

#endif
