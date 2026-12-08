#include "permission_store.h"
#include "permission_operations.h"
#include "permission_boot_seed.h"
#include "peach_core_permission_operations.h"
using namespace peach::services;
struct peach_permission_store { std::shared_ptr<PermissionStore> value; };
struct peach_permission_memory { PermissionMemory value; explicit peach_permission_memory(const Value& initial) : value(initial) {} };
extern "C" peach_permission_store* peach_permission_store_create(const peach_permission_host* host) {
  if (!host || !host->scheduler.schedule || !host->request || !host->now_ms || !host->compare || !host->same_json) return nullptr;
  auto store = new peach_permission_store{std::make_shared<PermissionStore>(*host)};
  store->value->initialize();
  return store;
}
extern "C" void peach_permission_store_destroy(peach_permission_store* store) { delete store; }
extern "C" uint64_t peach_permission_store_call(peach_permission_store* store, peach_permission_operation operation, const Value* args, void* user, peach_permission_reply reply) {
  if (!store || !args || !reply) return 0;
  auto owner = store->value;
  auto future = owner->call(operation, *args);
  future.observe([owner, user, reply](const Reply& result) { reply(user, &result.value, result.error ? result.error->data() : nullptr, result.error ? result.error->size() : 0); });
  return future.id();
}
extern "C" peach_permission_subscription peach_permission_store_subscribe(peach_permission_store* store, const char* scope, const char* app, size_t app_len, uint64_t identity, void* user, peach_permission_listener callback) {
  if (!store || !scope || !callback) return {};
  return store->value->subscribe(scope, app ? std::string(app, app_len) : std::string(), identity, [user, callback](const Value& value) { const auto error = callback(user, &value); return error.data ? std::optional<std::string>(std::string(error.data, error.len)) : std::nullopt; });
}
extern "C" void peach_permission_store_unsubscribe(peach_permission_store* store, peach_permission_subscription subscription) { if (store) store->value->unsubscribe(subscription); }
extern "C" peach_permission_memory* peach_permission_memory_create(const Value* initial) { return new peach_permission_memory(initial ? *initial : Value()); }
extern "C" void peach_permission_memory_destroy(peach_permission_memory* memory) { delete memory; }
extern "C" Value* peach_permission_memory_call(peach_permission_memory* memory, peach_permission_io operation, const Value* args) { return memory ? new Value(memory->value.call(operation, args ? *args : Value()).value) : nullptr; }

struct peach_permission_scope { std::shared_ptr<PermissionOperationScope> value = std::make_shared<PermissionOperationScope>(); };
struct peach_permission_executor { std::shared_ptr<PermissionOperations> value; };
namespace {
Value replyValue(Reply reply) {
  auto result = record({{"value", std::move(reply.value)}});
  if (reply.error) result.set("error", std::move(*reply.error));
  return result;
}
PermissionBootInbox inboxHost(peach_permission_inbox_host host) {
  auto call = [host](peach_permission_inbox_operation operation, Value argument = {}) {
    auto result = std::unique_ptr<Value>(host.call(host.user, operation, &argument));
    if (!result) return Reply{};
    const auto& error = result->get("error");
    return Reply{result->get("value"), error.defined() ? std::optional<std::string>(error.text) : std::nullopt};
  };
  return {[call] { return call(PEACH_PERMISSION_INBOX_READ); }, [call] { return call(PEACH_PERMISSION_INBOX_ERASE); }, [call](const Value& value) { return call(PEACH_PERMISSION_INBOX_PARSE_JSON, value); }};
}
void deliver(const std::shared_ptr<PermissionStore>& owner, const Future& future, void* user, peach_permission_reply reply) {
  future.observe([owner, user, reply](const Reply& result) { reply(user, &result.value, result.error ? result.error->data() : nullptr, result.error ? result.error->size() : 0); });
}
}
extern "C" peach_permission_scope* peach_permission_scope_create() { return new peach_permission_scope; }
extern "C" void peach_permission_scope_destroy(peach_permission_scope* scope) { delete scope; }
extern "C" void peach_permission_scope_hold(peach_permission_scope* scope, const Value* seed, const char* app, size_t len) { if (scope) scope->value->hold(seed ? *seed : Value(), app ? std::string(app, len) : std::string()); }
extern "C" peach_permission_executor* peach_permission_executor_create(peach_permission_store* store, peach_permission_scope* scope, const peach_permission_operation_host* host) {
  if (!store || !scope || !host || !host->resolve_app || !host->request) return nullptr;
  const auto primitives = *host;
  const auto scheduler = store->value->scheduler();
  PermissionOperationHost bridge;
  bridge.presenter = primitives.presenter ? *primitives.presenter : Value();
  bridge.resolve = [primitives](const Value& app) {
    auto result = std::unique_ptr<Value>(primitives.resolve_app(primitives.user, &app));
    if (!result) return Reply{};
    const auto& error = result->get("error");
    return Reply{result->get("value"), error.defined() ? std::optional<std::string>(error.text) : std::nullopt};
  };
  bridge.request = [primitives, scheduler](PermissionOperationIO operation, Value arguments) {
    Future result(scheduler);
    primitives.request(primitives.user, static_cast<peach_permission_operation_io>(operation), &arguments, new Future(result), [](void* context, const Value* value, const char* error, size_t len) {
      auto result = std::unique_ptr<Future>(static_cast<Future*>(context));
      result->settle({value ? *value : Value(), error ? std::optional<std::string>(std::string(error, len)) : std::nullopt});
    });
    return result;
  };
  return new peach_permission_executor{std::make_shared<PermissionOperations>(store->value, scope->value, std::move(bridge), scheduler)};
}
extern "C" void peach_permission_executor_destroy(peach_permission_executor* executor) { delete executor; }
extern "C" void peach_permission_executor_call(peach_permission_executor* executor, const Value* operation, void* user, peach_permission_reply reply) {
  if (!executor || !operation || !reply) return;
  auto owner = executor->value;
  owner->execute(*operation).observe([owner, user, reply](const Reply& result) { reply(user, &result.value, result.error ? result.error->data() : nullptr, result.error ? result.error->size() : 0); });
}
extern "C" Value* peach_permission_boot_seed_parse(const Value* value) { return new Value(replyValue(parseBootSeed(value ? *value : Value()))); }
extern "C" Value* peach_permission_boot_seed_peek(const peach_permission_inbox_host* host) { return new Value(host && host->call ? peekBootSeed(inboxHost(*host)) : Value::null()); }
extern "C" void peach_permission_boot_seed_consume(peach_permission_store* store, const peach_permission_inbox_host* host, void* user, peach_permission_reply reply) {
  if (store && host && host->call && reply) deliver(store->value, consumeBootSeed(store->value, inboxHost(*host), store->value->scheduler()), user, reply);
}
