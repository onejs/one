#ifndef PEACH_PAINT_SURFACE_FRAME_H_
#define PEACH_PAINT_SURFACE_FRAME_H_

#include "paint_facts.h"

#include <cstdint>
#include <vector>

namespace peach_paint {

// a capture-backed or shader-backed surface draws a live frame every paint,
// independently of when the node was classified
inline constexpr uint8_t kSurfaceFrameWebView = 1;
inline constexpr uint8_t kSurfaceFrameLayerShader = 2;

inline std::vector<uint8_t> surfaceFrames;
inline void setSurfaceFrameBit(int slot, uint8_t bit, bool draws) {
    if (slot < 0) return;
    if (slot >= static_cast<int>(surfaceFrames.size())) {
        if (!draws) return;
        surfaceFrames.resize(slot + 1, 0);
    }
    if (draws) surfaceFrames[slot] |= bit;
    else surfaceFrames[slot] &= static_cast<uint8_t>(~bit);
}
inline void setSurfaceFrame(int slot, bool draws) {
    setSurfaceFrameBit(slot, kSurfaceFrameWebView, draws);
}
inline void setLayerShaderFrame(int slot, bool draws) {
    setSurfaceFrameBit(slot, kSurfaceFrameLayerShader, draws);
}
inline void clearLayerShaderFrames() {
    for (uint8_t& bits : surfaceFrames) bits &= static_cast<uint8_t>(~kSurfaceFrameLayerShader);
}
inline bool webViewFrameDraws(int slot) {
    return nodeFacts(slot).webViewCapture ||
           (slot >= 0 && slot < static_cast<int>(surfaceFrames.size()) &&
            (surfaceFrames[slot] & kSurfaceFrameWebView) != 0);
}
inline bool surfaceFrameDraws(int slot) {
    return nodeFacts(slot).webViewCapture ||
           (slot >= 0 && slot < static_cast<int>(surfaceFrames.size()) && surfaceFrames[slot] != 0);
}

}
#endif
