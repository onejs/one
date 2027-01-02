#ifndef PEACH_CORE_INSPECT_VISIBILITY_HOST_H_
#define PEACH_CORE_INSPECT_VISIBILITY_HOST_H_

#include "peach_core.h"
#include "value_codec.h"

namespace peach_inspect_host {

peach::value::Value inspectVisibilityOp(peach_node handle, const peach::value::Value& args);
peach::value::Value debugSnapshotOp(const peach::value::Value& args, int scope);
peach::value::Value accessibilityFormatOp(const peach::value::Value& args);
bool keepOnScreen(peach::value::Value& node, double width, double height);
peach::value::Value accessibilityWebViewsOp(const peach::value::Value& args);
peach::value::Value inspectInfoOp(peach_node handle, const peach::value::Value& args);
peach::value::Value inspectNavOp(peach_node handle, const peach::value::Value& args);
peach::value::Value inspectSourceChainOp(const peach::value::Value& args);
peach::value::Value imageAuditOp(const peach::value::Value& args);
peach::value::Value fiberDebugOp(const peach::value::Value& args);
peach::value::Value inspectReactOp(const peach::value::Value& args);
peach::value::Value inspectOutlineOp(peach_node handle, const peach::value::Value& args);
bool inspectOutlineEligible(peach_node node, double rootArea, double geometryRevision,
                            bool semantic, bool forPoint, bool android);

// Native window-reachability queries for scene nodes and reveal-on-load images.
bool nodeReachesWindow(peach_node handle);
bool imageNodeReachesWindow(int slot);
// how many window heights or widths the node lies outside its window, nan when it is in none.
double windowsAway(int slot);
bool imageNodeVisibleReveal(int slot);
void invalidateWindowReachability();
uint64_t windowReachabilityEpoch();

}  // namespace peach_inspect_host

#endif
