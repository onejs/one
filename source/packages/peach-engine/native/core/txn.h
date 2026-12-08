#ifndef PEACH_CORE_TXN_H_
#define PEACH_CORE_TXN_H_

// the node and transaction calls every link shares (txn.cpp). each link
// defines struct peach_txn, its own peach_txn_begin, peach_txn_commit and
// peach_txn_abandon, where its core takes a commit, `scene` and `table`.

#include "node_table.h"

namespace peach_core_txn {

// the node table transaction inside a link's open transaction, or null
peach_core_scene::Txn* scene(peach_txn* txn);
// the node table a core's surface allocates from, or null for an invalid one.
// `surface` may be rewritten to the table's internal surface id.
peach_core_scene::Table* table(peach_core* core, peach_surface& surface);
peach_core_scene::Table* sceneNodeTable();

}  // namespace peach_core_txn

#endif
