// wireframe presentation: the structural draw ('clean', 'blueprint', and the
// drawing 'green' films) and the screen-space post-process of the other styles.
//
// the structural draw paints the scene AS a wireframe from the node tree:
// boxes that would have painted a visual (background, gradient, shadow,
// glass) stroke their real geometry instead, text and vector icons draw their
// shapes in ink, images trace their content edges, and every fill, shadow and
// blur is skipped. it has three ink and two line registers: source opacity
// picks dim or full ink, a primitive both translucent and half width is faint,
// and the primitive's authored on-screen width picks a half or full css pixel
// line. tone fills are a density of full-ink device pixels.
//
// the client supplies the authored colors and the target surface.
#ifndef PEACH_PAINT_WIREFRAME_H_
#define PEACH_PAINT_WIREFRAME_H_

#include "include/core/SkCanvas.h"
#include "include/core/SkColor.h"
#include "include/core/SkPaint.h"
#include "include/core/SkRefCnt.h"
#include "include/core/SkShader.h"
#include "include/core/SkSurface.h"
#include "include/effects/SkRuntimeEffect.h"

#include <functional>

namespace peach_wireframe {

struct State {
    // the structural draw is on; `composite` is the post-process style's
    // shader mode, -1 without one
    double epoch = 0;
    bool structural = false;
    int mode = -1, composite = -1;
    bool dark = false;
    SkColor4f inkOverride{0, 0, 0, -1}, paperOverride{0, 0, 0, -1};
    bool wallpaperHidden = false;
    // the scopes a walk opens, which javascript paint reads and writes in
    // place: the coverage depth (a mask's own element paints its real colors)
    // and whether the paint is a mask's content
    int32_t scope[2] = {};
    // the surface the frame paints, whose siblings hold contour scratch
    SkSurface* surface = nullptr;
    // the ink, the paper the post-process mixes toward, and the opaque
    // ground every structural surface clears to
    SkColor4f ink{}, paper{}, ground{};
};
State& state();
inline bool drawing() { return state().structural && state().scope[0] == 0; }

// a scope the walk opens for one subtree: 0 coverage, 1 masked content
class Scope {
public:
    Scope(int which, bool open) : which_(which), open_(open) {
        if (!open_) return;
        saved_ = state().scope[which_];
        state().scope[which_] = which_ == 0 ? saved_ + 1 : 1;
    }
    ~Scope() { if (open_) state().scope[which_] = saved_; }
private:
    int which_;
    bool open_;
    int32_t saved_ = 0;
};

enum InkLevel { kInkFull, kInkDim, kInkFaint };
SkColor4f ink(InkLevel level = kInkFull);
double lineDevicePx(double dpr, bool full);

// where a draw call lands: its canvas, the device scale a recording still
// owes (dpr while recording a boundary's picture, else 1), the dpr, and the
// scheme its colors resolve in
struct Target {
    SkCanvas* canvas;
    double pending, dpr;
    bool dark;
};

// a node's own box visual in ink: the stand-in for everything it would fill
// (background, gradient, glass, shadowed card). `ownBackground` paints its
// first background layer as the coverage a gradient fade masks with. `fill`
// is the background color its painter resolved, rgba with a negative alpha for
// none; null reads the style store's
void drawBox(const Target& target, int slot, double x, double y, double w, double h,
             double opacity, bool maskedMaterial, const float* fill,
             const std::function<void()>& ownBackground);
// the authored border as ink line work: a box, or only its authored sides
void drawBorders(const Target& target, int slot, double x, double y, double w, double h);
// animated raster content: paper so it occludes, then the outline and diagonals
void drawPlaceholder(const Target& target, int slot, double x, double y, double w, double h);


// replace the surface's pixels with the post-process style's rendering of
// themselves, at identity in device pixels after every draw pass
void composite(SkSurface* surface, double dpr);

// the post-process, a graphite known effect
sk_sp<SkRuntimeEffect> effect(int index);

}  // namespace peach_wireframe

#endif
