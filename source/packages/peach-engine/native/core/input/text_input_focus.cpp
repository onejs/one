#include "text_input_runtime.h"
#include "../../paint/walk_order.h"
#include "../../scene_table.h"
#include <unordered_set>
#include <vector>

namespace {
bool parked(const peach_core_scene::NodeRecord& record, peach_node node) {
  using namespace peach_core_scene;
  if (static_cast<uint32_t>(record.values[kInteractionFacts]) & kInputParked) return true;
  // a native container keeps its inactive screens mounted in React without a window;
  // a child placed remotely in the UI worker is live in that worker's window.
  return (record.flags & kFabricDrawnByParent) &&
      !record.fabricPlacedRemotely &&
      peach_paint::nativePlacementParent(sceneSlots().resolve(node)) < 0;
}

struct Traversal {
  int current = -1;
  std::vector<peach_node> fields;
};

Traversal traverse(peach_node root, peach_node current, bool toolbar) {
  using namespace peach_core_scene;
  auto& table = peach_core_scene::sceneSlots();
  Traversal result;
  if (!table.record(current)) return result;
  std::unordered_set<peach_node> paths;
  for (size_t slot = 0; slot < table.capacity(); ++slot) {
    if (table.slot(slot).state != State::live) continue;
    peach_node node = table.handle(slot);
    if (!(static_cast<uint32_t>(table.record(node)->values[kInteractionFacts]) & kInputMounted))
      continue;
    for (; node && paths.insert(node).second; node = table.record(node)->parent) {}
  }
  peach_node group = PEACH_NODE_NONE;
  if (toolbar) {
    for (peach_node node = table.record(current)->parent; node;
         node = table.record(node)->parent) {
      if (static_cast<uint32_t>(table.record(node)->values[kInteractionFacts]) & kInputToolbarGroup) {
        group = node;
        break;
      }
    }
  }
  if (peach_text_input::inputParked(group ? group : root)) return result;
  std::vector<peach_node> pending;
  if (group) {
    const auto& children = table.record(group)->children;
    pending.assign(children.rbegin(), children.rend());
  } else if (root) {
    pending.push_back(root);
  }
  while (!pending.empty()) {
    const peach_node node = pending.back();
    pending.pop_back();
    const auto& record = *table.record(node);
    if (record.flags & kFragmentRecord) continue;
    const auto facts = static_cast<uint32_t>(record.values[kInteractionFacts]);
    if (parked(record, node) || (toolbar && (facts & kInputToolbarGroup))) continue;
    const int slot = table.resolve(node);
    if ((facts & kInputText) && !(facts & kInputEditableFalse) &&
        !record.hidden() && slot >= 0) {
      const auto* geometry = table.doubles(slot);
      if (geometry[peach_scene::kWidth] > 0 && geometry[peach_scene::kHeight] > 0) {
        if (node == current) result.current = result.fields.size();
        result.fields.push_back(node);
      }
    }
    for (auto child = record.children.rbegin(); child != record.children.rend(); ++child)
      if (paths.count(*child)) pending.push_back(*child);
  }
  return result;
}
}

bool peach_text_input::inputParked(peach_node node) {
  auto& table = peach_core_scene::sceneSlots();
  while (const auto* record = table.record(node)) {
    if (parked(*record, node)) return true;
    // a remotely placed child lives inside a verified UIKit host on the display
    // worker, so its authored React parent chain is not its live window chain.
    if (record->fabricPlacedRemotely) return false;
    const int placed = peach_paint::nativePlacementParent(table.resolve(node));
    node = placed >= 0 ? table.handle(placed) : record->parent;
  }
  return false;
}

peach_node peach_text_input::adjacentInput(peach_node root, peach_node current, int direction,
                                          bool toolbar) {
  const auto result = traverse(root, current, toolbar);
  const int index = result.current + direction;
  return result.current >= 0 && index >= 0 && size_t(index) < result.fields.size()
      ? result.fields[index] : PEACH_NODE_NONE;
}

extern "C" const int32_t* peach_text_input_focus(
    peach_node root, peach_node current, int toolbar) {
  auto& table = peach_core_scene::sceneSlots();
  const auto traversal = traverse(root, current, toolbar);
  static std::vector<int32_t> result;
  result.assign({traversal.current, int(traversal.fields.size())});
  for (const auto node : traversal.fields) result.push_back(table.record(node)->tag);
  return result.data();
}
