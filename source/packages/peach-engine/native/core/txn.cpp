#include "txn.h"

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#define PEACH_TXN_EXPORT EMSCRIPTEN_KEEPALIVE
#else
#define PEACH_TXN_EXPORT
#endif

using peach_core_txn::scene;

extern "C" PEACH_TXN_EXPORT peach_status peach_node_create(peach_core* core, peach_surface surface,
                                                           peach_node_kind kind, peach_node* out) {
  if (!out) return PEACH_E_INVALID;
  *out = PEACH_NODE_NONE;
  if (kind < PEACH_NODE_BOX || kind > PEACH_NODE_VECTOR) return PEACH_E_INVALID;
  auto* nodes = peach_core_txn::table(core, surface);
  if (!nodes) return PEACH_E_INVALID;
  *out = nodes->handle(nodes->allocateLive(kind, surface));
  return PEACH_OK;
}

extern "C" PEACH_TXN_EXPORT peach_status peach_txn_create(peach_txn* txn, peach_node_kind kind,
                                                          peach_node* out) {
  auto* staged = scene(txn);
  return staged ? staged->create(kind, out) : PEACH_E_INVALID;
}

extern "C" peach_status peach_txn_reserve(peach_txn* txn, size_t count) {
  auto* staged = scene(txn);
  if (!staged) return PEACH_E_INVALID;
  staged->reserve(count);
  return PEACH_OK;
}

extern "C" PEACH_TXN_EXPORT peach_status peach_txn_insert(peach_txn* txn, peach_node parent,
                                                          peach_node child, peach_node before) {
  auto* staged = scene(txn);
  return staged ? staged->insert(parent, child, before) : PEACH_E_INVALID;
}

extern "C" PEACH_TXN_EXPORT peach_status peach_txn_remove(peach_txn* txn, peach_node child) {
  auto* staged = scene(txn);
  return staged ? staged->remove(child) : PEACH_E_INVALID;
}

extern "C" PEACH_TXN_EXPORT peach_status peach_txn_release(peach_txn* txn, peach_node node) {
  auto* staged = scene(txn);
  return staged ? staged->release(node) : PEACH_E_INVALID;
}

extern "C" PEACH_TXN_EXPORT peach_status peach_txn_apply(peach_txn* txn,
                                                         const peach_command* commands,
                                                         size_t count) {
  auto* staged = scene(txn);
  return staged ? staged->apply(commands, count) : PEACH_E_INVALID;
}
