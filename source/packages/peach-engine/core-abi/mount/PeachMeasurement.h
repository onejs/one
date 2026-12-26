#pragma once

#include "../peach_core_layers.h"
#include "../../native/core/control_placement.h"

namespace peach {

std::optional<peach_core_scene::ControlPlacement> measureControl(
    peach_core* core, peach_surface surface, peach_node node, peach_node dialog = PEACH_NODE_NONE);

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
