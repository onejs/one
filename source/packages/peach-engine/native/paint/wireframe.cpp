#include "wireframe.h"

#include <emscripten/emscripten.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>
#include <vector>
#include "include/core/SkColorSpace.h"

#include "boundary_policy.h"
#include "../pointer_lane.h"
#include "../core/style/gradient_style.h"
#include "../core/style/shadow_style.h"
#include "include/core/SkImage.h"
#include "include/core/SkImageFilter.h"
#include "include/core/SkImageInfo.h"
#include "include/core/SkMatrix.h"
#include "include/core/SkPixmap.h"
#include "include/effects/SkImageFilters.h"

extern "C" int peach_box_draw(SkCanvas* canvas, const SkPaint* paint, double x, double y, double w,
                              double h, double tl, double tr, double br, double bl, double squircle);

namespace peach_wireframe {
namespace {

using peach_paint::policyStyle;

// css px of the two line registers
constexpr double kLineHalfCss = 0.5;
constexpr double kLineFullCss = 1;
// the tone a shaded surface fills with, as a fraction of its device pixels.
// low on purpose: denser fields swallowed every label drawn over them
constexpr double kShadeDensity = 1.0 / 16;
// shading is tone distance from the paper, in either direction: how much a
// surface dims what sits behind it, or how far its own color lands from the
// page. they are different quantities, so each has its own threshold
constexpr double kShadeMinDim = 0.2;
constexpr double kShadeMinDistance = 0.72;
constexpr double kDecorationMinAlpha = 0.25;
// css px: under this a shading field is a few stray marks, not tone
constexpr double kShadeMinSize = 28;
constexpr double kLineLikeMaxCss = 1.25;
// the marks are one diagonal direction; the tile is as wide as the sparsest
// period so one diagonal per tile is still a density
constexpr int kTile = 16;

State current;

double jsRound(double value) { return std::floor(value + 0.5); }

double luma(const float c[4]) { return 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2]; }
double luma(const SkColor4f& c) { return 0.2126 * c.fR + 0.7152 * c.fG + 0.0722 * c.fB; }

SkColor4f mix(const SkColor4f& paper, const SkColor4f& ink, double t) {
    return {static_cast<float>(paper.fR + (ink.fR - paper.fR) * t),
            static_cast<float>(paper.fG + (ink.fG - paper.fG) * t),
            static_cast<float>(paper.fB + (ink.fB - paper.fB) * t), 1};
}

// the authored width is measured once for the complete primitive after its
// transform; absent geometry is structural and takes the full register
bool fullLine(double authoredCss) { return !(authoredCss < 0.75); }

// source alpha carries the structural priority authored width cannot: a solid
// hairline stays full ink, translucent decoration stays dim
InkLevel quantizeInk(double alpha, bool full) {
    if (!full && alpha < 0.75) return kInkFaint;
    return alpha < 0.85 ? kInkDim : kInkFull;
}

// device pixels per local unit: a picture recorder starts at identity and its
// content is scaled only on replay, so a recorded draw still owes the dpr
double deviceScale(const Target& t) {
    const SkMatrix m = t.canvas->getTotalMatrix();
    const double scale = (std::hypot(m.get(0), m.get(3)) + std::hypot(m.get(1), m.get(4))) / 2;
    return std::max(1e-6, scale * t.pending);
}

void deviceMatrix(const Target& t, double out[9]) {
    const SkMatrix m = t.canvas->getTotalMatrix();
    for (int i = 0; i < 9; i++) out[i] = m.get(i) * (i < 6 ? t.pending : 1);
}

bool invert(const double m[9], double out[9]) {
    const double det = m[0] * (m[4] * m[8] - m[5] * m[7]) - m[1] * (m[3] * m[8] - m[5] * m[6]) +
                       m[2] * (m[3] * m[7] - m[4] * m[6]);
    if (!std::isfinite(det) || det == 0) return false;
    const double inverse[9] = {
        (m[4] * m[8] - m[5] * m[7]) / det, (m[2] * m[7] - m[1] * m[8]) / det,
        (m[1] * m[5] - m[2] * m[4]) / det, (m[5] * m[6] - m[3] * m[8]) / det,
        (m[0] * m[8] - m[2] * m[6]) / det, (m[2] * m[3] - m[0] * m[5]) / det,
        (m[3] * m[7] - m[4] * m[6]) / det, (m[1] * m[6] - m[0] * m[7]) / det,
        (m[0] * m[4] - m[1] * m[3]) / det};
    std::copy(inverse, inverse + 9, out);
    return true;
}

SkMatrix skMatrix(const double m[9]) {
    return SkMatrix::MakeAll(m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8]);
}

SkPoint project(const double m[9], double x, double y) {
    const double w = m[6] * x + m[7] * y + m[8];
    if (w <= 0 || !std::isfinite(w)) return {NAN, NAN};
    return {static_cast<float>((m[0] * x + m[1] * y + m[2]) / w),
            static_cast<float>((m[3] * x + m[4] * y + m[5]) / w)};
}

struct Box {
    double radii[4];
    bool dark;
};

int drawGeometry(const Target& t, int slot, const SkPaint& paint, double x, double y, double w,
                 double h, const double radii[4]) {
    const double shape = peach_style_store::borderSquircleShape(slot, 0, radii, w, h, t.dark);
    return peach_box_draw(t.canvas, &paint, x, y, w, h, radii[0], radii[1], radii[2], radii[3],
                          shape);
}

