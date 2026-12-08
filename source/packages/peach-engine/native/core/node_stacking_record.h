#ifndef PEACH_CORE_NODE_STACKING_RECORD_H_
#define PEACH_CORE_NODE_STACKING_RECORD_H_
#include "peach_core.h"
#include "node_author.h"
#include "scene_snapshot.h"
#include <array>
#include <algorithm>
#include <map>
#include <memory>
#include <utility>
#include <vector>
namespace peach_core_scene {
struct StackingValues {
  std::array<double,5> initial{};
  peach_node owner=PEACH_NODE_NONE;
  bool bound=false;
  bool initialDirty=false;
  void bind(peach_node node) {
    if (bound) return;
    owner=node; std::copy(initial.begin(),initial.end(),peach_node_author::row(node)); bound=true;
  }
  double* data() {
    if (bound) return peach_node_author::row(owner);
    initialDirty = true;
    return initial.data();
  }
  const double* data() const { return bound?peach_node_author::row(owner):initial.data(); }
  double& operator[](size_t index) { return data()[index]; }
  double operator[](size_t index) const { return data()[index]; }
  std::array<double,5> snapshot() const { std::array<double,5> copy; std::copy_n(data(),5,copy.begin()); return copy; }
  void restore(const std::array<double,5>& values) { initial=values; bound=false; initialDirty=true; }
};
struct StackingRecord {
  struct Members {
    std::vector<peach_node> nodes, order;
    std::map<peach_node,std::vector<int>> paths;
  };
  StackingValues values;
  peach_node host = PEACH_NODE_NONE, parent = PEACH_NODE_NONE;
  int children = 0;
  bool hasMembers = false, hasOrder = false;
  std::unique_ptr<Members> members;
  const std::vector<peach_node>& memberNodes() const {
    static const std::vector<peach_node> empty;
    return members ? members->nodes : empty;
  }
  const std::vector<peach_node>& order() const {
    static const std::vector<peach_node> empty;
    return members ? members->order : empty;
  }
  void write(SnapshotWriter& out) const {
    out.value(values.snapshot()); out.value(host); out.value(parent); out.value(children);
    out.value(hasMembers); out.value(hasOrder);
    out.vector(memberNodes()); out.vector(order());
    out.value(static_cast<uint32_t>(members ? members->paths.size() : 0));
    if (members) for (const auto& [node,path] : members->paths) { out.value(node); out.vector(path); }
  }
  void read(SnapshotReader& in) {
    values.restore(in.value<std::array<double,5>>()); host=in.value<peach_node>(); parent=in.value<peach_node>();
    children=in.value<int>(); hasMembers=in.value<bool>(); hasOrder=in.value<bool>();
    Members held;
    in.vector(held.nodes); in.vector(held.order);
    const auto count=in.value<uint32_t>();
    for (uint32_t i=0;i<count;++i) { const auto node=in.value<peach_node>(); in.vector(held.paths[node]); }
    if (!held.nodes.empty() || !held.order.empty() || count)
      members = std::make_unique<Members>(std::move(held));
  }
};
}
#endif
