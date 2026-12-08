#ifndef PEACH_CORE_VECTOR_H_
#define PEACH_CORE_VECTOR_H_
#include "peach_core.h"
#ifdef __cplusplus
extern "C" {
#endif

// little endian float64 record, independent of pointer size. the first eight
// words are version(1), viewBox x/y/width/height, align(0=none,1..9), slice, 0.
// css source version 2 appends the viewport size and authored node records.
// zero viewBox width and height use the node's viewport. commands are opcode,
// argument count, arguments. paths remain current across fill and stroke.
typedef enum peach_vector_op {
  PEACH_VECTOR_SAVE = 1,     // opacity, affine a/b/c/d/e/f, optional filter byte count and packed UTF-8
  PEACH_VECTOR_RESTORE = 2,
  PEACH_VECTOR_BEGIN = 3,
  PEACH_VECTOR_MOVE = 4,     // x, y
  PEACH_VECTOR_LINE = 5,     // x, y
  PEACH_VECTOR_CUBIC = 6,    // x1, y1, x2, y2, x, y
  PEACH_VECTOR_QUAD = 7,     // x1, y1, x, y
  PEACH_VECTOR_CLOSE = 8,
  PEACH_VECTOR_SOLID = 9,    // r, g, b, a in [0,1]
  // units(0=bbox,1=user), x1/y1/x2/y2, affine(6), stop count,
  // then offset/r/g/b/a per stop
  PEACH_VECTOR_LINEAR = 10,
  PEACH_VECTOR_FILL = 11,    // evenodd(0|1), opacity
  // width, cap(0..2), join(0..2), miter, opacity, dash offset, dashes...
  PEACH_VECTOR_STROKE = 12,
  // x/y/width/height, align, slice, byte count, four little-endian bytes per word
  PEACH_VECTOR_IMAGE = 13,
  // alpha, extent units, mask content units, x/y/width/height,
  // target word count, target commands, affine(6) for transformed object
  // content units(2), then mask commands
  PEACH_VECTOR_MASK = 14,
  // x/y/width/height, source byte count, uniform count, packed source,
  // then packed name byte count, value count, packed name and values per uniform
  PEACH_VECTOR_SHADER = 15,
  // units(0=bbox,1=user), fx/fy/cx/cy/fr/r, affine(6), stop count, then offset/r/g/b/a
  PEACH_VECTOR_RADIAL = 16,
} peach_vector_op;

peach_status peach_txn_set_vector(peach_txn* txn, peach_node node, const uint8_t* bytes, size_t length);
// borrowed until the next commit. zero length clears content.
peach_status peach_vector_read(peach_core* core, peach_node node, const uint8_t** bytes, size_t* length, uint64_t* revision);
#ifdef __cplusplus
}
#endif
#endif
