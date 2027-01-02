#ifndef PEACH_CORE_INPUT_PAGE_SCENE_RECORD_H_
#define PEACH_CORE_INPUT_PAGE_SCENE_RECORD_H_

// what the page's input router reads, at each browser event, from the workers
// that own it. each record is a shared WebAssembly.Memory the page binds once
// through the input ring relays (load, store, add, cmpxchg, notify, copy out,
// copy in). byte 0 holds an int32 sequence the writer makes odd while it
// writes and even when done; doubles start at byte 8.
//
// the shell chunk writes kShell from its scene, overlay and android bar
// owners. the compositor chunk writes kWindows from its native window owner.

#include <cstdint>

namespace peach::input::page_scene {

inline constexpr int32_t kSequenceByte = 0;
inline constexpr int32_t kVisibilityByte = 4;
inline constexpr int32_t kDataByte = 8;

namespace visibility {
inline constexpr uint32_t kShowHome = 1u << 0;
inline constexpr uint32_t kShowAppOne = 1u << 1;
inline constexpr uint32_t kShowAppTwo = 1u << 2;
inline constexpr uint32_t kOverlayInteractive = 1u << 3;
inline constexpr uint32_t kShellTextFocused = 1u << 4;
// the upper bits of the visibility word advance on each foreground or mask change.
inline constexpr uint32_t kMask =
    kShowHome | kShowAppOne | kShowAppTwo | kOverlayInteractive | kShellTextFocused;
}  // namespace visibility

namespace shell {
inline constexpr int kFullscreen = 0;  // a top overlay is up or the device is locked
inline constexpr int kStatusBarHidden = 1;
inline constexpr int kDuo = 2;
inline constexpr int kDuoStatusX = 3;
inline constexpr int kDuoStatusY = 4;
inline constexpr int kDuoStatusWidth = 5;
inline constexpr int kDuoStatusHeight = 6;
inline constexpr int kDuoTopEdge = 7;
inline constexpr int kStatusBarsHidden = 8;
inline constexpr int kNavigationBarsHidden = 9;
inline constexpr int kBarsRevealed = 10;
inline constexpr int kStickyImmersive = 11;
inline constexpr int kForegroundSurface = 12;  // PageSurfaceCode
inline constexpr int kForegroundGeneration = 13;
inline constexpr int kTopmostSurface = 14;  // PageSurfaceCode of the topmost visible surface
inline constexpr int kDeferredSystemGestureEdges = 15;  // foreground UIKit UIRectEdge mask
inline constexpr int kOverlayCount = 16;
inline constexpr int kOverlayRects = 17;  // x, y, width, height
inline constexpr int kOverlayCapacity = 16;
inline constexpr int kExclusionSurface = kOverlayRects + kOverlayCapacity * 4;
inline constexpr int kExclusionCount = kExclusionSurface + 1;
inline constexpr int kExclusionRects = kExclusionCount + 1;
inline constexpr int kExclusionCapacity = 32;
inline constexpr int kLimitedCount = kExclusionRects + kExclusionCapacity * 4;
inline constexpr int kLimitedRects = kLimitedCount + 1;
// native shell controller snapshot read on demand by getShellScene()
inline constexpr int kControllerPresent = kLimitedRects + kExclusionCapacity * 4;
inline constexpr int kControllerState = kControllerPresent + 1;
inline constexpr int kControllerActiveApp = kControllerPresent + 2;
inline constexpr int kControllerPrewarmApp = kControllerPresent + 3;
inline constexpr int kControllerShowSwitcher = kControllerPresent + 4;
inline constexpr int kControllerLocked = kControllerPresent + 5;
inline constexpr int kControllerTopOverlay = kControllerPresent + 6;
inline constexpr int kControllerStatusAnim = kControllerPresent + 7;
inline constexpr int kControllerDismissTarget = kControllerPresent + 8;
inline constexpr int kControllerDismissRevealsHome = kControllerPresent + 9;
inline constexpr int kControllerShiftPivot = kControllerPresent + 10;
inline constexpr int kControllerShiftTargetCount = kControllerPresent + 11;
inline constexpr int kControllerShiftSourceFocus = kControllerPresent + 12;
inline constexpr int kControllerSwitcherPhase = kControllerPresent + 13;
inline constexpr int kControllerCanonicalFocus = kControllerPresent + 14;
inline constexpr int kControllerAppOneOrdinal = kControllerPresent + 15;
inline constexpr int kControllerAppTwoOrdinal = kControllerPresent + 16;
inline constexpr int kControllerCardCount = kControllerPresent + 17;
inline constexpr int kControllerCardCapacity = 16;
inline constexpr int kControllerCards = kControllerCardCount + 1;
// packed UTF-8 app-id slots: 8 doubles (64 bytes) each, byte 0 = length, bytes 1..63 = UTF-8
inline constexpr int kStringSlotDoubles = 8;
inline constexpr int kActiveAppName = kControllerCards + kControllerCardCapacity;
inline constexpr int kPrewarmAppName = kActiveAppName + kStringSlotDoubles;
inline constexpr int kDismissTargetName = kPrewarmAppName + kStringSlotDoubles;
inline constexpr int kAppOneName = kDismissTargetName + kStringSlotDoubles;
inline constexpr int kAppTwoName = kAppOneName + kStringSlotDoubles;
inline constexpr int kCardNames = kAppTwoName + kStringSlotDoubles;
inline constexpr int kAppOneGeneration = kCardNames + kControllerCardCapacity * kStringSlotDoubles;
inline constexpr int kAppTwoGeneration = kAppOneGeneration + 1;
inline constexpr int kControllerLaunchProgress = kAppTwoGeneration + 1;
inline constexpr int kControllerAppOpacity = kControllerLaunchProgress + 1;
inline constexpr int kInspectMode = kControllerAppOpacity + 1;
inline constexpr int kPermissionOverlay = kInspectMode + 1;
inline constexpr int kFrontActivity = kPermissionOverlay + 1;  // peach_shell::Activity
inline constexpr int kWords = kFrontActivity + 1;
inline constexpr int32_t kServiceWakeByte = kDataByte + kWords * sizeof(double);
}  // namespace shell

namespace windows {
inline constexpr int kSurface = 0;  // PageSurfaceCode
inline constexpr int kGeneration = 1;
inline constexpr int kCount = 2;
inline constexpr int kRecords = 3;  // keyboard window flag, view tag, x, y, width, height
inline constexpr int kCapacity = 16;
inline constexpr int kWords = kRecords + kCapacity * 6;
}  // namespace windows

}  // namespace peach::input::page_scene

#endif
