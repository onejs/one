#ifndef PEACH_CORE_PERMISSION_OPERATIONS_H_
#define PEACH_CORE_PERMISSION_OPERATIONS_H_
#include "peach_core_permissions.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct peach_permission_scope peach_permission_scope;
typedef struct peach_permission_executor peach_permission_executor;
typedef enum peach_permission_operation_io {
  PEACH_PERMISSION_OPERATION_PRESENT,
  PEACH_PERMISSION_OPERATION_LIMITED_PHOTOS,
  PEACH_PERMISSION_OPERATION_SHELL,
} peach_permission_operation_io;
typedef struct peach_permission_operation_host {
  void* user;
  peach_service_value* (*resolve_app)(void* user, const peach_service_value* app);
  void (*request)(void* user, peach_permission_operation_io operation, const peach_service_value* arguments, void* reply_user, peach_permission_reply reply);
  const peach_service_value* presenter;
} peach_permission_operation_host;
typedef enum peach_permission_inbox_operation {
  PEACH_PERMISSION_INBOX_READ,
  PEACH_PERMISSION_INBOX_ERASE,
  PEACH_PERMISSION_INBOX_PARSE_JSON,
} peach_permission_inbox_operation;
typedef struct peach_permission_inbox_host {
  void* user;
  peach_service_value* (*call)(void* user, peach_permission_inbox_operation operation, const peach_service_value* argument);
} peach_permission_inbox_host;

peach_permission_scope* peach_permission_scope_create(void);
void peach_permission_scope_destroy(peach_permission_scope* scope);
void peach_permission_scope_hold(peach_permission_scope* scope, const peach_service_value* seed, const char* app, size_t app_len);
peach_permission_executor* peach_permission_executor_create(peach_permission_store* store, peach_permission_scope* scope, const peach_permission_operation_host* host);
void peach_permission_executor_destroy(peach_permission_executor* executor);
void peach_permission_executor_call(peach_permission_executor* executor, const peach_service_value* operation, void* user, peach_permission_reply reply);
peach_service_value* peach_permission_boot_seed_parse(const peach_service_value* value);
peach_service_value* peach_permission_boot_seed_peek(const peach_permission_inbox_host* host);
void peach_permission_boot_seed_consume(peach_permission_store* store, const peach_permission_inbox_host* host, void* user, peach_permission_reply reply);

#ifdef __cplusplus
}
#endif
#endif
