#ifndef PEACH_CORE_HOST_IMPORT_TABLE_H_
#define PEACH_CORE_HOST_IMPORT_TABLE_H_

// Native answer table for PEACH_HOST_IMPORT (host_import.h) in zero-JS builds.

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum peach_host_import_phase {
  PEACH_HOST_PHASE_FRAME = 0,
  PEACH_HOST_PHASE_TOUCH = 1,
  PEACH_HOST_PHASE_COMMIT = 2,
  PEACH_HOST_PHASE_BOOT = 3,
} peach_host_import_phase;

typedef uint32_t peach_host_handle;

typedef double (*peach_host_import_fn)(void* user, const double* args, int count);

typedef struct peach_host_import_entry {
  const char* name;
  peach_host_import_fn fn;
  uint8_t phase;  // peach_host_import_phase
} peach_host_import_entry;

// Built-in sorted table of native host-import answers.
const peach_host_import_entry* peach_host_native_entries(size_t* count);

// Dispatches an import by exact name through the native table (zero JS).
// When strict mode is enabled (default), an unknown import logs and aborts.
double peach_host_native_invoke(const char* name, const double* args, int count);

// Overrides or restores a single import handler by exact name.
// Pass fn == NULL to restore the built-in native answer. Returns 1 if found.
int peach_host_native_set(const char* name, peach_host_import_fn fn, void* user);

// Clears all dynamic overrides and typed callback bindings back to built-in defaults.
void peach_host_native_reset(void);

// Controls whether an unanswered import aborts (1, default) or returns NAN (0).
void peach_host_native_set_strict(int abort_on_unhandled);

// Diagnostic call counters for runtime verification and tests.
uint64_t peach_host_native_call_count(const char* name);
uint64_t peach_host_native_unhandled_count(void);
void peach_host_native_reset_counts(void);

// Built-in native handle table backing peach_handle_{retain,release,same,call,copy_bytes}
// and peach_hold_text without JavaScript.
typedef double (*peach_host_callable_fn)(void* user, peach_host_handle receiver,
                                         const double* args, uint32_t count);
typedef void (*peach_host_deleter_fn)(void* ptr);

peach_host_handle peach_host_handle_hold_opaque(uint8_t kind, void* ptr,
                                                peach_host_deleter_fn deleter);
peach_host_handle peach_host_handle_hold_bytes(const uint8_t* data, size_t len);
peach_host_handle peach_host_handle_hold_string(const char* text, size_t len);
peach_host_handle peach_host_handle_hold_callable(peach_host_callable_fn fn, void* user);
void* peach_host_handle_get_opaque(peach_host_handle handle, uint8_t expected_kind);
peach_host_handle peach_host_handle_retain(peach_host_handle handle);
void peach_host_handle_release(peach_host_handle handle);
void peach_host_handle_clear(void);

// Typed callbacks for the One core's host imports.
// Bound by the Duo host process (packages/peach-engine/core-abi/macos/).
typedef struct peach_host_one_callbacks {
  void* user;
  // per-frame
  void (*request_frame)(void* user, uint32_t surface);
  void (*events_ready)(void* user);
  void (*notify_host)(void* user);
  // per-touch / input
  void (*gesture_pointer)(void* user, uint64_t handle, uint32_t phase,
                          const void* points, size_t count, uint32_t content_touch);
  int (*responder_invoke)(void* user, uint64_t node, uint32_t action, uint32_t phase);
  void (*nested_scroll)(void* user, const void* event, void* result);
  void (*focus)(void* user, const void* change);
  uint32_t (*key)(void* user, uint64_t node, const void* key_event);
  void (*activate)(void* user, uint64_t node);
  void (*close)(void* user, uint64_t node);
  uint32_t (*text)(void* user, uint64_t node, uint32_t before, uint32_t kind,
                   const uint16_t* data, size_t length);
  // per-commit
  void (*load_resource)(void* user, uint32_t resource, const char* url, size_t len);
  void (*need_container_host)(void* user, uint32_t surface);
} peach_host_one_callbacks;

void peach_host_bind_one(const peach_host_one_callbacks* callbacks);

// Typed callbacks for the in-process native frame driver (core-abi/macos/duo/).
typedef struct peach_host_frame_callbacks {
  void* user;
  // GPU layer backings (peach/composite/layer_backings.cpp)
  const uint8_t* (*backings_released)(void* user, peach_host_handle tree);
  void (*backings_acquire)(void* user, peach_host_handle tree, double id);
  void (*backings_release)(void* user, peach_host_handle tree, double id);
  const uint8_t* (*backings_layer_texture)(void* user, peach_host_handle tree,
                                           peach_host_handle gpu, peach_host_handle display,
                                           double generation, double width, double height);
  void (*backings_retire_scratch)(void* user, peach_host_handle gpu, peach_host_handle target);
  double (*backings_surface_pointer)(void* user, peach_host_handle host, peach_host_handle target);
  double (*backings_image_pointer)(void* user, peach_host_handle gpu, peach_host_handle target);
  int (*backings_contents)(void* user, peach_host_handle host, peach_host_handle target,
                           const uint32_t* nodes, int count, int own);
  int (*backings_record)(void* user, peach_host_handle host, peach_host_handle target);
  // fonts (peach/text/font_policy_wasm.cpp)
  void (*system_font_fetch)(void* user, int face, const char* name, const char* url);
  void (*language_font_fetch)(void* user, int kind, const char* url, const char* id,
                              const char* family);
  // images (image/image_cache_host.cpp)
  int (*image_state)(void* user);
  void (*image_store)(void* user, int op, const uint8_t* framed_key);
  void (*image_abort_load)(void* user, uint32_t load_id);
  int (*image_has_pending)(void* user, const uint8_t* framed_key);
  int (*image_reveal)(void* user, int node_id);
  int (*image_policy)(void* user, int kind, int slot);
  // paint leaves & text resources
  int (*text_asset)(void* user, int kind, int slot, const double* request,
                    double* result, int count, double dpr);
  double (*tenant_blur_source)(void* user, double* scale);
  int (*webview_frame)(void* user, const char* id, double* out);
  int (*svg_guest_image_bind)(void* user, int slot);
  void (*svg_guest_image_finish)(void* user, int slot, int result);
} peach_host_frame_callbacks;

void peach_host_bind_frame(const peach_host_frame_callbacks* callbacks);

#ifdef __cplusplus
}
#endif

#endif
