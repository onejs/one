#include "../../native/core/vector/vector.h"
#include "../core/core.h"

extern "C" peach_status peach_txn_set_vector(peach_txn* txn, peach_node node, const uint8_t* bytes, size_t length) {
#ifdef PEACH_NO_CSS_CASCADE
  constexpr bool allowSource = false;
#else
  constexpr bool allowSource = true;
#endif
  if (!txn || !peach_vector::valid(bytes, length, allowSource)) return PEACH_E_INVALID;
  const int slot = peach_core_impl::slotOf(txn->core, node);
  if (slot < 0) return PEACH_E_STALE_HANDLE;
  if (txn->core->table->slot(slot).kind != PEACH_NODE_VECTOR) return PEACH_E_INVALID;
  return txn->txn.payload(peach_core_impl::kPayloadVector, node, 0, bytes, length);
}
extern "C" peach_status peach_vector_read(peach_core* core, peach_node node, const uint8_t** bytes, size_t* length, uint64_t* revision) {
  if (!core || !bytes || !length || !revision) return PEACH_E_INVALID;
  const int slot = peach_core_impl::slotOf(core, node);
  if (slot < 0) return PEACH_E_STALE_HANDLE;
  if (core->table->slot(slot).kind != PEACH_NODE_VECTOR) return PEACH_E_INVALID;
  const auto& data = core->cold[slot];
  const auto& vec = data.vector();
  *bytes = vec.data(); *length = vec.size(); *revision = data.vectorRevision();
  return PEACH_OK;
}
