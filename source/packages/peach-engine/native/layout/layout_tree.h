#ifndef PEACH_LAYOUT_LAYOUT_TREE_H_
#define PEACH_LAYOUT_LAYOUT_TREE_H_

// the tree driver (layout_tree.cpp) and the root states that decide which of
// its operations a root's layout pass runs (layout_roots.cpp)

#include <array>
#include <functional>
#include <stdint.h>
#include <span>
#include <vector>

#include "../core/peach_core.h"

extern "C" int peach_layout_direction(int current);

namespace peach_layout_driver {
int32_t authoredParent(int32_t slot);

struct NativeLayoutHook {
  // a false result leaves the scene untouched and skips the guest hook.
  using Run = bool (*)(const double* frame, int owner, int key);
  Run run = nullptr;
  int owner = 0;
  int key = 0;
  bool watchSubtree = false;
  bool operator==(const NativeLayoutHook&) const = default;
};
void bindNativeLayoutHook(peach_node node, NativeLayoutHook hook);
void clearNativeLayoutHook(peach_node node, NativeLayoutHook hook, bool invalidate = true);
void retireHook(int slot);
bool hasAnyHook();
void noteHookRestyled(int slot);
bool settleHooks(int root,
#ifndef PEACH_GUEST
                 const std::function<bool(int)>& run,
#endif
                 const std::function<bool(int)>& sync,
                 const std::function<double()>& liveChanges, const std::function<bool()>& anyLive);
void directionChanged(int slot);
void restTextInput(int slot);


struct SlotFacts {
  double frame[4]{};
  double absolute[2]{};
  int parentScroll = -1;
  double scrollExtent[2]{};
  int textChild = -1;
  double textFrame[4]{};
};
bool readSlotFacts(int slot, SlotFacts& out);
std::span<const double> reanimatedGeometry(peach_node node);
bool authoredRightToLeft(int slot, bool rootRtl);
bool takesAnimatedStyle(int slot, int measureFacts, bool minHeight);
struct VerificationDifference {
  int32_t slot;
  std::array<double, 4> full;
};
struct Verification {
  int compared = 0;
  std::vector<VerificationDifference> differences;
};
Verification verify(int32_t root, double scale, double width, double height);

// `scale` is the device pixel grid new nodes round to. a sync or collect
// returns the dirty slots it processed, which the pass clears once it settles
void build(int32_t root, double scale);
void free(int32_t slot);
void retire(int32_t slot);
bool hasAny();
void invalidateSlotMeasure(int32_t slot);
std::vector<int32_t> sync(int32_t root, bool rebuildLeaves, double scale);
std::vector<int32_t> collect(int32_t root);

}  // namespace peach_layout_driver

namespace peach_layout_roots {

void retireMeasuresAt(int32_t slot);
void retireAt(int32_t slot);
bool hasAny();
// whether a root lays out from this slot in a tree of its own, not a borrowed one
bool laysOut(int32_t slot);

// the root state of a held node the tree driver frees, which loses its tree
void resetAt(int32_t slot);
// a borrowed root about to rebuild hands its owner's tree back first
void disownAt(int32_t slot);
// runs native yoga relayout for tracked roots left dirty by native controllers
bool relayoutDirtyRoots();

}  // namespace peach_layout_roots

#endif
