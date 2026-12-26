#pragma once

#include "peach_core.h"
#include <optional>

namespace peach_core_scene {

// both rectangles are in surface coordinates. clipping must not reflow the control.
struct ControlPlacement {
  peach_rect frame{}, clip{};
  double opacity = 0;

  bool operator==(const ControlPlacement& other) const {
    const auto same = [](const peach_rect& a, const peach_rect& b) {
      return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
    };
    return opacity == other.opacity && same(frame, other.frame) && same(clip, other.clip);
  }
};

// a detached control has no placement. a live control can be hidden and retain its state.
std::optional<ControlPlacement> controlPlacement(peach_node node, peach_node anchor,
                                                 peach_node dialog = PEACH_NODE_NONE);

}  // namespace peach_core_scene