// stroke a box's geometry as line work on the DEVICE pixel grid: the box is
// mapped into device pixels and snapped there, so straight edges keep full
// coverage at any scroll offset or scale. a rotated or skewed box has no grid
// to land on and keeps only its weight. `sides` draws only the authored edges
// (top, right, bottom, left), as straight lines
void strokeOnGrid(const Target& t, int slot, SkPaint& paint, double x, double y, double w,
                  double h, const double radii[4], const double* sides, bool full) {
    paint.setStyle(SkPaint::kStroke_Style);
    double dev[9];
    deviceMatrix(t, dev);
    const double deviceLine = lineDevicePx(t.dpr, full);
    double inverse[9];
    if (!(std::abs(dev[1]) < 1e-3 && std::abs(dev[3]) < 1e-3) || !invert(dev, inverse)) {
        paint.setStrokeWidth(static_cast<float>(deviceLine / deviceScale(t)));
        paint.setAntiAlias(true);
        drawGeometry(t, slot, paint, x, y, w, h, radii);
        return;
    }
    const double half = deviceLine / 2;
    const double x0 = dev[0] * x + dev[2], x1 = dev[0] * (x + w) + dev[2];
    const double y0 = dev[4] * y + dev[5], y1 = dev[4] * (y + h) + dev[5];
    const double left = jsRound(std::min(x0, x1)) + half;
    const double top = jsRound(std::min(y0, y1)) + half;
    const double right = std::max(left, jsRound(std::max(x0, x1)) - half);
    const double bottom = std::max(top, jsRound(std::max(y0, y1)) - half);
    paint.setStrokeWidth(static_cast<float>(deviceLine));
    paint.setAntiAlias(true);
    t.canvas->save();
    t.canvas->concat(skMatrix(inverse));
    const auto line = [&](double ax, double ay, double bx, double by) {
        t.canvas->drawLine(static_cast<float>(ax), static_cast<float>(ay), static_cast<float>(bx),
                           static_cast<float>(by), paint);
    };
    if (sides) {
        // a partial border is a divider, not a box: a radius has nothing to round
        if (sides[0] > 0) line(left, top, right, top);
        if (sides[2] > 0) line(left, bottom, right, bottom);
        if (sides[3] > 0) line(left, top, left, bottom);
        if (sides[1] > 0) line(right, top, right, bottom);
    } else {
        // the radii scale with the box and lose the same half pixel its edges
        // did, or the arcs stop meeting the edges at the corners
        const double tl = radii[0], tr = radii[1], br = radii[2], bl = radii[3];
        double mapped[4] = {tl, tr, br, bl};
        if (dev[0] >= 0 && dev[4] < 0) std::copy_n((const double[4]){bl, br, tr, tl}, 4, mapped);
        else if (dev[0] < 0 && dev[4] >= 0) std::copy_n((const double[4]){tr, tl, bl, br}, 4, mapped);
        else if (dev[0] < 0) std::copy_n((const double[4]){br, bl, tl, tr}, 4, mapped);
        const double scale = (std::abs(dev[0]) + std::abs(dev[4])) / 2;
        double scaled[4];
        for (int i = 0; i < 4; i++) scaled[i] = std::max(0.0, mapped[i] * scale - half);
        drawGeometry(t, slot, paint, left, top, right - left, bottom - top, scaled);
    }
    t.canvas->restore();
}

// the diagonal mark tiles, one per ink and period; tiny, and dropped with the palette
std::map<std::tuple<int, int, int, int>, sk_sp<SkImage>> tiles;

sk_sp<SkShader> ditherShader(const Target& t, const SkColor4f& color, double density) {
    if (!std::isfinite(density) || !(density > 0)) return nullptr;
    // one diagonal every `period` pixels covers 1/period of them
    const int period = static_cast<int>(std::min<double>(
        kTile, std::max(1.0, std::pow(2.0, jsRound(std::log2(1 / density))))));
    const auto channel = [](float value) {
        return std::isfinite(value) ? std::clamp(static_cast<int>(jsRound(value * 255.0)), 0, 255) : 0;
    };
    const int r = channel(color.fR);
    const int g = channel(color.fG);
    const int b = channel(color.fB);
    if (tiles.size() >= 256 && !tiles.contains({r, g, b, period})) tiles.clear();
    auto& tile = tiles[{r, g, b, period}];
    if (!tile) {
        uint8_t pixels[kTile * kTile * 4] = {};
        for (int i = 0; i < kTile * kTile; i++) {
            if (((i % kTile) + i / kTile) % period != 0) continue;
            pixels[i * 4] = static_cast<uint8_t>(r);
            pixels[i * 4 + 1] = static_cast<uint8_t>(g);
            pixels[i * 4 + 2] = static_cast<uint8_t>(b);
            pixels[i * 4 + 3] = 255;
        }
        const SkImageInfo info = SkImageInfo::Make(kTile, kTile, kRGBA_8888_SkColorType,
                                                   kUnpremul_SkAlphaType, SkColorSpace::MakeSRGB());
        tile = SkImages::RasterFromPixmapCopy(SkPixmap(info, pixels, kTile * 4));
    }
    // the tile is authored in device pixels and sampled nearest, so one mark
    // covers one device pixel whatever scale sits between node and surface
    double dev[9], inverse[9];
    deviceMatrix(t, dev);
    if (!tile || !invert(dev, inverse)) return nullptr;
    const SkMatrix local = skMatrix(inverse);
    return tile->makeShader(SkTileMode::kRepeat, SkTileMode::kRepeat,
                            SkSamplingOptions(SkFilterMode::kNearest, SkMipmapMode::kNone), &local);
}

