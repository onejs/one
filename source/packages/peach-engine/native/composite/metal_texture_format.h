#ifndef PEACH_COMPOSITE_METAL_TEXTURE_FORMAT_H_
#define PEACH_COMPOSITE_METAL_TEXTURE_FORMAT_H_

#include <cstdint>
#include <string>

namespace peach_composite::metal_effect {
inline uint32_t metalTextureFormatCode(const std::string& format) {
  return format == "r8unorm" || format == "rg8unorm" || format == "rgba8unorm" || format == "bgra8unorm" ? 1 : 0;
}
}

#endif
