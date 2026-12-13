#ifndef PEACH_CORE_VALUE_H_
#define PEACH_CORE_VALUE_H_
#include "peach_core_closure.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef uint64_t peach_value;
#define PEACH_VALUE_NONE UINT64_C(0)
typedef enum peach_value_kind {
  PEACH_VALUE_NUMBER = 0,
  PEACH_VALUE_TEXT = 1,
  PEACH_VALUE_STYLE = 2,
  PEACH_VALUE_OPAQUE = 3,
} peach_value_kind;
typedef struct peach_value_data {
  peach_value_kind kind;
  double number[4];
  const uint8_t* bytes;
  size_t length;
} peach_value_data;
typedef enum peach_platform_value {
  PEACH_VALUE_SAFE_TOP = 0, PEACH_VALUE_SAFE_RIGHT, PEACH_VALUE_SAFE_BOTTOM,
  PEACH_VALUE_SAFE_LEFT, PEACH_VALUE_WIDTH, PEACH_VALUE_HEIGHT,
  PEACH_VALUE_SCALE, PEACH_VALUE_DARK,
  PEACH_VALUE_KEYBOARD_X, PEACH_VALUE_KEYBOARD_Y, PEACH_VALUE_KEYBOARD_WIDTH,
  PEACH_VALUE_KEYBOARD_HEIGHT, PEACH_VALUE_KEYBOARD_PROGRESS, PEACH_VALUE_KEYBOARD_VISIBLE,
} peach_platform_value;

peach_status peach_value_create(peach_core* core, const peach_value_data* initial, peach_value* out);
peach_status peach_value_set(peach_core* core, peach_value value, const peach_value_data* data);
// returned bytes are borrowed until the next mutation of this value.
peach_status peach_value_get(peach_core* core, peach_value value, peach_value_data* out);
peach_status peach_value_release(peach_core* core, peach_value value);
peach_status peach_value_inputs(peach_core* core, peach_value value, const peach_value* inputs, size_t count);
peach_status peach_value_bind_text(peach_core* core, peach_node node, peach_value value);
// a style value holds the complete record for one field, including ordered transform entries.
// number and text values use the binding's field and unit instead.
peach_status peach_value_bind_style(peach_core* core, peach_node node, uint32_t field, uint32_t unit, peach_value value);
// field zero names text; unbinding retains the property's last presented value.
peach_status peach_value_unbind(peach_core* core, peach_node node, uint32_t field);
// publishes pending writes, committing bound properties together or joining the open transaction.
peach_status peach_value_flush(peach_core* core);
// nested batches defer publication until the outermost batch ends.
peach_status peach_value_batch_begin(peach_core* core);
peach_status peach_value_batch_end(peach_core* core);
// records: id u64, kind u32, byte length u32, four f64s, bytes padded to eight.
peach_status peach_value_write(peach_core* core, const uint8_t* bytes, size_t length);
peach_status peach_value_platform(peach_core* core, peach_platform_value field, peach_value* out);
// tracks whether a host subscriber wants wakeups when this value changes natively.
peach_status peach_value_observe(peach_core* core, peach_value value, uint32_t observed);
// the named numeric slots receive active gesture samples. state also receives
// transitions. zero leaves a channel unbound.
typedef struct peach_gesture_values {
  peach_value translation_x, translation_y, velocity_x, velocity_y;
  peach_value scale, rotation, focal_x, focal_y, state;
  // below/above these boundaries publishes a change only when its zone changes.
  // a NaN boundary is disabled.
  double change_x[2], change_y[2];
} peach_gesture_values;
peach_status peach_value_bind_gesture(peach_core* core, uint64_t recognizer,
    const peach_gesture_values* values, uint32_t updates);
// binds a numeric value to a scroll container's offset (horizontal: 0 for y, 1 for x).
// pass PEACH_NODE_NONE to unbind, keeping the value's current sample.
peach_status peach_value_bind_scroll(peach_core* core, peach_value value, peach_node scroll, uint32_t horizontal);
// kernel input zero is time; subsequent inputs read the named numeric values.
peach_status peach_value_kernel(peach_core* core, const peach_kernel* kernel, uint32_t output,
    const peach_value* inputs, size_t count, peach_value* out);
// replaces a numeric source without changing its bindings; null freezes its live sample.
// clock identifies the caller's time origin; the kernel is rebased to host time.
peach_status peach_value_source(peach_core* core, peach_value value, const peach_kernel* kernel,
    const uint32_t* outputs, uint32_t output_count, const peach_value* inputs, size_t input_count, double clock);
// wire header: clock f64, code/pool/output/input counts u32, four outputs u32,
// then code entries (four i32 and f64), pool f64s and input u64s. empty freezes.
peach_status peach_value_source_record(peach_core* core, peach_value value, const uint8_t* bytes, size_t length);
peach_status peach_value_bind_motion(peach_core* core, peach_node node, peach_motion_property property, peach_value value);
#ifdef __cplusplus
}
#endif
#endif