SkColor4f flatShade() { return mix(current.ground, current.ink, kShadeDensity); }

bool isShaded(const float color[4]) {
    if (color[3] < 0.95) return color[3] >= kShadeMinDim;
    return std::abs(luma(color) - luma(current.ground)) >= kShadeMinDistance;
}

// the terminal source tone maps to the flat shade instead of another hatch: a
// palette-relative class, so black hardware qualifies on light paper and its
// inverse on dark paper, across compositor surfaces, without sampling pixels
bool usesFlatShadeFill(const float color[4]) {
    if (!isShaded(color) || color[3] < 0.95) return false;
    const double l = luma(color);
    return std::abs(l - luma(current.ink)) < std::abs(l - luma(current.ground));
}

struct Effects {
    bool material, shadowed;
};

Effects surfaceEffects(int slot) {
    return {peach_glass_recorded(slot) || policyStyle(slot, "_liquidGlass").truthy() ||
                policyStyle(slot, "_tenantBlur").truthy() ||
                policyStyle(slot, "backdropFilter").numericValue() > 0,
            peach_style_store::surfaceCastsShadow(slot, peach_paint::policyContext.elevationShadow)};
}

bool hasGradient(int slot) { return peach_style_store::gradientLayerCount(slot) > 0; }

// whether a node fills a rectangular surface of its own, by the rule the
// ancestor walk uses: a tint, a gradient, a material or a shadow
bool paintsOwnSurface(int slot, bool dark) {
    const Effects effects = surfaceEffects(slot);
    if (hasGradient(slot) || effects.material || effects.shadowed) return true;
    return peach_style_store::borderBox(slot, dark).fill[3] > 0.001;
}

bool matchesNearestPaintedAncestorSurface(int slot, const float surface[4], bool dark) {
    using namespace peach_scene;
    using peach_paint::policyNumber;
    if (surface[3] < 0.999) return false;
    // the node's box in the space of the ancestor under examination
    double left = policyNumber(slot, kX), top = policyNumber(slot, kY);
    const double width = policyNumber(slot, kWidth), height = policyNumber(slot, kHeight);
    int child = slot;
    for (int ancestor = peach_paint::policyParent(slot), depth = 0;
         ancestor >= 0 && depth < 512;
         ancestor = peach_paint::policyParent(ancestor), ++depth) {
        const Effects effects = surfaceEffects(ancestor);
        // a gradient, material or shadow separates this node from every more
        // distant card, so none of those may erase it as a redundant fill
        if (hasGradient(ancestor) || effects.material || effects.shadowed) return false;
        // an earlier sibling painted under this node is the surface right
        // behind it, as a painted ancestor would be: a switch's knob over its
        // track must not be erased as the card behind the row's own fill
        for (int sibling = peach_paint::policyInteger(ancestor, kFirstChild), sibs = 0;
             sibling >= 0 && sibling != child && sibs < 4096;
             sibling = peach_paint::policyInteger(sibling, kNextSibling), ++sibs) {
            if (peach_paint::policyRawText(sibling) || !paintsOwnSurface(sibling, dark)) continue;
            const double bx = policyNumber(sibling, kX), by = policyNumber(sibling, kY);
            if (left < bx + policyNumber(sibling, kWidth) && left + width > bx &&
                top < by + policyNumber(sibling, kHeight) && top + height > by)
                return false;
        }
        const auto border = peach_style_store::borderBox(ancestor, dark);
        const float* candidate = border.fill;
        // a visible translucent background is a compositing boundary
        if (candidate[3] > 0.001 && candidate[3] < 0.999) return false;
        if (candidate[3] >= 0.999) {
            // only the nearest painted surface, owning the clip, fuses a
            // same-color child into one card
            return peach_paint::policyText(policyStyle(ancestor, "overflow"), "hidden") &&
                   std::abs(candidate[0] - surface[0]) < 0.002 &&
                   std::abs(candidate[1] - surface[1]) < 0.002 &&
                   std::abs(candidate[2] - surface[2]) < 0.002;
        }
        left += policyNumber(ancestor, kX);
        top += policyNumber(ancestor, kY);
        child = ancestor;
    }
    return false;
}

// a node's own opacity is part of its surface color: scrims are routinely an
// opaque color faded by an opacity, and identical scrims must not disagree by
// how their author spelled the transparency
void surfaceColor(const float* color, double opacity, float out[4]) {
    std::copy_n(color, 4, out);
    if (opacity < 0.999) out[3] *= static_cast<float>(std::max(0.0, opacity));
}

struct Visual {
    bool draw = false, fill = false, flatShade = false, stroke = false;
    double shadeDensity = 0;
    bool gradientMask = false, lineLike = false;
    double sourceAlpha = 1;
};

