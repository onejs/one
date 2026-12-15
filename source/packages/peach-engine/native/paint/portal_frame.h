#ifndef PEACH_PAINT_PORTAL_FRAME_H_
#define PEACH_PAINT_PORTAL_FRAME_H_

#include <cstdint>
#include <vector>

namespace peach_portals {

enum class BoundaryEdit { probe, client, imported };

enum PortalPlanHeader {
    kPlanRevision,
    kPlanPortalCount,
    kPlanAppCount,
    kPlanTop,
    kPlanWindowCount,
    kPlanHostCount,
    kPlanHeaderSize,
};

struct FramePlan {
    std::vector<int32_t> app;
    struct Window {
        int target;
        std::vector<int32_t> portals;
    };
    std::vector<Window> windows;
    int top = 1;
    bool overApp = false;
};

const FramePlan& framePlan(int slot);
const FramePlan& prepareFramePlan(int slot, double tree, double layout, double result);
// a portal view the system draws over the whole app, placed in window coordinates
bool overAppPortal(int slot);
bool frameNeedsClient(int slot);
const std::vector<int32_t>* currentHostedPortals(int slot);
bool hasHostedPaint(int slot);
std::vector<int> subtreePortals(int slot);
int plannedHost(int slot);
bool paintsAbove(int root, int first, int second);
// the roots whose plan changed since the last call: what each shows changed
std::vector<int> takeChangedRoots();

} // namespace peach_portals

#endif
