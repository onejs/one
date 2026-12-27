#ifndef PEACH_CORE_LAYOUT_TRANSITION_H_
#define PEACH_CORE_LAYOUT_TRANSITION_H_

#include "peach_core.h"
#include <array>
#include <span>
#include <vector>

// a core LayoutAnimation's geometry: which nodes hold a laid-out frame, the
// frames a root's nodes held before a commit, and the ones the commit moved
// (src/engine/core-layout-transition.ts)
namespace peach_layout_transition {

// the node in `slot` received its first laid-out frame
void framed(int slot);
void retire(int slot);
void reset();
bool hasAny();
void discard(peach_node root);
uintptr_t capture(peach_node root, bool removals);
void retainVisuals(peach_node root, uint32_t count);
uintptr_t plan(peach_node root, bool animateRemovals);
struct Planned {
  int32_t tag;
  peach_node node;
  // 0 entered under a node that held a frame, 1 moved
  int kind;
  std::array<double, 4> from, to;
};
// the captured root's entered and moved nodes after its layout; consumes the capture
std::vector<Planned> planFrames(peach_node root, std::span<const peach_node> created);

}  // namespace peach_layout_transition

#endif