// whether a node earns a box outline: anything that would have painted its
// own box visual. pure layout containers stay invisible
Visual boxVisual(int slot, double opacity, bool maskedMaterial, bool dark, const float* fill) {
    const Effects effects = surfaceEffects(slot);
    const bool material = effects.material, shadowed = effects.shadowed;
    // a clear lens bends what it floats over without frosting it
    const auto& glass = policyStyle(slot, "_liquidGlass");
    const auto& sigma = glass.get("blurSigma");
    const bool clearGlass = glass.truthy() && (sigma.defined() ? sigma.numericValue() : 20) == 0 &&
                            !policyStyle(slot, "_tenantBlur").truthy() &&
                            !(policyStyle(slot, "backdropFilter").numericValue() > 0);

    Visual out;
    bool painted = material || shadowed;
    // a shadowed card occludes what it sits over just as a material does
    out.fill = (material && !clearGlass) || shadowed;
    out.stroke = true;
    const auto gradient = hasGradient(slot) ? peach_style_store::gradientPaint(slot, dark, 0)
                                            : peach_style_store::GradientPaint{};
    const size_t stops = gradient.rgba.size() / 4;
    if (stops >= 2) {
        double maxAlpha = 0, minAlpha = 1;
        bool opaque = true;
        for (size_t i = 0; i < stops; i++) {
            float c[4];
            surfaceColor(gradient.rgba.data() + i * 4, opacity, c);
            maxAlpha = std::max<double>(maxAlpha, c[3]);
            minAlpha = std::min<double>(minAlpha, c[3]);
            if (c[3] < 0.95) opaque = false;
        }
        // a near-invisible gloss is decoration, not structure
        if (maxAlpha >= kDecorationMinAlpha) {
            painted = true;
            // translucent gradients sit above other content; only an opaque one occludes
            out.fill = out.fill || opaque;
            // an alpha ramp is coverage: its real alpha masks a stable hatch
            // instead of inventing a hard boundary at the layout box
            if (!material && !shadowed && maxAlpha - minAlpha >= 0.2) {
                out.fill = false;
                out.stroke = false;
                out.shadeDensity = kShadeDensity;
                out.gradientMask = true;
            }
            // only a uniformly see-through gradient is a tinted surface worth shading
            if (!out.gradientMask && !opaque && minAlpha >= 0.15) {
                float first[4];
                surfaceColor(gradient.rgba.data(), opacity, first);
                out.shadeDensity = isShaded(first) ? kShadeDensity : 0;
            }
            bool flat = opaque;
            for (size_t i = 0; flat && i < stops; i++) {
                float c[4];
                surfaceColor(gradient.rgba.data() + i * 4, opacity, c);
                flat = usesFlatShadeFill(c);
            }
            if (flat) {
                out.flatShade = true;
                out.shadeDensity = 0;
            }
        }
    } else if (const auto border = peach_style_store::borderBox(slot, dark);
               fill ? fill[3] >= 0 : border.hasFill) {
        float bg[4];
        surfaceColor(fill ? fill : border.fill, opacity, bg);
        if (bg[3] > 0.001) {
            if (!material && !shadowed && matchesNearestPaintedAncestorSurface(slot, bg, dark))
                return {};
            painted = true;
            // only a genuinely opaque background occludes with paper
            out.fill = out.fill || bg[3] >= 0.95;
            out.flatShade = bg[3] >= 0.95 && usesFlatShadeFill(bg);
            out.shadeDensity = !out.flatShade && isShaded(bg) ? kShadeDensity : 0;
            out.lineLike = true;
            out.sourceAlpha = bg[3];
        }
    }
    if (policyStyle(slot, "_liquidGlassEdge").truthy()) painted = true;
    if (!painted) return {};
    // a material's tint is its own wash, a plain outlined pane; beneath an
    // authored mask the hatch gives the mask something to fade
    if (material) {
        out.shadeDensity = maskedMaterial ? kShadeDensity : 0;
        if (maskedMaterial) out.stroke = false;
    }
    out.draw = true;
    return out;
}

// a narrow filled rectangle is one line primitive, not a two-sided box
bool drawLineLike(const Target& t, double x, double y, double w, double h, const Visual& box) {
    if (!box.lineLike || w <= 0 || h <= 0) return false;
    const double scale = deviceScale(t);
    const double shortCss = std::min(w, h) * scale / t.dpr;
    const double longCss = std::max(w, h) * scale / t.dpr;
    if (shortCss > kLineLikeMaxCss || longCss < shortCss * 2) return false;
    const bool full = fullLine(shortCss);
    SkPaint paint;
    paint.setColor4f(ink(quantizeInk(box.sourceAlpha, full)));
    paint.setStyle(SkPaint::kStroke_Style);
    paint.setStrokeWidth(static_cast<float>(lineDevicePx(t.dpr, full)));
    paint.setStrokeCap(SkPaint::kButt_Cap);
    paint.setAntiAlias(true);
    const bool vertical = h >= w;
    const double startX = vertical ? x + w / 2 : x, startY = vertical ? y : y + h / 2;
    const double endX = vertical ? startX : x + w, endY = vertical ? y + h : startY;
    double dev[9], inverse[9];
    deviceMatrix(t, dev);
    if (invert(dev, inverse)) {
        const SkPoint start = project(dev, startX, startY), end = project(dev, endX, endY);
        t.canvas->save();
        t.canvas->concat(skMatrix(inverse));
        t.canvas->drawLine(start, end, paint);
        t.canvas->restore();
    } else {
        paint.setStrokeWidth(static_cast<float>(lineDevicePx(t.dpr, full) / scale));
        t.canvas->drawLine(static_cast<float>(startX), static_cast<float>(startY),
                           static_cast<float>(endX), static_cast<float>(endY), paint);
    }
    return true;
}

