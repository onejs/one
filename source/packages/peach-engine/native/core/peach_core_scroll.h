#ifndef PEACH_CORE_SCROLL_H_
#define PEACH_CORE_SCROLL_H_
#include "peach_core.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum peach_scroll_command_kind {
  PEACH_SCROLL_COMMAND_TO = 0,
  PEACH_SCROLL_COMMAND_ZOOM_RECT = 1,
  PEACH_SCROLL_COMMAND_FLASH = 2,
} peach_scroll_command_kind;

typedef enum peach_scroll_command_flag {
  PEACH_SCROLL_COMMAND_ANIMATED = 1,
  PEACH_SCROLL_COMMAND_X = 2,
  PEACH_SCROLL_COMMAND_Y = 4,
  PEACH_SCROLL_COMMAND_FIRE = 8,
  PEACH_SCROLL_COMMAND_FORCE = 16,
  PEACH_SCROLL_COMMAND_PRESERVE_END = 32,
  PEACH_SCROLL_COMMAND_TO_END = 64,
  PEACH_SCROLL_COMMAND_STATUS_BAR = 128,
  PEACH_SCROLL_COMMAND_TO_TOP = 256,
  PEACH_SCROLL_COMMAND_LOGICAL_X = 512,
  PEACH_SCROLL_COMMAND_ROUND = 1024,
  PEACH_SCROLL_COMMAND_DEFER_EVENT = 2048,
} peach_scroll_command_flag;

// copied into the scene transaction; commands never enter a node snapshot.
// to uses x and y when their flags are set; zoom uses the whole rectangle.
typedef struct peach_scroll_command {
  peach_scroll_command_kind kind;
  uint32_t flags;
  peach_rect rect;
} peach_scroll_command;

typedef enum peach_scroll_host_kind {
  PEACH_SCROLL_HOST_REACT_NATIVE = 0,
  PEACH_SCROLL_HOST_PLATFORM = 1,
} peach_scroll_host_kind;

// the host supplies offsets for its scroll views through peach_scroll_report.
// platform mounts also own css scrolling.
peach_status peach_scroll_host(peach_core* core, peach_surface surface, peach_scroll_host_kind kind);

// the host's scroll view moved or a drag or momentum began or ended: the core
// writes the node's offset and queues PEACH_EVENT_SCROLL exactly as its own
// gesture does. a move to the current offset queues nothing. velocity in
// points per second.
peach_status peach_scroll_report(peach_core* core, peach_surface surface, peach_node node,
                                 peach_scroll_phase phase, double x, double y,
                                 double velocity_x, double velocity_y, double time_ms,
                                 peach_scroll_source source);

// the surface's hosted scroll containers in tree order: per node its value
// count n, then n kOpScrollNode values
// (layer_tree.h) keyed by the node handle, the parent scroll node's handle or
// -1. answers the doubles all nodes need and writes only when they fit.
size_t peach_scroll_nodes(peach_core* core, peach_surface surface, double* out, size_t capacity);
// the nearest scroll container between node and stop (the root of the content
// node composes in, or 0 for the surface root) whose host scroll view holds it,
// or 0, and how many peach_gpu_mount_path records lie below that container.
peach_status peach_scroll_owner(peach_core* core, peach_node node, peach_node stop, peach_node* scroll,
                                uint32_t* depth);
peach_status peach_txn_scroll_command(peach_txn* txn, peach_node node,
                                       const peach_scroll_command* command);

#ifdef __cplusplus
}
#endif
#endif
