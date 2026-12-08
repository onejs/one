#ifndef PEACH_ANIMATION_SHELL_ANIMATED_SLOTS_H_
#define PEACH_ANIMATION_SHELL_ANIMATED_SLOTS_H_

// Native owner for shell->compositor animated slot bindings, template schema,
// seqlocked shared-memory slot writes, deterministic time-graph collection,
// drive slot allocation/retirement, and layout-frame presentation forwarding.
// Replaces render-worker/shell-worker-animated-slots.ts,
// render-worker/compositor-animated-slot-retirement.ts,
// render-worker/animated-slot-template.ts, render-worker/animated-drive-output.ts,
// render-worker/native-anim-mirror.ts, render-worker/native-anim-mirror-item.ts,
// render-worker/nativeAnimMirrorContract.ts, and
// render-worker/nativeAnimatedControllerContract.ts.

#include <atomic>
#include <cstdint>
#include <span>
#include <vector>

#include "driven_style_writer.h"

namespace peach::animation {

struct SharedSlotArena {
  double* floats = nullptr;
  uint32_t capacity = 0;
  int32_t* demand_epoch = nullptr;

  bool valid() const { return floats != nullptr && capacity > 0; }
};

struct SlotTargetKey {
  uint32_t surface_hash = 0;
  uint32_t generation = 0;
  int32_t view_tag = 0;

  bool operator==(const SlotTargetKey&) const = default;
};

enum class AnimatedSlotValueKind : uint8_t {
  kNumber = 0,
  kAngleDeg = 1,
  kAngleRad = 2,
  kColorRgba = 3,
  kDriveLink = 4,
  kGraphLink = 5,
  kLayoutFrame = 6,
};

enum SlotForwardFlags : uint32_t {
  kSlotForwardNone = 0,
  kSlotForwardNotifyUnchanged = 1u << 0,
  kSlotForwardMapperOwnsTenant = 1u << 1,
  kSlotForwardNativeDriverOwnsTenant = 1u << 2,
  kSlotForwardTenantGraph = 1u << 3,
};

enum RetirementPartyMask : uint8_t {
  kRetirementCompositor = 1u << 0,
  kRetirementTenant = 1u << 1,
};

struct SlotPropWrite {
  uint32_t field_id = 0;
  AnimatedSlotValueKind kind = AnimatedSlotValueKind::kNumber;
  double values[4] = {};
  uint8_t value_count = 1;
  int32_t drive_id = -1;
  int32_t drive_value_index = 0;
  int32_t curve_handle = 0;
};

struct LayoutFrameUpdate {
  double offset_x = 0.0;
  double offset_y = 0.0;
  double width = 0.0;
  double height = 0.0;
  double target_x = 0.0;
  double target_y = 0.0;
  double target_width = 0.0;
  double target_height = 0.0;
  int32_t transition_id = 0;
  bool terminal = false;
};

struct SlotBindingSnapshot {
  uint32_t binding_generation = 0;
  uint32_t template_revision = 0;
  bool already_admitted = false;
  int32_t version_slot = -1;
  int32_t owner_slot = -1;
  uint32_t claim_owner = 0;
  int32_t border_radius_slot = -1;
  int32_t layout_slots[8] = {-1, -1, -1, -1, -1, -1, -1, -1};
};

struct DriveSlotAllocation {
  int32_t drive_id = 0;
  int32_t version_slot = -1;
  std::vector<int32_t> value_slots;
};

class ShellAnimatedSlotTable {
 public:
  void bindArena(SharedSlotArena arena);
  int32_t allocSlot(double initial_value);
  void freeSlot(int32_t slot);
  double readSlot(int32_t slot) const;
  void writeSlotsSeqlocked(int32_t version_slot, std::span<const std::pair<int32_t, double>> writes,
                           bool wake_demand = true);
  int32_t demandEpoch() const;

