#ifndef PEACH_CORE_PAINT_H_
#define PEACH_CORE_PAINT_H_

#include "peach_core.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct peach_polyline_point { double x, y; } peach_polyline_point;
typedef struct peach_polyline {
  double color[4];
  double width;
  uint32_t cap;
  uint32_t join;
  double miter_limit;
  double trim_start, trim_end;
  const peach_polyline_point* points;
  size_t count;
} peach_polyline;

peach_status peach_txn_set_polyline(peach_txn* txn, peach_node node, const peach_polyline* line);
// points borrow the committed record until the next commit; count zero means none.
peach_status peach_polyline_read(peach_core* core, peach_node node, peach_polyline* out);

#ifdef __cplusplus
}
#endif
#endif
