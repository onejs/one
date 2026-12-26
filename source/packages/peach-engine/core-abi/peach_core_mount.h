#ifndef PEACH_CORE_MOUNT_H_
#define PEACH_CORE_MOUNT_H_

#include "../native/core/peach_core.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
  PEACH_MOUNT_HIT_SELF = 1,
  PEACH_MOUNT_HIT_CHILDREN = 2,
  PEACH_MOUNT_HIT_CSS_POINTER_NONE = 4,
};

typedef enum peach_mount_interface_style {
  PEACH_MOUNT_INTERFACE_UNSPECIFIED,
  PEACH_MOUNT_INTERFACE_LIGHT,
  PEACH_MOUNT_INTERFACE_DARK,
} peach_mount_interface_style;

typedef struct peach_mount_node {
  peach_node node, parent;
  peach_node_kind kind;
  peach_rect frame;
  double opacity;
  double background[4];
  double corner_radii[4];
  double color[4];
  double font_size;
  double font_weight;
  double scroll_x, scroll_y;
  double scroll_shift, scroll_anchor_threshold;
  uint32_t clips;
  // PEACH_MOUNT_HIT bits: what the node's pointerEvents and display let a pointer
  // reach, as the core's own hit test reads them. each node's own, not inherited
  uint32_t hit;
  peach_mount_interface_style interface_style;
  const char* text;
  size_t text_len;
  // row-major local transform in layout units, or null for identity.
  const double* transform;
  uint64_t background_revision;
} peach_mount_node;

// visits the committed tree parents first, siblings back to front. frames are in
// parent coordinates; records and text live only for the callback. mutate the
// core only after the visit returns. omitted nodes must detach from the host.
typedef void (*peach_mount_visit)(void* user, const peach_mount_node* node);
// batches transactions on one surface. begin and end outside a transaction.
// batches cannot nest. end schedules layout for the next frame or geometry read.
peach_status peach_mount_layout_batch_begin(peach_core* core, peach_surface surface);
peach_status peach_mount_layout_batch_end(peach_core* core, peach_surface surface);
peach_status peach_mount_frame(peach_core* core, peach_surface surface, double time_ms);
// the next input, animation or pending list fill frame; NaN while idle.
// time is milliseconds.
peach_status peach_mount_next_frame(peach_core* core, peach_surface surface, double time_ms, double* out);
peach_status peach_mount_read(peach_core* core, peach_surface surface,
                              peach_mount_visit visit, void* user);
peach_status peach_mount_measure_layout(peach_core* core, peach_node node, peach_node ancestor, peach_rect* out);
// selection if hit, otherwise its word unless selected_only. returns the required UTF-8 byte count.
size_t peach_mount_text_lookup(peach_core*, peach_surface, double x, double y, int selected_only,
    peach_rect* box, char* out, size_t capacity);
peach_node peach_mount_hit_test(peach_core* core, peach_surface surface, double surface_x, double surface_y);
// css app-region at a point: the nearest node on the hit path that sets drag or
// no-drag decides, as in chromium; 0 none, 1 drag, 2 no-drag
uint32_t peach_mount_app_region_at(peach_core* core, peach_surface surface, double surface_x, double surface_y);
peach_node peach_mount_scroll_at(peach_core* core, peach_surface surface, double surface_x, double surface_y,
    uint32_t horizontal, double* offset, double* viewport, double* extent);
// the vertical scroll claimed by the active drag, with its offset and range relative to its leading edge
peach_node peach_mount_tracked_vertical_scroll(peach_core* core, peach_surface surface, double* offset, double* range);
peach_node peach_mount_hit_test_in_root(peach_core* core, peach_surface surface, peach_node root, double surface_x, double surface_y);
void peach_mount_context_menu(peach_core* core, peach_surface surface, peach_node root,
    double x, double y, double time_ms);
// computed css cursor keyword for the owning pointer target of `target`; returns required byte count
size_t peach_mount_cursor(peach_core* core, peach_surface surface, peach_node target,
    char* out, size_t cap);
int peach_mount_hit_slop_contains(peach_core* core, peach_node node, double local_x, double local_y);
// whether a gesture-handler blocker holds the touch away from a node's native view gesture
int peach_mount_native_gesture_blocked(peach_core* core, peach_node node);
// the host supplies view touches separately from recognizer samples and may
// supply the resolved hit and scroll content-touch policy for each changed pointer on down.
peach_status peach_mount_input_pointers(peach_core* core, peach_surface surface, peach_pointer_phase phase,
    const peach_pointer_point* points, size_t count, double time_ms, const peach_node* hits,
    const uint8_t* delays_content_touches);
peach_status peach_mount_input_pointers_in_root(peach_core* core, peach_surface surface, peach_node root,
    peach_pointer_phase phase, const peach_pointer_point* points, size_t count, double time_ms);
peach_status peach_mount_input_view_touches(peach_core* core, peach_surface surface, peach_touch_phase phase,
    const peach_pointer_point* points, size_t count, double time_ms, uint32_t* began_content_gesture);
void peach_mount_input_highlight(peach_core* core, peach_surface surface, uint32_t pointer, int highlighted);
// clockwise from top: positive values floor content padding; negative values
// subtract the safe area already included in the host's scroll inset.
void peach_mount_scroll_content_padding(peach_core* core, peach_node scroll, const float edges[4]);
peach_status peach_mount_scroll_anchor(peach_core* core, peach_node scroll,
                                      peach_node content, uint32_t min_index, double autoscroll_to_top_threshold);

typedef struct peach_virtual_view_record {
  uint32_t mode;
  peach_rect target, threshold;
} peach_virtual_view_record;
// react native modes: visible=0, prerender=1, hidden=2. rectangles are in the
// nearest scroll ancestor's content coordinates; prerender extends five viewports.
peach_status peach_mount_virtual_view(peach_core* core, peach_node node, peach_virtual_view_record* out);

#ifdef __cplusplus
}
#endif
#endif
