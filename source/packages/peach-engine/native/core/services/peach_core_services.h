#ifndef PEACH_CORE_SERVICES_H_
#define PEACH_CORE_SERVICES_H_

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct peach_service_value peach_service_value;
typedef enum peach_service_value_kind {
  PEACH_SERVICE_UNDEFINED = 0,
  PEACH_SERVICE_NULL,
  PEACH_SERVICE_BOOLEAN,
  PEACH_SERVICE_NUMBER,
  PEACH_SERVICE_TEXT,
  PEACH_SERVICE_ARRAY,
  PEACH_SERVICE_OBJECT,
  PEACH_SERVICE_RESOURCE,
} peach_service_value_kind;

typedef struct peach_service_text {
  const char* data;
  size_t len;
} peach_service_text;

typedef struct peach_service_scheduler {
  void* user;
  void (*schedule)(void* user, void (*callback)(void*), void* context);
} peach_service_scheduler;

peach_service_value* peach_service_value_create(peach_service_value_kind kind);
peach_service_value* peach_service_value_clone(const peach_service_value* value);
void peach_service_value_destroy(peach_service_value* value);
peach_service_value_kind peach_service_value_type(const peach_service_value* value);
double peach_service_value_number(const peach_service_value* value);
peach_service_text peach_service_value_text(const peach_service_value* value);
size_t peach_service_value_size(const peach_service_value* value);
const peach_service_value* peach_service_value_at(const peach_service_value* value, size_t index);
peach_service_text peach_service_value_key(const peach_service_value* value, size_t index);
const peach_service_value* peach_service_value_get(const peach_service_value* value, const char* key, size_t len);
void peach_service_value_set_number(peach_service_value* value, double number);
void peach_service_value_set_text(peach_service_value* value, const char* text, size_t len);
void peach_service_value_set(peach_service_value* value, const char* key, size_t len, const peach_service_value* child);
void peach_service_value_append(peach_service_value* value, const peach_service_value* child);
void peach_service_value_set_resource(peach_service_value* value, const char* type, size_t len, void* user, void (*release)(void*));
void* peach_service_value_resource(const peach_service_value* value);
void peach_service_run(void (*callback)(void*), void* context);

#ifdef __cplusplus
}
#endif

#endif
