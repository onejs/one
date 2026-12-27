#pragma once

#include "../peach_core_accessibility.h"

#include <unordered_map>
#include <vector>

namespace peach::desktop {

// labels, legends and generic elements with an id can be flattened out of the
// platform tree. their first exposed text peer still names the related control.
class AccessibilityRelations {
  struct Wrapper {
    peach_node parent, text;
  };
  std::unordered_map<peach_node, Wrapper> wrappers_;

 public:
  void clear() { wrappers_.clear(); }

  peach_node flatten(peach_node parent, peach_node node, const peach_accessibility_record& record) {
    if (!record.native_id.len && record.html_label != PEACH_ACCESSIBILITY_HTML_LABEL &&
        record.html_label != PEACH_ACCESSIBILITY_HTML_LEGEND) return parent;
    wrappers_.emplace(node, Wrapper{parent, 0});
    return node;
  }

  void text(peach_node parent, peach_node node) {
    while (parent) {
      auto& wrapper = wrappers_.at(parent);
      if (wrapper.text) break;
      wrapper.text = node;
      parent = wrapper.parent;
    }
  }

  std::vector<peach_node> targets(peach_core* core, peach_node node,
      const peach_accessibility_record& record, uint32_t relation) const {
    const auto count = record.relation_count[relation];
    if (!count && !(relation == PEACH_ACCESSIBILITY_LABELLED_BY && !record.label.len &&
        (record.html_label == PEACH_ACCESSIBILITY_HTML_LABELABLE ||
         record.html_label == PEACH_ACCESSIBILITY_HTML_FIELDSET))) return {};

    // missing aria ids can resolve to more html labels than the authored count.
    std::vector<peach_node> nodes(count);
    const auto resolved = peach_accessibility_relation(core, node, relation, nodes.data(), count);
    nodes.resize(resolved);
    if (resolved > count) peach_accessibility_relation(core, node, relation, nodes.data(), resolved);
    if (relation == PEACH_ACCESSIBILITY_LABELLED_BY || relation == PEACH_ACCESSIBILITY_DESCRIBED_BY ||
        relation == PEACH_ACCESSIBILITY_ERROR_MESSAGE) {
      for (auto& target : nodes)
        if (const auto it = wrappers_.find(target); it != wrappers_.end() && it->second.text)
          target = it->second.text;
    }
    return nodes;
  }
};

}  // namespace peach::desktop
