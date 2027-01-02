#pragma once

#include "../peach_core_layers.h"
#include "../peach_core_leaf.h"
#include "../../native/core/control_placement.h"

#include <algorithm>
#include <array>
#include <optional>
#include <span>
#include <vector>

namespace peach {

inline double clampMeasure(double value, double bound, peach_measure_mode mode) {
  if (mode == PEACH_MEASURE_EXACTLY) return bound;
  return mode == PEACH_MEASURE_AT_MOST ? std::min(value, bound) : value;
}

std::optional<peach_core_scene::ControlPlacement> measureControl(
    peach_core* core, peach_surface surface, peach_node node, peach_node dialog = PEACH_NODE_NONE);

// a box the page draws over a control, in surface coordinates
struct ControlCover {
  peach_rect rect{};
  std::array<double, 4> radii{};
  std::array<float, 4> color{};
  // a see-through fill colors what is under it. any other cover hides it by its alpha
  bool tints = false;

  bool operator==(const ControlCover& other) const {
    return rect.x == other.rect.x && rect.y == other.rect.y && rect.width == other.rect.width &&
        rect.height == other.rect.height && radii == other.radii && color == other.color && tints == other.tints;
  }
};

// for hosts whose native controls sit above the page's canvas. `elsewhere` names subtrees another surface draws.
// a control's border and padding: top, right, bottom, left
std::array<double, 4> controlInsets(peach_core* core, peach_surface surface, peach_node node);

std::vector<ControlCover> controlCovers(peach_core* core, peach_surface surface, peach_node node,
    peach_node dialog, const peach_rect& clip, std::span<const peach_node> elsewhere);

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
