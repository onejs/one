#pragma once

// C++-only: the pod module map also compiles this header in C, where the
// includes below do not exist. every consumer is .cpp/.mm.
#ifdef __cplusplus
#include "OneNativeSyncBridge.h"
#include <optional>

struct OneNativeSyncWorklets {
  facebook::jsi::Runtime *runtime;
  std::function<void(OneNativeSyncTask)> schedule;
  std::function<void(OneNativeSyncTask)> runSync;
};

// the returned handle reads and writes a Swift registry entry synchronously from either runtime.
void installOneNativeSyncState(
    facebook::jsi::Runtime &runtime,
    OneNativeSyncScheduler scheduleOnJS,
    std::optional<OneNativeSyncWorklets> uiRuntime = std::nullopt);
#endif
