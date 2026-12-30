#include "permission_client.h"
#include "peach_core_permission_client.h"
using namespace peach::services;
struct peach_permission_client { std::shared_ptr<PermissionClient> value; };
struct peach_permission_client_subscription { std::shared_ptr<ClientSubscription> value; };
namespace {
Value envelope(Reply reply) { auto result = record({{"value", std::move(reply.value)}}); if (reply.error) result.set("error", *reply.error); return result; }
Reply primitive(const peach_permission_client_host& host, unsigned operation, Value args = {}) {
  auto result = std::unique_ptr<Value>(host.primitive(host.user, operation, &args));
  if (!result) return {};
  const auto& error = result->get("error");
  return {result->get("value"), error.defined() ? std::optional<std::string>(error.text) : std::nullopt};
}
}
extern "C" peach_permission_client* peach_permission_client_create(const peach_permission_client_host* host) {
  if (!host || !host->scheduler.schedule || !host->primitive || !host->perform) return nullptr;
  const auto io = *host;
  PermissionClientHost adapter{io.scheduler, [io](Value operation) {
    Future future(io.scheduler);
    io.perform(io.user, &operation, new Future(future), [](void* context, const Value* value, const char* error, size_t len) { auto future = std::unique_ptr<Future>(static_cast<Future*>(context)); future->settle({value ? *value : Value(), error ? std::optional<std::string>(std::string(error, len)) : std::nullopt}); });
    return future;
  }, [io] { return primitive(io, PEACH_SETTINGS_HOST_PLATFORM).value.text; }, [io] { return primitive(io, PEACH_SETTINGS_HOST_SCOPE).value; }, [io] { return primitive(io, PEACH_SETTINGS_HOST_CAPTURE); }, [io](std::string error) { primitive(io, PEACH_SETTINGS_HOST_WARNING, error); }, [io](Value route) { return primitive(io, PEACH_SETTINGS_HOST_RETAIN_ROUTE, std::move(route)).value; }};
  return new peach_permission_client{std::make_shared<PermissionClient>(std::move(adapter))};
}
extern "C" void peach_permission_client_destroy(peach_permission_client* client) { delete client; }
extern "C" void peach_permission_client_call(peach_permission_client* client, peach_permission_client_operation operation, const Value* args, void* user, peach_service_reply reply) {
  if (!client || !reply) return;
  auto owner = client->value;
  owner->call(operation, args ? *args : Value()).observe([owner, user, reply](const Reply& result) { reply(user, &result.value, result.error ? result.error->data() : nullptr, result.error ? result.error->size() : 0); });
}
extern "C" Value* peach_permission_client_sync(peach_permission_client* client, peach_permission_client_sync_operation operation, const Value* input) {
  if (!client) return nullptr;
  auto owner = client->value; const auto args = input ? *input : Value();
  Reply result;
  switch (operation) {
    case PEACH_SETTINGS_READ_STATUS: result = owner->readStatus(args.get("appId").text, args.get("kind").text, args.get("notificationSettings").truthy()); break;
    case PEACH_SETTINGS_INITIAL_ROUTE: result = owner->initialRoute(); break;
    case PEACH_SETTINGS_OPEN_ROUTE: result = owner->openRoute(args); break;
    case PEACH_SETTINGS_ROUTE_EVENT: result = owner->routeEvent(args); break;
    case PEACH_SETTINGS_SNAPSHOT_CHANGED: result = owner->settingsChanged(args); break;
    case PEACH_SETTINGS_APPS_CHANGED: result = owner->appsChanged(args); break;
    case PEACH_SETTINGS_CAPTURE_ROUTES: result = owner->startCapture(); break;
  }
  return new Value(envelope(std::move(result)));
}
extern "C" peach_permission_client_subscription* peach_permission_client_subscribe(peach_permission_client* client, peach_permission_client_scope scope, const char* app, size_t len, uint64_t identity, void* user, peach_service_listener listener, Value** error) {
  if (error) *error = nullptr;
  if (!client || !listener || (!app && len)) return nullptr;
  auto owner = client->value;
  ClientNotify notify = [user, listener](const Value& value) { auto error = listener(user, &value); return error.data ? std::optional<std::string>(std::string(error.data, error.len)) : std::nullopt; };
  std::pair<std::shared_ptr<ClientSubscription>, std::optional<std::string>> result;
  if (scope == PEACH_SETTINGS_SUBSCRIBE_APP) result.first = owner->subscribeApp(app ? std::string(app, len) : std::string(), identity, std::move(notify));
  else if (scope == PEACH_SETTINGS_SUBSCRIBE_CATALOG) result = owner->subscribeCatalog(identity, std::move(notify));
  else if (scope == PEACH_SETTINGS_SUBSCRIBE_ROUTE) result = owner->subscribeRoute(identity, std::move(notify));
  if (error && result.second) *error = new Value(*result.second);
  return result.first ? new peach_permission_client_subscription{std::move(result.first)} : nullptr;
}
extern "C" void peach_permission_client_unsubscribe(peach_permission_client_subscription* subscription) { if (subscription) subscription->value->unsubscribe(); }
extern "C" void peach_permission_client_subscription_destroy(peach_permission_client_subscription* subscription) { delete subscription; }
