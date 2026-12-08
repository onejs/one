#include "polyline.h"
#include "record.h"
#include <cmath>
#include <cstring>
#include <unordered_map>

namespace {
struct Line : StoredPolyline {
  uint64_t revision = 0;
};
}
struct peach_core_impl::Polylines { std::unordered_map<int, Line> nodes; uint64_t revision = 0; };

void peach_core_impl::polylinesDestroy(Polylines* lines) { delete lines; }
void peach_core_impl::polylineRetire(peach_core* core, int slot) {
  if (core->polylines) core->polylines->nodes.erase(slot);
}
void peach_core_impl::polylineApply(peach_core* core, int slot, const uint8_t* bytes, size_t length) {
  if (!length) { polylineRetire(core, slot); return; }
  if (!core->polylines) core->polylines = new Polylines;
  auto& line = core->polylines->nodes[slot];
  line.assign(bytes);
  line.revision = ++core->polylines->revision;
}
peach_polyline peach_core_impl::polylineRead(peach_core* core, int slot, uint64_t* revision) {
  if (!core->polylines) return {};
  const auto found = core->polylines->nodes.find(slot);
  if (revision && found != core->polylines->nodes.end()) *revision = found->second.revision;
  return found == core->polylines->nodes.end() ? peach_polyline{} : found->second.props;
}
extern "C" peach_status peach_txn_set_polyline(peach_txn* txn, peach_node node, const peach_polyline* line) {
  if (!txn || !line) return PEACH_E_INVALID;
  const int slot = peach_core_impl::slotOf(txn->core, node);
  if (slot < 0) return PEACH_E_STALE_HANDLE;
  if (txn->core->table->slot(slot).kind != PEACH_NODE_BOX) return PEACH_E_INVALID;
  if (!validPolyline(*line)) return PEACH_E_INVALID;
  const auto bytes = copyPolyline(*line);
  return txn->txn.payload(peach_core_impl::kPayloadPolyline, node, 0, bytes.data(), bytes.size());
}
extern "C" peach_status peach_polyline_read(peach_core* core, peach_node node, peach_polyline* out) {
  if (!core || !out) return PEACH_E_INVALID;
  const int slot = peach_core_impl::slotOf(core, node);
  if (slot < 0) return PEACH_E_STALE_HANDLE;
  *out = peach_core_impl::polylineRead(core, slot);
  return PEACH_OK;
}
