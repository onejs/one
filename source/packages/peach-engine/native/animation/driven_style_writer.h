#ifndef PEACH_ANIMATION_DRIVEN_STYLE_WRITER_H_
#define PEACH_ANIMATION_DRIVEN_STYLE_WRITER_H_

// Native owner for mapper writer lifecycle, driven-style leases/retirements,
// direct scene-table animated prop batch writes, and Reanimated layout
// transition/exiting retention hooks.
// Replaces engine/animated-driven-style-writer.ts,
// engine/animated-driven-style.ts, engine/native-reanimated-layout.ts,
// engine/native-reanimated-retention.ts, engine/native-reanimated-module.ts,
// engine/reanimated-layout-host.ts, engine/native-worklet-lowering.ts,
// engine/layout-animation-owner.ts, engine/nativeReanimatedContract.ts,
// render-worker/layout-animation-bridge.ts,
// render-worker/nativeReanimatedCSSContract.ts,
// render-worker/shell-worker-worklets.ts, and
// render-worker/tenant-worklet-sender.ts.

#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace peach::animation {

enum StyleLeaseFamilyId : uint32_t {
  kLeaseFamilyMapper = 1,
  kLeaseFamilyReanimatedCss = 2,
  kLeaseFamilyNativeAnimated = 3,
  kLeaseFamilyLayoutAnimation = 4,
  kLeaseFamilyScreenTransition = 5,
};

enum class WriterPlaybackState : uint8_t {
  kIdle = 0,
  kBackground = 1,
  kBlocking = 2,
};

struct StyleLeaseOwner {
  uint32_t family_id = 0;
  uint64_t owner_id = 0;
  uint32_t generation = 0;

  bool operator==(const StyleLeaseOwner&) const = default;
};

struct StyleLeaseRef {
  StyleLeaseOwner owner{};
  uint64_t version = 0;
  double anchor_top = 0.0;
  bool has_anchor_top = false;
  std::vector<uint32_t> field_ids;
};

struct StyleLeaseRetirement {
  StyleLeaseOwner owner{};
  uint64_t through_version = 0;
  std::vector<uint32_t> field_ids;
  bool closed = false;
};

struct AnimatedPropEntry {
  uint32_t field_id = 0;
  uint8_t value_kind = 0;  // 0 number, 1 color argb, 2 string/other
  double number_value = 0.0;
  uint32_t color_argb = 0;
  bool is_host_prop = false;
  bool is_visibility_prop = false;
  bool is_scroll_mirror_prop = false;
  bool is_text_prop = false;
};

struct AnimatedPropsTargetBatch {
  int32_t scene_slot = -1;
  uint32_t generation = 0;
  uint32_t flags = 0;
  const StyleLeaseRef* lease = nullptr;
  std::span<const AnimatedPropEntry> entries;
};

struct AppliedPropsReceipt {
  bool changed = false;
  bool layout_affecting = false;
  bool visibility_affecting = false;
  bool scroll_mirror_affecting = false;
  bool text_affecting = false;
  int32_t lease_handle = 0;
};

struct WriterRetirementNotice {
  int32_t scene_slot = -1;
  StyleLeaseRetirement retirement{};
  bool drop_target = false;
};

bool leaseCoveredByRetirement(const StyleLeaseRef& lease,
                              const StyleLeaseRetirement& retirement);

class DrivenStyleWriter {
 public:
  int32_t startWriter(int32_t mapper_id, std::span<const int32_t> input_slots,
                      std::span<const int32_t> output_slots);
  void stopWriter(int32_t mapper_id);
  void releaseWriter(int32_t writer_handle);

  void enterWriter(int32_t writer_handle);
  void exitWriter(int32_t writer_handle);
  int32_t activeWriterHandle() const;

  bool acquireActiveLease(std::span<const uint32_t> field_ids, StyleLeaseRef& out);
  void recordWriterTarget(int32_t scene_slot, const StyleLeaseRef& lease, bool background);
  void setWriterUnbound(int32_t writer_handle, bool unbound);
  void setWriterPlayback(int32_t writer_handle, WriterPlaybackState state);
  WriterPlaybackState activeWriterPlayback() const;

  void drainRetirements(std::vector<WriterRetirementNotice>& out);
  void backgroundPlaybackTargets(std::vector<int32_t>& out_scene_slots) const;
  void targetsBySharedValue(int32_t shared_slot, std::vector<int32_t>& out_scene_slots) const;

  // Direct native batch write into scene_table + lease bookkeeping.
  void beginKeyboardDrivenStyleScope(double anchor_epoch_ms);
  void endKeyboardDrivenStyleScope();
  void applyAnimatedPropsBatch(std::span<const AnimatedPropsTargetBatch> batch,
                               std::vector<AppliedPropsReceipt>& out_receipts);
  bool retireNodeLease(int32_t scene_slot, const StyleLeaseRetirement& retirement);
  bool nodeHasDrivenField(int32_t scene_slot, uint32_t field_id) const;

  // Reanimated layout & retention bookkeeping.
  void bindExitingLayoutTags(uint32_t surface_hash, uint32_t generation,
                             std::span<const int32_t> view_tags);
  void releaseLayoutAnimationsForSurface(uint32_t surface_hash, uint32_t generation);
  bool hasActiveLayoutAnimations(uint32_t surface_hash) const;

  void reset();

 private:
  struct WriterEntry {
    int32_t handle = 0;
    int32_t mapper_id = 0;
    uint64_t version = 0;
    bool unbound = false;
    bool background = false;
    WriterPlaybackState playback = WriterPlaybackState::kIdle;
    std::vector<int32_t> input_slots;
    std::vector<int32_t> output_slots;
    std::vector<int32_t> target_slots;
    std::vector<uint32_t> owned_fields;
  };

  struct NodeLeaseState {
    int32_t scene_slot = -1;
    std::vector<StyleLeaseRef> leases;
    double translation_model[3] = {0.0, 0.0, 0.0};
  };

  struct SurfaceExitingTags {
    uint32_t surface_hash = 0;
    uint32_t generation = 0;
    std::vector<int32_t> view_tags;
  };

  WriterEntry* findWriter(int32_t handle);
  NodeLeaseState* findNodeLease(int32_t scene_slot);
  const NodeLeaseState* findNodeLease(int32_t scene_slot) const;
  void retireWriterInternal(const WriterEntry& writer, bool closed);

  int32_t next_writer_handle_ = 1;
  std::vector<int32_t> active_stack_;
  std::vector<WriterEntry> writers_;
  std::vector<NodeLeaseState> node_leases_;
  std::vector<WriterRetirementNotice> pending_retirements_;
  std::vector<SurfaceExitingTags> exiting_tags_;
};

DrivenStyleWriter& drivenStyleWriter();

}  // namespace peach::animation

#endif  // PEACH_ANIMATION_DRIVEN_STYLE_WRITER_H_
