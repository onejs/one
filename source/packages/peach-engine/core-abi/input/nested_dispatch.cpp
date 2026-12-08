#include "../core/core.h"

#include "../../native/scene_table.h"

using namespace peach_core_impl;

namespace {
class Host final : public peach::input::NestedScrolling::Host {
 public:
  explicit Host(peach_core* core) : core_(core) {}
  peach_node parent(peach_node node) override {
    const int slot = slotOf(core_, node);
    if (slot < 0) return 0;
    const int parent = core_->table->integers(slot)[peach_scene::kParent];
    return parent < 0 ? 0 : core_->table->handle(parent);
  }
  peach::input::NestedScrolling::Point origin(peach_node node) override {
    const int slot = slotOf(core_, node);
    peach::input::gesture::Frame frame{};
    if (slot >= 0) core_->active->input->frame_of(slot, frame);
    return {frame.left, frame.top};
  }
  void invoke(const peach_nested_scroll_event& event, peach_nested_scroll_result& result) override {
    if (core_->nestedHandler) core_->nestedHandler(core_->nestedUser, &event, &result);
  }

 private:
  peach_core* core_;
};
}  // namespace

void peach_core_impl::nestedRetire(peach_core* core, peach_node node) {
  Host host(core);
  core->active->nested.retire(node, host);
}

peach_status peach_core_impl::inputNestedScroll(void* user, int slot,
    const peach_nested_scroll_event& request, peach_nested_scroll_result& result) {
  auto* core = static_cast<peach_core*>(user);
  auto event = request;
  event.target = core->table->handle(slot);
  Host host(core);
  return core->active->nested.dispatch(event, result, host);
}

extern "C" peach_status peach_core_set_nested_scroll_handler(peach_core* core,
    peach_nested_scroll_handler handler, void* user) {
  if (!core) return PEACH_E_INVALID;
  if (core->active->transaction) return PEACH_E_STATE;
  Host host(core);
  core->active->nested.clear(host);
  core->nestedHandler = handler;
  core->nestedUser = user;
  return PEACH_OK;
}

extern "C" peach_status peach_core_nested_scroll(peach_core* core, const peach_nested_scroll_event* request,
    peach_nested_scroll_result* result) {
  if (!core || !request || !result) return PEACH_E_INVALID;
  if (core->active->transaction) return PEACH_E_STATE;
  const int slot = slotOf(core, request->target);
  if (slot < 0) return PEACH_E_STALE_HANDLE;
  if (!live(core, slot)) return PEACH_E_STATE;
  Host host(core);
  return core->active->nested.dispatch(*request, *result, host);
}
