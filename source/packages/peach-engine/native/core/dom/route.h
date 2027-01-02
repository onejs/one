#pragma once

// the DOM handler records each core keeps by slot and the capture and bubble
// route over them (peach_core_dom_route.h), shared by every core

#include "../peach_core_dom_route.h"
#include <unordered_map>

extern "C" peach_status peach_txn_dom_listen(peach_txn*, peach_node, peach_node parent,
    peach_node owner, peach_node after, uint32_t flags, const peach_dom_listen*);

namespace peach_core_impl {

// a node's DOM handlers and the node its events reach next when that is not
// its scene parent
struct DomListen {
  peach_dom_listen listen{};
  peach_node parent = 0;
  // a presented dialog's or popover's DOM parent and the sibling before it
  peach_node owner = 0, after = 0;
  uint32_t flags = 0;
};
using DomListens = std::unordered_map<int32_t, DomListen>;

// whether the element's own capture or bubble listeners changed
bool domListenApply(DomListens&, int slot, uint32_t flags, const uint8_t* bytes, size_t length);
// the routed types the element's own listeners handle, capture or bubble
uint32_t domOwnListen(const DomListens&, int slot);
void domListenReact(DomListens&, int slot, uint32_t capture, uint32_t bubble);

// the tree a route walks: a node's slot (negative when stale), a slot's scene
// parent and a slot's node
class DomRouteTree {
 public:
  virtual int resolve(peach_node) const = 0;
  virtual int parent(int slot) const = 0;
  virtual peach_node handle(int slot) const = 0;
  virtual bool element(int slot) const = 0;
};

// whether a node or anything its events reach handles the type
bool domHears(const DomListens&, const DomRouteTree&, int slot, uint32_t type);

size_t domRoute(const DomListens&, const DomRouteTree&, peach_node target, uint32_t type,
    uint32_t flags, peach_dom_route_step* out, size_t cap, peach_node related);

}  // namespace peach_core_impl
