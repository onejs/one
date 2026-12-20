#pragma once

#include "core.h"
#include <utility>

namespace peach_core_impl {

template <class Host>
class ClosureDomHost : public Host {
 public:
  template <class... Args>
  explicit ClosureDomHost(peach_core* core, Args&&... args)
      : Host(std::forward<Args>(args)...), core_(core) {}

  const peach_device& device() const override { return core_->active->device; }
  int container() const override { return slotOf(core_, core_->active->container); }
  int root() const override { return slotOf(core_, core_->active->root); }
  int resolve(peach_node node) const override { return slotOf(core_, node); }
  bool live(int slot) const override { return peach_core_impl::live(core_, slot); }
  peach_node handle(int slot) const override { return core_->table->handle(slot); }
  peach_node_kind kind(int slot) const override { return core_->table->slot(slot).kind; }
  bool generated(int slot) const override {
    return core_->table->slot(slot).record->flags & peach_core_scene::kGeneratedRecord;
  }
  const int32_t* integers(int slot) const override { return core_->table->integers(slot); }
  const double* doubles(int slot) const override { return core_->table->doubles(slot); }
  int parent(int slot) const override { return integers(slot)[peach_scene::kParent]; }
  int firstChild(int slot) const override { return integers(slot)[peach_scene::kFirstChild]; }
  int nextSibling(int slot) const override { return integers(slot)[peach_scene::kNextSibling]; }
  std::string_view text(int slot) const override { return core_->cold[slot].text; }
  const peach_core_style::Authored& authoredLayout(int slot) const override {
    return core_->cold[slot].layout();
  }
  bool isScrollContainer(int slot) const override { return peach_core_impl::isScrollContainer(core_, slot); }
  bool hostPlacement(int slot, double& x, double& y) const override {
    return core_->hostPlacement && core_->hostPlacement(handle(slot), x, y);
  }
  bool inTransaction() const override { return core_->active->transaction != nullptr; }
  void requestFrame() override {
    const auto& services = core_->services;
    if (services.request_frame) services.request_frame(services.user, core_->active->surface);
  }
  void settleLayout() override { peach_core_impl::settleLayout(core_); }

 protected:
  peach_core* core_;
};

}  // namespace peach_core_impl
