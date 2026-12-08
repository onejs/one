#pragma once
#include "../../native/core/peach_core.h"
#include <cstring>
#include <vector>

// peach_element_geometry as the numbers native-core.ts decodes: the three rects,
// the offset parent's handle as its low and high words, then the client and
// scroll fields in declaration order
constexpr int kNodeGeometryValues = 22;
inline bool peachNodeGeometryValues(peach_core* core, peach_node node, double out[kNodeGeometryValues]) {
  peach_element_geometry g;
  if (peach_node_read_geometry(core, node, &g) != PEACH_OK) return false;
  const double values[kNodeGeometryValues] = {g.client_rect.x, g.client_rect.y, g.client_rect.width,
      g.client_rect.height, g.offset_rect.x, g.offset_rect.y, g.offset_rect.width, g.offset_rect.height,
      g.content_box.x, g.content_box.y, g.content_box.width, g.content_box.height,
      double(uint32_t(g.offset_parent)), double(uint32_t(g.offset_parent >> 32)), g.client_left, g.client_top,
      g.client_width, g.client_height, g.scroll_left, g.scroll_top, g.scroll_width, g.scroll_height};
  for (int i = 0; i < kNodeGeometryValues; ++i) out[i] = values[i];
  return true;
}

inline std::vector<double> peachClientRectsValues(peach_core* core, peach_node node) {
  std::vector<peach_rect> rects(peach_node_client_rects(core, node, nullptr, 0));
  if (!rects.empty()) peach_node_client_rects(core, node, rects.data(), rects.size());
  std::vector<double> result;
  result.reserve(rects.size() * 4);
  for (const auto& rect : rects) result.insert(result.end(), {rect.x, rect.y, rect.width, rect.height});
  return result;
}

// peach_node_scroll_into_view as numbers: each container's handle as low and
// high words, then its x and y offsets
inline std::vector<double> peachScrollIntoViewValues(peach_core* core, peach_node node, double block, double inline_align) {
  const auto align = [](double value) { return static_cast<peach_scroll_align>(uint32_t(value)); };
  std::vector<peach_scroll_target> targets(peach_node_scroll_into_view(core, node, align(block), align(inline_align), nullptr, 0));
  peach_node_scroll_into_view(core, node, align(block), align(inline_align), targets.data(), targets.size());
  std::vector<double> values;
  values.reserve(targets.size() * 4);
  for (const auto& target : targets)
    values.insert(values.end(), {double(uint32_t(target.node)), double(uint32_t(target.node >> 32)), target.x, target.y});
  return values;
}

// an intersection registration as float64s: the four margins, the percent
// sides, then the thresholds
inline peach_status peachObserveIntersectionRecord(peach_core* core, double id, peach_node target, peach_node root,
                                                   const uint8_t* bytes, size_t length) {
  if (!bytes || length % sizeof(double) || length < 5 * sizeof(double)) return PEACH_E_INVALID;
  std::vector<double> values(length / sizeof(double));
  std::memcpy(values.data(), bytes, length);
  return peach_core_observe_intersection(core, uint32_t(id), target, root, values.data(), uint32_t(values[4]),
                                         values.data() + 5, values.size() - 5);
}

// peach_intersection as numbers: the bounds, intersection and root rects, the
// ratio and whether it intersects
constexpr int kIntersectionValues = 14;
inline bool peachIntersectionValues(peach_core* core, double id, double out[kIntersectionValues]) {
  peach_intersection value;
  if (peach_core_read_intersection(core, uint32_t(id), &value) != PEACH_OK) return false;
  const double values[kIntersectionValues] = {value.bounds.x, value.bounds.y, value.bounds.width, value.bounds.height,
      value.intersection.x, value.intersection.y, value.intersection.width, value.intersection.height, value.root.x,
      value.root.y, value.root.width, value.root.height, value.ratio, double(value.intersecting)};
  for (int i = 0; i < kIntersectionValues; ++i) out[i] = values[i];
  return true;
}
