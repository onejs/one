#ifndef PEACH_CORE_LIGHT_H_
#define PEACH_CORE_LIGHT_H_

#include "../../native/core/peach_core.h"

#ifdef __cplusplus
extern "C" {
#endif

// the light-v1 extension: the light web's tier 2 (specs/peach/light-web.md).
// the core links without Skia; each frame it publishes a display list the
// browser composes, drawing text itself.
#define PEACH_LIGHT_FILL 1u
#define PEACH_LIGHT_TEXT 2u
// clip the items until the matching unclip to the rect
#define PEACH_LIGHT_CLIP 3u
#define PEACH_LIGHT_UNCLIP 4u
// a loaded image (resource) drawn at the rect inside a clip to its node's box,
// its pixels times color: white at the image's opacity
#define PEACH_LIGHT_IMAGE 5u
// the core dropped the resource; first in the list, with no rect
#define PEACH_LIGHT_DROP 6u
// a tinted image (react native tintColor), as an image item: color, the tint
// at the image's opacity, wherever the image is opaque
#define PEACH_LIGHT_TINT 7u
#define PEACH_LIGHT_POLYLINE 8u
#define PEACH_LIGHT_VECTOR 9u

typedef struct peach_light_item {
  uint32_t op;
  peach_resource resource;
  peach_node node;
  // surface points, after scroll offsets and translation
  double x, y, width, height;
  // normalized rgba
  double color[4];
  double font_size;
  // a repeating image: how many of its tiles span the rect from its origin, or
  // 0 when it does not repeat
  double repeat_x, repeat_y;
} peach_light_item;

// the display list of the surface's last frame, valid until the next frame
peach_status peach_light_display(peach_core* core, peach_surface surface,
    const peach_light_item** items, size_t* count);
// a text node's utf-8, valid until the next commit
peach_status peach_light_text(peach_core* core, peach_node node, const char** utf8, size_t* len);

#ifdef __cplusplus
}
#endif

#endif
