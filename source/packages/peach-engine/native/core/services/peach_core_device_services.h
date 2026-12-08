#ifndef PEACH_CORE_DEVICE_SERVICES_H_
#define PEACH_CORE_DEVICE_SERVICES_H_
#include "peach_core_services.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct peach_clipboard peach_clipboard;
typedef struct peach_geolocation peach_geolocation;
typedef struct peach_worker_storage peach_worker_storage;
typedef struct peach_storage_sync peach_storage_sync;
typedef void (*peach_service_reply)(void* user, const peach_service_value* value, const char* error, size_t len);
typedef peach_service_text (*peach_service_listener)(void* user, const peach_service_value* value);
typedef peach_service_value* (*peach_service_primitive)(void* user, uint32_t operation, const peach_service_value* arguments);

typedef enum peach_clipboard_operation {
  PEACH_CLIPBOARD_READ_TEXT, PEACH_CLIPBOARD_READ_STRING, PEACH_CLIPBOARD_READ_URL,
  PEACH_CLIPBOARD_READ_ITEMS, PEACH_CLIPBOARD_READ_PRESENCE, PEACH_CLIPBOARD_READ_IMAGE,
  PEACH_CLIPBOARD_READ_IMAGE_DATA, PEACH_CLIPBOARD_WRITE_STRING, PEACH_CLIPBOARD_WRITE_URL,
  PEACH_CLIPBOARD_WRITE_ITEMS, PEACH_CLIPBOARD_WRITE_IMAGE, PEACH_CLIPBOARD_WRITE_IMAGE_DATA,
} peach_clipboard_operation;
typedef enum peach_clipboard_io {
  PEACH_CLIPBOARD_EXPORT, PEACH_CLIPBOARD_READ_EXTERNAL, PEACH_CLIPBOARD_READ_TYPE,
  PEACH_CLIPBOARD_READ_PAYLOAD_TEXT, PEACH_CLIPBOARD_NORMALIZE_IMAGE,
  PEACH_CLIPBOARD_DECODE_IMAGE, PEACH_CLIPBOARD_READ_BYTES,
} peach_clipboard_io;
typedef enum peach_clipboard_primitive {
  PEACH_CLIPBOARD_AVAILABLE, PEACH_CLIPBOARD_OBSERVE, PEACH_CLIPBOARD_TEXT_PAYLOAD,
  PEACH_CLIPBOARD_LISTENER_ERROR,
} peach_clipboard_primitive;
typedef struct peach_clipboard_host {
  void* user;
  peach_service_scheduler scheduler;
  peach_service_primitive primitive;
  void (*request)(void* user, peach_clipboard_io operation, const peach_service_value* arguments, void* context, peach_service_reply reply);
} peach_clipboard_host;
peach_clipboard* peach_clipboard_create(const peach_clipboard_host* host, const char* source, size_t len);
void peach_clipboard_destroy(peach_clipboard* clipboard);
void peach_clipboard_call(peach_clipboard* clipboard, peach_clipboard_operation operation, const peach_service_value* arguments, void* user, peach_service_reply reply);
void peach_clipboard_sync_text(peach_clipboard* clipboard, const char* text, size_t len);
void peach_clipboard_changed(peach_clipboard* clipboard, const char* id, size_t len, const peach_service_value* types);
void peach_clipboard_subscribe(peach_clipboard* clipboard, uint64_t identity, void* user, peach_service_listener listener);
void peach_clipboard_unsubscribe(peach_clipboard* clipboard, uint64_t identity);
peach_service_value* peach_pasteboard_parse_url(const char* text, size_t len);

typedef struct peach_geolocation_host {
  void* user;
  peach_service_scheduler scheduler;
  uint64_t (*arm)(void* user, double milliseconds, void (*callback)(void*), void* context);
  void (*cancel)(void* user, uint64_t timer);
} peach_geolocation_host;
peach_geolocation* peach_geolocation_create(const peach_geolocation_host* host);
void peach_geolocation_destroy(peach_geolocation* location);
peach_service_value* peach_geolocation_status(peach_geolocation* location);
peach_service_value* peach_geolocation_set(peach_geolocation* location, const peach_service_value* fix);
peach_service_value* peach_geolocation_clear(peach_geolocation* location);
void peach_geolocation_current(peach_geolocation* location, void* user, peach_service_reply reply);
peach_service_value* peach_geolocation_watch(peach_geolocation* location, void* user, peach_service_listener listener);
void peach_geolocation_unwatch(peach_geolocation* location, uint64_t identity);

peach_worker_storage* peach_worker_storage_create(const peach_service_value* entries, const char* name, size_t len, void* user, peach_service_listener changed);
void peach_worker_storage_destroy(peach_worker_storage* storage);
peach_service_value* peach_worker_storage_get(peach_worker_storage* storage, const char* key, size_t len);
peach_service_value* peach_worker_storage_key(peach_worker_storage* storage, double index);
size_t peach_worker_storage_length(peach_worker_storage* storage);
peach_service_value* peach_worker_storage_apply(peach_worker_storage* storage, const peach_service_value* message, uint32_t incoming);
peach_storage_sync* peach_storage_sync_create(void);
void peach_storage_sync_destroy(peach_storage_sync* sync);
void peach_storage_sync_subscribe(peach_storage_sync* sync, uint64_t identity, void* user, peach_service_listener listener);
void peach_storage_sync_unsubscribe(peach_storage_sync* sync, uint64_t identity);
peach_service_value* peach_storage_sync_apply(peach_storage_sync* sync, peach_worker_storage* storage, void* host_user, peach_service_primitive host, const peach_service_value* message);
#ifdef __cplusplus
}
#endif
#endif
