#ifndef PEACH_CORE_NODE_PAINT_STATE_H_
#define PEACH_CORE_NODE_PAINT_STATE_H_

#include "node_record.h"
#include "../paint/paint_facts.h"
#include <cstring>

namespace peach_node_paint_state {
using Record = std::array<double, 6>;
constexpr int columns[] = {peach_core_scene::kSelectionStart, peach_core_scene::kSelectionEnd,
    peach_core_scene::kSelectionHandlesHidden, peach_core_scene::kTextFontScale,
    peach_core_scene::kAccessibilityTextScale, peach_core_scene::kAccessibilityBoldText};

inline bool hasAny(const peach_core_scene::NodeRecord& node) {
  return !std::isnan(node.values[columns[0]]) || !std::isnan(node.values[columns[1]]) ||
      node.values[columns[2]] != 0 || !std::isnan(node.values[columns[3]]) ||
      !std::isnan(node.values[columns[4]]) || !std::isnan(node.values[columns[5]]);
}

inline Record read(const peach_core_scene::NodeRecord& node) {
  Record result;
  for (int index = 0; index < 6; ++index) {
    const double value = node.values[columns[index]];
    result[index] = std::isnan(value) ? std::numeric_limits<double>::quiet_NaN() : value;
  }
  return result;
}

inline bool valid(const uint8_t* bytes, size_t length) {
  if (length != sizeof(Record)) return false;
  Record record;
  std::memcpy(record.data(), bytes, length);
  for (double value : record) if (!std::isfinite(value) && !std::isnan(value)) return false;
  return (record[2] == 0 || record[2] == 1) &&
      (std::isnan(record[5]) || record[5] == 0 || record[5] == 1);
}

inline unsigned groups(const Record& record) {
  return (!std::isnan(record[0]) || !std::isnan(record[1]) || record[2] != 0 ? 1u : 0u) |
      (!std::isnan(record[3]) || !std::isnan(record[4]) || !std::isnan(record[5]) ? 2u : 0u);
}

inline unsigned adopt(peach_core_scene::NodeRecord& node, int slot, const uint8_t* bytes) {
  Record record;
  std::memcpy(record.data(), bytes, sizeof record);
  unsigned changed = 0;
  for (int index = 0; index < 6; ++index)
    if (node.write(columns[index], record[index])) changed |= index < 3 ? 1u : index == 3 ? 2u : 4u;
  if (!changed) return 0;
  auto facts = peach_paint::nodeFacts(slot);
  facts.flags &= ~(peach_paint::kNodeSelection | peach_paint::kNodeSelectionHidden);
  if (!std::isnan(record[0]) && !std::isnan(record[1])) facts.flags |= peach_paint::kNodeSelection;
  if (record[2]) facts.flags |= peach_paint::kNodeSelectionHidden;
  facts.selectionStart = std::isnan(record[0]) ? 0 : record[0];
  facts.selectionEnd = std::isnan(record[1]) ? 0 : record[1];
  peach_paint::setPaintNode(slot, facts);
  return changed;
}
}

#endif