// sksl comments live here because the literal bytes ship. transparent pixels
// read as paper-bright for silhouette edges; sketch mode displaces samples
// with low-frequency noise; dots use a staggered feathered lattice; one-bit
// mode uses a half-density ordered dither over an 8x8 bayer table; crosshatch
// adds its counter-diagonal only in the darkest tier; a stroke a few pixels
// wide is one ridge line rather than a sobel's double edge; final coverage
// preserves transparent overlay regions. panel films a lit pixel panel: one
// hard-edged square per cell of whole device pixels, lit by its source pixel in
// boosted color, a one-pixel gap, and a bloom from rings two and five cells
// out. green films the structural drawing as a green crt trace: soft,
// vertically smeared phosphor dots ramping deep green through mint to
// cyan-white cores, a bloom from a disc four cells across and a light leak
// from a far wider one, both sampled at jittered points so they read as grain.
constexpr const char* kCompositeSksl = R"sksl(
uniform shader src;uniform float px;uniform half4 ink;uniform half4 paper;
uniform float mode;uniform float edgeLo;uniform float edgeHi;
float hash(float2 p){return fract(sin(dot(p,float2(127.1,311.7)))*43758.5453);}
float vnoise(float2 p) {
float2 i=floor(p),f=fract(p),u=f*f*(3.0-2.0*f);
float a=hash(i),b=hash(i+float2(1.0,0.0)),c=hash(i+float2(0.0,1.0)),d=hash(i+float2(1.0,1.0));
return mix(mix(a,b,u.x),mix(c,d,u.x),u.y);
}
float luma(float2 p){half4 c=src.eval(p);float a=float(c.a);if(a<0.001){return 1.0;}
return clamp(float(dot(c.rgb,half3(0.299,0.587,0.114)))/a,0.0,1.0);}

float wireframeBayer8(float2 cell) {
  float x = mod(cell.x, 8.0);
  float y = mod(cell.y, 8.0);
  half4 low = y < 1.0 ? half4(0.0, 2.0, 32.0, 34.0)
    : y < 2.0 ? half4(3.0, 1.0, 35.0, 33.0)
    : y < 3.0 ? half4(48.0, 50.0, 16.0, 18.0)
    : y < 4.0 ? half4(51.0, 49.0, 19.0, 17.0)
    : y < 5.0 ? half4(12.0, 14.0, 44.0, 46.0)
    : y < 6.0 ? half4(15.0, 13.0, 47.0, 45.0)
    : y < 7.0 ? half4(60.0, 62.0, 28.0, 30.0)
    : half4(63.0, 61.0, 31.0, 29.0);
  half4 high = y < 1.0 ? half4(8.0, 10.0, 40.0, 42.0)
    : y < 2.0 ? half4(11.0, 9.0, 43.0, 41.0)
    : y < 3.0 ? half4(56.0, 58.0, 24.0, 26.0)
    : y < 4.0 ? half4(59.0, 57.0, 27.0, 25.0)
    : y < 5.0 ? half4(4.0, 6.0, 36.0, 38.0)
    : y < 6.0 ? half4(7.0, 5.0, 39.0, 37.0)
    : y < 7.0 ? half4(52.0, 54.0, 20.0, 22.0)
    : half4(55.0, 53.0, 23.0, 21.0);
  half4 row = x < 4.0 ? low : high;
  float column = mod(x, 4.0);
  float value = column < 1.0 ? float(row.x) : column < 2.0 ? float(row.y) : column < 3.0 ? float(row.z) : float(row.w);
  return (value + 0.5) / 64.0;
}


float wireframeRidgeAlong(float c, float a, float b) {
  return max(min(c - a, c - b), min(a - c, b - c));
}

float ridgeAt(float2 p, float2 stepX, float2 stepY) {
  float c = luma(p);
  float ridge = 0.0;
  ridge = max(ridge, wireframeRidgeAlong(c, luma(p + stepX * 1.0), luma(p - stepX * 1.0)));
  ridge = max(ridge, wireframeRidgeAlong(c, luma(p + stepY * 1.0), luma(p - stepY * 1.0)));
  ridge = max(ridge, wireframeRidgeAlong(c, luma(p + (stepX + stepY) * 1.0), luma(p - (stepX + stepY) * 1.0)));
  ridge = max(ridge, wireframeRidgeAlong(c, luma(p + (stepX - stepY) * 1.0), luma(p - (stepX - stepY) * 1.0)));
  ridge = max(ridge, wireframeRidgeAlong(c, luma(p + stepX * 2.0), luma(p - stepX * 2.0)));
  ridge = max(ridge, wireframeRidgeAlong(c, luma(p + stepY * 2.0), luma(p - stepY * 2.0)));
  ridge = max(ridge, wireframeRidgeAlong(c, luma(p + (stepX + stepY) * 2.0), luma(p - (stepX + stepY) * 2.0)));
  ridge = max(ridge, wireframeRidgeAlong(c, luma(p + (stepX - stepY) * 2.0), luma(p - (stepX - stepY) * 2.0)));
  return ridge;
}

