#pragma once

#include "../peach_core_layers.h"

namespace peach {

inline bool measureLayer(peach_core* core, peach_node target, peach_rect& frame, double& pageX, double& pageY) {
  peach_mount_node item{};
  if (peach_layers_node(core, peach_layers_id(target), &item) != PEACH_OK || item.node != target)
    return false;
  frame = item.frame;
  pageX = frame.x;
  pageY = frame.y;
  while (item.parent) {
    const auto parent = item.parent;
    if (peach_layers_node(core, peach_layers_id(parent), &item) != PEACH_OK || item.node != parent)
      return false;
    pageX += item.frame.x - item.scroll_x;
    pageY += item.frame.y - item.scroll_y;
  }
  return true;
}

}  // namespace peach
