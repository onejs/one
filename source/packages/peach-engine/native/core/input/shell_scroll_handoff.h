#pragma once
#include "../peach_core.h"

#include <algorithm>
#include <array>
#include <map>
#include <optional>
#include <utility>
#include <vector>

namespace peach::input {

void publishShellScrollHandoff(peach_node target, bool active);

class ShellScrollHandoff {
 public:
  enum Op {
    kAdmit, kAccept, kEndDrag = 4, kBeginMomentum, kFinishMomentum,
    kCancel, kRelease = 9, kForget, kErase, kReset,
  };

  double command(Op op, int owner, int surface, int tag, double* values,
                 peach_node node = PEACH_NODE_NONE) {
    const auto found = owners_.find(owner);
    if (op == kReset) {
      if (found != owners_.end()) {
        auto retired = std::move(found->second);
        owners_.erase(found);
        for (const auto& entry : retired) publish(entry.target);
      }
      return 0;
    }
    if (op == kAdmit) {
      const int flags = int(values[1]);
      // the shell can claim before the tenant sees a down, and a pan can run
      // beside a drag on the same scroll view.
      if ((flags & kBlocked) || ((flags & kPan) && !(flags & kSameScroll))) return 0;
      const int node = int(values[0]);
      const bool dragging = found != owners_.end() &&
          std::any_of(found->second.begin(), found->second.end(), [node](const Entry& entry) {
            return entry.node == node && !entry.ended;
          });
      return (flags & kPan ? 2 : 1) + (dragging ? 4 : 0);
    }
    if (op == kAccept) {
      auto& entries = owners_[owner];
      const auto target = find(entries, surface, tag);
      const peach_node previous_node = target == entries.end() ? PEACH_NODE_NONE : target->target;
      if (target == entries.end()) {
        entries.push_back({++sequence_, surface, tag, int(values[0]), node, false, false, {}});
      } else {
        target->node = int(values[0]);
        target->target = node;
        target->ended = target->momentum = false;
        if (node != previous_node) target->release.reset();
      }
      if (previous_node != node) publish(previous_node);
      publish(node);
      return 0;
    }
    if (found == owners_.end()) return 0;
    auto& entries = found->second;
    if (op == kForget) {
      forget(entries, tag);
      return 0;
    }
    if (op == kErase) {
      const auto retired = std::find_if(entries.begin(), entries.end(),
          [tag](const Entry& entry) { return entry.sequence == tag; });
      if (retired != entries.end()) {
        const auto node = retired->target;
        entries.erase(retired);
        publish(node);
      }
      return 0;
    }
    const auto target = find(entries, surface, tag);
    if (target == entries.end() || target->node != values[0]) return 0;
    switch (op) {
      case kRelease:
        target->release = std::array{values[1], values[2], values[3], values[4]};
        return 0;
      case kEndDrag: {
        const bool first = !std::exchange(target->ended, true);
        values[0] = target->release.has_value();
        if (target->release) {
          std::copy(target->release->begin(), target->release->end(), values + 1);
          target->release.reset();
        }
        return first ? 2 : 1;
      }
      case kBeginMomentum:
        return std::exchange(target->momentum, true) ? 1 : 2;
      case kFinishMomentum:
        return std::exchange(target->momentum, false) ? 3 : 1;
      case kCancel: {
        const int event = target->momentum ? 3 : target->ended ? 1 : 2;
        forget(entries, target->node);
        return event;
      }
      default:
        return 0;
    }
  }

  peach_node claimed_node(int owner, int surface, int pointer, int node) const {
    const auto found = owners_.find(owner);
    if (found == owners_.end()) return PEACH_NODE_NONE;
    const auto& entries = found->second;
    const auto at = std::find_if(entries.begin(), entries.end(), [&](const Entry& entry) {
      return entry.surface == surface && entry.pointer == pointer && entry.node == node;
    });
    return at == entries.end() ? PEACH_NODE_NONE : at->target;
  }

  std::optional<int> claimed_id(int owner, int surface, int pointer) const {
    const auto found = owners_.find(owner);
    if (found == owners_.end()) return std::nullopt;
    const auto& entries = found->second;
    const auto at = std::find_if(entries.begin(), entries.end(), [=](const Entry& entry) {
      return entry.surface == surface && entry.pointer == pointer;
    });
    if (at == entries.end()) return std::nullopt;
    return at->node;
  }

  struct Clearing { int sequence; peach_node target; int phase; };

  std::optional<Clearing> next(int owner, int surface, int after) {
    const auto found = owners_.find(owner);
    if (found == owners_.end()) return std::nullopt;
    auto& entries = found->second;
    const auto entry = std::find_if(entries.begin(), entries.end(), [surface, after](const Entry& value) {
      return value.sequence > after && (surface < 0 || value.surface == surface);
    });
    if (entry == entries.end()) return std::nullopt;
    const int phase = std::exchange(entry->momentum, false) ? 2 : !entry->ended ? 1 : 0;
    return Clearing{entry->sequence, entry->target, phase};
  }

 private:
  enum AdmissionFlags {
    kMenu = 1, kEndedDrag = 2, kSelectedText = 4, kSelectionHandle = 8,
    kTextHold = 16, kTextRefinement = 32, kPan = 64, kSameScroll = 128,
    kBlocked = kMenu | kEndedDrag | kSelectedText | kSelectionHandle | kTextHold | kTextRefinement,
  };
  struct Entry {
    int sequence, surface, pointer, node;
    peach_node target;
    bool ended = false, momentum = false;
    std::optional<std::array<double, 4>> release;
  };

  static std::vector<Entry>::iterator find(std::vector<Entry>& entries, int surface, int pointer) {
    return std::find_if(entries.begin(), entries.end(), [surface, pointer](const Entry& entry) {
      return entry.surface == surface && entry.pointer == pointer;
    });
  }

  void forget(std::vector<Entry>& entries, int node) {
    std::vector<peach_node> retired;
    for (const auto& entry : entries)
      if (entry.node == node) retired.push_back(entry.target);
    std::erase_if(entries, [node](const Entry& entry) { return entry.node == node; });
    for (const auto target : retired) publish(target);
  }

  void publish(peach_node node) const {
    if (!node) return;
    for (const auto& [owner, entries] : owners_)
      for (const auto& entry : entries)
        if (entry.target == node) {
          publishShellScrollHandoff(node, true);
          return;
        }
    publishShellScrollHandoff(node, false);
  }

  std::map<int, std::vector<Entry>> owners_;
  int sequence_ = 0;
};

}  // namespace peach::input
