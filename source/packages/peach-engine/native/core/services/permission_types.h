#ifndef PEACH_SERVICE_PERMISSION_TYPES_H_
#define PEACH_SERVICE_PERMISSION_TYPES_H_
#include "service_future.h"

namespace peach::services {
const Value& permissionCatalog();
const Value* permissionCatalogEntry(const std::string& kind);
const Value& notificationDefaults();
Value initialPermission(const std::string& kind);
Reply mutatedPermission(const std::string& platform, const std::string& kind, const Value& mutation);
Value stampPermission(Value row, const Value& counter);
double maximumPermissionRevision(const Value& rows);
Value permissionRowsForApp(const Value& rows, const std::string& app);
Value androidKinds();
Value androidPermissionKind(const std::string& name);
Value androidRuntimeKind(const std::string& kind);
Reply androidPermissionName(const std::string& kind);
std::string permissionKey(const std::string& app, const std::string& platform, const std::string& kind);
}
#endif
