#pragma once

#include "../peach_core.h"
#include "../../layout/authored_layout.h"
#include <string_view>

namespace peach_core_impl {

class DomTree {
 public:
  virtual ~DomTree() = default;

  virtual const peach_device& device() const = 0;
  virtual int container() const = 0;
  virtual int root() const = 0;
  virtual int resolve(peach_node) const = 0;
  virtual bool live(int slot) const = 0;
  virtual peach_node handle(int slot) const = 0;
  virtual peach_node_kind kind(int slot) const = 0;
  virtual bool generated(int slot) const = 0;
  virtual const int32_t* integers(int slot) const = 0;
  virtual const double* doubles(int slot) const = 0;
  // the document tree, which differs from the scene where a host view adopts a node's children
  virtual int parent(int slot) const = 0;
  virtual int firstChild(int slot) const = 0;
  virtual int nextSibling(int slot) const = 0;
  virtual std::string_view text(int slot) const = 0;
  virtual const peach_core_style::Authored& authoredLayout(int slot) const = 0;
  virtual bool isScrollContainer(int slot) const = 0;
  // where a native view host drew the slot's border box origin in surface coordinates, its own
  // transform excluded; false when the core's layout places it
  virtual bool hostPlacement(int, double&, double&) const { return false; }
  virtual bool inTransaction() const = 0;
  virtual void requestFrame() = 0;
  virtual void settleLayout() = 0;
};

}  // namespace peach_core_impl
