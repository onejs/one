#ifndef PEACH_CORE_SCENE_BOOKKEEPING_H_
#define PEACH_CORE_SCENE_BOOKKEEPING_H_

#include "../scene_table.h"
#include <algorithm>
#include <cstdint>
#include <limits>
#include <vector>

namespace peach_scene {

class Bookkeeping {
 public:
  using Classify = void (*)(int);
  using Scoped = bool (*)(int);
  using Matches = bool (*)(int);

  double* clock() { synchronize(); return clock_; }
  void bindFrame(double* config) { frame_ = config; }
  double generation() { synchronize(); return clock_[0]; }
  double floor() { synchronize(); return clock_[2]; }

  void invalidate(int slot) {
    ensure(slot);
    state_[slot] |= kFresh;
    const bool batched = batchDepth_ > 0;
    for (int at = slot; at >= 0; at = integer(at, kParent)) {
      ensure(at);
      if (batched && (state_[at] & kTouched) && records_[at].invalidatedBatch == invalidateBatch_) break;
      state_[at] |= kTouched;
      if (batched) records_[at].invalidatedBatch = invalidateBatch_;
      records_[at].flushed = records_[at].freshFlushed = -1;
    }
    number(slot, kKindStamp) = number(slot, kPaintInputStamp) = -1;
  }

  void batch(bool begin) {
    if (begin) {
      if (++batchDepth_ == 1) {
        batchGen_[0] = next(0);
        batchGen_[1] = next(1);
        ++invalidateBatch_;
      }
    } else if (batchDepth_ > 0) {
      --batchDepth_;
    }
  }

  double mark(int slot, int kind) {
    if (kind == 3) return clock_[2] = next(0);
    if (kind == 4) return batchDepth_ > 0 ? batchGen_[1] : next(1);
    const bool batched = batchDepth_ > 0;
    const bool boundsOnly = kind == 2 || kind == 5;
    const int clockIndex = boundsOnly ? 1 : 0;
    const double generation =
        batched ? batchGen_[clockIndex] : (kind == 5 ? nextScrollBounds() : next(clockIndex));
    if (!boundsOnly) dirty(slot, generation, kind == 1);
    if (kind == 1) number(slot, kSelfGen) = generation;
    if (kind == 0) {
      admission(slot, false);
      number(slot, kKindStamp) = -1;
      number(slot, kPaintInputStamp) = -1;
    }
    const int lane = boundsOnly ? kBoundsGen : kSubGen;
    for (int at = slot; at >= 0; at = integer(at, kParent)) {
      if (batched && number(at, lane) == generation) break;
      number(at, lane) = generation;
      if (boundsOnly) number(at, kBoundedVersion) = -1;
    }
    return generation;
  }

  void reset(int slot, bool fresh) {
    if (!fresh && static_cast<size_t>(slot) >= state_.size()) return;
    ensure(slot);
    if (state_[slot] & kTouched) {
      auto& rec = records_[slot];
      if (rec.chain >= 0) chains_[rec.chain] = -1;
      if (rec.tree >= 0) trees_[rec.tree] = -1;
      rec = Record{};
    }
    state_[slot] = fresh ? kFresh : 0;
    if (!refreshing_) {
      if (chains_.size() > state_.size() * 2) compact(chains_, false);
      if (trees_.size() > state_.size() * 2) compact(trees_, true);
    }
  }

  double resetBulk(const int32_t* slots, size_t count, bool fresh) {
    if (fresh) {
      int maxSlot = -1;
      for (size_t i = 0; i < count; ++i)
        if (slots[i] > maxSlot) maxSlot = slots[i];
      if (maxSlot >= 0) ensure(maxSlot);
      uint8_t* st = state_.data();
      for (size_t i = 0; i < count; ++i) {
        const int slot = slots[i];
        if (slot < 0) continue;
        if (__builtin_expect((st[slot] & kTouched) != 0, 0)) {
          auto& rec = records_[slot];
          if (rec.chain >= 0) chains_[rec.chain] = -1;
          if (rec.tree >= 0) trees_[rec.tree] = -1;
          rec = Record{};
        }
        st[slot] = kFresh;
      }
    } else {
      const size_t size = state_.size();
      uint8_t* st = state_.data();
      for (size_t i = 0; i < count; ++i) {
        const int slot = slots[i];
        if (slot < 0 || static_cast<size_t>(slot) >= size) continue;
        const uint8_t s = st[slot];
        if (!s) continue;
        if (__builtin_expect((s & kTouched) != 0, 0)) {
          auto& rec = records_[slot];
          if (rec.chain >= 0) chains_[rec.chain] = -1;
          if (rec.tree >= 0) trees_[rec.tree] = -1;
          rec = Record{};
        }
        st[slot] = 0;
      }
    }
    if (!refreshing_) {
      if (chains_.size() > state_.size() * 2) compact(chains_, false);
      if (trees_.size() > state_.size() * 2) compact(trees_, true);
    }
    return fresh ? (batchDepth_ > 0 ? batchGen_[1] : next(1)) : 0;
  }

