#include "peach_core_device_services.h"
#include "clipboard.h"
#include "geolocation.h"
#include "storage.h"
#include <unordered_map>
using namespace peach::services;
struct peach_clipboard { std::shared_ptr<Clipboard> value; };
struct peach_geolocation { std::shared_ptr<Geolocation> value; };
struct peach_worker_storage { WorkerStorage value; };
struct peach_storage_sync { StorageSync value; };
namespace {
struct TimerJob;
struct TimerTable {
  uint64_t nextKey = 0;
  std::unordered_map<uint64_t, std::unique_ptr<TimerJob>> byKey;
  std::unordered_map<uint64_t, uint64_t> timerToKey;
};
struct TimerJob { std::function<void()> call; std::weak_ptr<TimerTable> owner; uint64_t key = 0; uint64_t timer = 0; bool hasTimer = false; };
void timerFired(void* context) {
  auto* raw = static_cast<TimerJob*>(context);
  if (!raw) return;
  auto owner = raw->owner.lock();
  if (!owner) return;
  auto it = owner->byKey.find(raw->key);
  if (it == owner->byKey.end()) return;
  auto job = std::move(it->second);
  owner->byKey.erase(it);
  if (job && job->hasTimer) {
    if (auto mapIt = owner->timerToKey.find(job->timer); mapIt != owner->timerToKey.end() && mapIt->second == job->key)
      owner->timerToKey.erase(mapIt);
  }
  if (job && job->call) job->call();
}
Value envelope(Reply reply) { auto value = record({{"value", std::move(reply.value)}}); if (reply.error) value.set("error", *reply.error); return value; }
Reply owned(Value* input) { auto result = std::unique_ptr<Value>(input); if (!result) return {}; const auto& error = result->get("error"); return {result->get("value"), error.defined() ? std::optional<std::string>(error.text) : std::nullopt}; }
std::optional<std::string> notify(peach_service_listener listener, void* user, const Value& value) { auto error = listener(user, &value); return error.data ? std::optional<std::string>(std::string(error.data, error.len)) : std::nullopt; }
template<class T> void deliver(std::shared_ptr<T> owner, const Future& future, void* user, peach_service_reply reply) { future.observe([owner, user, reply](const Reply& result) { reply(user, &result.value, result.error ? result.error->data() : nullptr, result.error ? result.error->size() : 0); }); }
void complete(void* context, const Value* value, const char* error, size_t len) { auto result = std::unique_ptr<Future>(static_cast<Future*>(context)); if (result) result->settle({value ? *value : Value(), error ? std::optional<std::string>(std::string(error, len)) : std::nullopt}); }
}
extern "C" peach_clipboard* peach_clipboard_create(const peach_clipboard_host* host, const char* source, size_t len) {
  if (!host || !host->scheduler.schedule || !host->primitive || !host->request || (!source && len)) return nullptr;
  const auto io = *host;
  auto primitive = [io](uint32_t op, Value args = {}) { return owned(io.primitive(io.user, op, &args)); };
  ClipboardHost adapter{io.scheduler, [primitive] { return primitive(PEACH_CLIPBOARD_AVAILABLE).value.truthy(); }, [primitive] { primitive(PEACH_CLIPBOARD_OBSERVE); }, [primitive](const std::string& text) { return primitive(PEACH_CLIPBOARD_TEXT_PAYLOAD, text); }, [io](ClipboardIO operation, Value args) { Future result(io.scheduler); io.request(io.user, static_cast<peach_clipboard_io>(operation), &args, new Future(result), complete); return result; }, [primitive](std::string error) { primitive(PEACH_CLIPBOARD_LISTENER_ERROR, error); }};
  return new peach_clipboard{std::make_shared<Clipboard>(std::move(adapter), source ? std::string(source, len) : std::string())};
}
extern "C" void peach_clipboard_destroy(peach_clipboard* clipboard) { delete clipboard; }
extern "C" void peach_clipboard_call(peach_clipboard* clipboard, peach_clipboard_operation operation, const Value* args, void* user, peach_service_reply reply) { if (clipboard && reply) deliver(clipboard->value, clipboard->value->call(static_cast<ClipboardOperation>(operation), args ? *args : Value()), user, reply); }
extern "C" void peach_clipboard_sync_text(peach_clipboard* clipboard, const char* text, size_t len) { if (clipboard && (text || !len)) clipboard->value->syncHostText(text ? std::string(text, len) : std::string()); }
extern "C" void peach_clipboard_changed(peach_clipboard* clipboard, const char* id, size_t len, const Value* types) { if (clipboard && types && (id || !len)) clipboard->value->changed(id ? std::string(id, len) : std::string(), *types); }
extern "C" void peach_clipboard_subscribe(peach_clipboard* clipboard, uint64_t identity, void* user, peach_service_listener listener) { if (clipboard && listener) clipboard->value->subscribe(identity, [user, listener](const Value& value) { return notify(listener, user, value); }); }
extern "C" void peach_clipboard_unsubscribe(peach_clipboard* clipboard, uint64_t identity) { if (clipboard) clipboard->value->unsubscribe(identity); }
extern "C" Value* peach_pasteboard_parse_url(const char* text, size_t len) { if (!text && len) return new Value(Value::null()); auto value = pasteboardURL(text ? std::string(text, len) : std::string()); return new Value(value ? Value(*value) : Value::null()); }
extern "C" peach_geolocation* peach_geolocation_create(const peach_geolocation_host* host) {
  if (!host || !host->scheduler.schedule || !host->arm || !host->cancel) return nullptr;
  const auto io = *host;
  auto jobs = std::make_shared<TimerTable>();
  LocationHost adapter{io.scheduler,
      [io, jobs](double ms, std::function<void()> callback) {
        const uint64_t key = ++jobs->nextKey;
        auto job = std::make_unique<TimerJob>(TimerJob{std::move(callback), jobs, key, 0, false});
        auto* raw = job.get();
        jobs->byKey.emplace(key, std::move(job));
        const auto timer = io.arm(io.user, ms, timerFired, raw);
        if (auto it = jobs->byKey.find(key); it != jobs->byKey.end()) {
          it->second->timer = timer;
          it->second->hasTimer = true;
          jobs->timerToKey[timer] = key;
        }
        return timer;
      },
      [io, jobs](uint64_t timer) {
        io.cancel(io.user, timer);
        if (auto mapIt = jobs->timerToKey.find(timer); mapIt != jobs->timerToKey.end()) {
          jobs->byKey.erase(mapIt->second);
          jobs->timerToKey.erase(mapIt);
        }
      }};
  return new peach_geolocation{std::make_shared<Geolocation>(std::move(adapter))};
}
extern "C" void peach_geolocation_destroy(peach_geolocation* location) { delete location; }
extern "C" Value* peach_geolocation_status(peach_geolocation* location) { return location ? new Value(location->value->status()) : nullptr; }
extern "C" Value* peach_geolocation_set(peach_geolocation* location, const Value* fix) { return location && fix ? new Value(envelope(location->value->set(*fix))) : nullptr; }
extern "C" Value* peach_geolocation_clear(peach_geolocation* location) { return location ? new Value(location->value->clear()) : nullptr; }
extern "C" void peach_geolocation_current(peach_geolocation* location, void* user, peach_service_reply reply) { if (location && reply) deliver(location->value, location->value->current(), user, reply); }
extern "C" Value* peach_geolocation_watch(peach_geolocation* location, void* user, peach_service_listener listener) { if (!location || !listener) return nullptr; const auto result = location->value->watch([user, listener](const Value& value) { return notify(listener, user, value); }); return new Value(envelope({static_cast<double>(result.first), result.second})); }
extern "C" void peach_geolocation_unwatch(peach_geolocation* location, uint64_t id) { if (location) location->value->unwatch(id); }
extern "C" peach_worker_storage* peach_worker_storage_create(const Value* entries, const char* name, size_t len, void* user, peach_service_listener changed) { return new peach_worker_storage{WorkerStorage(entries ? *entries : Value::array(), name ? std::string(name, len) : "local", changed ? std::function<std::optional<std::string>(Value)>([user, changed](Value value) { return notify(changed, user, value); }) : std::function<std::optional<std::string>(Value)>())}; }
extern "C" void peach_worker_storage_destroy(peach_worker_storage* storage) { delete storage; }
extern "C" Value* peach_worker_storage_get(peach_worker_storage* storage, const char* key, size_t len) { return storage && (key || !len) ? new Value(storage->value.get(key ? std::string(key, len) : std::string())) : nullptr; }
extern "C" Value* peach_worker_storage_key(peach_worker_storage* storage, double index) { return storage ? new Value(storage->value.key(index)) : nullptr; }
extern "C" size_t peach_worker_storage_length(peach_worker_storage* storage) { return storage ? storage->value.length() : 0; }
extern "C" Value* peach_worker_storage_apply(peach_worker_storage* storage, const Value* message, uint32_t incoming) { return storage && message ? new Value(envelope(storage->value.apply(*message, incoming))) : nullptr; }
extern "C" peach_storage_sync* peach_storage_sync_create() { return new peach_storage_sync; }
extern "C" void peach_storage_sync_destroy(peach_storage_sync* sync) { delete sync; }
extern "C" void peach_storage_sync_subscribe(peach_storage_sync* sync, uint64_t identity, void* user, peach_service_listener listener) { if (sync && listener) sync->value.subscribe(identity, [user, listener](const Value& message) { listener(user, &message); }); }
extern "C" void peach_storage_sync_unsubscribe(peach_storage_sync* sync, uint64_t identity) { if (sync) sync->value.unsubscribe(identity); }
extern "C" Value* peach_storage_sync_apply(peach_storage_sync* sync, peach_worker_storage* storage, void* user, peach_service_primitive host, const Value* message) { if (!sync || !message) return nullptr; return new Value(envelope(sync->value.apply(storage ? &storage->value : nullptr, host ? std::function<Reply(Value)>([user, host](Value args) { return owned(host(user, 0, &args)); }) : std::function<Reply(Value)>(), *message))); }
