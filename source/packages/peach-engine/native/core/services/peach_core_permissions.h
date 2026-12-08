#ifndef PEACH_CORE_PERMISSIONS_H_
#define PEACH_CORE_PERMISSIONS_H_

#include "peach_core_services.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct peach_permission_store peach_permission_store;
typedef struct peach_permission_subscription { uint64_t group, identity; } peach_permission_subscription;
typedef enum peach_permission_io {
  PEACH_PERMISSION_LOAD = 0,
  PEACH_PERMISSION_LOAD_APP,
  PEACH_PERMISSION_PUT_APP,
  PEACH_PERMISSION_PUT_PERMISSION,
  PEACH_PERMISSION_DELETE_PERMISSION,
  PEACH_PERMISSION_DELETE_APP,
  PEACH_PERMISSION_PRESENT,
} peach_permission_io;

typedef enum peach_permission_operation {
  PEACH_PERMISSION_REGISTER_APP = 0,
  PEACH_PERMISSION_LIST_APPS,
  PEACH_PERMISSION_CHECK,
  PEACH_PERMISSION_REQUEST,
  PEACH_PERMISSION_SET,
  PEACH_PERMISSION_INSTALL_GRANTS,
  PEACH_PERMISSION_BOOT_SEED,
  PEACH_PERMISSION_PATCH_NOTIFICATIONS,
  PEACH_PERMISSION_TEMPORARY_ACCURACY,
  PEACH_PERMISSION_EXPIRE_SESSION,
  PEACH_PERMISSION_RECONCILE,
  PEACH_PERMISSION_REFRESH,
  PEACH_PERMISSION_SETTINGS,
  PEACH_PERMISSION_SET_SETTING,
  PEACH_PERMISSION_RESET_APP,
  PEACH_PERMISSION_RESET_PERMISSIONS,
} peach_permission_operation;

typedef void (*peach_permission_reply)(void* user, const peach_service_value* value, const char* error, size_t error_len);
typedef struct peach_permission_host {
  peach_service_scheduler scheduler;
  void* user;
  double (*now_ms)(void* user);
  int (*compare)(void* user, const char* left, size_t left_len, const char* right, size_t right_len);
  int (*same_json)(void* user, const peach_service_value* left, const peach_service_value* right);
  void (*request)(void* user, peach_permission_io operation, const peach_service_value* arguments, void* reply_user, peach_permission_reply reply);
} peach_permission_host;

peach_permission_store* peach_permission_store_create(const peach_permission_host* host);
void peach_permission_store_destroy(peach_permission_store* store);
uint64_t peach_permission_store_call(peach_permission_store* store, peach_permission_operation operation, const peach_service_value* arguments, void* user, peach_permission_reply reply);

typedef peach_service_text (*peach_permission_listener)(void* user, const peach_service_value* value);
peach_permission_subscription peach_permission_store_subscribe(peach_permission_store* store, const char* scope, const char* app, size_t app_len, uint64_t identity, void* user, peach_permission_listener callback);
void peach_permission_store_unsubscribe(peach_permission_store* store, peach_permission_subscription subscription);

typedef enum peach_permission_policy_operation {
  PEACH_PERMISSION_CATALOG, PEACH_PERMISSION_ENTRY,
  PEACH_PERMISSION_ANDROID_KINDS, PEACH_PERMISSION_ANDROID_KIND,
  PEACH_PERMISSION_ANDROID_RUNTIME_KIND, PEACH_PERMISSION_ANDROID_NAME,
  PEACH_PERMISSION_SETTINGS_VALID, PEACH_PERMISSION_SETTINGS_CLONE,
  PEACH_PERMISSION_SETTINGS_COLLECT, PEACH_PERMISSION_SETTINGS_FIND,
  PEACH_PERMISSION_SETTINGS_UPDATE, PEACH_PERMISSION_SETTINGS_PARSE,
  PEACH_PERMISSION_SETTINGS_STORED, PEACH_PERMISSION_STAMP,
  PEACH_PERMISSION_MAX_REVISION, PEACH_PERMISSION_ROWS_FOR_APP,
} peach_permission_policy_operation;
typedef struct peach_permission_primitives {
  void* user;
  peach_service_value* (*read)(void* user, const char* key, size_t len);
  peach_service_value* (*convert)(void* user, uint32_t number, const peach_service_value* value);
} peach_permission_primitives;
peach_service_value* peach_permission_policy(peach_permission_policy_operation operation, const peach_service_value* arguments, const peach_permission_primitives* host);

typedef struct peach_permission_memory peach_permission_memory;
peach_permission_memory* peach_permission_memory_create(const peach_service_value* initial);
void peach_permission_memory_destroy(peach_permission_memory* memory);
peach_service_value* peach_permission_memory_call(peach_permission_memory* memory, peach_permission_io operation, const peach_service_value* arguments);

#ifdef __cplusplus
}
#endif

#endif
