#ifndef PEACH_CORE_NODE_PAINT_STATE_H_
#define PEACH_CORE_NODE_PAINT_STATE_H_

#include "node_record.h"
#include "../paint/paint_facts.h"
#include <cstring>

namespace peach_node_paint_state {
constexpr std::array columns = {peach_core_scene::kSelectionStart, peach_core_scene::kSelectionEnd,
    peach_core_scene::kSelectionHandlesHidden, peach_core_scene::kSelectionTrailingHandleClipped,
    peach_core_scene::kTextFontScale, peach_core_scene::kAccessibilityTextScale,
    peach_core_scene::kAccessibilityBoldText};

using Record = std::array<double, columns.size()>;
inline constexpr auto defaults = [] {
  Record result{};
  for (size_t i = 0; i < columns.size(); ++i)
    result[i] = peach_core_scene::denseRecordDefaults[columns[i]];
  return result;
}();

inline bool hasAny(const peach_core_scene::NodeRecord& node) {
  return !std::isnan(node.values[columns[0]]) || !std::isnan(node.values[columns[1]]) ||
      node.values[columns[2]] != 0 || !std::isnan(node.values[columns[3]]) ||
      !std::isnan(node.values[columns[4]]) || !std::isnan(node.values[columns[5]]) ||
      !std::isnan(node.values[columns[6]]);
}

inline Record read(const peach_core_scene::NodeRecord& node) {
  Record result;
  for (size_t index = 0; index < columns.size(); ++index) {
    const double value = node.values[columns[index]];
    result[index] = std::isnan(value) ? std::numeric_limits<double>::quiet_NaN() : value;
  }
  return result;
}

inline bool unpack(const uint8_t* bytes, size_t length, Record& record) {
  if (length == sizeof record) {
    std::memcpy(record.data(), bytes, sizeof record);
  } else if (length == 6 * sizeof(double)) {
    // wire30 recordings made before trailing handle clipping keep text scales at index 3.
    constexpr size_t half = 3 * sizeof(double);
    std::memcpy(record.data(), bytes, half);
    record[3] = defaults[3];
    std::memcpy(record.data() + 4, bytes + half, half);
  } else return false;
  return true;
}

inline bool decode(const uint8_t* bytes, size_t length, Record& record) {
  if (!unpack(bytes, length, record)) return false;
  for (double value : record) if (!std::isfinite(value) && !std::isnan(value)) return false;
  const auto boolean = [](double value) { return value == 0 || value == 1; };
  return boolean(record[2]) && (std::isnan(record[3]) || boolean(record[3])) &&
      (std::isnan(record[6]) || boolean(record[6]));
}

inline unsigned groups(const Record& record) {
  return (!std::isnan(record[0]) || !std::isnan(record[1]) || record[2] != 0 ||
          !std::isnan(record[3]) ? 1u : 0u) |
      (!std::isnan(record[4]) || !std::isnan(record[5]) || !std::isnan(record[6]) ? 2u : 0u);
}

inline unsigned adopt(peach_core_scene::NodeRecord& node, int slot, const Record& record) {
  unsigned changed = 0;
  for (size_t index = 0; index < columns.size(); ++index)
    if (node.write(columns[index], record[index])) changed |= index < 4 ? 1u : index == 4 ? 2u : 4u;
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