  void dirty(int slot, double generation, bool subtree) {
    synchronize();
    clock_[0] = std::max(clock_[0], generation);
    if (frame_ && frame_[0]) frame_[5] = clock_[0];
    ensure(slot);
    if (records_[slot].chain < 0) {
      state_[slot] |= kTouched;
      records_[slot].chain = static_cast<int>(chains_.size());
      chains_.push_back(slot);
    }
    if (subtree && records_[slot].tree < 0) {
      state_[slot] |= kTouched;
      records_[slot].tree = static_cast<int>(trees_.size());
      trees_.push_back(slot);
    }
  }

  void stamp(int slot) {
    ensure(slot);
    state_[slot] &= ~kFresh;
  }

  void admission(int slot, bool present) {
    ensure(slot);
    if (present) state_[slot] |= kAdmission;
    else state_[slot] &= ~kAdmission;
  }

  void dropBelow(int slot, void (*drop)(int)) {
    std::vector<int> pending{integer(slot, kFirstChild)};
    while (!pending.empty()) {
      const int at = pending.back();
      pending.pop_back();
      if (at < 0) continue;
      ensure(at);
      if (state_[at] & kAdmission) {
        state_[at] &= ~kAdmission;
        number(at, kPaintInputStamp) = -1;
        drop(at);
      }
      pending.push_back(integer(at, kNextSibling));
      pending.push_back(integer(at, kFirstChild));
    }
  }

  template <typename Classifier, typename Scope>
  void flush(int root, bool freshOnly, Classifier classify, Scope scoped) {
    synchronize();
    double path = 0;
    for (int at = integer(root, kParent); at >= 0; at = integer(at, kParent))
      path = std::max(path, number(at, kSelfGen));
    struct Pending {
      int slot;
      double path, mark;
      size_t unsettled;
      bool exit;
    };
    std::vector<Pending> pending;
    pending.reserve(256);
    pending.push_back({root, path, 0, 0, false});
    std::vector<int> children;
    size_t unsettled = 0;
    while (!pending.empty()) {
      const Pending entry = pending.back();
      pending.pop_back();
      const int slot = entry.slot;
      if (integer(slot, kTextRole) == kTextFragment) continue;
      ensure(slot);
      if (entry.exit) {
        state_[slot] |= kTouched;
        (freshOnly ? records_[slot].freshFlushed : records_[slot].flushed) =
            unsettled == entry.unsettled ? entry.mark : -1;
        continue;
      }
      const double flushed = (state_[slot] & kTouched)
          ? (freshOnly ? records_[slot].freshFlushed : records_[slot].flushed) : -1;
      if (number(slot, kSubGen) <= flushed && entry.path <= flushed && clock_[2] <= flushed)
        continue;
      // a scoped node and its subtree classify under the scope the walk enters
      if (scoped(slot)) continue;
      const double mark = clock_[0];
      const size_t before = unsettled;
      if (freshOnly ? ((state_[slot] & kFresh) != 0) : !current(slot, entry.path)) {
        classify(slot);
        if (freshOnly && (state_[slot] & kFresh)) ++unsettled;
      }
      const int kind = integer(slot, kPaintKind);
      if (freshOnly && kind == kKindSkip && current(slot, entry.path)) continue;
      pending.push_back({slot, 0, mark, freshOnly ? unsettled : before, true});
      if (!freshOnly && kind == kKindSkip) continue;
      const int firstChild = integer(slot, kFirstChild);
      if (firstChild < 0) continue;
      const double childPath = std::max(entry.path, number(slot, kSelfGen));
      const int secondChild = integer(firstChild, kNextSibling);
      if (secondChild < 0) {
        if (!(integer(firstChild, kFlags) & kPortalView))
          pending.push_back({firstChild, childPath, 0, unsettled, false});
        continue;
      }
      children.clear();
      for (int child = firstChild; child >= 0; child = integer(child, kNextSibling))
        if (!(integer(child, kFlags) & kPortalView)) children.push_back(child);
      for (auto it = children.rbegin(); it != children.rend(); ++it)
        pending.push_back({*it, childPath, 0, unsettled, false});
    }
  }

