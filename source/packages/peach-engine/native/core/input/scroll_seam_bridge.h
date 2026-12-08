#ifndef PEACH_CORE_INPUT_SCROLL_SEAM_BRIDGE_H_
#define PEACH_CORE_INPUT_SCROLL_SEAM_BRIDGE_H_

// Native owner unifying scroll slot transport, tenant/remote scroll mirroring,
// scroll binding/scene/tracker/event/chrome-state coordination, and shell/
// tenant/local gesture-seam channels over shared memory.
// Replaces render-worker/scroll-slot-transport.ts,
// engine/native-scroll-controller.ts, render-worker/shell-gesture-seam-channel.ts,
// render-worker/scroll-mirror-tenant.ts, render-worker/gesture-seam-protocol.ts,
// engine/scroll-physics-native.ts, render-worker/scroll-mirror-remote.ts,
// render-worker/tenant-gesture-seam-channel.ts, render-worker/shellScrollContract.ts,
// render-worker/scroll-binding-client.ts, engine/native-scroll-scene.ts,
// render-worker/local-gesture-seam.ts, engine/native-scroll-momentum.ts,
// engine/native-scroll-geometry.ts, engine/native-scroll-personality.ts,
// engine/native-scroll-tree.ts, render-worker/scroll-mirror-entry.ts,
// engine/native-scroll-tracker.ts, engine/native-scroll-events.ts,
// render-worker/shell-scroll-observer.ts, and engine/native-scroll-chrome-state.ts.

#include <cstdint>
#include <span>
#include <vector>

#include "../../animation/shell_animated_slots.h"

namespace peach::scroll {

struct ScrollSlotMirrorEntry {
  uint32_t surface_hash = 0;
  uint32_t generation = 0;
  int32_t node_id = 0;
  int32_t scene_slot = -1;
  int32_t slot_x = -1;
  int32_t slot_y = -1;
  int32_t slot_version = -1;
  int32_t slot_sample_time = -1;
  int32_t slot_refresh_progress = -1;
  int32_t slot_refresh_holding = -1;
  int32_t slot_android_edge = -1;
  double content_w = 0.0;
  double content_h = 0.0;
  double viewport_w = 0.0;
  double viewport_h = 0.0;
  uint32_t flags = 0;
};

struct ScrollPresentationRow {
  int32_t scene_slot = -1;
  uint32_t surface_hash = 0;
  double offset_x = 0.0;
  double offset_y = 0.0;
  double sample_time_ms = 0.0;
  double refresh_progress = 0.0;
  double refresh_holding = 0.0;
  double android_edge = 0.0;
  bool has_effect = false;
};

struct ScrollChromeState {
  int32_t scene_slot = -1;
  double offset_x = 0.0;
  double offset_y = 0.0;
  bool dragging = false;
  bool momentum = false;
  bool refreshing = false;
};

class ScrollSeamBridge {
 public:
  void bindArena(peach::animation::SharedSlotArena arena);

  bool upsertMirror(const ScrollSlotMirrorEntry& entry);
  bool retireMirror(uint32_t surface_hash, uint32_t generation, int32_t node_id);
  void retireSurface(uint32_t surface_hash, uint32_t keep_generation = 0);

  bool writeScrollOffset(uint32_t surface_hash, uint32_t generation, int32_t node_id,
                         double x, double y, double sample_time_ms);
  bool readScrollOffset(uint32_t surface_hash, uint32_t generation, int32_t node_id,
                        double& out_x, double& out_y) const;
  bool hasMirror(uint32_t surface_hash, uint32_t generation, int32_t node_id) const;

  void collectPresentations(std::vector<ScrollPresentationRow>& out) const;
  uint32_t applyPresentationsToScene();

  void updateChromeState(const ScrollChromeState& state);
  bool readChromeState(int32_t scene_slot, ScrollChromeState& out) const;

  void bindSurfaceMirrorPair(uint32_t surface_hash, double mirror_tracker, double mirror_surface);
  void unbindSurfaceMirrorPair(uint32_t surface_hash);
  bool resolveSurfaceMirrorPair(uint32_t surface_hash, double& out_tracker,
                                double& out_surface) const;

  uint32_t activeMirrorCount() const { return static_cast<uint32_t>(mirrors_.size()); }
  void reset();

 private:
  struct SurfaceMirrorPair {
    uint32_t surface_hash = 0;
    double mirror_tracker = 0.0;
    double mirror_surface = 0.0;
  };
  ScrollSlotMirrorEntry* findMirror(uint32_t surface_hash, uint32_t generation, int32_t node_id);
  const ScrollSlotMirrorEntry* findMirror(uint32_t surface_hash, uint32_t generation,
                                          int32_t node_id) const;

  peach::animation::SharedSlotArena arena_{};
  std::vector<ScrollSlotMirrorEntry> mirrors_;
  std::vector<ScrollChromeState> chrome_states_;
  std::vector<SurfaceMirrorPair> surface_mirror_pairs_;
};

ScrollSeamBridge& scrollSeamBridge();

}  // namespace peach::scroll

#endif  // PEACH_CORE_INPUT_SCROLL_SEAM_BRIDGE_H_
