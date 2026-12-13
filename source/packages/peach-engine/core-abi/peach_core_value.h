#pragma once
#include "../native/core/peach_core_value.h"
#ifdef __cplusplus
extern "C" {
#endif
// returns 1 if any observed value changed natively since the last cleared read.
uint32_t peach_value_take_changed(peach_core* core, uint32_t clear);
#ifdef __cplusplus
}
#endif
