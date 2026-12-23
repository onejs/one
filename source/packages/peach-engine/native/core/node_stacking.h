#ifndef PEACH_CORE_NODE_STACKING_H_
#define PEACH_CORE_NODE_STACKING_H_
#include "peach_core.h"
#include "scene_snapshot.h"
#include <vector>
namespace peach_node_stacking {
std::vector<peach_node> mounted(peach_node node);
bool formsView(peach_node node);
bool paintsOnly(peach_node node);
int hostSlot(int slot);
void unlink(peach_node node);
void publish(peach_node node);
void publishPending();
void command(peach_node node,int operation,int argument,double value);
const std::vector<int32_t>& query(peach_node node, int kind);
void origin(peach_node node,peach_node host,double x,double y);
void erase(peach_node node);
void snapshot(peach_core_scene::SnapshotWriter& out);
void restore(peach_core_scene::SnapshotReader& in);
void reset();
}
#endif
