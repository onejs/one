#include "permission_store.h"
#include <algorithm>

namespace peach::services {
namespace {
Value array(std::initializer_list<Value> values) { auto result = Value::array(); result.items = values; return result; }
Value merge(Value left, const Value& right) { for (size_t i = 0; i < right.keys.size(); ++i) left.set(right.keys[i], right.items[i]); return left; }
std::string keyOf(const Value& row) { return permissionKey(row.get("appId").text, row.get("platform").text, row.get("kind").text); }
double revision(const Value& row) { return row.get("revision").kind == PEACH_SERVICE_NUMBER ? row.get("revision").number : 0; }
bool starts(const std::string& value, const std::string& prefix) { return value.compare(0, prefix.size(), prefix) == 0; }
Value appArgs(const std::string& app) { return record({{"appId", app}}); }
Value rowArgs(const std::string& app, const std::string& platform, const std::string& kind) { return record({{"appId", app}, {"platform", platform}, {"kind", kind}}); }
Value nullish(const Value& value, const Value& fallback) { return value.defined() && value.kind != PEACH_SERVICE_NULL ? value : fallback; }
template<class T, class Predicate> void eraseWhere(OrderedMap<T>& map, Predicate predicate) {
  std::vector<std::string> keys;
  for (const auto& [key, value] : map) if (predicate(key, value)) keys.push_back(key);
  for (const auto& key : keys) map.erase(key);
}
}
PermissionStore::PermissionStore(peach_permission_host host) : host_(host), ready_(host.scheduler) {}
Future PermissionStore::resolved(Value value) const { return Future::resolved(host_.scheduler, std::move(value)); }
Future PermissionStore::rejected(std::optional<std::string> error) const { return Future::rejected(host_.scheduler, std::move(error)); }
Future PermissionStore::io(peach_permission_io operation, Value arguments) {
  Future future(host_.scheduler);
  host_.request(host_.user, operation, &arguments, new Future(future), [](void* context, const peach_service_value* value, const char* error, size_t len) {
    auto future = std::unique_ptr<Future>(static_cast<Future*>(context));
    future->settle({value ? *value : Value(), error ? std::optional<std::string>(std::string(error, len)) : std::nullopt});
  });
  return future;
}
void PermissionStore::initialize() {
  io(PEACH_PERMISSION_LOAD).observe([self = shared_from_this()](const Reply& reply) {
    if (!reply.error) {
      for (const auto& app : reply.value.get("apps").items) self->apps_.set(app.get("appId").text, app);
      for (const auto& row : reply.value.get("permissions").items) self->permissions_.set(keyOf(row), row);
    }
    self->ready_.settle({{}, reply.error});
  });
}
Future PermissionStore::afterReady(std::function<Future()> operation) {
  return ready_.then([self = shared_from_this(), operation = std::move(operation)](const Reply& reply) { return !reply.error ? operation() : self->rejected(reply.error); });
}
double PermissionStore::claim(const std::string& key) { return tokens_[key] = ++sequence_; }
bool PermissionStore::current(const std::string& key, double token) const { const auto found = tokens_.find(key); return found != tokens_.end() && found->second == token; }
Value PermissionStore::appList() const {
  auto result = Value::array();
  for (const auto& [key, app] : apps_) result.items.push_back(app);
  std::stable_sort(result.items.begin(), result.items.end(), [&](const Value& a, const Value& b) {
    const auto& left = a.get("displayName").text; const auto& right = b.get("displayName").text;
    return host_.compare(host_.user, left.data(), left.size(), right.data(), right.size()) < 0;
  });
  return result;
}
Value PermissionStore::snapshot(const std::string& app, const std::string& platform) const {
  auto combined = permissions_;
  for (const auto& [key, row] : session_) combined.set(key, row);
  auto rows = Value::array();
  for (const auto& [key, row] : combined) if (row.get("appId").text == app && row.get("platform").text == platform) rows.items.push_back(row);
  std::stable_sort(rows.items.begin(), rows.items.end(), [&](const Value& a, const Value& b) {
    const auto& left = a.get("kind").text; const auto& right = b.get("kind").text;
    return host_.compare(host_.user, left.data(), left.size(), right.data(), right.size()) < 0;
  });
  for (auto& row : rows.items) {
    const auto entry = permissionCatalogEntry(row.get("kind").text);
    bool editable = false;
    if (entry) for (const auto& status : entry->get("settingsEditableStatuses").items) if (status.same(row.get("status"))) editable = true;
    auto setting = record({{"kind", row.get("kind")}, {"status", row.get("status")}, {"mutable", editable}});
    if (row.get("locationAccuracy").truthy()) setting.set("locationAccuracy", row.get("locationAccuracy"));
    row = std::move(setting);
  }
  auto result = record({{"appId", app}, {"platform", platform}, {"permissions", std::move(rows)}});
  if (auto notification = combined.get(permissionKey(app, platform, "notifications")); notification && notification->get("notifications").truthy()) result.set("notifications", notification->get("notifications"));
  if (auto metadata = apps_.get(app); metadata && metadata->get("settingsBundle").truthy()) {
    const auto& specifiers = metadata->get("settingsBundle");
    result.set("declaredSettings", record({{"specifiers", specifiers}, {"values", collectSettings(specifiers)}}));
  }
  return result;
}
peach_permission_subscription PermissionStore::subscribe(std::string scope, std::string app, uint64_t identity, Listener listener) {
  for (const auto& [id, entry] : subscriptions_) if (entry.scope == scope && entry.app == app && entry.identity == identity) return {entry.group, identity};
  uint64_t group = scope == "all" ? 1 : scope == "apps" ? 2 : 0;
  if (scope == "app") {
    for (const auto& [key, entry] : subscriptions_) if (entry.scope == scope && entry.app == app) { group = entry.group; break; }
    if (!group) group = ++groupSequence_;
  }
  auto id = ++subscriptionSequence_;
  subscriptions_.set(std::to_string(id), {std::move(scope), std::move(app), identity, id, group, std::move(listener)});
  return {group, identity};
}
void PermissionStore::unsubscribe(peach_permission_subscription subscription) { eraseWhere(subscriptions_, [&](const std::string&, const Subscription& entry) { return entry.group == subscription.group && entry.identity == subscription.identity; }); }
Future PermissionStore::emit(const std::string& app, const std::string& platform) {
  bool present = false;
  uint64_t group = 0;
  for (const auto& [id, entry] : subscriptions_) {
    if (entry.scope == "all") present = true;
    if (entry.scope == "app" && entry.app == app) { present = true; group = entry.group; }
  }
  if (!present) return resolved();
  return afterReady([this, app, platform, group] {
    auto value = snapshot(app, platform);
    value.event_id = ++eventSequence_;
    for (const char* scope : {"app", "all"}) {
      uint64_t last = 0;
      for (;;) {
        const Subscription* selected = nullptr;
        uint64_t next = 0;
        for (const auto& [id, entry] : subscriptions_) {
          auto number = entry.id;
          if (number > last && entry.scope == scope && (entry.scope != "app" || (entry.app == app && entry.group == group))) { selected = &entry; next = number; break; }
        }
        if (!selected) break;
        auto listener = selected->listener;
        auto error = listener(value);
        if (error) return rejected(error);
        last = next;
      }
    }
    return resolved();
  });
}
Future PermissionStore::emitApps() {
  bool present = false;
  for (const auto& [id, entry] : subscriptions_) if (entry.scope == "apps") present = true;
  if (!present) return resolved();
  return afterReady([this] {
    auto value = appList();
    value.event_id = ++eventSequence_;
    uint64_t last = 0;
    for (;;) {
      const Subscription* selected = nullptr;
      uint64_t next = 0;
      for (const auto& [id, entry] : subscriptions_) { auto number = std::stoull(id); if (number > last && entry.scope == "apps") { selected = &entry; next = number; break; } }
      if (!selected) break;
      auto listener = selected->listener;
      auto error = listener(value);
      if (error) return rejected(error);
      last = next;
    }
    return resolved();
  });
}
Future PermissionStore::emitPlatforms(const std::string& app, const Value& platforms) {
  std::vector<Future> futures;
  for (const auto& platform : platforms.items) futures.push_back(emit(app, platform.text));
  return Future::all(host_.scheduler, std::move(futures)).map([](const Reply& reply) { return Reply{{}, reply.error}; });
}
Future PermissionStore::registerApp(Value app, bool replace) {
  return afterReady([this, app, replace] {
    const auto id = app.get("appId").text;
    auto previous = apps_.get(id) ? *apps_.get(id) : Value();
    const auto bundle = replace ? app.get("settingsBundle") : nullish(app.get("settingsBundle"), previous.get("settingsBundle"));
    const auto scope = replace ? app.get("settingsStorageScopeUrl") : nullish(app.get("settingsStorageScopeUrl"), previous.get("settingsStorageScopeUrl"));
    auto next = record({{"appId", id}, {"displayName", app.get("displayName")}});
    for (const char* key : {"bundleIdentifier", "version", "icon"}) { auto value = nullish(app.get(key), previous.get(key)); if (value.truthy()) next.set(key, value); }
    if (bundle.truthy()) next.set("settingsBundle", cloneSettings(bundle, previous.get("settingsBundle").truthy() ? collectSettings(previous.get("settingsBundle")) : Value()));
    if (scope.truthy()) next.set("settingsStorageScopeUrl", scope);
    apps_.set(id, next);
    return io(PEACH_PERMISSION_PUT_APP, next).then([this, previous, next](const Reply& reply) { return reply.error ? rejected(reply.error) : (!previous.defined() || !host_.same_json(host_.user, &previous, &next) ? emitApps() : resolved()); });
  });
}
Future PermissionStore::check(std::string app, std::string platform, std::string kind) {
  return afterReady([this, app, platform, kind] {
    auto key = permissionKey(app, platform, kind);
    const auto row = session_.get(key) ? session_.get(key) : permissions_.get(key);
    auto state = row ? *row : initialPermission(kind);
    if (auto accuracy = accuracy_.get(key)) state.set("locationAccuracy", accuracy->value);
    return resolved(std::move(state));
  });
}
Future PermissionStore::set(std::string app, std::string platform, std::string kind, Value mutation) {
  return afterReady([this, app, platform, kind, mutation] {
    const auto key = permissionKey(app, platform, kind);
    const auto token = claim(key);
    const auto status = mutation.get("status").text;
    if (status == "not-determined") {
      permissions_.erase(key); session_.erase(key);
      return io(PEACH_PERMISSION_DELETE_PERMISSION, rowArgs(app, platform, kind)).then([this, key, token, app, platform, kind](const Reply& reply) {
        if (reply.error) return rejected(reply.error);
        return (current(key, token) ? emit(app, platform) : resolved()).map([kind](const Reply& result) { return Reply{initialPermission(kind), result.error}; });
      });
    }
    const auto state = mutatedPermission(platform, kind, mutation);
    if (state.error) return rejected(state.error);
    auto row = merge(record({{"appId", app}, {"platform", platform}, {"updatedAt", host_.now_ms(host_.user)}, {"revision", 0.0}}), state.value);
    const bool once = status == "authorized" && mutation.get("authorizationScope").text == "once";
    if (once) { permissions_.erase(key); session_.set(key, row); }
    else { session_.erase(key); permissions_.set(key, row); }
    return io(once ? PEACH_PERMISSION_DELETE_PERMISSION : PEACH_PERMISSION_PUT_PERMISSION, once ? rowArgs(app, platform, kind) : row).then([this, key, token, app, platform, once, row](const Reply& reply) {
      if (reply.error) return rejected(reply.error);
      const auto stored = once ? row : reply.value;
      if (current(key, token)) {
        if (!once) permissions_.set(key, stored);
        return emit(app, platform).map([stored](const Reply& result) { return Reply{stored, result.error}; });
      }
      return resolved(stored);
    });
  });
}
Future PermissionStore::request(Value args) {
  const auto context = args.get("context");
  const auto app = context.get("appId").text, platform = context.get("platform").text, kind = args.get("kind").text;
  const auto key = permissionKey(app, platform, kind);
  auto pending = pending_.find(key);
  if (pending != pending_.end()) return pending->second;
  auto future = afterReady([this, app, platform, kind, args, context] {
    return check(app, platform, kind).then([this, app, platform, kind, args, context](const Reply& reply) {
      if (reply.error) return rejected(reply.error);
      const auto& state = reply.value;
      const auto& status = state.get("status").text;
      const bool firstRequest = status == "not-determined";
      const bool calendarUpgrade = platform == "ios" && kind == "calendars" && status == "limited";
      if (!calendarUpgrade && !firstRequest && !(platform == "android" && status == "denied" && state.get("canAskAgain").truthy())) return resolved(state);
      return registerApp(context, false).then([this, app, platform, kind, args, context, firstRequest, calendarUpgrade](const Reply& registered) {
        if (registered.error) return rejected(registered.error);
        auto prompt = record({{"app", context}, {"kind", kind}, {"purpose", args.get("purpose")}, {"presenter", args.get("presenter")}});
        return io(PEACH_PERMISSION_PRESENT, prompt).then([this, app, platform, kind, firstRequest, calendarUpgrade](const Reply& presented) {
          if (presented.error) return rejected(presented.error);
          auto mutation = presented.value;
          if (mutation.get("status").text == "denied") {
            if (calendarUpgrade) return check(app, platform, kind);
            if (platform == "android") mutation = record({{"status", "denied"}, {"canAskAgain", firstRequest}});
          }
          return set(app, platform, kind, mutation);
        });
      });
    });
  }).map([this, key](const Reply& reply) { pending_.erase(key); return reply; });
  pending_.emplace(key, future);
  return future;
}
Future PermissionStore::install(std::string app, std::string platform) {
  if (platform != "android") return rejected("[sootsim] install grants are android-only");
  return afterReady([this, app, platform] {
    for (const auto& [key, row] : permissions_) if (row.get("appId").text == app && row.get("platform").text == platform) return resolved(false);
    auto chain = resolved();
    for (const auto& kind : androidKinds().items) chain = chain.then([this, app, platform, kind](const Reply& reply) { return !reply.error ? set(app, platform, kind.text, record({{"status", "authorized"}})) : rejected(reply.error); });
    return chain.map([](const Reply& reply) { return Reply{true, reply.error}; });
  });
}
Future PermissionStore::boot(Value args) {
  const auto app = args.get("appId").text; const auto seed = args.get("seed");
  auto chain = seed.get("grantInstallPermissions").truthy() ? install(app, seed.get("platform").text) : resolved();
  for (const auto& preset : seed.get("presets").items) chain = chain.then([this, app, seed, preset](const Reply& reply) { return !reply.error ? set(app, seed.get("platform").text, preset.get("kind").text, preset.get("mutation")) : rejected(reply.error); });
  return chain.map([](const Reply& reply) { return Reply{{}, reply.error}; });
}
Future PermissionStore::notifications(Value args) {
  const auto app = args.get("appId").text, platform = args.get("platform").text;
  return afterReady([this, app, platform, args] {
    return check(app, platform, "notifications").then([this, app, platform, args](const Reply& checked) {
      if (checked.error) return rejected(checked.error);
      auto notifications = merge(merge(notificationDefaults(), checked.value.get("notifications")), args.get("patch"));
      const auto status = notifications.get("authorizationStatus").text;
      if (status == "limited") return rejected("[sootsim] notifications do not support limited authorization");
      if (status != "authorized" && status != "provisional" && status != "ephemeral") for (const char* field : {"alerts", "sounds", "badges", "lockScreen", "notificationCenter", "banners", "criticalAlerts", "announcements", "scheduledDelivery", "timeSensitive"}) notifications.set(field, false);
      auto row = record({{"appId", app}, {"platform", platform}, {"kind", "notifications"}, {"status", status}, {"requested", status != "not-determined"}, {"canAskAgain", status == "not-determined"}, {"notifications", std::move(notifications)}, {"updatedAt", host_.now_ms(host_.user)}, {"revision", 0.0}});
      const auto key = permissionKey(app, platform, "notifications"); const auto token = claim(key);
      permissions_.set(key, row);
      return io(PEACH_PERMISSION_PUT_PERMISSION, row).then([this, key, token, app, platform](const Reply& stored) {
        if (stored.error) return rejected(stored.error);
        auto emitted = resolved();
        if (current(key, token)) { permissions_.set(key, stored.value); emitted = emit(app, platform); }
        return emitted.then([this, app, platform](const Reply& result) { return !result.error ? call(PEACH_PERMISSION_SETTINGS, rowArgs(app, platform, "")) : rejected(result.error); });
      });
    });
  });
}
Future PermissionStore::expire(std::string app) {
  return afterReady([this, app] {
    auto platforms = Value::array();
    auto add = [&](const Value& value) { for (const auto& item : platforms.items) if (item.same(value)) return; platforms.items.push_back(value); };
    eraseWhere(session_, [&](const std::string&, const Value& row) { if (row.get("appId").text != app) return false; add(row.get("platform")); return true; });
    eraseWhere(accuracy_, [&](const std::string& key, const Accuracy&) {
      const auto prefix = app + std::string(1, '\0');
      if (!starts(key, prefix)) return false;
      const auto platform = key.substr(prefix.size(), key.find('\0', prefix.size()) - prefix.size());
      if (platform == "ios" || platform == "android") add(platform);
      return true;
    });
    return emitPlatforms(app, platforms);
  });
}
Future PermissionStore::reconcile(std::string app) {
  return afterReady([this, app] {
    return io(PEACH_PERMISSION_LOAD_APP, appArgs(app)).then([this, app](const Reply& reply) {
      if (reply.error) return rejected(reply.error);
      bool changed = false;
      const auto& apps = reply.value.get("apps").items;
      if (!apps.empty() && !apps_.get(apps[0].get("appId").text)) { apps_.set(apps[0].get("appId").text, apps[0]); changed = true; }
      for (const auto& row : reply.value.get("permissions").items) {
        const auto key = keyOf(row); const auto existing = permissions_.get(key);
        if (session_.get(key) || (existing && revision(row) <= revision(*existing))) continue;
        permissions_.set(key, row); changed = true;
      }
      return changed ? emitPlatforms(app, array({"ios", "android"})) : resolved();
    });
  });
}
Future PermissionStore::refresh(std::string app) {
  return afterReady([this, app] {
    const auto sequence = sequence_;
    return io(PEACH_PERMISSION_LOAD_APP, appArgs(app)).then([this, app, sequence](const Reply& reply) {
      if (reply.error) return rejected(reply.error);
      auto settled = [&](const std::string& key) { const auto found = tokens_.find(key); return (found == tokens_.end() ? 0 : found->second) <= sequence; };
      const auto& apps = reply.value.get("apps").items;
      if (!apps.empty()) apps_.set(apps[0].get("appId").text, apps[0]);
      auto remove = [&](const std::string& key, const Value& row) { return row.get("appId").text == app && settled(key); };
      eraseWhere(permissions_, remove); eraseWhere(session_, remove);
      eraseWhere(accuracy_, [&](const std::string& key, const Accuracy& entry) { return starts(key, app + std::string(1, '\0')) && entry.sequence <= sequence; });
      for (const auto& row : reply.value.get("permissions").items) { const auto key = keyOf(row); if (!session_.get(key) && settled(key)) permissions_.set(key, row); }
      return emitPlatforms(app, array({"ios", "android"}));
    });
  });
}
Future PermissionStore::setting(Value args) {
  const auto app = args.get("appId").text, platform = args.get("platform").text, key = args.get("key").text;
  return afterReady([this, app, platform, key, args] {
    auto metadata = apps_.get(app);
    if (!metadata || !metadata->get("settingsBundle").truthy()) return rejected("[sootsim] app " + app + " has no declared settings");
    const auto setting = findSetting(metadata->get("settingsBundle"), key);
    if (!setting) return rejected("[sootsim] app " + app + " has no declared setting " + key);
    const auto value = args.get("value");
    if (setting->get("currentValue").same(value)) return call(PEACH_PERMISSION_SETTINGS, args);
    auto result = updateSetting(metadata->get("settingsBundle"), key, value);
    if (result.error) return rejected(result.error);
    if (!result.value.get("updated").truthy()) return rejected("[sootsim] invalid declared setting value for " + key);
    auto next = *metadata;
    next.set("settingsBundle", result.value.get("specifiers")); apps_.set(app, next);
    return io(PEACH_PERMISSION_PUT_APP, next).then([this, app, platform, args](const Reply& reply) {
      if (reply.error) return rejected(reply.error);
      return emit(app, platform).then([this, args](const Reply& result) { return !result.error ? call(PEACH_PERMISSION_SETTINGS, args) : rejected(result.error); });
    });
  });
}
Future PermissionStore::reset(std::string app, Value platform, bool removeApp) {
  return afterReady([this, app, platform, removeApp] {
    auto loaded = removeApp ? resolved() : io(PEACH_PERMISSION_LOAD_APP, appArgs(app));
    return loaded.then([this, app, platform, removeApp](const Reply& reply) {
      if (reply.error) return rejected(reply.error);
      if (removeApp) apps_.erase(app);
      auto remove = [&](const std::string& key, const Value& row) { if (row.get("appId").text != app || (platform.truthy() && !row.get("platform").same(platform))) return false; claim(key); return true; };
      eraseWhere(permissions_, remove); eraseWhere(session_, remove);
      eraseWhere(accuracy_, [&](const std::string& key, const Accuracy&) { return starts(key, app + std::string(1, '\0') + (platform.truthy() ? platform.text + std::string(1, '\0') : "")); });
      std::vector<Future> deletes;
      if (removeApp) deletes.push_back(io(PEACH_PERMISSION_DELETE_APP, appArgs(app)));
      else for (const auto& row : reply.value.get("permissions").items) if (!platform.truthy() || row.get("platform").same(platform)) deletes.push_back(io(PEACH_PERMISSION_DELETE_PERMISSION, rowArgs(row.get("appId").text, row.get("platform").text, row.get("kind").text)));
      return Future::all(host_.scheduler, std::move(deletes)).then([this, app, platform, removeApp](const Reply& result) {
        if (result.error) return rejected(result.error);
        std::vector<Future> emissions;
        if (platform.truthy()) emissions.push_back(emit(app, platform.text));
        else { emissions.push_back(emit(app, "ios")); emissions.push_back(emit(app, "android")); }
        if (removeApp) emissions.push_back(emitApps());
        return Future::all(host_.scheduler, std::move(emissions)).map([](const Reply& reply) { return Reply{{}, reply.error}; });
      });
    });
  });
}
Future PermissionStore::call(peach_permission_operation operation, Value args) {
  const auto app = args.get("appId").text;
  const auto platform = args.get("platform").defined() ? args.get("platform").text : std::string("ios");
  if (operation != PEACH_PERMISSION_RESET_PERMISSIONS) args.set("platform", platform);
  switch (operation) {
    case PEACH_PERMISSION_REGISTER_APP: return registerApp(args.get("app"), args.get("replace").truthy());
    case PEACH_PERMISSION_LIST_APPS: return afterReady([this] { return resolved(appList()); });
    case PEACH_PERMISSION_CHECK: return check(app, platform, args.get("kind").text);
    case PEACH_PERMISSION_REQUEST: return request(args);
    case PEACH_PERMISSION_SET: return set(app, platform, args.get("kind").text, args.get("mutation"));
    case PEACH_PERMISSION_INSTALL_GRANTS: return install(app, platform);
    case PEACH_PERMISSION_BOOT_SEED: return boot(args);
    case PEACH_PERMISSION_PATCH_NOTIFICATIONS: return notifications(args);
    case PEACH_PERMISSION_TEMPORARY_ACCURACY: return afterReady([this, args, app, platform] { accuracy_.set(permissionKey(app, platform, "location-when-in-use"), {args.get("accuracy"), ++sequence_}); return emit(app, platform); });
    case PEACH_PERMISSION_EXPIRE_SESSION: return expire(app);
    case PEACH_PERMISSION_RECONCILE: return reconcile(app);
    case PEACH_PERMISSION_REFRESH: return refresh(app);
    case PEACH_PERMISSION_SETTINGS: return afterReady([this, app, platform] { return resolved(snapshot(app, platform)); });
    case PEACH_PERMISSION_SET_SETTING: return setting(args);
    case PEACH_PERMISSION_RESET_APP: return reset(app, {}, true);
    case PEACH_PERMISSION_RESET_PERMISSIONS: return reset(app, args.get("platform"), false);
  }
  return rejected("unknown permission operation");
}
PermissionMemory::PermissionMemory(const Value& snapshot) {
  for (const auto& app : snapshot.get("apps").items) apps_.set(app.get("appId").text, app);
  for (const auto& row : snapshot.get("permissions").items) permissions_.set(keyOf(row), row);
  for (const auto& [key, row] : permissions_) revision_ = std::isnan(revision(row)) ? revision(row) : std::max(revision_, revision(row));
}
Reply PermissionMemory::call(peach_permission_io operation, const Value& args) {
  if (operation == PEACH_PERMISSION_LOAD || operation == PEACH_PERMISSION_LOAD_APP) {
    auto apps = Value::array(), rows = Value::array();
    for (const auto& [key, app] : apps_) if (operation == PEACH_PERMISSION_LOAD || key == args.get("appId").text) apps.items.push_back(app);
    for (const auto& [key, row] : permissions_) if (operation == PEACH_PERMISSION_LOAD || row.get("appId").same(args.get("appId"))) rows.items.push_back(row);
    return {record({{"apps", std::move(apps)}, {"permissions", std::move(rows)}}), {}};
  }
  if (operation == PEACH_PERMISSION_PUT_APP) apps_.set(args.get("appId").text, args);
  if (operation == PEACH_PERMISSION_PUT_PERMISSION) { auto row = args; row.set("revision", ++revision_); permissions_.set(keyOf(row), row); return {row, {}}; }
  if (operation == PEACH_PERMISSION_DELETE_PERMISSION) permissions_.erase(keyOf(args));
  if (operation == PEACH_PERMISSION_DELETE_APP) { apps_.erase(args.get("appId").text); eraseWhere(permissions_, [&](const std::string&, const Value& row) { return row.get("appId").same(args.get("appId")); }); }
  return {};
}
}
