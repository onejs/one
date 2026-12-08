#ifndef PEACH_CORE_ACCESSIBILITY_H_
#define PEACH_CORE_ACCESSIBILITY_H_
#include "peach_core.h"
#include "accessibility/record_types.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct peach_accessibility_action {
  peach_accessibility_string name, label;
} peach_accessibility_action;

peach_status peach_txn_set_accessibility(peach_txn* txn, peach_node node, const void* bytes, size_t len);
peach_status peach_accessibility_read(peach_core* core, peach_node node, peach_accessibility_record* out);
// the node's record as peach_txn_set_accessibility takes it, copied up to cap;
// returns its length
size_t peach_accessibility_record_bytes(peach_core* core, peach_node node, uint8_t* out, size_t cap);
size_t peach_accessibility_label(peach_core* core, peach_node node, char* out, size_t cap);
size_t peach_accessibility_description(peach_core* core, peach_node node, char* out, size_t cap);
size_t peach_accessibility_text(peach_core* core, peach_node node, char* out, size_t cap);
typedef void (*peach_accessibility_text_visitor)(void*, peach_node, peach_accessibility_string);
void peach_accessibility_live_content(peach_core*, peach_node, peach_accessibility_text_visitor, void*);
size_t peach_accessibility_live_text(peach_core*, peach_node, char*, size_t);
size_t peach_accessibility_relation(peach_core* core, peach_node node, uint32_t relation, peach_node* out, size_t cap);
size_t peach_accessibility_order(peach_core* core, peach_node node, peach_node* out, size_t cap);
peach_status peach_accessibility_action_read(peach_core* core, peach_node node, uint32_t action,
    peach_accessibility_action* out);
peach_status peach_accessibility_perform(peach_core* core, peach_node node, uint32_t action);

// a node's interaction target for performance spans: its data-one-id utf8,
// with PEACH_INTERACTION_IGNORE for data-one-ignore. an empty id without the
// flag clears it.
enum { PEACH_INTERACTION_IGNORE = 1 };
peach_status peach_txn_set_interaction(peach_txn* txn, peach_node node, uint32_t flags, const void* id, size_t len);
typedef enum peach_interaction_source {
  PEACH_INTERACTION_SOURCE_NONE = 0,
  PEACH_INTERACTION_SOURCE_ONE_ID = 1,
  PEACH_INTERACTION_SOURCE_ID = 2,
  PEACH_INTERACTION_SOURCE_TEST_ID = 3,
  PEACH_INTERACTION_SOURCE_IGNORED = 4,
} peach_interaction_source;
// resolves the target of an interaction on a node from it and its ancestors:
// the nearest data-one-id, else the nearest id react did not generate, else the
// nearest data-testid or testID. a data-one-ignore on any of them ignores it.
// copies the target into out when it fits and sets *len to its byte length.
peach_interaction_source peach_interaction_target(peach_core* core, peach_node node, char* out, size_t cap,
    size_t* len);

static inline uint32_t peach_event_accessibility_action(const peach_event* event) {
  return ((const uint32_t*)&event->data)[0];
}

#ifdef __cplusplus
}
#endif
#endif
