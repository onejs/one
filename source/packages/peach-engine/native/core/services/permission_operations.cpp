#include "permission_operations.h"
namespace peach::services {
namespace {
Value args(const Value& app, const std::string& kind = "") { return record({{"appId", app.get("appId")}, {"platform", app.get("platform")}, {"kind", kind}}); }
Value storedKind(const Value& app, const Value& kind) { return app.get("platform").text == "android" ? androidRuntimeKind(kind.text) : kind; }
Value unavailable(const Value& kind) { return record({{"kind", kind}, {"status", "unavailable"}, {"canAskAgain", false}, {"requested", false}}); }
Value response(const char* kind, const char* field, Value value) { return record({{"kind", kind}, {field, std::move(value)}}); }
Value completed() { return record({{"kind", "completed"}}); }
Value failure(const char* message) { return record({{"kind", "error"}, {"message", message}}); }
}
Future PermissionOperations::execute(Value operation) {
  auto self = shared_from_this();
  const auto kind = operation.get("kind").text;
  auto held = scope_->pending;
  Reply resolvedApp;
  const bool readsPermission = kind == "check" || kind == "request" || kind == "request-location-accuracy";
  if (readsPermission && held) {
    resolvedApp = host_.resolve(operation.get("app"));
    if (resolvedApp.error) return rejected(resolvedApp.error);
  }
  if (readsPermission && held && resolvedApp.value.get("appId").text == held->app) {
    Future application = resolved();
    if (held->application) {
      application = held->application->then([self, held](const Reply& reply) { return reply.error ? self->rejected(reply.error) : self->call(PEACH_PERMISSION_RECONCILE, record({{"appId", held->app}})); });
    } else {
      auto applied = call(PEACH_PERMISSION_BOOT_SEED, record({{"seed", held->seed}, {"appId", held->app}}));
      held->application = applied;
      application = applied.map([held, id = applied.id()](const Reply& reply) { if (reply.error && held->application && held->application->id() == id) held->application.reset(); return reply; });
    }
    return application.then([self, operation](const Reply& reply) { return reply.error ? self->rejected(reply.error) : self->run(operation); });
  }
  return run(std::move(operation));
}
Future PermissionOperations::requestPermission(Value app, Value permission) {
  auto self = shared_from_this();
  auto kind = storedKind(app, permission.get("kind"));
  if (!kind.truthy()) return resolved(unavailable(permission.get("kind")));
  auto request = record({{"context", app}, {"kind", kind}, {"purpose", permission.get("purpose")}, {"presenter", host_.presenter}});
  if (kind.text == "notifications") request.set("notificationOptions", permission.get("notificationOptions"));
  if (kind.text != "photo-library") return call(PEACH_PERMISSION_REQUEST, std::move(request));
  return call(PEACH_PERMISSION_CHECK, args(app, kind.text)).then([self, app, request, kind](const Reply& checked) {
    if (checked.error) return self->rejected(checked.error);
    auto state = self->call(PEACH_PERMISSION_REQUEST, request);
    if (checked.value.get("status").text != "not-determined") return state;
    return state.then([self, app, kind](const Reply& result) {
      if (result.error) return self->rejected(result.error);
      if (result.value.get("status").text != "limited") return self->resolved(result.value);
      return self->host_.request(PermissionOperationIO::LimitedPhotos, app.get("appId")).then([self, app, kind](const Reply& picked) {
        if (picked.error) return self->rejected(picked.error);
        auto arguments = args(app, kind.text); arguments.set("mutation", record({{"status", "limited"}, {"limitedResourceIds", picked.value.kind == PEACH_SERVICE_NULL ? Value::array() : picked.value}}));
        return self->call(PEACH_PERMISSION_SET, std::move(arguments));
      });
    });
  });
}
Future PermissionOperations::run(Value operation) {
  auto self = shared_from_this();
  const auto kind = operation.get("kind").text;
  const auto resolvedApp = (kind == "check" || kind == "request" || kind == "request-location-accuracy") ? host_.resolve(operation.get("app")) : Reply{};
  if (resolvedApp.error) return rejected(resolvedApp.error);
  const auto app = resolvedApp.value;
  if (kind == "check") {
    std::vector<Future> futures;
    for (const auto& permission : operation.get("permissions").items) {
      auto stored = storedKind(app, permission.get("kind"));
      futures.push_back(stored.truthy() ? call(PEACH_PERMISSION_CHECK, args(app, stored.text)) : resolved(unavailable(permission.get("kind"))));
    }
    return Future::all(scheduler_, std::move(futures)).map([](const Reply& reply) { return Reply{response("states", "states", reply.value), reply.error}; });
  }
  if (kind == "request") {
    auto states = std::make_shared<Value>(Value::array()); auto chain = resolved();
    for (const auto& permission : operation.get("permissions").items) chain = chain.then([self, app, permission, states](const Reply& reply) {
      if (reply.error) return self->rejected(reply.error);
      return self->requestPermission(app, permission).map([states](const Reply& result) { if (!result.error) states->items.push_back(result.value); return result; });
    });
    return chain.map([states](const Reply& reply) { return Reply{response("states", "states", *states), reply.error}; });
  }
  if (kind == "list-settings-apps") return call(PEACH_PERMISSION_LIST_APPS, {}).map([](const Reply& reply) { return Reply{response("settings-apps", "apps", reply.value), reply.error}; });
  if (kind == "get-app-settings") return call(PEACH_PERMISSION_SETTINGS, operation).map([](const Reply& reply) { return Reply{response("app-settings", "snapshot", reply.value), reply.error}; });
  if (kind == "set-app-permission") {
    auto arguments = operation; arguments.set("kind", operation.get("permission"));
    return call(PEACH_PERMISSION_SET, std::move(arguments)).then([self, operation](const Reply& reply) {
      if (reply.error) return self->rejected(reply.error);
      return self->call(PEACH_PERMISSION_SETTINGS, operation).map([](const Reply& result) { return Reply{response("app-settings", "snapshot", result.value), result.error}; });
    });
  }
  if (kind == "patch-notification-settings") return call(PEACH_PERMISSION_PATCH_NOTIFICATIONS, operation).map([](const Reply& reply) { return Reply{response("app-settings", "snapshot", reply.value), reply.error}; });
  if (kind == "set-app-declared-setting" || kind == "open-app-settings") return host_.request(PermissionOperationIO::Shell, operation);
  if (kind == "request-location-accuracy") {
    return call(PEACH_PERMISSION_CHECK, args(app, "location-when-in-use")).then([self, app, operation](const Reply& reply) {
      if (reply.error) return self->rejected(reply.error);
      if (reply.value.get("status").text != "authorized") return self->resolved(failure("[sootsim] precise location requires location authorization"));
      const auto current = reply.value.get("locationAccuracy");
      if (!current.defined() || current.text == "full") return self->resolved(response("location-accuracy", "accuracy", "full"));
      return self->host_.request(PermissionOperationIO::Present, record({{"app", app}, {"kind", "location-when-in-use"}, {"purpose", operation.get("purpose")}, {"variant", "location-accuracy"}})).then([self, app](const Reply& prompted) {
        if (prompted.error) return self->rejected(prompted.error);
        if (prompted.value.get("status").text != "authorized") return self->resolved(response("location-accuracy", "accuracy", "reduced"));
        auto arguments = args(app); arguments.set("accuracy", "full");
        return self->call(PEACH_PERMISSION_TEMPORARY_ACCURACY, std::move(arguments)).map([](const Reply& result) { return Reply{response("location-accuracy", "accuracy", "full"), result.error}; });
      });
    });
  }
  if (kind == "open-limited-photo-library-picker") {
    auto context = record({{"appId", operation.get("appId")}, {"platform", "ios"}});
    return call(PEACH_PERMISSION_CHECK, args(context, "photo-library")).then([self, context](const Reply& reply) {
      if (reply.error) return self->rejected(reply.error);
      if (reply.value.get("status").text != "limited") return self->resolved(failure("[sootsim] photo library access is not limited"));
      return self->host_.request(PermissionOperationIO::LimitedPhotos, context.get("appId")).then([self, context](const Reply& picked) {
        if (picked.error) return self->rejected(picked.error);
        if (!picked.value.truthy()) return self->resolved(completed());
        auto arguments = args(context, "photo-library"); arguments.set("mutation", record({{"status", "limited"}, {"limitedResourceIds", picked.value}}));
        return self->call(PEACH_PERMISSION_SET, std::move(arguments)).map([](const Reply& result) { return Reply{completed(), result.error}; });
      });
    });
  }
  if (kind == "reset-app-permissions") return call(PEACH_PERMISSION_RESET_PERMISSIONS, operation).map([](const Reply& reply) { return Reply{completed(), reply.error}; });
  return resolved();
}
}
