#ifndef PEACH_SCENE_PAINT_MATRIX_H_
#define PEACH_SCENE_PAINT_MATRIX_H_
#include <algorithm>
#include <cmath>
#include "paint/paint_facts.h"
#include "scene_table.h"
namespace peach_scene {
// nearest ancestor canvas camera scale, or 0 when no camera ancestor exists
inline double canvasCameraScale(int slot) {
    using peach_paint::CanvasNoteScale;
    for (int camera = scene_integers[slot * kI32Stride + kParent]; camera >= 0;
         camera = scene_integers[camera * kI32Stride + kParent]) {
        if (peach_paint::nodeFacts(camera).noteScale != CanvasNoteScale::camera) continue;
        const double scale = scene_integers[camera * kI32Stride + kFlags] & kTransform
            ? scene_doubles[camera * kF64Stride + kMatrix] : 1;
        if (scale > 0 && std::isfinite(scale)) return scale;
        break;
    }
    return 0;
}

// note anchors and captions translate at board scale and use the current camera for size
inline const double* canvasNoteMatrix(int slot, const double* matrix, double out[9]) {
    using peach_paint::CanvasNoteScale;
    if (peach_paint::nodeFacts(slot).noteScale != CanvasNoteScale::anchor) return matrix;
    const double camera = canvasCameraScale(slot);
    if (!(camera > 0)) return matrix;
    const auto& caption = peach_paint::canvasProps(slot);
    const double scale = caption.anchorScale(camera);
    if (matrix != out) std::copy_n(matrix, 9, out);
    out[0] = out[4] = 1 / scale;
    const double lift = caption.anchorLift(scale);
    if (lift != 0 && std::isfinite(lift)) out[5] -= lift / scale;
    return out;
}

inline const double* localPaintMatrix(int slot, double out[9]) {
    return canvasNoteMatrix(slot, scene_doubles + slot * kF64Stride + kMatrix, out);
}

// sceneTable.paintMatrix: T(x, y) · L · T(-x, -y) from the matrix lanes
inline void paintMatrix(int slot, double x, double y, double out[9]) {
    const double* l = localPaintMatrix(slot, out);
    const double m0 = l[0] + x * l[6];
    const double m1 = l[1] + x * l[7];
    const double m3 = l[3] + y * l[6];
    const double m4 = l[4] + y * l[7];
    out[0] = m0;
    out[1] = m1;
    out[2] = l[2] + x * l[8] - m0 * x - m1 * y;
    out[3] = m3;
    out[4] = m4;
    out[5] = l[5] + y * l[8] - m3 * x - m4 * y;
    out[6] = l[6];
    out[7] = l[7];
    out[8] = l[8] - l[6] * x - l[7] * y;
}

inline bool unprojectPaintPoint(const double m[9], double& x, double& y) {
    const auto a = m[0], b = m[1], c = m[2], d = m[3], e = m[4], f = m[5];
    const auto g = m[6], h = m[7], i = m[8];
    const double u = e * i - f * h, v = f * g - d * i, w = d * h - e * g;
    const double determinant = a * u + b * v + c * w;
    if (!std::isfinite(determinant) || std::abs(determinant) < 1e-12) return false;
    const double denominator = w * x + (b * g - a * h) * y + a * e - b * d;
    const double depth = denominator / determinant;
    if (!std::isfinite(depth) || depth <= 0) return false;
    const double localX = (u * x + (c * h - b * i) * y + b * f - c * e) / denominator;
    const double localY = (v * x + (a * i - c * g) * y + c * d - a * f) / denominator;
    if (g * localX + h * localY + i <= 0) return false;
    x = localX;
    y = localY;
    return true;
}

inline bool unprojectBoxPoint(const double* d, int32_t flags, const double* matrix,
                              double& x, double& y) {
    x -= d[flags & kPresentedBox ? kPresentedX : kX];
    y -= d[flags & kPresentedBox ? kPresentedY : kY];
    if (flags & kTransform) return unprojectPaintPoint(matrix, x, y);
    x -= d[kTranslateX];
    y -= d[kTranslateY];
    return true;
}

// core-abi tables own their lanes, so they pass the slot's lanes and flags directly
inline bool unprojectBoxPoint(const double* d, int32_t flags, double& x, double& y) {
    return unprojectBoxPoint(d, flags, d + kMatrix, x, y);
}

inline bool unprojectBoxPoint(int slot, double& x, double& y) {
    double local[9];
    return unprojectBoxPoint(scene_doubles + slot * kF64Stride,
        scene_integers[slot * kI32Stride + kFlags], localPaintMatrix(slot, local), x, y);
}
}
#endif
