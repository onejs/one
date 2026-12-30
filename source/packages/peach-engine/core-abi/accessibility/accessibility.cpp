// the closure's accessibility records over the shared native computation
// (native/core/dom/accessibility.h)
#include "accessibility.h"
#include "../core/core.h"
#include "../core/dom_host.h"
#include "../mount/stream.h"
#include "../text/text_record.h"
#include "../../native/core/accessibility/accessibility_record.h"
#include "../../native/core/dom/accessibility.h"
#include "../../native/scene_table.h"
#include <algorithm>
#include <cstring>

using namespace peach_core_impl;

namespace {

class ClosureAccessibilityHost final : public ClosureDomHost<AccessibilityHost> {
 public:
  explicit ClosureAccessibilityHost(peach_core* core) : ClosureDomHost(core) {}

  peach_core* core() const override { return core_; }
  const std::vector<uint8_t>& accessibility(int slot) const override { return core_->cold[slot].accessibility(); }
  bool paragraph(int slot, std::string_view& text) const override {
    const auto* record = textRecord(core_, slot);
    if (!record) return false;
    text = {record->utf8, record->len};
    return true;
  }
  void performed(peach_node node, uint32_t action) override {
    peach_event value{PEACH_EVENT_ACCESSIBILITY_ACTION, core_->active->surface, node, core_->active->time};
    std::memcpy(&value.data, &action, sizeof action);
    event(core_, value);
    if (core_->services.request_frame) core_->services.request_frame(core_->services.user, core_->active->surface);
  }
  AccessibilityIndex& index() const override { return core_->active->accessibilityIndex; }
  // neither ever falls, so their sum is new after a change to either
  uint64_t recordsRevision() const override { return core_->topologyRevision + core_->accessibilityRevision; }
};

int resolve(peach_core* core, peach_node node) {
  const int slot = core ? slotOf(core, node) : -1;
  return slot >= 0 && live(core, slot) ? slot : -1;
}

}  // namespace

