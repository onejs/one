#include "storage.h"
namespace peach::services {
Value WorkerStorage::key(double index) {
  if (!keys_) { keys_.emplace(); for (const auto& [key, value] : entries_) keys_->push_back(key); }
  if (!std::isfinite(index) || index < 0 || std::floor(index) != index || index >= keys_->size()) return Value::null();
  return Value((*keys_)[static_cast<size_t>(index)]);
}
Reply WorkerStorage::apply(Value message, bool incoming) {
  const auto operation = message.get("op").text;
  const auto key = message.get("key");
  if (operation == "clear") { entries_.clear(); keys_.reset(); }
  else if (operation == "remove") { if (key.kind == PEACH_SERVICE_TEXT && entries_.erase(key.text)) keys_.reset(); }
  else if (operation == "set" && key.kind == PEACH_SERVICE_TEXT) {
    if (!entries_.get(key.text)) keys_.reset();
    auto value = message.get("value");
    entries_.set(key.text, value.defined() && value.kind != PEACH_SERVICE_NULL ? value.text : std::string());
  }
  if (!incoming && changed_) { auto event = record({{"type", "storageSync"}, {"storage", name_}, {"op", operation}}); if (message.has("key")) event.set("key", key); if (message.has("value")) event.set("value", message.get("value")); return {{}, changed_(std::move(event))}; }
  return {};
}
}
namespace peach::services {
Reply StorageSync::apply(WorkerStorage* storage, std::function<Reply(Value)> host, Value message) {
  if (!storage && !host) return {};
  if (storage) { auto result = storage->apply(message, true); if (result.error) return result; }
  else {
    const auto op = message.get("op").text;
    if ((op == "set" || op == "remove") && message.get("key").kind != PEACH_SERVICE_TEXT) return {};
    auto command = record({{"op", op}, {"key", message.get("key")}, {"value", message.get("value").kind == PEACH_SERVICE_NULL || !message.get("value").defined() ? Value("") : message.get("value")}});
    if (op == "clear" || op == "set" || op == "remove") { auto result = host(std::move(command)); if (result.error) return result; }
  }
  uint64_t last = 0;
  for (;;) {
    std::function<void(const Value&)> next; uint64_t sequence = 0;
    for (const auto& [key, listener] : listeners_) {
      if (listener.sequence > last && (!next || listener.sequence < sequence)) {
        next = listener.callback;
        sequence = listener.sequence;
      }
    }
    if (!next) break;
    next(message); last = sequence;
  }
  return {};
}
}
