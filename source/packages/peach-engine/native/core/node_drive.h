#ifndef PEACH_CORE_NODE_DRIVE_H_
#define PEACH_CORE_NODE_DRIVE_H_
#include "peach_core.h"
#include "scene_snapshot.h"
#include <functional>
#include <vector>
namespace peach_node_drive {
enum InputEffects : uint32_t {
  kDependency = 1,
  kBoundaryPaint = 2,
  kBoundaryLayout = 4,
  kBoundaryDerived = 8,
};

struct Input {
  uint32_t identity;
  int resource;
  uint32_t effects;
};

void begin(peach_node node);
void queue(peach_node node);
bool queued(peach_node node);
void connect(peach_node node,std::vector<Input> incoming);
void flush();
void publish(peach_node node);
void republish();
void disconnect(peach_node node);
const std::vector<int32_t>& effectTags(uint32_t identity, unsigned mask);
bool sharesConsumers(uint32_t first, uint32_t second);
bool dispatchEffects(uint32_t identity, const std::function<bool(peach_node, unsigned)>& emit);
void snapshot(peach_core_scene::SnapshotWriter& out);
void restore(peach_core_scene::SnapshotReader& in);
void reset();
}
#endif
