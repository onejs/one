#pragma once
#include "../peach_core_value.h"
#include <span>
namespace peach_core_impl {
struct Values;
Values* valuesCreate();
void valuesDestroy(Values* values);
bool valuesPending(const peach_core* core);
peach_status valuesPrepare(peach_core* core, peach_txn* txn);
void valuesCommitted(peach_core* core);
void valuesOverride(peach_txn* txn, peach_node node, uint32_t field);
void valuesOverrideStyle(peach_txn* txn, peach_node node, const uint8_t* bytes, size_t length);
void valuesAbandoned(peach_core* core);
void valuesRetire(peach_core* core, peach_node node);
void valuesDevice(peach_core* core);
void valuesCloseSurface(peach_core* core);
peach_status valuesPlatformSet(peach_core* core, peach_platform_value first, std::span<const double> scalars);
bool valuesAcceptGesture(peach_core* core, peach_value id);
void valuesGestureSet(peach_core* core, peach_value id, double scalar);
peach_status valuesFrame(peach_core* core, double time, bool scrolling = false);
peach_status valuesScrolled(peach_core* core, peach_node scroll, double time);
bool valuesObserveScroll(peach_core* core, peach_node scroll);
bool valuesNextFrame(peach_core* core);
bool valuesEnding(peach_core* core);
void valuesUseCoreBackgroundColor(peach_core* core, int slot);
}
