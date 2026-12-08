#ifndef PEACH_CORE_LIST_H_
#define PEACH_CORE_LIST_H_

#include "peach_core.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum peach_list_change {
  PEACH_LIST_PREPEND, PEACH_LIST_APPEND, PEACH_LIST_INSERT,
  PEACH_LIST_MOVE, PEACH_LIST_REMOVE, PEACH_LIST_RESIZE, PEACH_LIST_CHANGES
} peach_list_change;
typedef struct peach_list_driver {
  const double* data;
  uint32_t count;
  uint32_t observe;
} peach_list_driver;
typedef struct peach_list_motion {
  peach_list_driver changes[PEACH_LIST_CHANGES];
} peach_list_motion;

typedef struct peach_list_props {
  uint32_t count;
  double estimate;
  double lead;
  const uint64_t* keys;
  uint32_t follow_end;
  const peach_list_motion* motion;
  double follow_threshold;
} peach_list_props;

peach_status peach_txn_list_set(peach_txn* txn, peach_node list, const peach_list_props* props);
#define PEACH_LIST_UNBOUND 0xffffffffu
#define PEACH_LIST_PINNED 0x80000000u
#define PEACH_LIST_EXITING 0x40000000u
peach_status peach_txn_list_bind(peach_txn* txn, peach_node row, uint32_t index);

typedef struct peach_list_item_record {
  peach_rect frame;
  peach_node row;
  uint32_t measured;
} peach_list_item_record;
peach_status peach_list_item_read(peach_core* core, peach_node list, uint32_t index,
                                  peach_list_item_record* out);
int peach_list_scroll_needs_refill(peach_core* core, peach_node scroll);
int peach_list_scroll_following(peach_core* core, peach_node scroll);
// an end seek: a spring from the scroll's place and `velocity` (points per second) to its
// end, wherever that end is on each frame. inside the display tick the host passes its
// scroll end and the reader's exact place, and shows the place written back:
// 0 no seek, 1 moving, 2 arrived.
void peach_list_scroll_seek(peach_core* core, peach_node scroll, double velocity);
int peach_list_scroll_seek_frame(peach_core* core, peach_node scroll, double end,
                                 double* position);
void peach_list_scroll_seek_stop(peach_core* core, peach_node scroll);
// a reader travelling toward the end (travel > 0) who would rest at `rest`, just short of a
// following list's end, lands on that end
int peach_list_scroll_joins_end(peach_core* core, peach_node scroll, double rest, double travel);

typedef struct peach_list_row_record {
  uint64_t key, epoch;
  uint32_t index, count, pinned;
} peach_list_row_record;
peach_status peach_list_row_read(peach_core* core, peach_node row, peach_list_row_record* out);

typedef struct peach_list_presentation {
  double offset, opacity, clip;
  uint32_t horizontal, clipping;
  double fade;
} peach_list_presentation;
peach_status peach_list_row_presentation(peach_core* core, peach_node row,
                                        peach_list_presentation* out);

typedef struct peach_list_range_event {
  uint32_t first, end, sequence;
  uint32_t visible_first, visible_end;
} peach_list_range_event;
static inline peach_list_range_event peach_event_list_range(const peach_event* event) {
  peach_list_range_event range;
  __builtin_memcpy(&range, &event->data, sizeof range);
  return range;
}

#ifdef __cplusplus
}
#endif

#endif
