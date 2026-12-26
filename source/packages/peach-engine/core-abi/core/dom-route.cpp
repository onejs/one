#include "core.h"
#include "css.h"
#include "../peach_core_css.h"
#include "../peach_core_mount.h"

namespace {
#if defined(PEACH_NO_CSS_CASCADE)
uint32_t domFlags(peach_core* core, int slot) {
  const auto entry = core->domListen.find(slot);
  return entry == core->domListen.end() ? 0 : entry->second.flags;
}
#endif

class ClosureRouteTree final : public peach_core_impl::DomRouteTree {
 public:
  explicit ClosureRouteTree(peach_core* core) : core_(core) {}
  int resolve(peach_node node) const override { return peach_core_impl::slotOf(core_, node); }
  int parent(int slot) const override { return core_->table->integers(slot)[peach_scene::kParent]; }
  peach_node handle(int slot) const override { return core_->table->handle(slot); }
  bool element(int slot) const override {
#if defined(PEACH_NO_CSS_CASCADE)
    return domFlags(core_, slot) & PEACH_DOM_LISTEN_ELEMENT;
#else
    return peach_core_impl::cssPointerTarget(core_, slot) == slot;
#endif
  }

 private:
  peach_core* core_;
};
}  // namespace

bool peach_core_impl::domHearsMotion(peach_core* core, int slot) {
  return domHears(core->domListen, ClosureRouteTree(core), slot, PEACH_DOM_MOTION);
}

int peach_core_impl::domPointerTarget(peach_core* core, int slot) {
#if defined(PEACH_NO_CSS_CASCADE)
  ClosureRouteTree tree(core);
  for (; slot >= 0; slot = tree.parent(slot))
    if (tree.element(slot)) return slot;
  return -1;
#else
  return cssPointerTarget(core, slot);
#endif
}

extern "C" void peach_mount_context_menu(peach_core* core, peach_surface surface, peach_node root,
    double x, double y, double time) {
  using namespace peach_core_impl;
  const SurfaceScope scope(core, surface);
  if (!scope) return;
  const auto hit = peach_mount_hit_test_in_root(core, surface, root, x, y);
  const int target = domPointerTarget(core, slotOf(core, hit));
  if (target < 0) return;
  peach_event menu{PEACH_EVENT_CONTEXT_MENU, surface, core->table->handle(target), time};
  menu.data.context_menu = {x, y};
  event(core, menu);
}

extern "C" size_t peach_mount_cursor(peach_core* core, peach_surface surface, peach_node target,
    char* out, size_t cap) {
  using namespace peach_core_impl;
  const SurfaceScope scope(core, surface);
  if (!scope || !target) return 0;
  const int slot = domPointerTarget(core, slotOf(core, target));
  const peach_node element = slot >= 0 ? core->table->handle(slot) : target;
  return element ? peach_node_computed_value(core, element, "cursor", 6, out, cap) : 0;
}

extern "C" size_t peach_dom_route(peach_core* core, peach_node target, uint32_t type, uint32_t flags,
    peach_dom_route_step* out, size_t cap, peach_node related) {
  if (!core) return 0;
  if (flags & PEACH_DOM_ROUTE_BOUNDARY) {
    const peach_core_impl::SurfaceScope scope(core, target ? target : related);
    if (!scope) return 0;
    return peach_core_impl::domRoute(core->domListen, ClosureRouteTree(core), target, type, flags, out, cap, related);
  }
  return peach_core_impl::domRoute(core->domListen, ClosureRouteTree(core), target, type, flags, out, cap, related);
}