float3 straight(float2 p){half4 c=src.eval(p);float a=float(c.a);if(a<0.001){return float3(0.0);}return clamp(float3(c.rgb)/a,0.0,1.0);}
float rgbLuma(float2 p){return dot(straight(p),float3(0.2126,0.7152,0.0722));}
float3 panelLight(float2 p){float3 d=straight(p);d=pow(max(mix(float3(rgbLuma(p)),d,1.3),0.0),float3(1.5))*1.45;float pk=max(max(d.r,d.g),d.b);return min(d+float3(max(pk-1.0,0.0)*0.5),float3(1.0));}
half4 panel(float2 xy) {
float cell=max(floor(1.34*px+0.5),3.0);float2 cp=xy/cell,ctr=floor(cp)+0.5,local=floor(fract(cp)*cell);
float3 lit=panelLight(ctr*cell),near=float3(0.0),far=float3(0.0);
for(int i=0;i<8;i++){float an=float(i)*0.7854;float2 dir=float2(cos(an),sin(an));near+=panelLight((ctr+dir*2.0)*cell);far+=panelLight((ctr+dir*5.0)*cell);}
float3 glow=near*(0.22/8.0)+far*(0.12/8.0);
float on=step(local.x,cell-2.0)*step(local.y,cell-2.0);
float3 col=on*(float3(0.02,0.02,0.025)+lit)+glow+lit*0.08;
return half4(half3(min(col,float3(1.0))),1.0)*half(smoothstep(0.02,0.2,float(src.eval(xy).a)));
}
float glevel(float2 c,float cell){float v=0.0;for(int i=0;i<3;i++){for(int j=0;j<3;j++){v=max(v,rgbLuma(c+(float2(float(i),float(j))-1.0)*(cell/3.0)));}}return min(v*1.2,1.0);}
float3 gramp(float v){float3 c=mix(float3(0.03,0.32,0.14),float3(0.3,1.0,0.6),smoothstep(0.0,0.55,v));return mix(c,float3(0.82,1.0,0.95),smoothstep(0.6,1.0,v))*pow(v,0.8);}
float ring(float2 c,float r){float j=hash(c)*6.283,v=0.0;for(int i=0;i<12;i++){float an=float(i)*0.5236+j,rr=r*sqrt(fract(hash(c+float(i))+float(i)*0.618));v+=rgbLuma(c+float2(cos(an),sin(an))*rr);}return v/12.0;}
half4 green(float2 xy) {
float cell=max(floor(1.6*px+0.5),3.0);float2 cp=xy/cell,ctr=floor(cp)+0.5,c=ctr*cell;
float v=glevel(c,cell),b=0.0;
for(int i=0;i<8;i++){float an=float(i)*0.7854;b+=glevel(c+float2(cos(an),sin(an))*cell,cell);}
float lv=max(v,b*(0.85/8.0));
float near=ring(xy,4.0*cell)*1.6,leak=ring(xy,24.0*cell)*1.5;
float2 d=fract(cp)-0.5;float spot=exp(-(d.x*d.x/0.05+d.y*d.y/0.11));
float3 col=gramp(lv)*(0.3+0.95*spot)+gramp(min(near,1.0))*0.4+float3(0.04,0.42,0.26)*leak*0.55+float3(0.0,0.03,0.022)*(0.6+0.4*spot);
return half4(half3(min(col,float3(1.0))),1.0)*half(smoothstep(0.02,0.2,float(src.eval(xy).a)));
}
half4 main(float2 xy) {
if(mode>6.5){return green(xy);}
if(mode>5.5){return panel(xy);}
float2 p=xy;if(mode>0.5&&mode<1.5){float n1=vnoise(p/(13.0*px)),n2=vnoise(p/(13.0*px)+float2(41.3,17.9));p+=(float2(n1,n2)-0.5)*(2.8*px);}
float s=px,tl=luma(p+float2(-s,-s)),tc=luma(p+float2(0.0,-s)),tr=luma(p+float2(s,-s));
float ml=luma(p+float2(-s,0.0)),mr=luma(p+float2(s,0.0)),bl=luma(p+float2(-s,s)),bc=luma(p+float2(0.0,s)),br=luma(p+float2(s,s));
float gx=(tr+2.0*mr+br)-(tl+2.0*ml+bl),gy=(bl+2.0*bc+br)-(tl+2.0*tc+tr);
float line=max(smoothstep(edgeLo,edgeHi,sqrt(gx*gx+gy*gy)),smoothstep(edgeLo,edgeHi,4.0*ridgeAt(p,float2(s,0.0),float2(0.0,s))));
float lc=luma(p),shade=0.0;
if(mode>3.5){float dark=1.0-lc,cell=8.0*px;float2 g=xy/cell;g.x+=0.5*floor(mod(g.y,2.0));float d=length(fract(g)-0.5)*cell;float r=smoothstep(0.12,0.95,dark)*(0.35*cell);shade=1.0-smoothstep(r-px,r+px,d);
}else if(mode>2.5){shade=(1.0-lc)*0.5>1.0-wireframeBayer8(floor(xy/px))?1.0:0.0;
}else if(mode>1.5){float dark=1.0-lc,t1=smoothstep(0.5,0.7,dark),t2=smoothstep(0.72,0.88,dark);float h1=step(0.91,fract((xy.x+xy.y)/(16.0*px))),h2=step(0.91,fract((xy.x-xy.y)/(16.0*px)));shade=max(t1*h1,t2*h2);}
float t=clamp(max(line,shade),0.0,1.0);half4 col=mix(paper,ink,half(t));
float srcA=float(src.eval(xy).a),cover=smoothstep(0.02,0.2,srcA);return half4(col.rgb*col.a,col.a)*half(cover);
}
)sksl";


}  // namespace

