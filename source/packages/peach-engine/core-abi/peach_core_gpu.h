#ifndef PEACH_CORE_GPU_H_
#define PEACH_CORE_GPU_H_

// the gpu-v1 extension (specs/peach/core-abi.md): a surface draws on the host's
// webgpu.h device. peach_core_frame records the scene through graphite into the
// surface's layer backings and sends the render owner a layer tree
// transaction; peach_gpu_compose draws the retained tree into the host's target.

#include <webgpu/webgpu.h>

#include "../native/core/peach_core.h"

#ifdef __cplusplus
extern "C" {
#endif

// from now on the surface records on `device`, and composes into targets of
// `format` (BGRA8Unorm or RGBA8Unorm). the core holds a reference to the device
// until the surface is destroyed or attached again
peach_status peach_gpu_attach(peach_core* core, peach_surface surface, WGPUDevice device,
                              WGPUTextureFormat format);

// applies the layer transactions the surface's frames have sent, samples the
// retained tree's motion at time_ms and draws it into `target`, a texture of the
// surface's pixel size and the attached format with RenderAttachment,
// TextureBinding and CopySrc usage. submits on the device's queue; the host
// presents after it returns
peach_status peach_gpu_compose(peach_core* core, peach_surface surface, WGPUTexture target,
                               double time_ms);
// out is 1 when peach_gpu_compose would draw pixels the last compose did not:
// a frame published since, the retained tree was still moving, or nothing was
// composed since attach. a host acquires and presents a target only then
peach_status peach_gpu_compose_due(peach_core* core, peach_surface surface, uint32_t* out);

// for a host whose render owner composes the tree itself: the layer_tree.h ops
// peach_gpu_compose would apply, each backing texture the host has not been
// given (borrowed until that backing drops or is given again at a new size), and
// the backings dropped since. the host applies them in order instead of calling
// peach_gpu_compose. from then on peach_gpu_compose_due reports only new
// transactions, since the render owner runs the motion. full 1 takes instead
// the ops that rebuild the whole tree and every backing, for a render owner that
// starts its tree over. the arrays stay valid until the next call
typedef struct peach_gpu_transaction {
  const double* ops;
  size_t op_count;
  const uint32_t* backing_ids;
  const WGPUTexture* backing_textures;
  size_t backing_count;
  const uint32_t* dropped;
  size_t dropped_count;
} peach_gpu_transaction;
peach_status peach_gpu_take_transaction(peach_core* core, peach_surface surface,
                                        int full, peach_gpu_transaction* out);
// host view tag whose compositor-owned offset moves a retained scroll backing.
// a zero tag removes the binding.
peach_status peach_gpu_scroll_source(peach_core* core, peach_surface surface, peach_node node,
                                    uint32_t tag);
uint32_t peach_gpu_scroll_projection(peach_core* core, peach_surface surface, uint32_t content);

// content ids are stable client keys, from 2 through UINT32_MAX - 4. binding a live
// node isolates its subtree into a retained backing of that id. inline_only
// keeps its native mount scope while leaving its pixels in the parent. node 0
// releases the binding.
peach_status peach_gpu_content(peach_core* core, peach_surface surface, uint32_t id,
    peach_node node, int inline_only);

// shared layer_tree.h operations for content placement and motion. malformed
// transactions are rejected before publication; no scene pixels are repainted.
peach_status peach_gpu_content_commit(peach_core* core, peach_surface surface, const double* ops, size_t count);

// a platform container can retain its own canvas for this content, applying
// its native transition above the core backing. an unpainted binding returns state.
peach_status peach_gpu_content_compose(peach_core* core, peach_surface surface, uint32_t id, WGPUTexture target);
// moves when the content backing paints or a retained scroll layer changes;
// zero before the first frame. a container canvas recomposes when it changes or resizes
peach_status peach_gpu_content_generation(peach_core* core, peach_surface surface, uint32_t id, uint64_t* out);
// the nearest content binding above node, or zero for the surface's base frame.
peach_status peach_gpu_content_parent(peach_core* core, peach_node node, uint32_t* out);
// borrowed ancestor records from node up to (excluding) content's root, or the
// surface root for content zero. each record has 24 doubles: frame, opacity,
// clip, four radii, corner shape, scroll x/y, zoom, hit bits and a 3x3 matrix.
peach_status peach_gpu_mount_path(peach_core* core, peach_node node, uint32_t content,
                                  const double** out, size_t* count);
// advances when the registered native mount paths or paint order may have changed.
peach_status peach_gpu_mount_revision(peach_core* core, peach_surface surface, uint32_t* out);
// paint-ordered pairs of node and kind (0 native attachment, 1 foreground backing,
// 2 interaction attachment whose subtree must paint above a preceding native view).
// the first visual_count attachments move later sibling subtrees above them.
// remaining attachments own their native subtree without starting a foreground.
// needs_backing is set for paint owned by this content or whose ownership is unknown.
peach_status peach_gpu_mount_order(peach_core* core, peach_surface surface, uint32_t content,
    const peach_node* native_nodes, size_t native_count, size_t visual_count,
    const uint64_t** out, size_t* count, uint32_t* needs_backing);

// an image node showing no resource can show a gpu layer instead: textures the
// client renders on the attached device, as a view backed by a CAMetalLayer
typedef enum peach_gpu_layer_flag {
  // CAMetalLayer.opaque: the layer covers what is under it
  PEACH_GPU_LAYER_OPAQUE = 1,
} peach_gpu_layer_flag;

// the texture the client draws the node's next layer frame into: the node's
// frame times the surface scale in pixels (a drawable's size follows bounds
// times contentsScale), the attached format, RenderAttachment and
// TextureBinding, CopySrc and CopyDst usage. the core keeps two per node and hands out the one
// frames do not draw; it owns them, and the texture stays valid until the
// node's next acquire, its release or another attach. PEACH_E_STATE before
// attach, on an empty frame or while the node shows a resource
peach_status peach_gpu_layer_acquire(peach_core* core, peach_node node, uint32_t flags, WGPUTexture* out);

// frames from the next peach_core_frame draw the texture acquired last over
// the node's box, after the client submitted its passes on the device's
// queue. PEACH_E_STATE when nothing was acquired since the last present
peach_status peach_gpu_layer_present(peach_core* core, peach_node node);
peach_status peach_gpu_layer_clear(peach_core* core, peach_node node);

#ifdef __cplusplus
}
#endif
#endif