  void refresh(Matches matches) {
    synchronize();
    if (refreshedGeneration_ == clock_[0]) return;
    refreshedGeneration_ = clock_[0];
    const uint64_t pass = ++pass_;
    const bool outer = refreshing_;
    refreshing_ = true;
    for (size_t index = 0; index < trees_.size(); ++index) {
      const int top = trees_[index];
      if (top < 0) continue;
      bool covered = false;
      for (int at = integer(top, kParent); at >= 0 && !covered; at = integer(at, kParent))
        covered = records_[at].tree >= 0;
      if (covered) continue;
      std::vector<int> pending{integer(top, kFirstChild)};
      while (!pending.empty()) {
        const int slot = pending.back();
        pending.pop_back();
        if (slot < 0) continue;
        pending.push_back(integer(slot, kNextSibling));
        if (integer(slot, kTextRole) == kTextFragment) continue;
        refreshAdmission(slot, pass, matches);
        pending.push_back(integer(slot, kFirstChild));
      }
    }
    for (size_t index = 0; index < chains_.size(); ++index) {
      if (chains_[index] < 0) continue;
      for (int at = chains_[index]; at >= 0; at = integer(at, kParent)) {
        ensure(at);
        if ((state_[at] & kTouched) && records_[at].checked == pass) break;
        state_[at] |= kTouched;
        records_[at].checked = pass;
        refreshAdmission(at, pass, matches);
      }
    }
    for (int slot : chains_) if (slot >= 0) records_[slot].chain = -1;
    for (int slot : trees_) if (slot >= 0) records_[slot].tree = -1;
    chains_.clear();
    trees_.clear();
    refreshing_ = outer;
  }

 private:
  void synchronize() {
    if (!frame_ || !frame_[0]) return;
    for (int index = 0; index < 2; ++index)
      clock_[index] = frame_[5 + index] = std::max(clock_[index], frame_[5 + index]);
  }
  double next(int index) {
    synchronize();
    const double generation = ++clock_[index];
    if (index == 1) ++clock_[3];
    if (frame_ && frame_[0]) frame_[5 + index] = generation;
    return generation;
  }
  double nextScrollBounds() {
    synchronize();
    const double generation = ++clock_[1];
    if (frame_ && frame_[0]) frame_[6] = generation;
    return generation;
  }
  double* frame_ = nullptr;
  static constexpr uint8_t kFresh = 1;
  static constexpr uint8_t kAdmission = 2;
  static constexpr uint8_t kTouched = 4;
  struct Record {
    double flushed = -1, freshFlushed = -1, ancestry = 0;
    uint64_t ancestryPass = 0, checked = 0, invalidatedBatch = 0;
    int chain = -1, tree = -1;
  };
  void compact(std::vector<int>& slots, bool tree) {
    size_t next = 0;
    for (int slot : slots) {
      if (slot < 0) continue;
      slots[next] = slot;
      (tree ? records_[slot].tree : records_[slot].chain) = static_cast<int>(next++);
    }
    slots.resize(next);
  }
  [[gnu::noinline]] void ensure(int slot) {
    if (static_cast<size_t>(slot) >= state_.size()) {
      const size_t next = static_cast<size_t>(slot) + 1;
      state_.resize(next, 0);
      records_.resize(next);
    }
  }
  static int integer(int slot, int lane) { return scene_integers[slot * kI32Stride + lane]; }
  static double& number(int slot, int lane) {
    return const_cast<double*>(scene_doubles)[slot * kF64Stride + lane];
  }
  bool current(int slot, double path) const {
    const int kind = integer(slot, kPaintKind);
    const bool box = kind == kKindBox || kind == kKindSkip || kind == kKindHost;
    const double stamp = paintClassificationStamp(scene_doubles + slot * kF64Stride);
    return stamp >= number(slot, box ? kSelfGen : kSubGen) && stamp >= path && stamp >= clock_[2];
  }
  double ancestry(int slot, uint64_t pass) {
    std::vector<int> chain;
    int top = slot;
    while (top >= 0) {
      ensure(top);
      if (records_[top].ancestryPass == pass) break;
      chain.push_back(top);
      top = integer(top, kParent);
    }
    double generation = top >= 0 ? records_[top].ancestry : -std::numeric_limits<double>::infinity();
    while (!chain.empty()) {
      const int at = chain.back();
      chain.pop_back();
      generation = std::max(generation, number(at, kSelfGen));
      state_[at] |= kTouched;
      records_[at].ancestry = generation;
      records_[at].ancestryPass = pass;
    }
    return generation;
  }
  void refreshAdmission(int slot, uint64_t pass, Matches matches) {
    ensure(slot);
    if (!(state_[slot] & kAdmission) || number(slot, kKindStamp) < clock_[2]) return;
    // an admitted node is a box, skip or host, whose classification reads only
    // its own generation, so a change below it leaves its inputs to match
    const double stamp = std::max(number(slot, kKindStamp), number(slot, kPaintInputStamp));
    if (stamp >= number(slot, kSelfGen) && stamp >= ancestry(integer(slot, kParent), pass)) return;
    if (matches(slot)) number(slot, kPaintInputStamp) = clock_[0];
  }
  double clock_[4] = {};
  double batchGen_[2] = {};
  int batchDepth_ = 0;
  double refreshedGeneration_ = -1;
  uint64_t pass_ = 0;
  uint64_t invalidateBatch_ = 0;
  bool refreshing_ = false;
  std::vector<uint8_t> state_;
  std::vector<Record> records_;
  std::vector<int> chains_, trees_;
};

}  // namespace peach_scene
#endif
