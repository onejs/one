#include <cstddef>
#include <cstdint>

#include "../../peach_core_gpu.h"
#include "../../../native/core/input/shared_input_ring.h"
#include "../../../native/core/peach_core_gesture.h"

using Ref = __externref_t;

extern "C" {
void* peach_webgpu_import(Ref object);
Ref peach_webgpu_ref(const void* handle);
void peach_webgpu_release(void* handle);
WGPUTexture peach_webgpu_canvas_texture(const void* context);

int peach_browser_tree_create(uintptr_t device, int format);
void peach_browser_tree_release(int handle);
int peach_browser_tree_valid(int handle);
void peach_browser_tree_commit_transaction(
    int handle, const uint32_t* dropped, size_t droppedCount,
    const uint32_t* backingIds, const WGPUTexture* backingTextures, size_t backingCount,
    const double* ops, size_t opCount);
int peach_browser_tree_compose_canvas(int handle, const void* canvasContext, double epoch,
                                      uint32_t subtree);
uint32_t peach_browser_tree_state(int handle, uint32_t node, bool update, double x, double y);

peach_wheel_result peach_input_wheel(peach_core* core, peach_surface surface, double x, double y,
                                     double dx, double dy, double time, uint32_t* held);
}

extern "C" peach_status peach_web_gpu_attach(peach_core* core, peach_surface surface,
                                             Ref deviceObject, uint32_t bgra) {
  auto* device = static_cast<WGPUDevice>(peach_webgpu_import(deviceObject));
  if (!device) return PEACH_E_INVALID;
  const peach_status status = peach_gpu_attach(
      core, surface, device,
      bgra ? WGPUTextureFormat_BGRA8Unorm : WGPUTextureFormat_RGBA8Unorm);
  wgpuDeviceRelease(device);
  return status;
}

// returns 1 when composed, 0 when nothing was due, or -peach_status on failure.
extern "C" int peach_web_gpu_compose_canvas(peach_core* core, peach_surface surface,
                                            const void* canvasContext, double timeMs) {
  uint32_t due = 0;
  if (const peach_status check = peach_gpu_compose_due(core, surface, &due); check != PEACH_OK)
    return -int(check);
  if (!due) return 0;
  WGPUTexture target = peach_webgpu_canvas_texture(canvasContext);
  if (!target) return -int(PEACH_E_HOST);
  const peach_status status = peach_gpu_compose(core, surface, target, timeMs);
  wgpuTextureRelease(target);
  return status == PEACH_OK ? 1 : -int(status);
}

// returns 1 when composed, 0 when unpainted (PEACH_E_STATE), or -peach_status on failure.
extern "C" int peach_web_gpu_content_compose_canvas(peach_core* core, peach_surface surface,
                                                    uint32_t id, const void* canvasContext) {
  WGPUTexture target = peach_webgpu_canvas_texture(canvasContext);
  if (!target) return -int(PEACH_E_HOST);
  const peach_status status = peach_gpu_content_compose(core, surface, id, target);
  wgpuTextureRelease(target);
  if (status == PEACH_E_STATE) return 0;
  return status == PEACH_OK ? 1 : -int(status);
}

extern "C" Ref peach_web_gpu_layer_acquire(peach_core* core, peach_node node, uint32_t flags,
                                           uint32_t* outStatus) {
  WGPUTexture texture = nullptr;
  const peach_status status = peach_gpu_layer_acquire(core, node, flags, &texture);
  if (outStatus) *outStatus = uint32_t(status);
  if (status != PEACH_OK || !texture) return __builtin_wasm_ref_null_extern();
  return peach_webgpu_ref(texture);
}

extern "C" int peach_web_gpu_tree_create(Ref deviceObject, uint32_t bgra) {
  auto* device = static_cast<WGPUDevice>(peach_webgpu_import(deviceObject));
  if (!device) return 0;
  const int handle = peach_browser_tree_create(reinterpret_cast<uintptr_t>(device), bgra ? 2 : 1);
  if (!handle) wgpuDeviceRelease(device);
  return handle;
}

extern "C" void peach_web_gpu_tree_release(int handle) { peach_browser_tree_release(handle); }

