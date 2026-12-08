#pragma once
#include "../native/core/peach_core_value.h"
#ifdef __cplusplus
extern "C" {
#endif
// tracks whether a host subscriber wants wakeups when this value changes natively.
peach_status peach_value_observe(peach_core* core, peach_value value, uint32_t observed);
// returns 1 if any observed value changed natively since the last cleared read.
uint32_t peach_value_take_changed(peach_core* core, uint32_t clear);
#ifdef __cplusplus
}
#endif
