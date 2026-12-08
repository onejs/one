#pragma once

// C++-only: the pod module map also compiles this header in C, where the
// includes below do not exist. every consumer is .cpp/.mm.
#ifdef __cplusplus
#include <cstdint>
#include <functional>
#include <jsi/jsi.h>

using OneNativeSyncTask = std::function<void(facebook::jsi::Runtime &)>;
using OneNativeSyncScheduler = std::function<void(OneNativeSyncTask)>;

int32_t OneNativeSyncCreate(facebook::jsi::Runtime &runtime, const facebook::jsi::Value &initial);
void OneNativeSyncRelease(int32_t stateId);
facebook::jsi::Value OneNativeSyncGet(facebook::jsi::Runtime &runtime, int32_t stateId);
void OneNativeSyncSet(
    facebook::jsi::Runtime &runtime,
    int32_t stateId,
    const facebook::jsi::Value &value);
// a write that bypassed every host object (user typing in a bound view): the
// generated component view calls this so the JSI listener still fires.
void OneNativeSyncDidSetExternally(int32_t stateId);
void installOneNativeAnimation(
    facebook::jsi::Runtime &runtime,
    OneNativeSyncScheduler scheduleOnJS);
#endif