State& state() { return current; }

double lineDevicePx(double dpr, bool full) {
    return std::max(1.0, jsRound((full ? kLineFullCss : kLineHalfCss) * dpr));
}

SkColor4f ink(InkLevel level) {
    if (level == kInkFull) return current.ink;
    return mix(current.ground, current.ink, level == kInkDim ? 0.48 : 0.18);
}

void drawBox(const Target& t, int slot, double x, double y, double w, double h, double opacity,
             bool maskedMaterial, const float* fill, const std::function<void()>& ownBackground) {
    const Visual box = boxVisual(slot, opacity, maskedMaterial, t.dark, fill);
    if (!box.draw || drawLineLike(t, x, y, w, h, box)) return;
    const auto border = peach_style_store::borderBox(slot, t.dark);
    const SkRect bounds = SkRect::MakeXYWH(x, y, w, h);
    if (box.gradientMask) t.canvas->saveLayer(&bounds, nullptr);
    // an opaque surface (or a glass material, which occludes what it floats
    // over) fills with paper first, so content behind it does not read through
    if (box.fill) {
        SkPaint paint;
        paint.setColor4f(box.flatShade ? flatShade() : current.ground);
        paint.setAntiAlias(true);
        drawGeometry(t, slot, paint, x, y, w, h, border.radii);
    }
    // a shaded surface is a field of marks over its real geometry; the marks
    // never occlude, and at icon scale a few marks read as noise, not tone
    if (box.shadeDensity > 0 && w >= kShadeMinSize && h >= kShadeMinSize) {
        if (auto shader = ditherShader(t, current.ink, box.shadeDensity)) {
            SkPaint paint;
            paint.setAntiAlias(false);
            paint.setShader(std::move(shader));
            drawGeometry(t, slot, paint, x, y, w, h, border.radii);
        }
    }
    if (box.gradientMask) {
        SkPaint mask;
        mask.setBlendMode(SkBlendMode::kDstIn);
        t.canvas->saveLayer(&bounds, &mask);
        ownBackground();
        t.canvas->restore();
        t.canvas->restore();
    }
    if (box.stroke && !policyStyle(slot, "_wireframeBackdrop").truthy()) {
        SkPaint paint;
        paint.setColor4f(current.ink);
        strokeOnGrid(t, slot, paint, x, y, w, h, border.radii, nullptr, true);
    }
}

void drawBorders(const Target& t, int slot, double x, double y, double w, double h) {
    const auto border = peach_style_store::borderBox(slot, t.dark);
    const double* widths = border.widths;
    if (widths[0] <= 0 && widths[1] <= 0 && widths[2] <= 0 && widths[3] <= 0) return;
    SkPaint paint;
    paint.setColor4f(current.ink);
    const bool allSides = widths[0] > 0 && widths[1] > 0 && widths[2] > 0 && widths[3] > 0;
    // one decision for the whole border keeps a corner from changing weight;
    // the strongest authored side wins
    const double authoredCss = *std::max_element(widths, widths + 4) * deviceScale(t) / t.dpr;
    strokeOnGrid(t, slot, paint, x, y, w, h, border.radii, allSides ? nullptr : widths,
                 fullLine(authoredCss));
}

void drawPlaceholder(const Target& t, int slot, double x, double y, double w, double h) {
    SkPaint paint;
    paint.setColor4f(current.ground);
    t.canvas->drawRect(SkRect::MakeXYWH(x, y, w, h), paint);
    paint.setColor4f(current.ink);
    strokeOnGrid(t, slot, paint, x, y, w, h, peach_style_store::borderBox(slot, t.dark).radii,
                 nullptr, true);
    paint.setStrokeWidth(static_cast<float>(lineDevicePx(t.dpr, true) / deviceScale(t)));
    t.canvas->drawLine(x, y, x + w, y + h, paint);
    t.canvas->drawLine(x + w, y, x, y + h, paint);
}

}  // namespace peach_wireframe

