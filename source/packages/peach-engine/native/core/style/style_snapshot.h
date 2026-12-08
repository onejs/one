#pragma once

#include "style_entries.h"

#include <unordered_map>

namespace peach_style_store {

inline bool matchesStyleSnapshot(std::span<const peach_style_entry> previous,
                                 const uint8_t* record, size_t length) {
  return previous.size_bytes() == length &&
    (!length || std::memcmp(previous.data(), record, length) == 0);
}

inline std::vector<peach_style_entry> styleSnapshotChanges(
    std::span<const peach_style_entry> before, std::span<const peach_style_entry> after) {
  struct FieldEntries {
    std::span<const peach_style_entry> first;
    std::vector<peach_style_entry> repeated;

    std::span<const peach_style_entry> entries() const {
      return repeated.empty() ? first : std::span<const peach_style_entry>(repeated);
    }

    void append(std::span<const peach_style_entry> entries) {
      if (first.empty()) {
        first = entries;
        return;
      }
      if (repeated.empty()) repeated.assign(first.begin(), first.end());
      repeated.insert(repeated.end(), entries.begin(), entries.end());
    }
  };
  const auto groupsFor = [](std::span<const peach_style_entry> entries) {
    std::unordered_map<uint32_t, FieldEntries> groups;
    for (size_t offset = 0; offset < entries.size();) {
      const auto* entry = &entries[offset];
      const size_t count = styleSpan(entry, entries.size() - offset);
      if (!count) break;
      groups[entry->field].append(entries.subspan(offset, count));
      offset += count;
    }
    return groups;
  };

  auto previous = groupsFor(before);
  const auto next = groupsFor(after);
  std::vector<peach_style_entry> changes;
  for (const auto& [field, group] : next) {
    const auto entries = group.entries();
    const auto prior = previous.find(field);
    if (prior == previous.end() || !matchesStyleSnapshot(prior->second.entries(),
        reinterpret_cast<const uint8_t*>(entries.data()), entries.size_bytes()))
      changes.insert(changes.end(), entries.begin(), entries.end());
    if (prior != previous.end()) previous.erase(prior);
  }
  for (const auto& [field, _] : previous)
    changes.push_back({field, PEACH_STYLE_UNSET, {}});
  return changes;
}

}  // namespace peach_style_store
