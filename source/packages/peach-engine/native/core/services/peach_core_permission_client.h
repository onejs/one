#ifndef PEACH_CORE_PERMISSION_CLIENT_H_
#define PEACH_CORE_PERMISSION_CLIENT_H_
#include "peach_core_device_services.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct peach_permission_client peach_permission_client;
typedef struct peach_permission_client_subscription peach_permission_client_subscription;
typedef enum peach_permission_client_operation {
  PEACH_SETTINGS_LIST_APPS, PEACH_SETTINGS_GET_SNAPSHOT, PEACH_SETTINGS_SET_PERMISSION,
  PEACH_SETTINGS_PATCH_NOTIFICATIONS, PEACH_SETTINGS_SET_DECLARED, PEACH_SETTINGS_RESET,
} peach_permission_client_operation;
typedef enum peach_permission_client_sync_operation {
  PEACH_SETTINGS_READ_STATUS, PEACH_SETTINGS_INITIAL_ROUTE, PEACH_SETTINGS_OPEN_ROUTE,
  PEACH_SETTINGS_ROUTE_EVENT, PEACH_SETTINGS_SNAPSHOT_CHANGED, PEACH_SETTINGS_APPS_CHANGED,
  PEACH_SETTINGS_CAPTURE_ROUTES,
} peach_permission_client_sync_operation;
typedef enum peach_permission_client_primitive {
  PEACH_SETTINGS_HOST_PLATFORM, PEACH_SETTINGS_HOST_SCOPE, PEACH_SETTINGS_HOST_CAPTURE,
  PEACH_SETTINGS_HOST_WARNING, PEACH_SETTINGS_HOST_RETAIN_ROUTE,
} peach_permission_client_primitive;
typedef enum peach_permission_client_scope {
  PEACH_SETTINGS_SUBSCRIBE_APP, PEACH_SETTINGS_SUBSCRIBE_CATALOG, PEACH_SETTINGS_SUBSCRIBE_ROUTE,
} peach_permission_client_scope;
typedef struct peach_permission_client_host {
  void* user;
  peach_service_scheduler scheduler;
  peach_service_primitive primitive;
  void (*perform)(void* user, const peach_service_value* operation, void* context, peach_service_reply reply);
} peach_permission_client_host;
peach_permission_client* peach_permission_client_create(const peach_permission_client_host* host);
void peach_permission_client_destroy(peach_permission_client* client);
void peach_permission_client_call(peach_permission_client* client, peach_permission_client_operation operation, const peach_service_value* arguments, void* user, peach_service_reply reply);
peach_service_value* peach_permission_client_sync(peach_permission_client* client, peach_permission_client_sync_operation operation, const peach_service_value* arguments);
peach_permission_client_subscription* peach_permission_client_subscribe(peach_permission_client* client, peach_permission_client_scope scope, const char* app, size_t len, uint64_t identity, void* user, peach_service_listener listener, peach_service_value** error);
void peach_permission_client_unsubscribe(peach_permission_client_subscription* subscription);
void peach_permission_client_subscription_destroy(peach_permission_client_subscription* subscription);
#ifdef __cplusplus
}
#endif
#endif
