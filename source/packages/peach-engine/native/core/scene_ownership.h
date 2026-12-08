#ifndef PEACH_CORE_SCENE_OWNERSHIP_H_
#define PEACH_CORE_SCENE_OWNERSHIP_H_
#include "scene_snapshot.h"
#include <cstdint>
#include <vector>
namespace peach_scene_ownership {
void snapshot(peach_core_scene::SnapshotWriter& out);
void restore(peach_core_scene::SnapshotReader& in);
void reset();
int classicLayoutActive(int slot);
bool sharedTransitionBoundary(int slot);
// the portal views `host` draws after its children, in paint order
void setPortals(int host, const std::vector<int32_t>& portals);
}
#endif
