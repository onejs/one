#include "permission_client.h"
namespace peach::services {
std::optional<std::string> ClientListeners::publish(const Value& value) {
  uint64_t last = 0;
  for (;;) {
    ClientNotify notify; uint64_t sequence = 0;
    for (const auto& [key, entry] : entries_) {
      if (entry.sequence > last && (!notify || entry.sequence < sequence)) {
        notify = entry.notify;
        sequence = entry.sequence;
      }
    }
    if (!notify) return {};
    auto error = notify(value); if (error) return error;
    last = sequence;
  }
}
void PermissionClient::retain(const Value& snapshot) {
  auto statuses = Value::object();
  for (const auto& permission : snapshot.get("permissions").items) statuses.set(permission.get("kind").text, permission.get("status"));
  statuses.set("notificationSettings", snapshot.get("notifications"));
  statuses_.set(snapshot.get("platform").text + '\0' + snapshot.get("appId").text, std::move(statuses));
}
Reply PermissionClient::capture() {
  if (capturing_) return {};
  auto result = host_.captureRoutes();
  if (!result.error) capturing_ = true;
  return result;
}
Future PermissionClient::request(Value operation, std::string kind, std::string field) {
  auto self = shared_from_this();
  return host_.perform(std::move(operation)).map([self, kind = std::move(kind), field = std::move(field)](const Reply& reply) {
    if (reply.error) return reply;
    if (reply.value.get("kind").text == kind) return Reply{field.empty() ? Value() : reply.value.get(field), {}};
    const auto& message = reply.value.get("message");
    return Reply{{}, message.defined() && message.kind != PEACH_SERVICE_NULL ? message.text : "unexpected permission result: " + reply.value.get("kind").text};
  });
}
Future PermissionClient::call(unsigned operation, Value args) {
  if (operation == 0) return request(record({{"kind", "list-settings-apps"}}), "settings-apps", "apps");
  const auto platform = host_.platform();
  auto message = record({{"kind", "get-app-settings"}, {"appId", args.get("appId")}, {"platform", platform}});
  if (operation == 1) {
    const auto key = platform + '\0' + args.get("appId").text;
    const auto current = revisions_.get(key); const auto revision = current ? *current : 0;
    auto self = shared_from_this();
    return request(std::move(message), "app-settings", "snapshot").map([self, key, revision](const Reply& reply) {
      const auto live = self->revisions_.get(key);
      if (!reply.error && revision == (live ? *live : 0)) self->retain(reply.value);
      return reply;
    });
  }
  if (operation == 2) message.set("kind", "set-app-permission").set("permission", args.get("permission")).set("mutation", args.get("mutation"));
  else if (operation == 3) message.set("kind", "patch-notification-settings").set("patch", args.get("patch"));
  else if (operation == 4) message.set("kind", "set-app-declared-setting").set("key", args.get("key")).set("value", args.get("value")).set("callerStorageScopeUrl", host_.scope());
  else if (operation == 5) message.set("kind", "reset-app-permissions");
  else return Future::rejected(host_.scheduler, "unknown app settings operation");
  return request(std::move(message), operation == 5 ? "completed" : "app-settings", operation == 5 ? "" : "snapshot");
}
Reply PermissionClient::readStatus(std::string app, std::string kind, bool notificationSettings) {
  const auto statuses = statuses_.get(host_.platform() + '\0' + app);
  if (!statuses) return {{}, "system permission status snapshot has not been prepared"};
  if (notificationSettings && kind == "notifications") return {statuses->get("notificationSettings"), {}};
  const auto& status = statuses->get(kind);
  if (status.defined() && status.kind != PEACH_SERVICE_NULL) return {status, {}};
  const auto entry = permissionCatalogEntry(kind);
  return entry ? Reply{entry->get("initialStatus"), {}} : Reply{{}, "[sootsim] unknown system permission: " + kind};
}
Reply PermissionClient::initialRoute() { auto result = capture(); if (result.error) return result; auto copy = route_; if (copy.truthy()) { copy.resource.reset(); copy.kind = PEACH_SERVICE_OBJECT; } return {std::move(copy), {}}; }
Reply PermissionClient::openRoute(Value route) { route_ = route; return {{}, routeListeners_.publish(route)}; }
Reply PermissionClient::routeEvent(Value detail) { if (detail.get("appId").text != "settings" || !detail.get("settingsPage").truthy()) return {}; return openRoute(host_.retainRoute(record({{"kind", "system"}, {"page", detail.get("settingsPage")}}))); }
Reply PermissionClient::settingsChanged(Value snapshot) {
  if (snapshot.get("platform").text != host_.platform()) return {};
  const auto key = snapshot.get("platform").text + '\0' + snapshot.get("appId").text;
  const auto live = revisions_.get(key); revisions_.set(key, (live ? *live : 0) + 1);
  retain(snapshot);
  const auto group = apps_.get(snapshot.get("appId").text);
  auto retained = group ? *group : nullptr;
  return {{}, retained ? retained->publish(snapshot) : std::nullopt};
}
Reply PermissionClient::appsChanged(Value apps) { catalog_ = apps; ++catalogRevision_; return {{}, catalogListeners_.publish(apps)}; }
std::shared_ptr<ClientSubscription> PermissionClient::subscribeApp(std::string app, uint64_t identity, ClientNotify notify) {
  auto found = apps_.get(app); auto group = found ? *found : std::make_shared<ClientListeners>();
  if (!found) apps_.set(app, group);
  group->add(identity, std::move(notify)); auto self = shared_from_this();
  return std::make_shared<ClientSubscription>(ClientSubscription{[self, app, group, identity] {
    group->erase(identity);
    if (group->empty()) {
      if (auto live = self->apps_.get(app); live && *live == group) self->apps_.erase(app);
    }
  }});
}
std::pair<std::shared_ptr<ClientSubscription>, std::optional<std::string>> PermissionClient::subscribeCatalog(uint64_t identity, ClientNotify notify) {
  auto self = shared_from_this(); auto subscribed = std::make_shared<bool>(true);
  auto subscription = std::make_shared<ClientSubscription>(ClientSubscription{[self, identity, subscribed] { *subscribed = false; self->catalogListeners_.erase(identity); }});
  catalogListeners_.add(identity, notify);
  if (catalog_.truthy()) return {std::move(subscription), notify(catalog_)};
  const auto revision = catalogRevision_;
  if (!initialCatalog_) initialCatalog_ = call(0, {});
  auto initial = *initialCatalog_;
  initial.observe([self, subscribed, revision, initial, notify](const Reply& reply) {
    auto error = reply.error;
    if (!error && *subscribed && revision == self->catalogRevision_) { self->catalog_ = reply.value; error = notify(reply.value); }
    if (error) {
      if (self->initialCatalog_ && self->initialCatalog_->id() == initial.id()) self->initialCatalog_.reset();
      self->host_.warning(*error);
    }
  });
  return {std::move(subscription), {}};
}
std::pair<std::shared_ptr<ClientSubscription>, std::optional<std::string>> PermissionClient::subscribeRoute(uint64_t identity, ClientNotify notify) {
  auto result = capture(); if (result.error) return {{}, result.error};
  routeListeners_.add(identity, std::move(notify)); auto self = shared_from_this();
  return {std::make_shared<ClientSubscription>(ClientSubscription{[self, identity] { self->routeListeners_.erase(identity); }}), {}};
}
}
