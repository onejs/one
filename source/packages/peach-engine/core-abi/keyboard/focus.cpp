// the closure's surface focus and text controls over the shared native
// implementation (native/core/dom/focus.h)
#include "../core/core.h"
#include "../core/css.h"
#include "../core/dom_host.h"
#include "../mount/stream.h"
#include "../peach_core_dom_text.h"
#include "../peach_core_leaf.h"
#include "../text/text_record.h"
#include "../../native/layout/layout.h"
#include "../../native/text/utf8.h"
#include <cmath>

using namespace peach_core_impl;

namespace {

class ClosureFocusHost final : public ClosureDomHost<FocusHost> {
 public:
  explicit ClosureFocusHost(peach_core* core) : ClosureDomHost(core, core->active->focus, core->domText) {}

  peach_surface surface() const override { return core_->active->surface; }
  double time() const override { return core_->active->time; }
  uint64_t topologyRevision() const override { return core_->topologyRevision; }
  int resolve(peach_node node) const override { return surfaceSlot(core_, node); }
  uint32_t focusFlags(int slot) const override { return core_->cold[slot].focusFlags; }
  int32_t tabIndex(int slot) const override { return core_->cold[slot].tabIndex; }
  void storeFocus(int slot, uint32_t flags, int32_t tabIndex) override {
    auto& cold = core_->cold[slot];
    if (cold.focusFlags != flags || cold.tabIndex != tabIndex) {
      layersTabStopsChanged(core_);
#if defined(__APPLE__)
      layersChanged(core_, slot);
#endif
    }
    cold.focusFlags = flags;
    cold.tabIndex = tabIndex;
  }
  bool disabled(int slot) override {
#ifndef PEACH_NO_CSS_CASCADE
    return cssStyleDisabled(core_, slot);
#else
    (void)slot;
    return false;
#endif
  }
  bool pressable(int slot) const override {
    return peach::recognizers::pressable(core_->active->recognizers, slot);
  }
  void showFocus(int slot, bool visible) override {
#ifndef PEACH_NO_CSS_CASCADE
    cssStyleFocus(core_, slot, visible);
#else
    (void)slot;
    (void)visible;
#endif
    layersFocusMoved(core_);
  }
  void reveal(int slot) override { revealNode(core_, slot); }
  bool copySelection() override { return textSelectionCopy(core_); }
  bool selectionKey(const peach_key_event& key) override { return textSelectionKey(core_, key); }
  bool hostScroll() const override { return core_->active->hostScroll; }
  bool keyScroll(int slot, int axis, ScrollStep step, double sign) override {
    return peach_core_impl::keyScroll(core_, slot, axis, step, sign);
  }
  void emit(const peach_event& value) override { event(core_, value); }
  bool fieldContentChanged(int slot) override {
#ifndef PEACH_NO_CSS_CASCADE
    if (kind(slot) == PEACH_NODE_LEAF && cssStyleFieldMetrics(core_, slot).content)
      return peach_leaf_invalidate(core_, handle(slot)) == PEACH_OK;
#endif
    return false;
  }
  void fieldRowsChanged(int slot, bool created) override {
    if (created) peach_layout_text_policy(slot, peach_layout::kMeasureHost, core_->active->device.scale);
    if (kind(slot) == PEACH_NODE_LEAF) peach_leaf_invalidate(core_, handle(slot));
  }
  bool measuresFields() const override { return core_->leafMeasurer.measures_dom_text; }
};

}  // namespace

void peach_core_impl::focusApply(peach_core* core, int slot, uint32_t flags, int32_t tabIndex) {
  ClosureFocusHost host(core);
  focusApply(host, slot, flags, tabIndex);
}

void peach_core_impl::focusRetire(peach_core* core, int slot) {
  ClosureFocusHost host(core);
  focusRetire(host, slot);
}

void peach_core_impl::focusClear(peach_core* core) {
  ClosureFocusHost host(core);
  focusSet(host, -1, PEACH_FOCUS_ORIGIN_SCRIPT);
}

void peach_core_impl::focusCommitted(peach_core* core) {
  ClosureFocusHost host(core);
  focusCommitted(host);
}

void peach_core_impl::focusPointers(peach_core* core, peach_pointer_phase phase,
    std::span<const peach_pointer_point> points, int hit, double time, size_t queued) {
  ClosureFocusHost host(core);
  focusPointers(host, phase, points, hit, core->active->input->stopped_scroll(), time, core->events, queued);
}

extern "C" peach_status peach_txn_set_focus(peach_txn* txn, peach_node node, const peach_focus_record* record) {
  constexpr uint32_t known = 1023;
  if (!txn || !record || (record->flags & ~known)) return PEACH_E_INVALID;
  if (slotOf(txn->core, node) < 0) return PEACH_E_STALE_HANDLE;
  return txn->txn.payload(kPayloadFocus, node, record->flags, &record->tab_index, sizeof record->tab_index);
}

