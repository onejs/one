#ifndef PEACH_SHARED_TRANSITIONS_H_
#define PEACH_SHARED_TRANSITIONS_H_

#include <unordered_map>
#include <vector>

#include "scene_table.h"

namespace peach_shared {

// reanimated 4.7's light-tree selection, over the retained native scene links.
// style/config values remain owned by the original upstream worklets.
struct Node {
  int boundary = 0;  // 0 ordinary, 1 inactive boundary, 2 active boundary
  int shared = 0;
  bool exiting = false;
};

class Transitions {
 public:
  void set(int slot, int boundary, int shared, bool exiting) {
    if (!boundary && !shared && !exiting) nodes_.erase(slot);
    else nodes_[slot] = {boundary, shared, exiting};
  }

  void reset() { nodes_.clear(); result_.clear(); }

  int collect(int root, bool guess) {
    const int boundary = findBoundary(root, guess);
    std::unordered_map<int, int> elements;
    if (boundary >= 0) collectElements(boundary, elements);
    result_.clear();
    result_.push_back(boundary);
    for (const auto& [shared, slot] : elements) {
      result_.push_back(slot);
      result_.push_back(shared);
    }
    return static_cast<int>(result_.size());
  }

  const int* result() const { return result_.data(); }

 private:
  Node read(int slot) const {
    const auto entry = nodes_.find(slot);
    return entry == nodes_.end() ? Node{} : entry->second;
  }

  int findBoundary(int slot, bool guess) const {
    if (slot < 0) return -1;
    const Node node = read(slot);
    if (node.exiting) return -1;
    if (!guess && node.boundary == 2) return slot;
    int found = guess && node.boundary ? slot : -1;
    // selecting the last matching child is reverse-order depth-first selection.
    for (int child = peach_scene::scene_integers[slot * peach_scene::kI32Stride + peach_scene::kFirstChild];
         child >= 0;
         child = peach_scene::scene_integers[child * peach_scene::kI32Stride + peach_scene::kNextSibling]) {
      const int candidate = findBoundary(child, guess);
      if (candidate >= 0) found = candidate;
    }
    return found;
  }

  void collectElements(int slot, std::unordered_map<int, int>& elements) const {
    const Node node = read(slot);
    if (node.exiting) return;
    if (node.shared) elements[node.shared] = slot;
    for (int child = peach_scene::scene_integers[slot * peach_scene::kI32Stride + peach_scene::kFirstChild];
         child >= 0;
         child = peach_scene::scene_integers[child * peach_scene::kI32Stride + peach_scene::kNextSibling])
      collectElements(child, elements);
  }

  std::unordered_map<int, Node> nodes_;
  std::vector<int> result_;
};

}  // namespace peach_shared

#endif
