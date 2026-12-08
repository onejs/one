#ifndef PEACH_PAINT_SVG_PAINT_H_
#define PEACH_PAINT_SVG_PAINT_H_

#include "../image/symbol_metrics.h"

// react-native-svg trees painted from their paint props (paint_values.h) and
// the scene's child lanes, as RNSVG's iOS and Android renderers draw them.

#include "include/core/SkCanvas.h"
#include "include/core/SkSurface.h"

#include <array>
#include <optional>

namespace skia::textlayout {
class FontCollection;
}
#include "svg_hit.h"

namespace peach_svg {

enum FrameFlag {
    kFrameAndroid = 1,
    kFrameDark = 2,
    kFrameRecording = 4,
    kFrameSuppressText = 8,
    kFrameWireframe = 16,
};

inline int frameFlags(bool android, bool dark, bool recording, bool suppressText, bool wireframe) {
    return (android ? kFrameAndroid : 0) | (dark ? kFrameDark : 0) |
        (recording ? kFrameRecording : 0) | (suppressText ? kFrameSuppressText : 0) |
        (wireframe ? kFrameWireframe : 0);
}

// the frame an svg draws under. `surface` backs pattern tiles and packed
// symbol images, and is null when nothing may rasterize; `recording` marks a
// boundary recording whose canvas holds no dpr; its text shapes against `fonts`
struct Frame {
    SkSurface* surface = nullptr;
    skia::textlayout::FontCollection* fonts = nullptr;
    bool android = false;
    bool dark = false;
    bool recording = false;
    bool suppressText = false;
    double dpr = 1;
    double deviceScale = 1;
    // structural wireframe: the ink and paper colors, or wireframe off
    bool wireframe = false;
    float ink[4] = {}, paper[4] = {};
};

// a packed symbol image in its root's viewBox units, centered in its measured
// layout box before the draw snaps it to device pixels
struct SymbolRect : peach_symbol_metrics::Rect {
    double referenceHeight = 0;
    peach_symbol_metrics::Fit fit = peach_symbol_metrics::Fit::centered;
};

// draws an svg root at x, y in a w by h box; returns the svg nodes it drew
int drawRoot(SkCanvas* canvas, const Frame& frame, int slot, double x, double y, double w,
             double h);

// whether the root holds text, which shapes against the font generation
bool holdsText(int slot);

// whether an svg shape holds a point of the hit walk, given its svg view's origin
bool hitContains(int slot, double x, double y, double originX, double originY);

// a packed symbol image's content, without the UIImage padding around it, for
// a root whose layout box sits at x, y; nullopt when it holds no valid symbol image
std::optional<std::array<double, 4>> symbolContent(int slot, double scale, double x, double y);

// drops the caches a released slot held
void retire(int slot);
bool hasAny();

void disposeSurface(SkSurface* surface);

}  // namespace peach_svg

#endif
