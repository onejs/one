#pragma once

#include <cstdint>

enum TenantCounter {
  kNodeTransactionsApplied,
  kNodeTransactionsRejected,
  kNodeSlotsStaged,
  kSwiftGeometryPasses,
  kSwiftGeometryCapFrames,
  kLayoutRootsRun,
  kLayoutRootsSkipped,
  kLayoutNodeFrames,
  kReactCommitsApplied,
  kReactCommitsRejected,
  kUIKitCommitsApplied,
  kUIKitCommitsRejected,
  kUIKitRecordsSkipped,
  kOneTabMounts,
  kNavigationCardPaints,
  kNavigationIdleFrames,
  kSceneRingPublishes,
  kSceneScrollLayerMoves,
  // a guest scroll move that repainted its scene: without slots, then by scrollRefusal code 1 to 6
  kSceneScrollRepaints,
  kTenantCounterCount = kSceneScrollRepaints + 7,
};

namespace peach::diagnostics {
inline constexpr const char* kTenantCounterNames[kTenantCounterCount] = {
    "nodeTransactionsApplied", "nodeTransactionsRejected", "nodeSlotsStaged",
    "swiftGeometryPasses", "swiftGeometryCapFrames",
    "layoutRootsRun", "layoutRootsSkipped", "layoutNodeFrames", "reactCommitsApplied",
    "reactCommitsRejected", "uikitCommitsApplied", "uikitCommitsRejected", "uikitRecordsSkipped",
    "oneTabMounts", "navigationCardPaints", "navigationIdleFrames", "sceneRingPublishes",
    "sceneScrollLayerMoves", "sceneScrollRepaintsUnbound", "sceneScrollRepaintsNotScrollView",
    "sceneScrollRepaintsZoomed", "sceneScrollRepaintsOffsetCallback",
    "sceneScrollRepaintsStickyHidden", "sceneScrollRepaintsClippedContent",
    "sceneScrollRepaintsPaintInvalidates"};
inline uint64_t tenant[kTenantCounterCount]{};
}
