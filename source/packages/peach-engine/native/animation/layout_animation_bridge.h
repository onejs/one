#ifndef PEACH_ANIMATION_LAYOUT_ANIMATION_BRIDGE_H_
#define PEACH_ANIMATION_LAYOUT_ANIMATION_BRIDGE_H_

// native generation-gated queue for Reanimated layout animation configuration
// batches crossing from a tenant worklet to the shell compositor.

#include <cstddef>
#include <cstdint>
#include <vector>

namespace peach_layout_animation_bridge {

enum class Result : int {
  kApplied = 0,
  kQueued = 1,
  kRejected = 2,
};

struct ConfigItem {
  int surface_id = -1;
  uint32_t generation = 0;
  int view_tag = 0;
  int host_view_tag = 0;
  int animation_type = 0;
  uint32_t config_id = 0;
  uint64_t shared_transition_tag_hash = 0;
  uint32_t entering_snapshot_id = 0;
};

struct Disposition {
  int surface_id = -1;
  uint32_t generation = 0;
  uint32_t current_generation = 0;
  Result result = Result::kRejected;
  bool valid = false;
};

struct Stats {
  uint32_t applied = 0;
  uint32_t queued = 0;
  uint32_t rejected = 0;
  Disposition last{};
};

class Queue {
 public:
  template <typename ApplyFn, typename FinishFn>
  bool queue_or_apply(const ConfigItem& item, uint32_t current_generation,
                      ApplyFn&& apply, FinishFn&& finish) {
    if (item.generation < current_generation) {
      finish(item);
      ++stats_.rejected;
      stats_.last = {item.surface_id, item.generation, current_generation, Result::kRejected, true};
      return false;
    }
    if (item.generation > current_generation) {
      pending_.push_back(item);
      ++stats_.queued;
      stats_.last = {item.surface_id, item.generation, current_generation, Result::kQueued, true};
      return true;
    }
    apply(item);
    finish(item);
    ++stats_.applied;
    stats_.last = {item.surface_id, item.generation, current_generation, Result::kApplied, true};
    return true;
  }

  template <typename ApplyFn, typename FinishFn>
  void flush(int surface_id, uint32_t generation, ApplyFn&& apply, FinishFn&& finish) {
    size_t out = 0;
    for (size_t i = 0; i < pending_.size(); ++i) {
      const ConfigItem item = pending_[i];
      if (item.surface_id != surface_id || item.generation > generation) {
        pending_[out++] = item;
        continue;
      }
      if (item.generation == generation) {
        apply(item);
      }
      finish(item);
    }
    pending_.resize(out);
  }

  template <typename FinishFn>
  void clear(int surface_id, FinishFn&& finish) {
    size_t out = 0;
    for (size_t i = 0; i < pending_.size(); ++i) {
      if (pending_[i].surface_id != surface_id) {
        pending_[out++] = pending_[i];
        continue;
      }
      finish(pending_[i]);
    }
    pending_.resize(out);
  }

  bool has_pending() const { return !pending_.empty(); }
  size_t pending_count() const { return pending_.size(); }
  const Stats& stats() const { return stats_; }

 private:
  std::vector<ConfigItem> pending_;
  Stats stats_{};
};

inline Queue& shell_queue() {
  static Queue queue;
  return queue;
}

}  // namespace peach_layout_animation_bridge

#endif
