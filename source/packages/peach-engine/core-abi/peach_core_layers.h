#ifndef PEACH_CORE_LAYERS_H_
#define PEACH_CORE_LAYERS_H_

#include "peach_core_mount.h"

#ifdef __cplusplus
extern "C" {
#endif

// one host consumes the surface's layer_tree.h transactions. each visible
// node is promoted; a read with no changes invokes no callback. borrowed
// values live only for the callback, which must not mutate the core.
typedef void (*peach_layers_visit)(void* user, const double* values, size_t count);
// changes to real platform peers and drawn viewports in the layer projection.
// a record with no reasons and no drawn content removes the entry.
typedef struct peach_layer_peer {
  peach_node node;
  peach_node parent;
  uint32_t reasons;
  uint32_t draws_content; // the peer owns a viewport whose descendants all draw, some with an effect
} peach_layer_peer;
typedef void (*peach_layers_peer_visit)(void* user, const peach_layer_peer* peers, size_t count);
static inline uint32_t peach_layers_id(peach_node node) { return (uint32_t)node * 2 + 2; }
peach_status peach_layers_read(peach_core* core, peach_surface surface,
                               peach_layers_visit visit, void* user,
                               peach_layers_peer_visit peers
#ifdef __cplusplus
                               = nullptr
#endif
                               );
// a fresh mount asks for the complete model on its next read.
peach_status peach_layers_reset(peach_core* core, peach_surface surface);
typedef enum peach_layer_live_view_reason {
  PEACH_LAYER_PLATFORM_VIEW = 1u << 0,
  PEACH_LAYER_FIRST_RESPONDER = 1u << 1,
  PEACH_LAYER_ACTIVE_INTERACTION = 1u << 2,
  PEACH_LAYER_PREVIEW = 1u << 3,
} peach_layer_live_view_reason;
// even ids name core nodes; their following odd id is an optional paint backing.
// resolves a core node layer to its current generation.
peach_status peach_layers_node(peach_core* core, uint32_t layer, peach_mount_node* out);

typedef struct peach_layer_accessibility_node {
  peach_node node, parent;
  peach_rect bounds;
  peach_node_kind kind;
  uint32_t named; // a box there for its test id alone, which assistive tech passes over
} peach_layer_accessibility_node;
typedef struct peach_layer_accessibility_revision {
  uint64_t projection, transaction;
  double bounds;
} peach_layer_accessibility_revision;
typedef void (*peach_layers_accessibility_visit)(void* user, const peach_layer_accessibility_node* node);
// visit a drawn scope's virtual elements in traversal order after a layer read.
// bounds are in layout units, on android within the scope root's visible box and
// elsewhere clipped to the surface. real peer subtrees keep
// their own accessibility. a real peer root visits its drawn children.
// an unchanged revision invokes no callback.
peach_status peach_layers_accessibility(peach_core* core, peach_surface surface, peach_node root,
    peach_layer_accessibility_revision* revision, peach_layers_accessibility_visit visit, void* user);

#ifdef __cplusplus
}
#endif
#endif
