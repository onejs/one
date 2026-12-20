#pragma once
#include "../peach_core_accessibility.h"
namespace peach_core_impl {
void accessibilityApply(peach_core* core, int slot, const uint8_t* bytes, size_t length);
void interactionApply(peach_core* core, int slot, uint32_t flags, const uint8_t* bytes, size_t length);
// an element written as several text runs and nothing else reads as one text, like a single string
bool accessibilityTextRuns(peach_core* core, int slot);
}
