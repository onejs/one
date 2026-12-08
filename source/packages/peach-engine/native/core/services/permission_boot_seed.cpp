#include "permission_boot_seed.h"
namespace peach::services {
namespace {
Reply invalid(const char* field) { return {{}, std::string("[sootsim] invalid permission boot seed: ") + field}; }
bool object(const Value& value) { return value.kind == PEACH_SERVICE_OBJECT || value.kind == PEACH_SERVICE_ARRAY; }
}
Reply parseBootSeed(const Value& value) {
  if (!object(value)) return invalid("not an object");
  const auto app = value.get("appId"), platform = value.get("platform"), presets = value.get("presets"), grants = value.get("grantInstallPermissions");
  if (app.kind != PEACH_SERVICE_NULL && (app.kind != PEACH_SERVICE_TEXT || app.text.empty())) return invalid("appId");
  if (platform.text != "ios" && platform.text != "android") return invalid("platform");
  if (presets.kind != PEACH_SERVICE_ARRAY) return invalid("presets");
  auto parsed = Value::array();
  for (const auto& preset : presets.items) {
    if (!object(preset)) return invalid("preset");
    const auto kind = preset.get("kind"), mutation = preset.get("mutation");
    if (kind.kind != PEACH_SERVICE_TEXT || !permissionCatalogEntry(kind.text)) return invalid("preset kind");
    if (!object(mutation)) return invalid("preset mutation");
    const auto status = mutation.get("status");
    auto result = record({{"status", status}});
    if (status.text == "denied") {
      const auto again = mutation.get("canAskAgain");
      if (again.defined() && again.kind != PEACH_SERVICE_BOOLEAN) return invalid("canAskAgain");
      if (again.defined()) result.set("canAskAgain", again);
    } else if (status.text == "authorized") {
      const auto scope = mutation.get("authorizationScope"), accuracy = mutation.get("locationAccuracy");
      if (scope.defined() && scope.text != "persistent" && scope.text != "once") return invalid("authorizationScope");
      if (accuracy.defined() && accuracy.text != "full" && accuracy.text != "reduced") return invalid("locationAccuracy");
      if (scope.defined()) result.set("authorizationScope", scope);
      if (accuracy.defined()) result.set("locationAccuracy", accuracy);
    } else if (status.text == "limited") {
      const auto ids = mutation.get("limitedResourceIds");
      if (ids.defined()) {
        if (ids.kind != PEACH_SERVICE_ARRAY) return invalid("limitedResourceIds");
        for (const auto& id : ids.items) if (id.kind != PEACH_SERVICE_TEXT) return invalid("limitedResourceIds");
        result.set("limitedResourceIds", ids);
      }
    } else if (status.text != "not-determined" && status.text != "restricted" && status.text != "provisional" && status.text != "ephemeral" && status.text != "unavailable") return invalid("status");
    parsed.items.push_back(record({{"kind", kind}, {"mutation", std::move(result)}}));
  }
  if (grants.kind != PEACH_SERVICE_BOOLEAN) return invalid("grantInstallPermissions");
  return {record({{"appId", app}, {"platform", platform}, {"presets", std::move(parsed)}, {"grantInstallPermissions", grants}}), {}};
}
Value peekBootSeed(const PermissionBootInbox& host) {
  const auto read = host.read();
  if (read.error || !read.value.defined() || read.value.kind == PEACH_SERVICE_NULL) return Value::null();
  auto parsed = host.parse(read.value);
  if (parsed.error) return Value::null();
  parsed = parseBootSeed(parsed.value);
  return parsed.error ? Value::null() : std::move(parsed.value);
}
Future consumeBootSeed(const std::shared_ptr<PermissionStore>& store, const PermissionBootInbox& host, peach_service_scheduler scheduler) {
  const auto read = host.read();
  if (read.error || !read.value.defined() || read.value.kind == PEACH_SERVICE_NULL) return Future::resolved(scheduler, false);
  host.erase();
  auto parsed = host.parse(read.value);
  if (parsed.error) return Future::rejected(scheduler, "[sootsim] invalid permission boot seed: not json");
  parsed = parseBootSeed(parsed.value);
  if (parsed.error) return Future::rejected(scheduler, parsed.error);
  const auto app = parsed.value.get("appId");
  if (app.kind == PEACH_SERVICE_NULL) return Future::resolved(scheduler, true);
  return store->call(PEACH_PERMISSION_BOOT_SEED, record({{"seed", parsed.value}, {"appId", app}})).map([](const Reply& result) { return Reply{true, result.error}; });
}
}
