#pragma once

#include "../peach_core_mount.h"

#include <cstdint>
#include <map>

namespace peach::native {

class VirtualViewTracker {
 public:
  struct State {
    uint32_t mode = 0;
    int renderState = 0;
  };

  bool configure(peach_node node, bool initialHidden, int renderState) {
    auto [entry, added] = views_.try_emplace(node, State{initialHidden ? 2u : 0u, renderState});
    entry->second.renderState = renderState;
    return added;
  }

  bool empty() const { return views_.empty(); }
  void clear() { views_.clear(); }

  template <class Emit>
  void update(peach_core* core, Emit&& emit) {
    for (auto entry = views_.begin(); entry != views_.end();) {
      auto& [node, state] = *entry;
      peach_virtual_view_record record{};
      const auto status = peach_mount_virtual_view(core, node, &record);
      if (status == PEACH_E_STALE_HANDLE) {
        entry = views_.erase(entry);
        continue;
      }
      ++entry;
      if (status != PEACH_OK || record.mode == state.mode) continue;
      const auto previous = state.mode;
      state.mode = record.mode;
      if (record.mode == 0 && previous == 1 && state.renderState == 1) continue;
      emit(node, record);
    }
  }

 private:
  std::map<peach_node, State> views_;
};

}  // namespace peach::native