namespace peach_wireframe {

sk_sp<SkRuntimeEffect> effect(int index) {
    static const sk_sp<SkRuntimeEffect> composite =
        SkRuntimeEffect::MakeForShader(SkString(kCompositeSksl)).effect;
    return index == 0 ? composite : nullptr;
}

void composite(SkSurface* surface, double dpr) {
    const auto shaderEffect = effect(0);
    if (current.composite < 0 || !shaderEffect || !surface) return;
    const int w = surface->width(), h = surface->height();
    // the pass cannot render into the surface it samples: a full-surface
    // snapshot aliases the live backing texture, and shading back into it is
    // texture feedback that reads transparent black on some gl backends. so it
    // renders into a sibling and blits back
    const auto scratch = surface->makeSurface(SkImageInfo::Make(
        w, h, surface->imageInfo().colorType(), kPremul_SkAlphaType, SkColorSpace::MakeSRGB()));
    if (!scratch) return;
    // one row short on purpose: a sub-rect snapshot is a real copy, reliable
    // on software gl once the swap chain is warm; clamp sampling repaints the
    // missing bottom row
    auto image = surface->makeImageSnapshot(SkIRect::MakeWH(w, h - 1));
    if (!image) return;
    const float uniforms[12] = {
        static_cast<float>(std::max(1.0, dpr)),
        current.ink.fR, current.ink.fG, current.ink.fB, current.ink.fA,
        current.paper.fR, current.paper.fG, current.paper.fB, current.paper.fA,
        static_cast<float>(current.composite),
        // sobel magnitude thresholds, tuned for ui content where hairlines
        // matter and gradients stay quiet
        0.35f, 0.9f};
    sk_sp<SkShader> children[] = {image->makeShader(
        SkTileMode::kClamp, SkTileMode::kClamp, SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kNone))};
    SkPaint paint;
    paint.setShader(shaderEffect->makeShader(SkData::MakeWithCopy(uniforms, sizeof(uniforms)), children, 1));
    paint.setBlendMode(SkBlendMode::kSrc);
    scratch->getCanvas()->drawRect(SkRect::MakeIWH(w, h), paint);
    // drop the source before writing back into the surface it references
    paint.setShader(nullptr);
    children[0].reset();
    image.reset();
    const auto result = scratch->makeImageSnapshot();
    if (!result) return;
    SkPaint blit;
    blit.setBlendMode(SkBlendMode::kSrc);
    surface->getCanvas()->drawImageRect(result, SkRect::MakeIWH(w, h), SkRect::MakeIWH(w, h),
                                        SkSamplingOptions(SkFilterMode::kNearest, SkMipmapMode::kNone),
                                        &blit, SkCanvas::kStrict_SrcRectConstraint);
}

}  // namespace peach_wireframe

namespace {
void wireframePalette() {
    using namespace peach_wireframe;
    auto& s = state();
    const float neutral = s.dark || s.mode == 6 ? 0.78f : 0.235f;
    const SkColor4f ink = s.inkOverride.fA >= 0 ? s.inkOverride :
        s.mode == 5 ? SkColor4f{0.722f, 0.851f, 0.949f, 1} :
        s.mode == 7 ? SkColor4f{0.3f, 1, 0.6f, 1} : SkColor4f{neutral, neutral, neutral, 1};
    if (ink != s.ink) tiles.clear();
    s.ink = ink;
    s.paper = s.paperOverride.fA >= 0 ? s.paperOverride :
        s.mode == 5 ? SkColor4f{0.082f, 0.243f, 0.408f, 1} :
        SkColor4f{0, 0, 0, s.mode >= 6 ? 1.f : 0.f};
    const double inkLuma = 0.299 * ink.fR + 0.587 * ink.fG + 0.114 * ink.fB;
    s.ground = s.paper.fA > 0.001 ? s.paper : inkLuma > 0.5 ?
        SkColor4f{0.055f, 0.055f, 0.063f, 1} : SkColor4f{0.965f, 0.965f, 0.972f, 1};
}

}  // namespace

// the wireframe mode: `mode` indexes clean, sketch, hatch, onebit, dots,
// blueprint, panel, green (-1 for none or an unknown style); an ink or paper
// alpha below 0 follows the scheme
extern "C" EMSCRIPTEN_KEEPALIVE void peach_wireframe_configure(int mode, int wallpaper, float inkR,
        float inkG, float inkB, float inkA, float paperR, float paperG, float paperB,
        float paperA) {
    using namespace peach_wireframe;
    auto& s = state();
    s.inkOverride = inkA < 0 ? SkColor4f{0, 0, 0, -1} : SkColor4f{inkR, inkG, inkB, inkA};
    s.paperOverride =
        paperA < 0 ? SkColor4f{0, 0, 0, -1} : SkColor4f{paperR, paperG, paperB, paperA};
    s.mode = mode;
    s.structural = mode == 0 || mode == 5 || mode == 7;
    s.wallpaperHidden = s.structural && !wallpaper;
    s.composite = mode == 0 || mode == 5 ? -1 : mode;
    ++s.epoch;
    wireframePalette();
}

namespace {

void targetWireframe(double target, bool dark) {
    auto& s = peach_wireframe::state();
    s.surface = peach::lanePointer<SkSurface>(target);
    if (s.dark == dark) return;
    s.dark = dark;
    wireframePalette();
}
}  // namespace

extern "C" EMSCRIPTEN_KEEPALIVE int peach_wireframe_flags() {
    using namespace peach_wireframe;
    const auto& s = state();
    return int(drawing()) | (int(s.composite >= 0) << 1) |
        (int(drawing() && s.wallpaperHidden) << 2);
}
extern "C" EMSCRIPTEN_KEEPALIVE void peach_wireframe_target(double target, int dark) {
    targetWireframe(target, dark != 0);
}
extern "C" EMSCRIPTEN_KEEPALIVE void peach_wireframe_composite(double target, double dpr,
                                                              int readback) {
    auto* surface = peach::lanePointer<SkSurface>(target);
    if (readback) {
        const auto info = SkImageInfo::Make(surface->width(), 1, kRGBA_8888_SkColorType,
            kUnpremul_SkAlphaType, SkColorSpace::MakeSRGB());
        std::vector<uint8_t> row(info.minRowBytes());
        surface->readPixels(info, row.data(), row.size(), 0, surface->height() / 2);
    } else peach_wireframe::composite(surface, dpr);
}
