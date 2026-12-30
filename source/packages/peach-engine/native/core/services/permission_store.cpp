#include "permission_store.h"
#include <algorithm>

namespace peach::services {
namespace {
constexpr struct { const char* option; const char* setting; int flag; } notificationFields[] = {
  {"badge", "badges", 1}, {"sound", "sounds", 2}, {"alert", "alerts", 4}, {"criticalAlert", "criticalAlerts", 8},
};

int requestedOptions(const Value& state) {
  const auto& bits = state.get("notifications").get("requestedOptions");
  if (bits.kind == PEACH_SERVICE_NUMBER && bits.number >= 0 && bits.number <= 15) return static_cast<int>(bits.number);
  return state.get("requested").truthy() ? 7 : 0;
}

Value array(std::initializer_list<Value> values) { auto result = Value::array(); result.items = values; return result; }
Value merge(Value left, const Value& right) { for (size_t i = 0; i < right.keys.size() && i < right.items.size(); ++i) left.set(right.keys[i], right.items[i]); return left; }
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
    if (future) future->settle({value ? *value : Value(), error ? std::optional<std::string>(std::string(error, len)) : std::nullopt});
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
  return afterReady([self = shared_from_this(), app, platform, group] {
    auto value = self->snapshot(app, platform);
    value.event_id = ++self->eventSequence_;
    for (const char* scope : {"app", "all"}) {
      uint64_t last = 0;
      for (;;) {
        const Subscription* selected = nullptr;
        uint64_t next = 0;
        for (const auto& [id, entry] : self->subscriptions_) {
          auto number = entry.id;
          if (number > last && entry.scope == scope && (entry.scope != "app" || (entry.app == app && entry.group == group))) { selected = &entry; next = number; break; }
        }
        if (!selected) break;
        auto listener = selected->listener;
        auto error = listener(value);
        if (error) return self->rejected(error);
        last = next;
      }
    }
    return self->resolved();
  });
}
Future PermissionStore::emitApps() {
  bool present = false;
  for (const auto& [id, entry] : subscriptions_) if (entry.scope == "apps") present = true;
  if (!present) return resolved();
  return afterReady([self = shared_from_this()] {
    auto value = self->appList();
    value.event_id = ++self->eventSequence_;
    uint64_t last = 0;
    for (;;) {
      const Subscription* selected = nullptr;
      uint64_t next = 0;
      for (const auto& [id, entry] : self->subscriptions_) { auto number = entry.id; if (number > last && entry.scope == "apps") { selected = &entry; next = number; break; } }
      if (!selected) break;
      auto listener = selected->listener;
      auto error = listener(value);
      if (error) return self->rejected(error);
      last = next;
    }
    return self->resolved();
  });
}
Future PermissionStore::emitPlatforms(const std::string& app, const Value& platforms) {
  std::vector<Future> futures;
  for (const auto& platform : platforms.items) futures.push_back(emit(app, platform.text));
  return Future::all(host_.scheduler, std::move(futures)).map([](const Reply& reply) { return Reply{{}, reply.error}; });
}
Future PermissionStore::registerApp(Value app, bool replace) {
  return afterReady([self = shared_from_this(), app, replace] {
    const auto id = app.get("appId").text;
    auto previous = self->apps_.get(id) ? *self->apps_.get(id) : Value();
    const auto bundle = replace ? app.get("settingsBundle") : nullish(app.get("settingsBundle"), previous.get("settingsBundle"));
    const auto scope = replace ? app.get("settingsStorageScopeUrl") : nullish(app.get("settingsStorageScopeUrl"), previous.get("settingsStorageScopeUrl"));
    auto next = record({{"appId", id}, {"displayName", app.get("displayName")}});
    for (const char* key : {"bundleIdentifier", "version", "icon"}) { auto value = nullish(app.get(key), previous.get(key)); if (value.truthy()) next.set(key, value); }
    if (bundle.truthy()) next.set("settingsBundle", cloneSettings(bundle, previous.get("settingsBundle").truthy() ? collectSettings(previous.get("settingsBundle")) : Value()));
    if (scope.truthy()) next.set("settingsStorageScopeUrl", scope);
    self->apps_.set(id, next);
    return self->io(PEACH_PERMISSION_PUT_APP, next).then([self, previous, next](const Reply& reply) { return reply.error ? self->rejected(reply.error) : (!previous.defined() || !self->host_.same_json(self->host_.user, &previous, &next) ? self->emitApps() : self->resolved()); });
  });
}
Future PermissionStore::check(std::string app, std::string platform, std::string kind) {
  return afterReady([self = shared_from_this(), app, platform, kind] {
    auto key = permissionKey(app, platform, kind);
    const auto row = self->session_.get(key) ? self->session_.get(key) : self->permissions_.get(key);
    auto state = row ? *row : initialPermission(kind);
    if (auto accuracy = self->accuracy_.get(key)) state.set("locationAccuracy", accuracy->value);
    return self->resolved(std::move(state));
  });
}
Future PermissionStore::set(std::string app, std::string platform, std::string kind, Value mutation, int notificationOptions) {
  return afterReady([self = shared_from_this(), app, platform, kind, mutation, notificationOptions] {
    const auto key = permissionKey(app, platform, kind);
    const auto token = self->claim(key);
    const auto status = mutation.get("status").text;
    if (status == "not-determined") {
      self->permissions_.erase(key); self->session_.erase(key);
      return self->io(PEACH_PERMISSION_DELETE_PERMISSION, rowArgs(app, platform, kind)).then([self, key, token, app, platform, kind](const Reply& reply) {
        if (reply.error) return self->rejected(reply.error);
        return (self->current(key, token) ? self->emit(app, platform) : self->resolved()).map([kind](const Reply& result) { return Reply{initialPermission(kind), result.error}; });
      });
    }
    const auto state = mutatedPermission(platform, kind, mutation);
    if (state.error) return self->rejected(state.error);
    auto row = merge(record({{"appId", app}, {"platform", platform}, {"updatedAt", self->host_.now_ms(self->host_.user)}, {"revision", 0.0}}), state.value);
    if (notificationOptions >= 0) {
      const auto prior = self->permissions_.get(key);
      const bool unchanged = prior && prior->get("status").text == status;
      auto settings = (unchanged ? *prior : row).get("notifications");
      const int previous = prior ? requestedOptions(*prior) : 0;
      const int requested = previous | notificationOptions;
      settings.set("requestedOptions", requested);
      for (const auto& field : notificationFields) {
        // repeat requests must respect switches the user has turned off.
        if (unchanged && (previous & field.flag)) continue;
        settings.set(field.setting, (status == "authorized" || status == "ephemeral") && (requested & field.flag));
      }
      row.set("notifications", std::move(settings));
    }
    const bool once = status == "authorized" && mutation.get("authorizationScope").text == "once";
    if (once) { self->permissions_.erase(key); self->session_.set(key, row); }
    else { self->session_.erase(key); self->permissions_.set(key, row); }
    return self->io(once ? PEACH_PERMISSION_DELETE_PERMISSION : PEACH_PERMISSION_PUT_PERMISSION, once ? rowArgs(app, platform, kind) : row).then([self, key, token, app, platform, once, row](const Reply& reply) {
      if (reply.error) return self->rejected(reply.error);
      const auto stored = once ? row : reply.value;
      if (self->current(key, token)) {
        if (!once) self->permissions_.set(key, stored);
        return self->emit(app, platform).map([stored](const Reply& result) { return Reply{stored, result.error}; });
      }
      return self->resolved(stored);
    });
  });
}
Future PermissionStore::request(Value args) {
  const auto context = args.get("context");
  const auto app = context.get("appId").text, platform = context.get("platform").text, kind = args.get("kind").text;
  // ios asks one location question at a time: the first request wins and later ones wait for its answer
  const bool location = platform == "ios" && (kind == "location-always" || kind == "location-when-in-use");
  const auto key = permissionKey(app, platform, location ? "location-when-in-use" : kind);
  auto self = shared_from_this();
  auto pending = pending_.find(key);
  if (pending != pending_.end()) {
    if (platform == "ios" && kind == "notifications")
      return pending->second.then([self, args](const Reply& reply) { return reply.error ? self->rejected(reply.error) : self->request(args); });
    if (!location) return pending->second;
    return pending->second.then([self, app, platform, kind](const Reply& reply) { return reply.error ? self->rejected(reply.error) : self->check(app, platform, kind); });
  }
  auto settled = std::make_shared<bool>(false);
  auto future = afterReady([self, app, platform, kind, args, context] {
    return self->check(app, platform, kind).then([self, app, platform, kind, args, context](const Reply& reply) {
      if (reply.error) return self->rejected(reply.error);
      const auto& state = reply.value;
      const auto& status = state.get("status").text;
      if (platform == "ios" && kind == "location-always" && status == "not-determined") return self->requestAlwaysLocation(args, state);
      const bool firstRequest = status == "not-determined";
      const bool calendarUpgrade = platform == "ios" && kind == "calendars" && status == "limited";
      int notificationOptions = -1;
      const bool notifications = platform == "ios" && kind == "notifications";
      const auto& options = args.get("notificationOptions");
      if (notifications && options.kind == PEACH_SERVICE_ARRAY) {
        if (options.items.empty()) return self->resolved(state);
        bool quiet = false;
        notificationOptions = 0;
        for (const auto& option : options.items) {
          if (option.text == "provisional") quiet = true;
          for (const auto& field : notificationFields)
            if (option.text == field.option) notificationOptions |= field.flag;
        }
        if (firstRequest && quiet) return self->set(app, platform, kind, record({{"status", "provisional"}}), notificationOptions);
        if (!firstRequest && (quiet || status != "provisional")) {
          if (!(notificationOptions & ~requestedOptions(state))) return self->resolved(state);
          return self->set(app, platform, kind, state, notificationOptions);
        }
      }
      if (!calendarUpgrade && !firstRequest && !(notifications && status == "provisional") && !(platform == "android" && status == "denied" && state.get("canAskAgain").truthy())) return self->resolved(state);
      return self->registerApp(context, false).then([self, app, platform, kind, args, context, firstRequest, calendarUpgrade, notificationOptions](const Reply& registered) {
        if (registered.error) return self->rejected(registered.error);
        auto prompt = record({{"app", context}, {"kind", kind}, {"purpose", args.get("purpose")}, {"presenter", args.get("presenter")}});
        return self->io(PEACH_PERMISSION_PRESENT, prompt).then([self, app, platform, kind, firstRequest, calendarUpgrade, notificationOptions](const Reply& presented) {
          if (presented.error) return self->rejected(presented.error);
          auto mutation = presented.value;
          if (mutation.get("status").text == "denied") {
            if (calendarUpgrade) return self->check(app, platform, kind);
            if (platform == "android") mutation = record({{"status", "denied"}, {"canAskAgain", firstRequest}});
          }
          return self->set(app, platform, kind, mutation, notificationOptions);
        });
      });
    });
  }).map([self, key, settled](const Reply& reply) { *settled = true; self->pending_.erase(key); return reply; });
  if (!*settled) pending_.emplace(key, future);
  return future;
}
// RAN iOS 27.0: a first request for always asks the when-in-use question, and allowing it grants always.
// the question about always comes only once the app is allowed while in use, and never after allow once.
Future PermissionStore::requestAlwaysLocation(Value args, Value state) {
  const auto context = args.get("context");
  const auto app = context.get("appId").text, platform = context.get("platform").text;
  auto self = shared_from_this();
  return check(app, platform, "location-when-in-use").then([self, app, platform, args, context, state](const Reply& reply) {
    if (reply.error) return self->rejected(reply.error);
    const auto status = reply.value.get("status").text;
    const bool upgrade = status == "authorized" && reply.value.get("authorizationScope").text != "once";
    if (!upgrade && status != "not-determined") return self->resolved(state);
    return self->registerApp(context, false).then([self, app, platform, args, context, upgrade](const Reply& registered) {
      if (registered.error) return self->rejected(registered.error);
      const std::string asked = upgrade ? "location-always" : "location-when-in-use";
      auto prompt = record({{"app", context}, {"kind", asked}, {"purpose", args.get("purpose")}, {"presenter", args.get("presenter")}});
      return self->io(PEACH_PERMISSION_PRESENT, prompt).then([self, app, platform, upgrade](const Reply& presented) {
        if (presented.error) return self->rejected(presented.error);
        const auto mutation = presented.value;
        if (upgrade) return self->set(app, platform, "location-always", mutation);
        const bool grants = mutation.get("status").text == "authorized" && mutation.get("authorizationScope").text != "once";
        // always goes first, so nobody reads the app as allowed only while in use in between
        auto granted = grants ? self->set(app, platform, "location-always", mutation) : self->resolved();
        return granted.then([self, app, platform, mutation](const Reply& always) {
          if (always.error) return self->rejected(always.error);
          return self->set(app, platform, "location-when-in-use", mutation).then([self, app, platform](const Reply& used) {
            return used.error ? self->rejected(used.error) : self->check(app, platform, "location-always");
          });
        });
      });
    });
  });
}
Future PermissionStore::install(std::string app, std::string platform) {
  if (platform != "android") return rejected("[sootsim] install grants are android-only");
  return afterReady([self = shared_from_this(), app, platform] {
    for (const auto& [key, row] : self->permissions_) if (row.get("appId").text == app && row.get("platform").text == platform) return self->resolved(false);
    auto chain = self->resolved();
    for (const auto& kind : androidKinds().items) chain = chain.then([self, app, platform, kind](const Reply& reply) { return !reply.error ? self->set(app, platform, kind.text, record({{"status", "authorized"}})) : self->rejected(reply.error); });
    return chain.map([](const Reply& reply) { return Reply{true, reply.error}; });
  });
}
Future PermissionStore::boot(Value args) {
  const auto app = args.get("appId").text; const auto seed = args.get("seed");
  auto self = shared_from_this();
  auto chain = seed.get("grantInstallPermissions").truthy() ? install(app, seed.get("platform").text) : resolved();
  for (const auto& preset : seed.get("presets").items) chain = chain.then([self, app, seed, preset](const Reply& reply) { return !reply.error ? self->set(app, seed.get("platform").text, preset.get("kind").text, preset.get("mutation")) : self->rejected(reply.error); });
  return chain.map([](const Reply& reply) { return Reply{{}, reply.error}; });
}
Future PermissionStore::notifications(Value args) {
  const auto app = args.get("appId").text, platform = args.get("platform").text;
  return afterReady([self = shared_from_this(), app, platform, args] {
    return self->check(app, platform, "notifications").then([self, app, platform, args](const Reply& checked) {
      if (checked.error) return self->rejected(checked.error);
      auto notifications = merge(merge(notificationDefaults(), checked.value.get("notifications")), args.get("patch"));
      const auto status = notifications.get("authorizationStatus").text;
      if (status == "limited") return self->rejected("[sootsim] notifications do not support limited authorization");
      if (status != "authorized" && status != "provisional" && status != "ephemeral") for (const char* field : {"alerts", "sounds", "badges", "lockScreen", "notificationCenter", "banners", "criticalAlerts", "announcements", "scheduledDelivery", "timeSensitive"}) notifications.set(field, false);
      auto row = record({{"appId", app}, {"platform", platform}, {"kind", "notifications"}, {"status", status}, {"requested", status != "not-determined"}, {"canAskAgain", status == "not-determined"}, {"notifications", std::move(notifications)}, {"updatedAt", self->host_.now_ms(self->host_.user)}, {"revision", 0.0}});
      const auto key = permissionKey(app, platform, "notifications"); const auto token = self->claim(key);
      self->permissions_.set(key, row);
      return self->io(PEACH_PERMISSION_PUT_PERMISSION, row).then([self, key, token, app, platform](const Reply& stored) {
        if (stored.error) return self->rejected(stored.error);
        auto emitted = self->resolved();
        if (self->current(key, token)) { self->permissions_.set(key, stored.value); emitted = self->emit(app, platform); }
        return emitted.then([self, app, platform](const Reply& result) { return !result.error ? self->call(PEACH_PERMISSION_SETTINGS, rowArgs(app, platform, "")) : self->rejected(result.error); });
      });
    });
  });
}
Future PermissionStore::expire(std::string app) {
  return afterReady([self = shared_from_this(), app] {
    auto platforms = Value::array();
    auto add = [&](const Value& value) { for (const auto& item : platforms.items) if (item.same(value)) return; platforms.items.push_back(value); };
    eraseWhere(self->session_, [&](const std::string&, const Value& row) { if (row.get("appId").text != app) return false; add(row.get("platform")); return true; });
    eraseWhere(self->accuracy_, [&](const std::string& key, const Accuracy&) {
      const auto prefix = app + std::string(1, '\0');
      if (!starts(key, prefix)) return false;
      const auto sep = key.find('\0', prefix.size());
      const auto platform = sep == std::string::npos ? key.substr(prefix.size()) : key.substr(prefix.size(), sep - prefix.size());
      if (platform == "ios" || platform == "android") add(platform);
      return true;
    });
    return self->emitPlatforms(app, platforms);
  });
}
Future PermissionStore::reconcile(std::string app) {
  return afterReady([self = shared_from_this(), app] {
    return self->io(PEACH_PERMISSION_LOAD_APP, appArgs(app)).then([self, app](const Reply& reply) {
      if (reply.error) return self->rejected(reply.error);
      bool changed = false;
      const auto& apps = reply.value.get("apps").items;
      if (!apps.empty() && !self->apps_.get(apps[0].get("appId").text)) { self->apps_.set(apps[0].get("appId").text, apps[0]); changed = true; }
      for (const auto& row : reply.value.get("permissions").items) {
        const auto key = keyOf(row); const auto existing = self->permissions_.get(key);
        if (self->session_.get(key) || (existing && revision(row) <= revision(*existing))) continue;
        self->permissions_.set(key, row); changed = true;
      }
      return changed ? self->emitPlatforms(app, array({"ios", "android"})) : self->resolved();
    });
  });
}
Future PermissionStore::refresh(std::string app) {
  return afterReady([self = shared_from_this(), app] {
    const auto sequence = self->sequence_;
    return self->io(PEACH_PERMISSION_LOAD_APP, appArgs(app)).then([self, app, sequence](const Reply& reply) {
      if (reply.error) return self->rejected(reply.error);
      auto settled = [&](const std::string& key) { const auto found = self->tokens_.find(key); return (found == self->tokens_.end() ? 0 : found->second) <= sequence; };
      const auto& apps = reply.value.get("apps").items;
      if (!apps.empty()) self->apps_.set(apps[0].get("appId").text, apps[0]);
      auto remove = [&](const std::string& key, const Value& row) { return row.get("appId").text == app && settled(key); };
      eraseWhere(self->permissions_, remove); eraseWhere(self->session_, remove);
      eraseWhere(self->accuracy_, [&](const std::string& key, const Accuracy& entry) { return starts(key, app + std::string(1, '\0')) && entry.sequence <= sequence; });
      for (const auto& row : reply.value.get("permissions").items) { const auto key = keyOf(row); if (!self->session_.get(key) && settled(key)) self->permissions_.set(key, row); }
      return self->emitPlatforms(app, array({"ios", "android"}));
    });
  });
}
Future PermissionStore::setting(Value args) {
  const auto app = args.get("appId").text, platform = args.get("platform").text, key = args.get("key").text;
  return afterReady([self = shared_from_this(), app, platform, key, args] {
    auto metadata = self->apps_.get(app);
    if (!metadata || !metadata->get("settingsBundle").truthy()) return self->rejected("[sootsim] app " + app + " has no declared settings");
    const auto setting = findSetting(metadata->get("settingsBundle"), key);
    if (!setting) return self->rejected("[sootsim] app " + app + " has no declared setting " + key);
    const auto value = args.get("value");
    if (setting->get("currentValue").same(value)) return self->call(PEACH_PERMISSION_SETTINGS, args);
    auto result = updateSetting(metadata->get("settingsBundle"), key, value);
    if (result.error) return self->rejected(result.error);
    if (!result.value.get("updated").truthy()) return self->rejected("[sootsim] invalid declared setting value for " + key);
    auto next = *metadata;
    next.set("settingsBundle", result.value.get("specifiers")); self->apps_.set(app, next);
    return self->io(PEACH_PERMISSION_PUT_APP, next).then([self, app, platform, args](const Reply& reply) {
      if (reply.error) return self->rejected(reply.error);
      return self->emit(app, platform).then([self, args](const Reply& result) { return !result.error ? self->call(PEACH_PERMISSION_SETTINGS, args) : self->rejected(result.error); });
    });
  });
}
Future PermissionStore::reset(std::string app, Value platform, bool removeApp) {
  return afterReady([self = shared_from_this(), app, platform, removeApp] {
    auto loaded = removeApp ? self->resolved() : self->io(PEACH_PERMISSION_LOAD_APP, appArgs(app));
    return loaded.then([self, app, platform, removeApp](const Reply& reply) {
      if (reply.error) return self->rejected(reply.error);
      if (removeApp) self->apps_.erase(app);
      auto remove = [&](const std::string& key, const Value& row) { if (row.get("appId").text != app || (platform.truthy() && !row.get("platform").same(platform))) return false; self->claim(key); return true; };
      eraseWhere(self->permissions_, remove); eraseWhere(self->session_, remove);
      eraseWhere(self->accuracy_, [&](const std::string& key, const Accuracy&) { return starts(key, app + std::string(1, '\0') + (platform.truthy() ? platform.text + std::string(1, '\0') : "")); });
      std::vector<Future> deletes;
      if (removeApp) deletes.push_back(self->io(PEACH_PERMISSION_DELETE_APP, appArgs(app)));
      else for (const auto& row : reply.value.get("permissions").items) if (!platform.truthy() || row.get("platform").same(platform)) deletes.push_back(self->io(PEACH_PERMISSION_DELETE_PERMISSION, rowArgs(row.get("appId").text, row.get("platform").text, row.get("kind").text)));
      return Future::all(self->host_.scheduler, std::move(deletes)).then([self, app, platform, removeApp](const Reply& result) {
        if (result.error) return self->rejected(result.error);
        std::vector<Future> emissions;
        if (platform.truthy()) emissions.push_back(self->emit(app, platform.text));
        else { emissions.push_back(self->emit(app, "ios")); emissions.push_back(self->emit(app, "android")); }
        if (removeApp) emissions.push_back(self->emitApps());
        return Future::all(self->host_.scheduler, std::move(emissions)).map([](const Reply& reply) { return Reply{{}, reply.error}; });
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
    case PEACH_PERMISSION_LIST_APPS: return afterReady([self = shared_from_this()] { return self->resolved(self->appList()); });
    case PEACH_PERMISSION_CHECK: return check(app, platform, args.get("kind").text);
    case PEACH_PERMISSION_REQUEST: return request(args);
    case PEACH_PERMISSION_SET: return set(app, platform, args.get("kind").text, args.get("mutation"));
    case PEACH_PERMISSION_INSTALL_GRANTS: return install(app, platform);
    case PEACH_PERMISSION_BOOT_SEED: return boot(args);
    case PEACH_PERMISSION_PATCH_NOTIFICATIONS: return notifications(args);
    case PEACH_PERMISSION_TEMPORARY_ACCURACY: return afterReady([self = shared_from_this(), args, app, platform] { self->accuracy_.set(permissionKey(app, platform, "location-when-in-use"), {args.get("accuracy"), ++self->sequence_}); return self->emit(app, platform); });
    case PEACH_PERMISSION_EXPIRE_SESSION: return expire(app);
    case PEACH_PERMISSION_RECONCILE: return reconcile(app);
    case PEACH_PERMISSION_REFRESH: return refresh(app);
    case PEACH_PERMISSION_SETTINGS: return afterReady([self = shared_from_this(), app, platform] { return self->resolved(self->snapshot(app, platform)); });
    case PEACH_PERMISSION_SET_SETTING: return setting(args);
    case PEACH_PERMISSION_RESET_APP: return reset(app, {}, true);
    case PEACH_PERMISSION_RESET_PERMISSIONS: return reset(app, args.get("platform"), false);
  }
  return rejected("unknown permission operation");
}
PermissionMemory::PermissionMemory(const Value& snapshot) {
  for (const auto& app : snapshot.get("apps").items) apps_.set(app.get("appId").text, app);
  for (const auto& row : snapshot.get("permissions").items) permissions_.set(keyOf(row), row);
  for (const auto& [key, row] : permissions_) if (const double r = revision(row); std::isfinite(r)) revision_ = std::max(revision_, r);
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
