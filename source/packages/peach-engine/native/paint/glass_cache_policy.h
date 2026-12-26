#ifndef PEACH_PAINT_GLASS_CACHE_POLICY_H_
#define PEACH_PAINT_GLASS_CACHE_POLICY_H_
#include <cstddef>
namespace peach_glass {
inline constexpr size_t kBackdropSurfaces = 32;
inline constexpr size_t kBackdropEntries = 64;
inline constexpr size_t kBackdropBytes = 96 * 1024 * 1024;
inline constexpr size_t kConstrainedBackdropBytes = 32 * 1024 * 1024;
inline constexpr int kBackdropSettledPaints = 2;
}
#endif
