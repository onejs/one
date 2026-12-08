#ifndef PEACH_CLOSURE_H_
#define PEACH_CLOSURE_H_

#include "peach_core.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PEACH_CLOSURE_FRAME 1u
// touch phases arrive as PEACH_EVENT_TOUCH under the recognizers on their path
#define PEACH_CLOSURE_TOUCH 2u
#define PEACH_CLOSURE_SCROLL 4u
// with TOUCH: a move inside the platform touch slop arrives as
// PEACH_TOUCH_MOVED_IN_SLOP
#define PEACH_CLOSURE_TOUCH_SLOP 8u
// wheel input over the node's subtree arrives as PEACH_EVENT_WHEEL at the
// nearest such node
#define PEACH_CLOSURE_WHEEL 16u
// with WHEEL: the scroll waits for peach_input_wheel_resolve, as a browser
// waits on a wheel listener that is not passive
#define PEACH_CLOSURE_WHEEL_BLOCKING 32u
#define PEACH_CLOSURE_RESIZE 64u

// field ids and schema fingerprint are generated from one-runtime/src/core/style/style_schema.json.
// unit 1 is a point length, unit 0 a number, enum ordinal or rgba channels.
typedef struct peach_closure_style_entry {
  uint32_t field;
  uint32_t unit;
  double value[4];
} peach_closure_style_entry;

peach_status peach_txn_replace_style(peach_txn*, peach_node, const uint8_t*, size_t);

typedef enum peach_transform_unit {
  PEACH_TRANSFORM_MATRIX_0 = 32,
  PEACH_TRANSFORM_MATRIX_1 = 33,
  PEACH_TRANSFORM_MATRIX_2 = 34,
  PEACH_TRANSFORM_MATRIX_3 = 35,
  PEACH_TRANSFORM_TRANSLATE_X = 40,
  PEACH_TRANSFORM_TRANSLATE_Y = 41,
  PEACH_TRANSFORM_TRANSLATE_Z = 42,
  PEACH_TRANSFORM_SCALE_X = 43,
  PEACH_TRANSFORM_SCALE_Y = 44,
  PEACH_TRANSFORM_SCALE_Z = 45,
  PEACH_TRANSFORM_ROTATE_X = 46,
  PEACH_TRANSFORM_ROTATE_Y = 47,
  PEACH_TRANSFORM_ROTATE_Z = 48,
  PEACH_TRANSFORM_PERSPECTIVE = 49,
  PEACH_TRANSFORM_SKEW_X = 50,
  PEACH_TRANSFORM_SKEW_Y = 51,
  PEACH_TRANSFORM_TRANSLATE_X_PERCENT = 52,
  PEACH_TRANSFORM_TRANSLATE_Y_PERCENT = 53,
} peach_transform_unit;

// a kernel (native/animation/kernel.h): instructions in dependency order, each reading only
// earlier ones, and the constant pool their tables read. input slot 0 is the frame time in ms.
typedef struct peach_kernel_instruction {
  int32_t op, a, b, c;
  double imm;
} peach_kernel_instruction;
typedef struct peach_kernel {
  const peach_kernel_instruction* code;
  size_t count;
  const double* pool;
  size_t pool_count;
} peach_kernel;

typedef enum peach_motion_property {
  PEACH_MOTION_TRANSLATE_X = 1,
  PEACH_MOTION_TRANSLATE_Y = 2,
  PEACH_MOTION_TRANSLATE_Z = 3,
  PEACH_MOTION_SCALE_X = 4,
  PEACH_MOTION_SCALE_Y = 5,
  PEACH_MOTION_SCALE_Z = 6,
  PEACH_MOTION_ROTATE_X = 7,
  PEACH_MOTION_ROTATE_Y = 8,
  PEACH_MOTION_ROTATE_Z = 9,
  PEACH_MOTION_OPACITY = 10,
  PEACH_MOTION_BACKGROUND_COLOR = 11,
  PEACH_MOTION_BORDER_COLOR = 12,
  PEACH_MOTION_SHADOW_COLOR = 13,
  PEACH_MOTION_LAYOUT_X = 14,
  PEACH_MOTION_LAYOUT_Y = 15,
  PEACH_MOTION_LAYOUT_WIDTH = 16,
  PEACH_MOTION_LAYOUT_HEIGHT = 17,
} peach_motion_property;

typedef int (*peach_property_motion_presenter)(void* user, peach_node node,
    peach_motion_property property, const peach_kernel* kernel, const uint32_t* outputs,
    uint32_t count);
peach_status peach_closure_property_motion_presenter(peach_core* core,
    peach_property_motion_presenter presenter, void* user);
// scalar transforms use radians for rotation; colors use four normalized rgba outputs.
peach_status peach_closure_property_motion(peach_core* core, peach_node node,
    peach_motion_property property, const peach_kernel* kernel, const uint32_t* outputs,
    uint32_t count);
peach_status peach_closure_cancel_motion(peach_core* core, peach_node node,
    peach_motion_property property);
// the node's transform-origin in its own coordinates, the point a layer animation scales and
// rotates about; writes x and y.
peach_status peach_closure_transform_origin(peach_core* core, peach_node node, double* origin);

// adds a face under the family atom (peach_core_atom), as a css @font-face rule
// names it; atom 0 takes the family its name table carries. React Native text
// selects faces as UIKit does, a css family list by family, weight and slant
peach_status peach_closure_font(peach_core* core, uint32_t family, const uint8_t* bytes, size_t len);
double peach_closure_zero_advance(peach_core* core, const char* family, size_t length,
    double size, int weight, int italic);
// drives the node's translateY from the kernel's output instruction each frame
peach_status peach_closure_motion(peach_core* core, peach_node node, const peach_kernel* kernel,
    uint32_t output);
// input slot 0 is the scroll node's current offset in points, x if horizontal,
// otherwise y. the same kernel runs after both core and platform scrolling.
peach_status peach_closure_scroll_motion(peach_core* core, peach_node node, peach_node scroll,
    uint32_t horizontal, const peach_kernel* kernel, uint32_t output);
// a platform may present time kernels itself. return nonzero only when it does;
// a null kernel cancels a previously accepted presentation. kernel data is borrowed
// until return. scroll kernels never leave the core.
typedef int (*peach_motion_presenter)(void* user, peach_node node, const peach_kernel* kernel, uint32_t output);
peach_status peach_closure_motion_presenter(peach_core* core, peach_motion_presenter presenter, void* user);
peach_status peach_closure_pixels(peach_core* core, peach_surface surface,
    const uint8_t** bytes, size_t* len);

#ifdef __cplusplus
}
#endif
#endif
