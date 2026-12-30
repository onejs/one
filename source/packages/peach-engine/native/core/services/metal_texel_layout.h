#pragma once

#include <algorithm>
#include <cstdint>
#include <string_view>

#define PEACH_METAL_ASTC_BLOCKS(M) \
  M(4, 4) M(5, 4) M(5, 5) M(6, 5) M(6, 6) M(8, 5) M(8, 6) M(8, 8) \
  M(10, 5) M(10, 6) M(10, 8) M(10, 10) M(12, 10) M(12, 12)

#define PEACH_METAL_ETC_FORMATS(M) \
  M("eac-r11unorm", EACR11Unorm, 8) \
  M("eac-r11snorm", EACR11Snorm, 8) \
  M("eac-rg11unorm", EACRG11Unorm, 16) \
  M("eac-rg11snorm", EACRG11Snorm, 16) \
  M("etc2-rgb8unorm", ETC2RGB8Unorm, 8) \
  M("etc2-rgb8unorm-srgb", ETC2RGB8UnormSrgb, 8) \
  M("etc2-rgb8a1unorm", ETC2RGB8A1Unorm, 8) \
  M("etc2-rgb8a1unorm-srgb", ETC2RGB8A1UnormSrgb, 8) \
  M("etc2-rgba8unorm", ETC2RGBA8Unorm, 16) \
  M("etc2-rgba8unorm-srgb", ETC2RGBA8UnormSrgb, 16)

namespace peach::services {

inline uint32_t texelSize(std::string_view fmt) {
  if (fmt == "r8unorm" || fmt == "r8unorm-srgb" || fmt == "r8snorm" || fmt == "r8uint" || fmt == "r8sint" ||
      fmt == "a8unorm" || fmt == "stencil8") return 1;
  if (fmt == "abgr4unorm" || fmt == "b5g6r5unorm" || fmt == "a1bgr5unorm" || fmt == "bgr5a1unorm" || fmt == "r16float" || fmt == "r16unorm" || fmt == "r16snorm" ||
      fmt == "r16uint" || fmt == "r16sint" ||
      fmt == "rg8unorm" || fmt == "rg8unorm-srgb" || fmt == "rg8snorm" || fmt == "rg8uint" || fmt == "rg8sint" ||
      fmt == "depth16unorm") return 2;
  if (fmt == "rgba16float" || fmt == "rgba16unorm" || fmt == "rgba16snorm" ||
      fmt == "rgba16uint" || fmt == "rgba16sint" ||
      fmt == "rg32float" || fmt == "rg32uint" || fmt == "rg32sint") return 8;
  if (fmt == "rgba32float" || fmt == "rgba32uint" || fmt == "rgba32sint") return 16;
  return 4;
}

inline uint32_t aspectTexelSize(std::string_view fmt, std::string_view aspect) {
  if (aspect == "stencil-only") return 1;
  if (aspect == "depth-only") return fmt == "depth16unorm" ? 2 : 4;
  return texelSize(fmt);
}

struct MetalTexelLayout {
  uint32_t width, height, bytes, minimum = 1;
  bool compressed() const { return width > 1; }
  uint32_t columns(uint32_t pixels) const { return std::max(minimum, (pixels + width - 1) / width); }
  uint32_t rows(uint32_t pixels) const { return std::max(minimum, (pixels + height - 1) / height); }
};

inline MetalTexelLayout metalTexelLayout(std::string_view fmt) {
  if (fmt.substr(0, 5) == "astc-") {
#define ASTC(w, h) if (fmt == "astc-" #w "x" #h "-unorm" || fmt == "astc-" #w "x" #h "-unorm-srgb") return {w, h, 16};
    PEACH_METAL_ASTC_BLOCKS(ASTC)
#undef ASTC
  } else if (fmt.substr(0, 4) == "eac-" || fmt.substr(0, 5) == "etc2-") {
#define EAC(name, type, bytes) if (fmt == name) return {4, 4, bytes};
    PEACH_METAL_ETC_FORMATS(EAC)
#undef EAC
  } else if (fmt.substr(0, 6) == "pvrtc-") {
    return {fmt.find("2bpp") != std::string_view::npos ? 8u : 4u, 4, 8, 2};
  }
  return {1, 1, texelSize(fmt)};
}

}  // namespace peach::services
