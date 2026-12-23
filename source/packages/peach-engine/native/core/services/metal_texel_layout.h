#pragma once

#include <cstdint>
#include <string_view>

#define PEACH_METAL_ASTC_BLOCKS(M) \
  M(4, 4) M(5, 4) M(5, 5) M(6, 5) M(6, 6) M(8, 5) M(8, 6) M(8, 8) \
  M(10, 5) M(10, 6) M(10, 8) M(10, 10) M(12, 10) M(12, 12)

namespace peach::services {

inline uint32_t texelSize(std::string_view fmt) {
  if (fmt == "r8unorm" || fmt == "a8unorm") return 1;
  if (fmt == "abgr4unorm" || fmt == "r16float" || fmt == "rg8unorm" || fmt == "r16uint" || fmt == "depth16unorm") return 2;
  if (fmt == "rgba16float" || fmt == "rgba16unorm" || fmt == "rg32float") return 8;
  if (fmt == "rgba32float" || fmt == "rgba32uint" || fmt == "rgba32sint") return 16;
  return 4;
}

struct MetalTexelLayout {
  uint32_t width, height, bytes;
  bool compressed() const { return width > 1; }
  uint32_t columns(uint32_t pixels) const { return (pixels + width - 1) / width; }
  uint32_t rows(uint32_t pixels) const { return (pixels + height - 1) / height; }
};

inline MetalTexelLayout metalTexelLayout(std::string_view fmt) {
  if (fmt.substr(0, 5) == "astc-") {
#define ASTC(w, h) if (fmt == "astc-" #w "x" #h "-unorm" || fmt == "astc-" #w "x" #h "-unorm-srgb") return {w, h, 16};
    PEACH_METAL_ASTC_BLOCKS(ASTC)
#undef ASTC
  }
  return {1, 1, texelSize(fmt)};
}

}  // namespace peach::services
