#ifndef PEACH_SCENE_TRANSFORM_H_
#define PEACH_SCENE_TRANSFORM_H_

#include <algorithm>
#include <cmath>

#include "scene_table.h"
#include "scene_paint_matrix.h"
#include "scene_bounds.h"
#include "core/style/style_store.h"
#include "core/style/transform_style.h"

extern "C" void peach_transform_resolve(int slot, double x, double y, double w, double h);

namespace peach_scene {

// the planar authored ops at the supplied box and origin
inline void resolveAuthoredMatrix(int slot, double x, double y, double width, double height,
                   double* m, bool layout) {
  int32_t* i32 = const_cast<int32_t*>(scene_integers);
  double* f64 = const_cast<double*>(scene_doubles);
  const int ib = slot * kI32Stride;
  const int fb = slot * kF64Stride;
  const double ox = resolveOrigin(f64[fb + kOriginModeX], f64[fb + kOriginX], x, width);
  const double oy = resolveOrigin(f64[fb + kOriginModeY], f64[fb + kOriginY], y, height);
  // the planar rows of style-transform.ts's 4x4 product: 2d ops never touch
  // z, so its z row and column stay identity and drop out
  double a = 1, b = 0, c = ox, d = 0, e = 1, f = oy;
  const int count = i32[ib + kOpCount];
  for (int index = 0; index < count; index++) {
    const double* op = f64 + fb + kTransformOps + index * kTransformOpStride;
    const int kind = static_cast<int>(op[0]);
    if (kind == kOpTranslate) {
      const int pct = static_cast<int>(op[3]);
      const double tx = (pct & kPctA) != 0 ? (op[1] * width) / 100 : op[1];
      const double ty = (pct & kPctB) != 0 ? (op[2] * height) / 100 : op[2];
      // style-transform.ts applies translateX then translateY as two ops
      c = a * tx + c;
      f = d * tx + f;
      c = b * ty + c;
      f = e * ty + f;
    } else if (kind == kOpScale) {
      a *= op[1];
      d *= op[1];
      b *= op[2];
      e *= op[2];
    } else {
      double cos = std::cos(op[1]);
      double sin = std::sin(op[1]);
      // layout transforms use TypeScript's published quarter-turn snap threshold
      if (layout && std::abs(cos) < op[3]) cos = 0;
      if (layout && std::abs(sin) < op[3]) sin = 0;
      const double na = a * cos + b * sin;
      const double nb = a * -sin + b * cos;
      const double nd = d * cos + e * sin;
      const double ne = d * -sin + e * cos;
      a = na;
      b = nb;
      d = nd;
      e = ne;
    }
  }
  m[0] = a;
  m[1] = b;
  m[2] = c - a * ox - b * oy;
  m[3] = d;
  m[4] = e;
  m[5] = f - d * ox - e * oy;
  m[6] = 0;
  m[7] = 0;
  m[8] = 1;
}

// the layout-sized extent matrix scene-table.ts writeLayoutMatrix resolves
// from the style, here from the ops the lanes hold
inline void refreshLayoutMatrix(int slot) {
  const double* d = scene_doubles + slot * kF64Stride;
  resolveAuthoredMatrix(slot, d[kX], d[kY], d[kWidth], d[kHeight],
                        layoutMatrix(slot, true), true);
  const_cast<int32_t*>(scene_integers)[slot * kI32Stride + kFlags] |= kLayoutTransform;
}

// the presented paint matrix at the presented box when one is active, and the
// layout-sized extent matrix, with the same origin math as TypeScript's style
// writer. a drive and a native layout commit both re-resolve through here
inline void resolveSlotMatrices(int slot) {
  int32_t* i32 = const_cast<int32_t*>(scene_integers);
  double* d = const_cast<double*>(scene_doubles) + slot * kF64Stride;
  const bool presented = (i32[slot * kI32Stride + kFlags] & kPresentedBox) != 0;
  resolveAuthoredMatrix(slot, 0, 0, d[presented ? kPresentedWidth : kWidth],
                        d[presented ? kPresentedHeight : kHeight], d + kMatrix, false);
  refreshLayoutMatrix(slot);
  i32[slot * kI32Stride + kFlags] |= kTransform;
}

// the walk calls this again after applying its physical hairline size snap.
inline void refreshResolvedMatrices(int slot, double width, double height) {
    int32_t* ints = const_cast<int32_t*>(scene_integers) + slot * kI32Stride;
    if (!(ints[kFlags] & kTransformStyle)) return;
    double* d = const_cast<double*>(scene_doubles) + slot * kF64Stride;
    if (ints[kFlags] & kTransformUnbounded) {
        // the full resolver scene-table.ts writeTransform reads, at this box
        peach_transform_resolve(slot, 0, 0, width, height);
        const double* resolved = peach_style_store::outputBuffer();
        if (resolved[peach_style_store::kTResValid] != 1) {
            ints[kFlags] &= ~kTransform;
            return;
        }
        std::copy_n(resolved + peach_style_store::kTResMatrix, 9, d + kMatrix);
        if (resolved[peach_style_store::kTResHasPercentTranslate] == 1) {
            d[kTranslateX] = resolved[peach_style_store::kTResPercentTx];
            d[kTranslateY] = resolved[peach_style_store::kTResPercentTy];
        }
        ints[kFlags] |= kTransform;
        return;
    }
    resolveAuthoredMatrix(slot, 0, 0, width, height, d + kMatrix, false);
    refreshLayoutMatrix(slot);
    ints[kFlags] |= kTransform;
}



}  // namespace peach_scene

#endif
