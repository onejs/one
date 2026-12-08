#ifndef PEACH_CORE_IMAGE_H_
#define PEACH_CORE_IMAGE_H_

// images a host decodes and draws itself. the core still owns each
// resource's users, load events and an image node's placement; a device host
// decodes with the platform at the size it draws and only reports the size.
#include "peach_core.h"

#ifdef __cplusplus
extern "C" {
#endif

// answers load_resource for a host that decodes the resource itself: its
// intrinsic size in pixels as displayed, or 0 by 0 when it failed. scale is
// the source density, or 0 when it is unknown.
peach_status peach_core_resource_size(peach_core* core, peach_resource resource, uint32_t width,
                                      uint32_t height, double scale);

// supplies tightly packed, unpremultiplied rgba8 pixels. more frames can
// replace a loaded raster's pixels without firing another load event.
peach_status peach_core_resource_decoded(peach_core* core, peach_resource resource, uint32_t width,
                                        uint32_t height, const uint8_t* rgba, size_t len);

// releases pending host work when the last client and node release a resource
typedef void (*peach_resource_cancel_fn)(void* user, peach_resource resource);
void peach_core_resource_canceller(peach_core* core, peach_resource_cancel_fn cancel, void* user);

// a committed image node's draw: its resource and url, the image's pixel
// size, where the image lands relative to the node's box (the tile at the box
// origin when it repeats), and its SrcIn tint (tint[3] < 0 for none)
typedef struct peach_image_draw {
  peach_resource resource;
  const char* url;
  size_t url_len;
  double image_width, image_height;
  peach_rect place;
  uint32_t repeat;
  float tint[4];
  double image_scale;
} peach_image_draw;

// PEACH_E_STATE while the node shows no loaded image or has an empty box.
// the url lives until the next commit.
peach_status peach_image_read(peach_core* core, peach_node node, peach_image_draw* out);

#ifdef __cplusplus
}
#endif
#endif