// hands the surface's layer transaction directly from gpu_surface.cpp into browser_tree.cpp
// inside Wasm without exporting backing textures or copying op arrays through JS.
// returns 1 when committed, 0 when nothing was due, or -peach_status on failure.
extern "C" int peach_web_gpu_commit_browser_tree(peach_core* core, peach_surface surface,
                                                 int treeHandle, int full) {
  if (!peach_browser_tree_valid(treeHandle))
    return -int(treeHandle <= 0 ? PEACH_E_INVALID : PEACH_E_STALE_HANDLE);
  if (!full) {
    uint32_t due = 0;
    if (const peach_status check = peach_gpu_compose_due(core, surface, &due); check != PEACH_OK)
      return -int(check);
    if (!due) return 0;
  }
  peach_gpu_transaction tx{};
  const peach_status status = peach_gpu_take_transaction(core, surface, full, &tx);
  if (status != PEACH_OK) return -int(status);
  peach_browser_tree_commit_transaction(treeHandle, tx.dropped, tx.dropped_count, tx.backing_ids,
                                        tx.backing_textures, tx.backing_count, tx.ops, tx.op_count);
  return 1;
}

extern "C" int peach_web_gpu_tree_compose_canvas(int treeHandle, const void* canvasContext,
                                                 double epochMs, uint32_t subtree) {
  return peach_browser_tree_compose_canvas(treeHandle, canvasContext, epochMs, subtree);
}

extern "C" uint32_t peach_web_gpu_tree_state(int treeHandle, uint32_t node, int update,
                                             double x, double y) {
  return peach_browser_tree_state(treeHandle, node, update != 0, x, y);
}

// one-call rAF tick: advances core frame, commits the transaction into browser_tree when bound,
// and composes into the WebGPU canvas context via peach_webgpu_canvas_texture.
extern "C" int peach_web_gpu_frame_compose(peach_core* core, peach_surface surface,
                                           const void* canvasContext, double timeMs,
                                           int treeHandle, int full) {
  if (const peach_status frame = peach_core_frame(core, surface, timeMs); frame != PEACH_OK)
    return -int(frame);
  if (treeHandle > 0) {
    const int committed = peach_web_gpu_commit_browser_tree(core, surface, treeHandle, full);
    if (committed < 0) return committed;
    return peach_browser_tree_compose_canvas(treeHandle, canvasContext, timeMs, 0);
  }
  return peach_web_gpu_compose_canvas(core, surface, canvasContext, timeMs);
}

// decodes packed shared_input_ring binary records directly into the surface's native PointerArena
// (matching T2b's one-way input ring wire format). returns bit 0 delivered, bit 1 wheel handled,
// or -peach_status on failure.
extern "C" int peach_web_gpu_drain_input(peach_core* core, peach_surface surface,
                                         const double* records, size_t wordCount) {
  if (!core || !records) return -int(PEACH_E_INVALID);
  using namespace peach::input_ring;
  int result = 0;
  size_t at = 0;
  while (at + size_t(kRecordHeaderWords) <= wordCount) {
    const double rawLen = records[at];
    if (!std::isfinite(rawLen) || rawLen < double(kRecordHeaderWords)) break;
    const auto len = size_t(rawLen);
    if (at + len > wordCount) break;
    const int kind = int(records[at + 2]);
    Decoder dec(records + at + kRecordHeaderWords, len - size_t(kRecordHeaderWords));
    if (kind == kKindPointer) {
      PointerRecord rec{};
      if (dec.pointer(rec) && rec.phase >= 0 && rec.phase <= 3) {
        const auto phase = static_cast<peach_pointer_phase>(rec.phase);
        const auto id = static_cast<uint32_t>(rec.pointerId);
        for (const auto& sample : rec.samples) {
          const peach_status st =
              peach_input_pointer(core, surface, PEACH_POINTER_MOVE, id, sample.x, sample.y, sample.now);
          if (st != PEACH_OK && st != PEACH_E_STATE) return -int(st);
          result |= 1;
        }
        const peach_status st = peach_input_pointer(
            core, surface, phase, id, rec.finalSample.x, rec.finalSample.y, rec.finalSample.now);
        if (st != PEACH_OK && st != PEACH_E_STATE) return -int(st);
        result |= 1;
      }
    } else if (kind == kKindWheel) {
      WheelRecord rec{};
      if (dec.wheel(rec)) {
        uint32_t held = rec.flags;
        const peach_wheel_result wheel = peach_input_wheel(
            core, surface, rec.x, rec.y, rec.deltaX, rec.deltaY, rec.timestamp, &held);
        result |= 1;
        if (wheel != PEACH_WHEEL_PASSED) result |= 2;
      }
    }
    at += len;
  }
  return result;
}