extern "C" peach_status peach_focus_set(peach_core* core, peach_surface surface, peach_node node,
    peach_focus_origin origin, peach_focus_change* out) {
  const SurfaceScope scope(core, surface);
  if (!scope) return PEACH_E_INVALID;
  ClosureFocusHost host(core);
  return focusRequest(host, node, origin, out);
}

extern "C" peach_node peach_focus_current(peach_core* core, peach_surface surface, uint32_t* visible) {
  const SurfaceScope scope(core, surface);
  if (!scope) return 0;
  if (visible) *visible = core->active->focus.visible;
  return core->active->focus.handle;
}

// uikit can only move to a field or a control that is mounted.
std::array<peach_node, 4> peach_core_impl::layersTabNeighbors(peach_core* core) {
  ClosureFocusHost host(core);
  const auto neighbors = [&](LayerPlatformFact kind) {
    return focusTabNeighbors(host, [&](peach_node node) { return layersHasPlatformFact(core, node, kind); });
  };
  const auto fields = neighbors(LayerPlatformFact::field);
  const auto controls = neighbors(LayerPlatformFact::control);
  return {fields[0], fields[1], controls[0], controls[1]};
}

extern "C" uint32_t peach_focus_tabbable(peach_core* core, peach_node node) {
  if (!core) return 0;
  const int slot = slotOf(core, node);
  if (slot < 0 || !(core->cold[slot].focusFlags & PEACH_FOCUS_FOCUSABLE) ||
      core->cold[slot].tabIndex < 0)
    return 0;
  const SurfaceScope scope(core, core->table->slot(slot).surface);
  ClosureFocusHost host(core);
  return focusTabbable(host, slot);
}

extern "C" peach_status peach_focus_set_client(peach_core* core, const peach_focus_client* client) {
  if (!core) return PEACH_E_INVALID;
  auto& focus = core->active->focus;
  focus.client = client ? *client : peach_focus_client{};
  if (!focus.client.focus) focus.pendingPresses.clear();
  return PEACH_OK;
}

extern "C" peach_status peach_focus_set_native_handler(peach_core* core, peach_focus_native_handler handler,
    void* user) {
  if (!core) return PEACH_E_INVALID;
  core->active->focus.native = handler;
  core->active->focus.nativeUser = user;
  return PEACH_OK;
}

extern "C" peach_status peach_input_close_request(peach_core* core, peach_surface surface, uint32_t* handled) {
  const SurfaceScope scope(core, surface);
  if (!scope || !handled) return PEACH_E_INVALID;
  ClosureFocusHost host(core);
  *handled = inputCloseRequest(host);
  return PEACH_OK;
}

extern "C" peach_status peach_input_key(peach_core* core, peach_surface surface, const peach_key_event* key,
    uint32_t* handled) {
  const SurfaceScope scope(core, surface);
  if (!scope || !key || !handled || key->phase > PEACH_KEY_UP ||
      key->repeat > 1 || key->composing > 1 || (key->key_len && !key->key) || (key->code_len && !key->code) ||
      !validUtf8(key->key, key->key_len) || !validUtf8(key->code, key->code_len) || !std::isfinite(key->time_ms))
    return PEACH_E_INVALID;
  ClosureFocusHost host(core);
  inputKey(host, *key, handled);
  return PEACH_OK;
}

extern "C" size_t peach_dom_text(peach_core* core, peach_node node, peach_dom_text_command command,
    const uint8_t* request, size_t request_size, uint8_t* reply, size_t reply_size) {
  const SurfaceScope scope(core, node);
  const int slot = slotOf(core, node);
  if (slot < 0 || !live(core, slot)) return 0;
  ClosureFocusHost host(core);
  return domText(host, slot, command, request, request_size, reply, reply_size);
}

extern "C" uint32_t peach_dom_text_will_edit(peach_core* core, peach_node node, uint32_t start, uint32_t end,
    peach_dom_edit_kind kind, const uint16_t* data, size_t length) {
  if (!core) return 0;
  const SurfaceScope scope(core, node);
  ClosureFocusHost host(core);
  return domTextWillEdit(host, node, start, end, kind, data, length);
}

extern "C" void peach_dom_text_did_edit(peach_core* core, peach_node node, const uint16_t* value,
    size_t value_length, uint32_t start, uint32_t end, peach_dom_edit_kind kind,
    const uint16_t* data, size_t length) {
  const SurfaceScope scope(core, node);
  if (!scope) return;
  ClosureFocusHost host(core);
  domTextDidEdit(host, slotOf(core, node), value, value_length, start, end, kind, data, length);
}

extern "C" uint32_t peach_dom_text_composition(peach_core* core, peach_node node,
    peach_dom_edit_kind phase, const uint16_t* data, size_t length) {
  if (!core) return 0;
  const SurfaceScope scope(core, node);
  if (!scope) return 0;
  ClosureFocusHost host(core);
  return domTextComposition(host, slotOf(core, node), phase, data, length);
}
