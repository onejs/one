#pragma once

#include "../core/host_handle.h"
#include "../core/services/service_value.h"
#include <cstdint>
#include <vector>

namespace peach_animation {
void installPresentationLaneWrites(int id, int slot, int surface, int handle, bool android);
// builds the readers of entry `id` on the lane style object the host holds for `client`; `client`,
// `node` and `host` are borrowed. the style fields the readers cover
std::vector<uint32_t> installPresentationLaneReaders(int id, peach_handle client, peach_handle node,
    peach_handle host, const peach::services::Value& values);
}
