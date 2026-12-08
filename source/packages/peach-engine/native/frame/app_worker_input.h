#ifndef PEACH_FRAME_APP_WORKER_INPUT_H_
#define PEACH_FRAME_APP_WORKER_INPUT_H_

// Native app-worker input ring drainer and touch/pointer/scroll/responder
// dispatcher (implemented in native/peach/core/input/app_worker_input.cpp).
// Replaces render-worker/input-ring-host.ts (per-frame paths),
// worker-input-host.ts, worker-handlers/input-bridge.ts,
// host-input-receiver.ts, worker-input-runtime.ts, local-edge-swipe.ts,
// tenant-edge-swipe-commit-channel.ts, tenant-form-sheet-commit-channel.ts,
// engine/touch/responder-delivery.ts, engine/touch/pan-responder-host.ts,
// and engine/touch/native-touch-bank.ts.

#include "../core/input/input_ring_host.h"
#include "../core/peach_core.h"
#include "../core/value_codec.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace peach::input {

struct TenantAuxSurfaceConfig {
  uint32_t surface_hash = 0;
  uint32_t generation = 0;
  peach_node root_node = PEACH_NODE_NONE;
  double width = 0.0;
  double height = 0.0;
  int mirror_surface = 0;
  bool active = false;
};

struct TenantDrainReceipt {
  int status_mask = 0;
  int rings_drained = 0;
  bool woke_scroll = false;
  bool woke_frame = false;
  bool pointer_idle = false;
};

struct TenantPointerSample {
  int pointer_id = 0;
  int phase = 0;
  int pointer_type = 0;
  int buttons = 0;
  double x = 0.0;
  double y = 0.0;
  double time_ms = 0.0;
  double delivery_epoch = 0.0;
};

struct TenantWheelSample {
  double x = 0.0;
  double y = 0.0;
  double delta_x = 0.0;
  double delta_y = 0.0;
  int phase = 0;
  double time_ms = 0.0;
};

struct TenantResponderTouch {
  int touch_id = 0;
  int phase = 0;
  peach_node target = PEACH_NODE_NONE;
  double page_x = 0.0;
  double page_y = 0.0;
  double location_x = 0.0;
  double location_y = 0.0;
  double timestamp_ms = 0.0;
};

// Registers or removes a reader ring handle bound at worker boot.
void bindTenantInputRing(int handle, double time_origin_ms);
void unbindTenantInputRing(int handle);

// Drains every bound reader ring at the top of peach_app_frame, delivering
// fence -1 records in order (contract with page-host b116088) and advancing
// aux pointer holds.
TenantDrainReceipt drainTenantInputRings(double now_ms, double pointer_wait_ms);

void bindReactEventMethods(const uint8_t* methods);

// queues the node's `prop` handler with `argument` as its only parameter
bool deliverNodeHandler(peach_node node, std::string_view prop,
                        const peach::services::Value* argument);
// queues the node's `prop` handler with a direct React synthetic event of
// `type` around `nativeEvent`, which gains the node's tag as its target
bool deliverReactEvent(peach_node node, std::string_view prop, const char* type,
                       peach::services::Value nativeEvent, double time_ms);

// Delivers queued app-surface sceneEvents (press, responder/raw touch, pan,
// scroll, layout) directly into React node handlers via peach_commit.
bool flushAppSceneEvents();

// Aux surface registration for tenant pointer/scroll routing.
void configureTenantAuxSurface(const TenantAuxSurfaceConfig& config);
void clearTenantAuxSurface(uint32_t surface_hash);
const TenantAuxSurfaceConfig* findTenantAuxSurface(uint32_t surface_hash);

// Direct native dispatch for pointer, wheel, scroll controls, and RN responder.
int dispatchTenantPointer(uint32_t surface_hash, const TenantPointerSample& sample);
int dispatchTenantWheel(uint32_t surface_hash, const TenantWheelSample& sample);
bool dispatchTenantScrollControl(uint32_t surface_hash, int32_t scroll_slot, int command,
                                 double arg0, double arg1);
bool deliverResponderTouch(uint32_t surface_hash, const TenantResponderTouch& touch);
bool deliverPanResponder(uint32_t surface_hash, const TenantResponderTouch& touch,
                         double dx, double dy, double vx, double vy);

// Local edge-swipe and form-sheet commit channel handoff into native controllers.
bool commitTenantEdgeSwipe(uint32_t surface_hash, int direction, double progress,
                           double velocity, bool completed);
bool commitTenantFormSheet(uint32_t surface_hash, int detent, double offset, bool dismissed);

// Input ring state queries and accessibility root metadata.
bool hasActiveTenantPointer();
void setTenantAccessibilityRoot(int root_slot, uint32_t root_generation);
void resetTenantInputState();

}  // namespace peach::input

#endif  // PEACH_FRAME_APP_WORKER_INPUT_H_
