#pragma once

#include <cstdint>
#include <algorithm>
#include <cmath>
#include <string_view>

namespace peach_image {
enum ResizeMode { kCover, kContain, kStretch, kCenter, kRepeat, kNone, kScaleDown };
inline constexpr const char* kResizeNames[] = {
    "cover", "contain", "stretch", "center", "repeat", "none", "scale-down"};
inline int resizeMode(std::string_view value) {
  for (int i = kCover; i <= kScaleDown; ++i)
    if (value == kResizeNames[i]) return i;
  return -1;
}

inline int authoredResizeMode(int fit, std::string_view prop, int style) {
  if (fit >= 0) return fit;
  const int effective = resizeMode(prop);
  return effective >= 0 ? effective : style >= 0 ? style : kCover;
}
namespace {
inline double placementAdjustment(double diff, const double* position, bool authored) {
  if (authored) return -diff / 2 + diff * position[0];
  if (std::isfinite(position[1])) return -diff / 2 + position[1];
  if (std::isfinite(position[2])) return diff / 2 - position[2];
  if (std::isfinite(position[3])) return -diff / 2 + diff * position[3];
  if (std::isfinite(position[4])) return diff / 2 - diff * position[4];
  return 0;
}
}

inline void place(const double* in, double* out, double displayScale = 0) {
  const int mode = static_cast<int>(in[0]);
  const bool rn = in[1] != 0;
  const double img_w = in[2], img_h = in[3], w = in[4], h = in[5], scale = in[6];
  out[0] = out[1] = 0;
  out[2] = img_w;
  out[3] = img_h;
  out[4] = out[5] = out[6] = out[7] = 0;
  if (mode == kNone && rn) {
    out[8] = img_w / scale;
    out[9] = img_h / scale;
    return;
  }
  if (in[7] != 0) {
    const double sx = img_w / in[12], sy = img_h / in[13];
    out[0] = static_cast<float>(in[8] * sx);
    out[1] = static_cast<float>(in[9] * sy);
    out[2] = static_cast<float>((in[8] + in[10]) * sx);
    out[3] = static_cast<float>((in[9] + in[11]) * sy);
  }
  double dw = w, dh = h;
  if (mode == kContain || mode == kCover || mode == kScaleDown) {
    double s = mode == kCover ? std::max(w / img_w, h / img_h) : std::min(w / img_w, h / img_h);
    if (mode == kScaleDown) s = std::min(s, 1 / scale);
    dw = img_w * s;
    dh = img_h * s;
    out[4] = (w - dw) / 2;
    out[6] = (h - dh) / 2;
  } else if (mode == kCenter || mode == kRepeat) {
    dw = img_w / scale;
    dh = img_h / scale;
    if (mode == kCenter) {
      out[4] = (w - dw) / 2;
      out[6] = (h - dh) / 2;
      if (rn) {
        const double grid = displayScale > 0 ? displayScale : scale;
        out[4] = std::floor(out[4] * grid) / grid;
        out[6] = std::floor(out[6] * grid) / grid;
      }
    }
  }
  out[5] = placementAdjustment(w - dw, in + 14, in[24] != 0);
  out[7] = placementAdjustment(h - dh, in + 19, in[25] != 0);
  out[8] = dw;
  out[9] = dh;
}


int blur_kernel(double radius, double scale);
void box_blur(const uint8_t* source, int width, int height, int kernel, uint8_t* output);
}
namespace peach_image {
void svg_target(double width, double height, double requested_width, double requested_height, double* output);
}
namespace peach_image {
void audit(const double* input, double* output);
}