void peach_core_impl::accessibilityApply(peach_core* core, int slot, const uint8_t* bytes, size_t length) {
  const auto& cur = core->cold[slot].accessibility();
  if (cur.size() == length && std::equal(cur.begin(), cur.end(), bytes)) return;
  auto& rare = core->cold[slot].ensureRare();
  rare.accessibility.assign(bytes, bytes + length);
  ++rare.accessibilityRevision;
  ++core->accessibilityRevision;
  layersChanged(core, slot);
}
extern "C" peach_status peach_txn_set_accessibility(peach_txn* txn, peach_node node, const void* record, size_t len) {
  if (!txn || !record) return PEACH_E_INVALID;
  if (slotOf(txn->core, node) < 0) return PEACH_E_STALE_HANDLE;
  const auto* bytes = static_cast<const uint8_t*>(record);
  if (peach::accessibility::wire::validate(bytes, len) != PEACH_OK) return PEACH_E_INVALID;
  return txn->txn.payload(kPayloadAccessibility, node, 0, bytes, len);
}
extern "C" peach_status peach_accessibility_read(peach_core* core, peach_node node, peach_accessibility_record* out) {
  const SurfaceScope scope(core, node);
  if (!core || !out) return PEACH_E_INVALID;
  const int slot = resolve(core, node);
  if (slot < 0) return PEACH_E_STALE_HANDLE;
  const ClosureAccessibilityHost host(core);
  return accessibilityRead(host, slot, out);
}
extern "C" peach_status peach_accessibility_action_read(peach_core* core, peach_node node, uint32_t action,
    peach_accessibility_action* out) {
  if (!core || !out) return PEACH_E_INVALID;
  const int slot = resolve(core, node);
  if (slot < 0) return PEACH_E_STALE_HANDLE;
  const ClosureAccessibilityHost host(core);
  return accessibilityActionRead(host, slot, action, out);
}
extern "C" size_t peach_accessibility_record_bytes(peach_core* core, peach_node node, uint8_t* out,
    size_t cap) {
  const SurfaceScope scope(core, node);
  const int slot = resolve(core, node);
  if (slot < 0) return 0;
  const ClosureAccessibilityHost host(core);
  return accessibilityRecordBytes(host, slot, out, cap);
}
extern "C" size_t peach_accessibility_label(peach_core* core, peach_node node, char* out, size_t cap) {
  const SurfaceScope scope(core, node);
  const int slot = resolve(core, node);
  if (slot < 0) return 0;
  const ClosureAccessibilityHost host(core);
  return accessibilityLabel(host, slot, out, cap);
}
extern "C" size_t peach_accessibility_description(peach_core* core, peach_node node, char* out, size_t cap) {
  const SurfaceScope scope(core, node);
  const int slot = resolve(core, node);
  if (slot < 0) return 0;
  const ClosureAccessibilityHost host(core);
  return accessibilityDescription(host, slot, out, cap);
}
extern "C" size_t peach_accessibility_text(peach_core* core, peach_node node, char* out, size_t cap) {
  const SurfaceScope scope(core, node);
  const int slot = resolve(core, node);
  if (slot < 0) return 0;
  const ClosureAccessibilityHost host(core);
  return accessibilityText(host, slot, out, cap);
}
extern "C" void peach_accessibility_live_content(peach_core* core, peach_node node,
    peach_accessibility_text_visitor visit, void* user) {
  const SurfaceScope scope(core, node);
  const int slot = resolve(core, node);
  if (slot < 0 || !visit) return;
  const ClosureAccessibilityHost host(core);
  accessibilityLiveContent(host, slot, visit, user);
}
extern "C" size_t peach_accessibility_live_text(peach_core* core, peach_node node, char* out, size_t cap) {
  const SurfaceScope scope(core, node);
  const int slot = resolve(core, node);
  if (slot < 0) return 0;
  const ClosureAccessibilityHost host(core);
  return accessibilityLiveText(host, slot, out, cap);
}
extern "C" size_t peach_accessibility_relation(peach_core* core, peach_node node, uint32_t relation, peach_node* out,
    size_t cap) {
  const SurfaceScope scope(core, node);
  const int slot = resolve(core, node);
  if (slot < 0) return 0;
  const ClosureAccessibilityHost host(core);
  return accessibilityRelation(host, slot, relation, out, cap);
}
extern "C" size_t peach_accessibility_order(peach_core* core, peach_node node, peach_node* out, size_t cap) {
  const SurfaceScope scope(core, node);
  const int slot = resolve(core, node);
  if (slot < 0) return 0;
  const ClosureAccessibilityHost host(core);
  return accessibilityOrder(host, slot, out, cap);
}
extern "C" peach_status peach_accessibility_perform(peach_core* core, peach_node node, uint32_t action) {
  const SurfaceScope scope(core, node);
  if (!core) return PEACH_E_INVALID;
  const int slot = resolve(core, node);
  if (slot < 0) return PEACH_E_STALE_HANDLE;
  ClosureAccessibilityHost host(core);
  return accessibilityPerform(host, slot, action);
}
void peach_core_impl::interactionApply(peach_core* core, int slot, uint32_t flags, const uint8_t* bytes,
    size_t length) {
  interactionApply(core->interactionTags, slot, flags, bytes, length);
}
extern "C" peach_status peach_txn_set_interaction(peach_txn* txn, peach_node node, uint32_t flags, const void* id,
    size_t len) {
  if (!txn || interactionValidate(flags, id, len) != PEACH_OK) return PEACH_E_INVALID;
  if (slotOf(txn->core, node) < 0) return PEACH_E_STALE_HANDLE;
  return txn->txn.payload(kPayloadInteraction, node, flags, id, len);
}
extern "C" peach_interaction_source peach_interaction_target(peach_core* core, peach_node node, char* out,
    size_t cap, size_t* len) {
  if (len) *len = 0;
  const SurfaceScope scope(core, node);
  const int slot = resolve(core, node);
  if (slot < 0) return PEACH_INTERACTION_SOURCE_NONE;
  const ClosureAccessibilityHost host(core);
  return interactionTarget(host, core->interactionTags, slot, out, cap, len);
}

bool peach_core_impl::accessibilityTextRuns(peach_core* core, int slot) {
  auto& table = *core->table;
  if (table.slot(slot).kind == PEACH_NODE_TEXT) return false;
  const auto next = [&](int at) { return table.integers(at)[peach_scene::kNextSibling]; };
  const int first = table.integers(slot)[peach_scene::kFirstChild];
  if (first < 0 || next(first) < 0) return false;
  for (int child = first; child >= 0; child = next(child))
    if (table.slot(child).kind != PEACH_NODE_TEXT) return false;
  peach_accessibility_record record{};
  return peach_accessibility_read(core, table.handle(slot), &record) == PEACH_OK && !record.role &&
      !record.label.len && !record.action_count &&
      !(record.flags & (PEACH_ACCESSIBILITY_HIDDEN | PEACH_ACCESSIBILITY_EXCLUDED));
}