  void forwardProps(SlotTargetKey target, std::span<const SlotPropWrite> writes,
                    uint32_t flags = kSlotForwardNone, const StyleLeaseRef* lease = nullptr);
  void forwardLayoutFrame(SlotTargetKey target, const LayoutFrameUpdate& frame);
  void presentGraphStyle(SlotTargetKey target, std::span<const SlotPropWrite> writes);
  void endGraphPresentation(SlotTargetKey target);

  bool retireBinding(SlotTargetKey target, bool tenant_ended = false);
  bool retireBindingKeys(SlotTargetKey target, std::span<const uint32_t> field_ids,
                         bool tenant_ended = false);
  void retireCoveredLease(SlotTargetKey target, const StyleLeaseRetirement& retirement,
                          uint64_t retirement_id = 0);
  void pruneSurface(uint32_t surface_hash,
                    bool (*is_node_alive)(uint32_t surface_hash, uint32_t generation,
                                          int32_t view_tag, void* user),
                    void* user);
  void republishUnownedSlots(uint32_t surface_hash, uint32_t generation,
                             std::span<const int32_t> view_tags);
  void releaseSlotOwners(uint32_t surface_hash, uint32_t generation,
                         std::span<const int32_t> view_tags);
  void recordAdmission(int32_t version_slot, uint32_t binding_generation,
                       uint32_t template_revision, bool admitted);
  bool readBinding(SlotTargetKey target, SlotBindingSnapshot& out) const;

  // Drive-backed slot ownership (replaces nativeAnimDriveHost).
  int32_t createDriveSlots(uint32_t surface_hash, std::span<const double> seeds,
                           bool low_priority, bool presentation_only);
  double readDriveSlot(int32_t drive_id, uint32_t value_index) const;
  bool stopDriveSlots(int32_t drive_id);
  void setDriveVisibility(int32_t drive_id, bool visible);

  // Two-party retirement ack barrier (compositor + tenant).
  uint64_t beginRetirement(std::span<const int32_t> slots, uint8_t waiting_parties);
  void acknowledgeRetirement(uint64_t retirement_id, uint8_t party_mask);
  void acknowledgeAllRetirements(uint8_t party_mask);

  uint32_t activeBindingCount() const;
  uint32_t pendingRetirementCount() const;
  void reset();

 private:
  struct PropSlotEntry {
    uint32_t field_id = 0;
    AnimatedSlotValueKind kind = AnimatedSlotValueKind::kNumber;
    int32_t slots[4] = {-1, -1, -1, -1};
    uint8_t slot_count = 0;
    int32_t drive_id = -1;
    int32_t drive_value_index = 0;
    int32_t curve_handle = 0;
    bool tenant_graph_owned = false;
    bool has_lease = false;
    StyleLeaseRef lease{};
  };

  struct Binding {
    SlotTargetKey key{};
    uint32_t binding_generation = 0;
    uint32_t template_revision = 0;
    uint32_t admitted_template_revision = 0;
    int32_t version_slot = -1;
    int32_t owner_slot = -1;
    uint32_t claim_owner = 0;
    uint8_t tenant_mode = 0;  // 0 none, 1 freeze-final, 2 restore-source
    std::vector<PropSlotEntry> props;
  };

  struct PendingRetirement {
    uint64_t id = 0;
    uint8_t remaining_parties = 0;
    std::vector<int32_t> slots;
  };

  Binding* findBinding(SlotTargetKey key);
  const Binding* findBinding(SlotTargetKey key) const;
  void collectBindingSlots(const Binding& binding, std::vector<int32_t>& out) const;

  SharedSlotArena arena_{};
  uint32_t next_slot_ = 16;
  std::vector<int32_t> free_slots_;
  uint32_t next_binding_generation_ = 1;
  uint64_t next_retirement_id_ = 1;
  int32_t next_drive_id_ = 1;
  std::vector<Binding> bindings_;
  std::vector<DriveSlotAllocation> drives_;
  std::vector<PendingRetirement> retirements_;
};

ShellAnimatedSlotTable& shellAnimatedSlots();

}  // namespace peach::animation

#endif  // PEACH_ANIMATION_SHELL_ANIMATED_SLOTS_H_
