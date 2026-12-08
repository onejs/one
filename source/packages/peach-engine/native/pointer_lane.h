#pragma once

// a native pointer carried in a double: a frame record slot, a scene lane or a
// walk argument. wasm32 pointers are the numbers javascript reads and writes;
// a 64-bit host keeps the pointer's bits, so pointers above 2^53, such as
// android's tagged heap pointers, survive the trip
//
// a 64-bit simulator build (PEACH_NUMERIC_POINTER_LANES) keeps the number form:
// its typescript writes and reads these lanes as it does on wasm, and its
// hosts hand out addresses a double holds exactly
#include <cstdint>
#include <cstring>

namespace peach {

inline double pointerLane(const void* pointer) {
#if UINTPTR_MAX == UINT32_MAX || defined(PEACH_NUMERIC_POINTER_LANES)
    return static_cast<double>(reinterpret_cast<uintptr_t>(pointer));
#else
    const uint64_t bits = reinterpret_cast<uintptr_t>(pointer);
    double lane;
    std::memcpy(&lane, &bits, sizeof lane);
    return lane;
#endif
}

template <class T>
T* lanePointer(double lane) {
#if UINTPTR_MAX == UINT32_MAX || defined(PEACH_NUMERIC_POINTER_LANES)
    return reinterpret_cast<T*>(static_cast<uintptr_t>(lane));
#else
    uint64_t bits;
    std::memcpy(&bits, &lane, sizeof bits);
    return reinterpret_cast<T*>(static_cast<uintptr_t>(bits));
#endif
}

}  // namespace peach
