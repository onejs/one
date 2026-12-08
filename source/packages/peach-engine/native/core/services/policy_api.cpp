#include "peach_core_permissions.h"
#include "permission_types.h"
#include "preferences.h"
using namespace peach::services;
extern "C" Value* peach_permission_policy(peach_permission_policy_operation operation, const Value* arguments, const peach_permission_primitives* host) {
  const auto args = arguments ? *arguments : Value();
  Reply reply;
  const auto kind = args.get("kind").text;
  auto convert = [host](bool number, const Value& value) {
    auto result = host->convert(host->user, number, &value);
    auto copy = result ? *result : Value();
    peach_service_value_destroy(result);
    return copy;
  };
  auto read = [host](const std::string& key) {
    auto result = host->read(host->user, key.data(), key.size());
    auto copy = result ? *result : Value::null();
    peach_service_value_destroy(result);
    return copy;
  };
  switch (operation) {
    case PEACH_PERMISSION_CATALOG: reply.value = permissionCatalog(); break;
    case PEACH_PERMISSION_ENTRY: { auto entry = permissionCatalogEntry(kind); if (entry) reply.value = *entry; else reply.error = "[sootsim] unknown system permission: " + kind; break; }
    case PEACH_PERMISSION_ANDROID_KINDS: reply.value = androidKinds(); break;
    case PEACH_PERMISSION_ANDROID_KIND: reply.value = androidPermissionKind(args.get("name").text); break;
    case PEACH_PERMISSION_ANDROID_RUNTIME_KIND: reply.value = androidRuntimeKind(kind); break;
    case PEACH_PERMISSION_ANDROID_NAME: reply = androidPermissionName(kind); break;
    case PEACH_PERMISSION_SETTINGS_VALID: reply.value = validSettings(args.get("specifiers")); break;
    case PEACH_PERMISSION_SETTINGS_CLONE: reply.value = cloneSettings(args.get("specifiers"), args.get("values")); break;
    case PEACH_PERMISSION_SETTINGS_COLLECT: reply.value = collectSettings(args.get("specifiers"), args.get("defaults").truthy(), args.get("values").defined() ? args.get("values") : Value::object()); break;
    case PEACH_PERMISSION_SETTINGS_FIND: { auto found = findSetting(args.get("specifiers"), args.get("key").text); reply.value = found ? *found : Value::null(); break; }
    case PEACH_PERMISSION_SETTINGS_UPDATE: reply = updateSetting(args.get("specifiers"), args.get("key").text, args.get("value")); break;
    case PEACH_PERMISSION_STAMP: reply.value = stampPermission(args.get("record"), args.get("counter")); break;
    case PEACH_PERMISSION_MAX_REVISION: reply.value = maximumPermissionRevision(args.get("records")); break;
    case PEACH_PERMISSION_ROWS_FOR_APP: reply.value = permissionRowsForApp(args.get("records"), args.get("appId").text); break;
    case PEACH_PERMISSION_SETTINGS_STORED:
      if (!host || !host->read || !host->convert) reply.error = "preference storage host is required";
      else reply.value = storedSettings(args.get("specifiers"), read, convert);
      break;
    case PEACH_PERMISSION_SETTINGS_PARSE:
      if (!host || !host->convert) reply.error = "preference conversion host is required";
      else reply.value = parseSetting(args.get("specifier"), args.get("text"), convert);
      break;
  }
  auto result = record({{"value", std::move(reply.value)}});
  if (reply.error) result.set("error", std::move(*reply.error));
  return new Value(std::move(result));
}
