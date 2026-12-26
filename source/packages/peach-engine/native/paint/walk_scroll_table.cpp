#include "walk_internal.h"
#include "../core/scene_producer.h"

using namespace peach_walk;
using namespace peach_scene;

namespace peach_walk {

// ran: ios 27 UIKitCore's _hideScrollIndicator:afterDelay:animated: block
// uses a 1s delay and animateWithDuration:0.25 with curve bits 0 in options
// 0xf000000. the iphone 16 Settings capture (video sha256
// 75dd5907d69bc74235f396fbce8c42f4597036ee8765818c757bb62a54a6220c) has its
// last moving frame at 2.700s and indicator opacity 0.83, 0.43, 0.05, and
// 0.00 at video times 3.765, 3.830, 3.893, and 3.950s. ios 27 keeps the
// indicator at full alpha from the first dragged frame through the lift; the
// hide that follows an animated programmatic scroll runs at once over 0.5s;
// original mounted ios 27 UIScrollView flash opacity animations last 0.5s.
constexpr double kIndicatorFadeDelayMs = 1000;
constexpr double kIndicatorFadeMs = 250;
constexpr double kIndicatorProgrammaticHideMs = 500;
constexpr double kIndicatorMoveThreshold = 0.01;
constexpr double kIndicatorFlashMs = 500;
// scroll-platform.ts IOS_SCROLL_INDICATOR_MIN_OVERSCROLL_LENGTH
constexpr double kIndicatorMinOverscrollLength = 7;

// native-scroll-momentum.ts roundToIosPixel
double roundToIosPixel(double value, double scale) {
    if (scale == 1) return std::copysign(std::floor(std::abs(value) + 0.5), value);
    const double whole = std::floor(value);
    return whole + std::floor((value - whole) * scale + 0.5) / scale;
}

// the scroll lane along the indicator's axis
double indicatorOffset(int slot, const ScrollIndicatorRecord& s) {
    return doubles(slot)[s.horizontal ? kScrollX : kScrollY];
}

struct IndicatorShape {
    double pos;
    double length;
    double alpha;
};

// where the indicator sits along its track at content offset `offset`, and
// how opaque it draws: ios lays it out as UIScrollView's
// _iOS_frameForLayoutVerticalScrollIndicatorWithBounds: does, on the device
// pixel grid and shortened past either end; android takes the viewport's share
// of the track and travels the rest
IndicatorShape indicatorShape(const ScrollIndicatorRecord& s, double offset) {
    const double alpha = std::max(s.opacity, s.idleOpacity) * s.alphaScale;
    const double scrolled = offset - s.minOffset;
    if (!s.ios) {
        const double trackLength = s.viewport - s.startInset - s.endInset;
        const double length =
                std::max(s.minLength, s.viewport / (s.viewport + s.scrollRange) * trackLength);
        const double travel = trackLength - length - s.trackMargin * 2;
        const double progress = std::max(0.0, std::min(1.0, scrolled / s.scrollRange));
        return {s.startInset + s.trackMargin + progress * travel, length, alpha};
    }
    const double trackStart = s.startInset + s.trackMargin;
    const double trackLength = s.viewport - s.startInset - s.endInset - s.trackMargin * 2;
    const double full = std::max(
            s.minLength,
            roundToIosPixel(s.viewport / (s.viewport + s.scrollRange) * trackLength, s.scale));
    if (scrolled < 0)
        return {trackStart, std::max(kIndicatorMinOverscrollLength, full + scrolled), alpha};
    if (scrolled > s.scrollRange) {
        const double length =
                std::max(kIndicatorMinOverscrollLength, full - (scrolled - s.scrollRange));
        return {trackStart + trackLength - length, length, alpha};
    }
    return {roundToIosPixel(offset + trackStart + (trackLength - full) * (scrolled / s.scrollRange),
                            s.scale) -
                    offset,
            full, alpha};
}

// scroll-indicator-state.ts hasScrollIndicatorAnimation
bool indicatorAnimating(const ScrollIndicatorRecord& s, double now) {
    return (!std::isnan(s.flashStart) && now < s.flashStart + kIndicatorFlashMs) ||
           (s.opacity > 0 && now >= s.lastActive + kIndicatorFadeDelayMs);
}

extern "C" void peach_scroll_indicator_scrolled(int slot);

// step the indicator at `now`, then lay out its shape. true when
// that differs from what the last tick laid out
bool tickIndicator(int slot, double now) {
    ScrollIndicatorRecord& s = scrollIndicators[slot];
    const double offset = indicatorOffset(slot, s);
    if (std::abs(offset - s.lastScroll) > kIndicatorMoveThreshold) {
        if (now > 0) {
            s.opacity = 1;
            s.lastActive = now;
            s.flashStart = NAN;
            s.hideMs = kIndicatorFadeMs;
            peach_scroll_indicator_scrolled(slot);
        }
    } else if (!std::isnan(s.flashStart)) {
        const double elapsed = now - s.lastActive - kIndicatorFadeDelayMs;
        const double progress = std::max(
                0.0, std::min(1.0, (elapsed >= 0 ? elapsed : now - s.flashStart) /
                                           kIndicatorFlashMs));
        const double eased = peach_motion::sampleCubicBezierEasing(progress, 0.42, 0, 0.58, 1);
        s.opacity = elapsed >= 0 ? 1 - eased : eased;
    } else if (s.opacity > 0 && now > 0) {
        if (s.lastActive <= 0) s.lastActive = now;
        const double since = now - s.lastActive;
        if (since > kIndicatorFadeDelayMs) {
            const double progress = std::min(1.0, (since - kIndicatorFadeDelayMs) / s.hideMs);
            s.opacity = 1 - peach_motion::sampleCubicBezierEasing(progress, 0.42, 0, 0.58, 1);
        }
    }
    s.lastScroll = offset;
    const IndicatorShape shape = indicatorShape(s, offset);
    if (shape.pos == s.drawnPos && shape.length == s.drawnLength && shape.alpha == s.drawnAlpha)
        return false;
    if ((shape.alpha > 0) != (s.drawnAlpha > 0) && !s.promotedLayer) peach_paint::retainedChanged(slot);
    s.drawnPos = shape.pos;
    s.drawnLength = shape.length;
    s.drawnAlpha = shape.alpha;
    return true;
}

// the indicator leaves the live slots. a released node's slot starts over; a
// resting one keeps the offset its next scroll moves from
void dropIndicator(int slot, bool release) {
    if (slot < static_cast<int>(scrollIndicators.size())) {
        ScrollIndicatorRecord& s = scrollIndicators[slot];
        if (s.track || s.drawnAlpha > 0 || s.lastActive != 0 || !std::isnan(s.lastScroll) ||
            !std::isnan(s.flashStart) || s.promotedLayer || s.opacity != 0 || s.drawnLength != 0) {
            if (s.drawnAlpha > 0 && !s.promotedLayer) peach_paint::retainedChanged(slot);
            const double lastScroll = s.lastScroll;
            const int horizontal = s.horizontal;
            const bool promotedLayer = s.promotedLayer;
            s = ScrollIndicatorRecord{};
            if (!release) {
                s.lastScroll = lastScroll;
                s.horizontal = horizontal;
                s.promotedLayer = promotedLayer;
            }
        }
    }
    if (!liveIndicators.empty())
        liveIndicators.erase(std::remove(liveIndicators.begin(), liveIndicators.end(), slot),
                             liveIndicators.end());
}

peach_damage::Damage indicatorDamage(int slot, bool chrome) {
    if (size_t(slot) >= scrollIndicators.size()) return chrome ? peach_damage::kFullDamage : peach_damage::kNoDamage;
    auto& s = scrollIndicators[slot];
    auto now = peach_damage::kNoDamage;
    if (s.drawnAlpha > 0) {
        const double* d = doubles(slot);
        double box[4];
        peach_box_scroll_indicator_rect(0, 0, d[kWidth], d[kHeight], s.horizontal, s.drawnPos,
                                        s.drawnLength, s.thickness, s.margin, s.rtl, box);
        now = {box[0] - 1, box[1] - 1, box[2] + 1, box[3] + 1, false, false};
    }
    const auto before = std::exchange(s.drawnBox, now);
    return chrome ? peach_damage::kFullDamage : peach_damage::join(before, now);
}

// the indicator as the last tick laid it out, over the scroll view's box
void drawIndicator(SkCanvas* canvas, int slot, double x, double y, double w, double h) {
    const ScrollIndicatorRecord& s = scrollIndicators[slot];
    peach_box_scroll_indicator(canvas, x, y, w, h, s.horizontal, s.drawnPos, s.drawnLength,
                               s.thickness, s.margin, s.radius, static_cast<float>(s.drawnAlpha),
                               s.white, s.rtl);
}

// only an opaque fill already visited in this raster can close a reader's backdrop.
void addCover(const Walk& walk, int slot, double childX, double childY) {
    const int32_t* i = ints(slot);
    const double* d = doubles(slot);
    const int bits = i[kPaintBits];
    if (walk.pathAlpha != 1 || d[kOpacity] != 1 || peach_paint::nodeFacts(slot).gradientMask ||
        peach_paint::nodeFacts(slot).cssClip ||
        (i[kFlags] & (kTransformStyle | kStickyHeader | kPresentedBox | kHoisted | kHoistHost |
                      kZDynamic | kPortalView | kSourceLayerProjection)) ||
        (i[kPaintKind] != kKindBox && i[kPaintKind] != kKindHost) ||
        !(bits & kPaintFill) || floats(slot)[kFill + 3] < 1 ||
        (bits & (kPaintGradient | kPaintGlass | kPaintMaterial | kPaintBlendLayer |
                 kPaintFillBlend | kPaintMixBlend | kPaintViewMask))) return;
    SkDevice* device = SkCanvasPriv::TopDevice(walk.canvas);
    const SkMatrix matrix = walk.canvas->getTotalMatrix();
    if (device != scrollRaster->device || !device->isClipRect() ||
        device->isClipAntiAliased() || !matrix.isScaleTranslate()) return;
    const double radius = std::max({d[kRadii], d[kRadii + 1], d[kRadii + 2], d[kRadii + 3]});
    const SkRect box = SkRect::MakeXYWH(childX + d[kX], childY + d[kY], d[kWidth], d[kHeight]);
    SkIRect inner = matrix.mapRect(box.makeInset(radius, radius)).roundIn();
    if (inner.intersect(device->devClipBounds())) {
        scrollRaster->cover.op(inner, SkRegion::kUnion_Op);
        scrollRaster->uncertain.op(inner, SkRegion::kDifference_Op);
    }
}

// the most a backdrop reader's material or glass capture reads past the box it
// draws in, in its own points; -1 when it samples further than its programs
// bound, and -2 when it reads no backdrop
double readerReach(int slot) {
    if (doubles(slot)[kOpacity] <= 0) return -2;
    const int bits = ints(slot)[kPaintBits];
    if (bits & (kPaintBlendLayer | kPaintMixBlend | kPaintMaskSamplesBackdrop |
                kPaintMaskSeedsBackdrop)) return -1;
    if (!(bits & (kPaintGlass | kPaintMaterial)))
        return slot < static_cast<int>(inks.size()) && inks[slot].glass >= 0 ? -1 : -2;
    double reach = 0;
    const double* d = doubles(slot);
    if ((bits & kPaintGlass) && !glassPrograms.localReader(slot, d[kWidth], d[kHeight], reach))
        return -1;
    if (bits & kPaintMaterial) {
        const auto* material = materialRecord(slot);
        if (!material) return -1;
        if (material->flags & (kMaterialVariable | kMaterialCapture)) return -1;
        if (!(material->flags & kMaterialWithinBounds))
            reach = std::max(reach, std::ceil(3 * std::max(material->lightSigma, material->darkSigma) *
                                            jsMin(1, material->amount / 100)));
    }
    return reach;
}

// a backdrop reader inside a strip draws into the strip when everything it
// can sample lies in the strip's own pixels over the content's opaque cover:
// its backdrop is then content that moves with it, as a backdrop layer inside
// a scrolled core animation layer tree samples layers that scroll with it
bool readerHeld(const Walk& walk, int slot, double childX, double childY) {
    ScrollRaster& raster = *scrollRaster;
    if (!raster.localCapture || raster.scroll < 0 || (ints(slot)[kFlags] & kTransformStyle))
        return false;
    const int bits = ints(slot)[kPaintBits];
    const double reach = readerReach(slot);
    if (reach < 0) return false;
    const double* d = doubles(slot);
    const SkMatrix matrix = walk.canvas->getTotalMatrix();
    if (!matrix.isScaleTranslate()) return false;
    const double x = childX + d[kX], y = childY + d[kY];
    SkRect read = matrix.mapRect(SkRect::MakeLTRB(
            static_cast<float>(x - reach), static_cast<float>(y - reach),
            static_cast<float>(x + d[kWidth] + reach),
            static_cast<float>(y + d[kHeight] + reach)));
    // past the target surface a capture clamps there and here alike
    if (!read.intersect(SkRect::Make(raster.target))) return true;
    const bool contained = SkRect::Make(raster.pixels).contains(read);
    const bool covered = raster.opaque || raster.cover.contains(read.roundOut());
    const bool uncertain = raster.uncertain.intersects(read.roundOut());
    if (contained && covered && !uncertain) return true;
    if (bits & kPaintMaterial) {
        SkIRect output = matrix.mapRect(SkRect::MakeXYWH(x, y, d[kWidth], d[kHeight])).roundOut();
        if (output.intersect(raster.pixels)) raster.uncertain.op(output, SkRegion::kUnion_Op);
        return true;
    }
    return false;
}

// a strip raster's visit of `slot`: what it draws is recorded, and a node that
// paints anything but itself in isolation stops the raster
void scrollVisit(const Walk& walk, int slot, double childX, double childY) {
    addCover(walk, slot, childX, childY);
    const int32_t* i = ints(slot);
    const double* d = doubles(slot);
    if (mirrorChildren(slot) || peach_paint::surfaceFrameDraws(slot) ||
        (i[kFlags] & (kStickyHeader | kHoisted | kHoistHost |
                      kSourceLayerProjection | kPortalView)) ||
        ((i[kFlags] & kPortalHost) && !hostedPortals.empty() &&
         hostedPortals.find(slot) != hostedPortals.end() &&
         !hostedPortals.find(slot)->second.empty()))
        scrollAbort(kStripAbortFlags, true);
    if (i[kFlags] & (kPresentedBox | kZDynamic))
        scrollAbort(kStripAbortFlags, false);
    if (((i[kPaintBits] & (kPaintGlass | kPaintMaterial | kPaintBlendLayer | kPaintMixBlend |
                           kPaintMaskSeedsBackdrop)) ||
         (slot < static_cast<int>(inks.size()) && inks[slot].glass >= 0)) &&
        !readerHeld(walk, slot, childX, childY))
        scrollAbort(kStripAbortReader);
    i = ints(slot);
    d = doubles(slot);
    if (peach_classic_layout::active(slot))
        scrollAbort(kStripAbortLayout, true);
    const Layer* layer = layers.find(slot);
    scrollRaster->visits.push_back(
            {slot, i[kTag], layer ? layer->generation : 0, peach_paint::retainedSubtreeRevision(slot), d[kBoundsGen],
             d[kSelfGen], d[kSubGen], d[kOpacity], d[kScrollX], d[kScrollY], d[kKindStamp], d[kX],
             d[kY], d[kWidth], d[kHeight], orderRevisionAt(slot)});
}

bool visitHolds(const ScrollVisit& visit) {
    const int slot = visit.slot;
    const int32_t* i = ints(slot);
    const double* d = doubles(slot);
    const Layer* layer = layers.find(slot);
    return i[kTag] == visit.tag && (layer ? layer->generation : 0) == visit.layerGeneration &&
           peach_paint::retainedSubtreeRevision(slot) == visit.revision && d[kBoundsGen] == visit.boundsGen &&
           d[kSelfGen] == visit.selfGen && d[kSubGen] == visit.subGen &&
           d[kOpacity] == visit.opacity && d[kScrollX] == visit.scrollX &&
           d[kScrollY] == visit.scrollY;
}

bool scrollVisitCurrent(const ScrollVisit& visit) {
    // native presentation bindings can be stationary. every lane write moves
    // the node's and its ancestors' bounds generations, which visitHolds checks.
    return visitHolds(visit) && !peach_classic_layout::active(visit.slot);
}

// the slots a strip drew, stamped while its visits are checked
std::vector<uint32_t> stripDrawn;
uint32_t stripDrawnEpoch = 0;

// whether every change beneath `slot` (content-space start `y` along the
// scroll axis) since a strip visit recorded `since` lies in nodes the strip
// did not draw and paints out of the band [top, bottom) in content points along
// that axis. a changed node the strip drew answers through its own visit, and
// one painting into the band that the strip drew inside a retained ancestor
// holds while only its descendants changed
bool beneathOutsideBand(const Walk& walk, int slot, double y, const ScrollVisit& since,
                        double top, double bottom, bool horizontal, int depth) {
    const double* d = doubles(slot);
    // a generation no changed child explains moved for the node itself
    bool sub = !(d[kSubGen] > since.subGen);
    bool bounds = !(d[kBoundsGen] > since.boundsGen);
    bool revision = !(peach_paint::retainedSubtreeRevision(slot) > since.revision);
    for (int child = ints(slot)[kFirstChild]; child >= 0; child = ints(child)[kNextSibling]) {
        const double* c = doubles(child);
        const bool childSub = c[kSubGen] > since.subGen;
        const bool childBounds = c[kBoundsGen] > since.boundsGen;
        const bool childRevision = peach_paint::retainedSubtreeRevision(child) > since.revision;
        if (!childSub && !childBounds && !childRevision) continue;
        sub |= childSub;
        bounds |= childBounds;
        revision |= childRevision;
        if (child < static_cast<int>(stripDrawn.size()) && stripDrawn[child] == stripDrawnEpoch)
            continue;
        const int flags = ints(child)[kFlags];
        if (std::isnan(y) || depth > 64 ||
            (flags & (kStickyHeader | kPresentedBox | kHoisted | kHoistHost | kZDynamic)))
            return false;
        extentPaintFloor = walk.floor;
        const PaintExtent extent = subtreePaintExtent(child, walk.layoutVersion, walk.android);
        if (!extent.finite) return false;
        if (flags & kTransformStyle) {
            // an authored planar transform moves the box as subtreePaintExtent maps it
            Rect rect;
            if (!(flags & kExtentTransform) ||
                (flags & (kPresentationLayerTransform | kTransformUnbounded)) ||
                !(extent.left >= 0) || !(extent.top >= 0) || !(extent.right <= c[kWidth]) ||
                !(extent.bottom <= c[kHeight])) return false;
            const double* matrix = extentLayoutMatrix(child);
            if (!matrix || !projectedBounds(matrix, c[kX], c[kY], c[kWidth], c[kHeight], rect))
                return false;
            const double start = horizontal ? rect.x : rect.y;
            const double end = start + (horizontal ? rect.w : rect.h);
            if (y + end <= top || y + start >= bottom) continue;
            return false;
        }
        const double childY = y + c[horizontal ? kX : kY];
        if (childY + (horizontal ? extent.right : extent.bottom) <= top ||
            childY + (horizontal ? extent.left : extent.top) >= bottom)
            continue;
        if (childBounds || c[kSelfGen] > since.subGen || c[kKindStamp] < 0 ||
            c[kKindStamp] > since.subGen || (flags & kVerticalScroll))
            return false;
        if (!beneathOutsideBand(walk, child, childY, since, top, bottom, horizontal, depth + 1))
            return false;
    }
    return sub && bounds && revision;
}

// a visit whose node changed only beneath it, every change outside the band:
// a row that ticks or animates elsewhere in the content leaves this band as it
// was, as core animation leaves the other layers' backing stores
bool changedOutsideBand(const Walk& walk, int scroll, const ScrollVisit& visit, double top,
                        double bottom, bool horizontal) {
    const int slot = visit.slot;
    const int32_t* i = ints(slot);
    const double* d = doubles(slot);
    if (i[kTag] != visit.tag || d[kSelfGen] != visit.selfGen || d[kKindStamp] != visit.kindStamp ||
        d[kOpacity] != visit.opacity || d[kScrollX] != visit.scrollX ||
        d[kScrollY] != visit.scrollY || d[kX] != visit.x || d[kY] != visit.y ||
        d[kWidth] != visit.width || d[kHeight] != visit.height ||
        orderRevisionAt(slot) != visit.orderRevision || peach_classic_layout::active(slot) ||
        ((i[kFlags] & kTransformStyle) && d[kBoundsGen] != visit.boundsGen))
        return false;
    // the node's content-space start, unknown under a transform, pin or nested scroll
    double y = 0;
    int at = slot;
    for (; at >= 0 && at != scroll; at = ints(at)[kParent]) {
        if (ints(at)[kFlags] & (kTransformStyle | kStickyHeader | kPresentedBox | kHoisted |
                                kHoistHost | kZDynamic | (at == slot ? 0 : kVerticalScroll))) {
            y = NAN;
            break;
        }
        y += doubles(at)[horizontal ? kX : kY];
    }
    if (at != scroll) y = NAN;
    return beneathOutsideBand(walk, slot, y, visit, top, bottom, horizontal, 0);
}

// a moving scroll view's content in device-pixel strips, as core animation
// keeps a scrolled layer tree's backing stores while only the scroll layer's
// bounds origin changes: each strip is the scroll view's children rastered
// once over a band of its content along the scroll axis, anchored to the
// content origin on one sub-pixel phase, and composited at the live content
// origin while the nodes it drew hold and every other change beneath them
// stays out of its band. a vertical band is kScrollStripHeight pixels and a
// horizontal one the viewport's width, so a pager's page is one band. each
// strip rasters a margin of content past both ends of its band: kStripMargin
// points on a horizontal one, so a backdrop reader near a band's end samples
// the content beside it (readerHeld), and one pixel on a vertical one, so a
// strip resampled between pixels reads content past its end. without it skia
// trims the strip to its image and blends the trimmed edge. a changed band
// rasters again alone, and one that changes again within kScrollRestaleMs of
// its raster draws live. a strip lands on the pixel grid when the origin keeps
// the phase it was rastered at and is resampled otherwise; the surface
// repaints exactly once the app's motion ends. a band reaching a node that
// cannot draw in isolation (a volatile or unclassified javascript paint, a
// backdrop reader whose backdrop is not the strip's own content) draws live
// each frame while the other bands stay strips; one reaching a node drawn away
// from its band (a pinned or hoisted node, a layout animation) refuses the
// scroll view until its motion ends
constexpr int kScrollStripHeight = 512;
constexpr double kStripMargin = 96;
constexpr int kScrollDropLimit = 8;
constexpr double kScrollRestaleMs = 50;
constexpr int kScrollKeys = 16;
struct ScrollStrip {
    int index;
    sk_sp<SkImage> image;
    double bytes;
    std::vector<ScrollVisit> visits;
    std::vector<int32_t> images;
    double rasterMs;
};
struct ScrollBacking {
    int tag = -1;
    uintptr_t target = 0;
    double lastScrollX = NAN, lastScrollY = NAN, lastOriginC = NAN;
    bool refused = false;
    int drops = 0;
    // the frame inputs every strip was rastered under, and their grid: the
    // content origin's phase along and across the scroll axis, the strip's
    // start across it, its length along it, its margin and its breadth
    double key[kScrollKeys] = {};
    double phase = 0, crossPhase = 0, crossOrigin = 0;
    int length = 0, margin = 0, breadth = 0;
    std::vector<ScrollStrip> strips;
    // bands whose raster met a backdrop reader or volatile paint, drawn live
    std::vector<int> live;

    void release() {
        for (const ScrollStrip& strip : strips) motionBytes -= strip.bytes;
        strips.clear();
        live.clear();
    }
};
std::unordered_map<int, ScrollBacking> scrollBackings;

// release every scroll backing on the canvas, or on every canvas for null
void releaseScrollBackings(uintptr_t target) {
    for (auto& entry : scrollBackings) {
        ScrollBacking& backing = entry.second;
        if (target && backing.target != target) continue;
        backing.release();
        backing.refused = false;
        backing.drops = 0;
        backing.lastScrollX = backing.lastScrollY = NAN;
    }
}

// the opaque color a plain box fills its whole box with, as the strip's
// background: content scrolled over a uniform fill shows the same pixels
// wherever it moves
bool opaqueBackground(int slot, SkColor4f& color, double inset) {
    const int32_t* i = ints(slot);
    const double* d = doubles(slot);
    const int bits = i[kPaintBits];
    const float* fill = floats(slot) + kFill;
    if ((i[kPaintKind] != kKindBox && i[kPaintKind] != kKindHost) || !(bits & kPaintFill) ||
        fill[3] < 1 || d[kOpacity] != 1 ||
        !std::all_of(d + kRadii, d + kRadii + 4, [inset](double r) { return r >= 0 && r <= inset; }) ||
        (bits & (kPaintGradient | kPaintGlass | kPaintMaterial | kPaintBlendLayer |
                 kPaintFillBlend | kPaintMixBlend | kPaintViewMask | kPaintMaskSamplesBackdrop |
                 kPaintMaskSeedsBackdrop)))
        return false;
    color = {fill[0], fill[1], fill[2], 1};
    return true;
}

bool scrollContent(Walk& walk, int slot, double childX, double childY, double txOffX,
                   double txOffY, const Clip* clip, double pathGen) {
    SkCanvas* canvas = walk.canvas;
    SkCanvas* target = peach_recorded::ProgramCanvas::target(canvas);
    const uintptr_t targetId = reinterpret_cast<uintptr_t>(target);
    const bool vertical = (ints(slot)[kFlags] & kVerticalScroll) != 0;
    // a horizontal scroll view reaches its strips once its content has moved
    if (!vertical && !(doubles(slot)[kScrollX] != 0)) return false;
    scrollCensus(kScrollEntered);
    const auto gate = [](StripGate reason) {
        scrollCensus(kScrollGates + reason);
        return false;
    };
    if (!(walk.flags & kWalkAppMotion)) return gate(kStripGateMotion);
    if (!(walk.flags & kWalkGpuBacked)) return gate(kStripGateGpu);
    if ((walk.flags & (kWalkRecording | kWalkPortal | kWalkNoViewportCull)) ||
        ((walk.flags & kWalkNoReplay) && !walk.fadeNoReplay))
        return gate(kStripGateWalk);
    if (walk.retaining || scrollRaster || glassPrograms.capturing() || drawingSourceProjections || walk.pathAlpha != 1 ||
        !clip || !target->getSurface())
        return gate(kStripGateState);
    const int32_t* i = ints(slot);
    const double* d = doubles(slot);
    ScrollBacking& backing = scrollBackings[slot];
    if (backing.tag != i[kTag] || backing.target != targetId) {
        backing.release();
        backing = {};
        backing.tag = i[kTag];
        backing.target = targetId;
    }
    // a still walk releases the backings, so a motion's first frame has no
    // earlier offset and draws live: a gesture that never moves the content
    // keeps the pixels the still frames drew
    const bool moved = !std::isnan(backing.lastScrollY) &&
                       (backing.lastScrollX != d[kScrollX] || backing.lastScrollY != d[kScrollY]);
    backing.lastScrollX = d[kScrollX];
    backing.lastScrollY = d[kScrollY];
    if (backing.refused) return gate(kStripGateRefused);
    if (backing.strips.empty() && !moved) return gate(kStripGateStill);
    const SkMatrix matrix = canvas->getTotalMatrix();
    if (!matrix.isScaleTranslate() || !(matrix.getScaleX() > 0) || !(matrix.getScaleY() > 0))
        return gate(kStripGateMatrix);
    const double sx = matrix.getScaleX(), sy = matrix.getScaleY();
    const double tx = matrix.getTranslateX(), ty = matrix.getTranslateY();
    // the scale, translation, content origin and viewport clip along the
    // scroll axis (a) and across it (c), in device pixels
    const double sa = vertical ? sy : sx, sc = vertical ? sx : sy;
    const double ta = vertical ? ty : tx, tc = vertical ? tx : ty;
    const double offA = vertical ? txOffY : txOffX, offC = vertical ? txOffX : txOffY;
    const double originA = vertical ? sy * childY + ty : sx * childX + tx;
    const double originC = vertical ? sx * childX + tx : sy * childY + ty;
    const double clipA0 = vertical ? clip->top : clip->left;
    const double clipA1 = vertical ? clip->bottom : clip->right;
    const double clipC0 = vertical ? clip->left : clip->top;
    const double clipC1 = vertical ? clip->right : clip->bottom;
    // strips keep the cross phase they were rastered at, so a content origin
    // sliding across the scroll axis is drawn live until it holds still
    const bool crossMoved = backing.lastOriginC != originC;
    backing.lastOriginC = originC;
    if (crossMoved) {
        backing.release();
        return gate(kStripGateMatrix);
    }
    const double low = sc * (clipC0 - offC) + tc;
    const double high = sc * (clipC1 - offC) + tc;
    const double span = sa * (clipA1 - clipA0);
    SkColor4f background;
    const bool opaque = !vertical && opaqueBackground(slot, background);
    const float* fill = floats(slot) + kFill;
    const double key[kScrollKeys] = {walk.dpr, walk.paintEpoch, walk.fontGeneration, walk.floor,
                                     sx, sy, low - originC, high - originC,
                                     vertical ? 0.0 : 1.0, vertical ? 0.0 : std::ceil(span),
                                     opaque ? 1.0 : 0.0, fill[0], fill[1], fill[2], fill[3],
                                     static_cast<double>(walk.swiftUIOpacity)};
    if (!std::equal(key, key + kScrollKeys, backing.key)) {
        if (!backing.strips.empty()) {
            backing.release();
            if (++backing.drops > kScrollDropLimit) backing.refused = true;
            if (backing.refused) return gate(kStripGateKey);
        }
        std::copy(key, key + kScrollKeys, backing.key);
        backing.phase = originA - std::floor(originA);
        backing.crossPhase = originC - std::floor(originC);
        backing.crossOrigin = std::floor(low - originC + backing.crossPhase) - backing.crossPhase;
        backing.breadth = static_cast<int>(std::ceil(high - originC - backing.crossOrigin));
        backing.length = vertical ? kScrollStripHeight : static_cast<int>(std::ceil(span));
        backing.margin = vertical ? 1 : static_cast<int>(std::ceil(kStripMargin * sa));
    }
    const int extent = backing.length + 2 * backing.margin;
    if (backing.breadth <= 0 || backing.length <= 0 || backing.breadth > hosts.params.maxSidePx ||
        extent > hosts.params.maxSidePx)
        return gate(kStripGateSize);
    // a band and its margins in content points along the scroll axis
    const auto bandStart = [&](int index) {
        return (static_cast<double>(index) * backing.length - backing.phase) / sa;
    };
    const double marginPoints = backing.margin / sa;
    size_t held = 0;
    for (ScrollStrip& strip : backing.strips) {
        if (++stripDrawnEpoch == 0) {
            std::fill(stripDrawn.begin(), stripDrawn.end(), 0);
            stripDrawnEpoch = 1;
        }
        for (const ScrollVisit& visit : strip.visits) {
            if (visit.slot >= static_cast<int>(stripDrawn.size())) stripDrawn.resize(visit.slot + 1, 0);
            stripDrawn[visit.slot] = stripDrawnEpoch;
        }
        const double top = bandStart(strip.index) - marginPoints;
        const double bottom = bandStart(strip.index + 1) + marginPoints;
        bool current = true;
        for (ScrollVisit& visit : strip.visits) {
            if (scrollVisitCurrent(visit)) continue;
            if (!changedOutsideBand(walk, slot, visit, top, bottom, !vertical)) {
                current = false;
                break;
            }
            const Layer* layer = layers.find(visit.slot);
            const double* vd = doubles(visit.slot);
            visit.layerGeneration = layer ? layer->generation : 0;
            visit.revision = peach_paint::retainedSubtreeRevision(visit.slot);
            visit.boundsGen = vd[kBoundsGen];
            visit.subGen = vd[kSubGen];
        }
        if (current) {
            if (&backing.strips[held] != &strip) backing.strips[held] = std::move(strip);
            held++;
            continue;
        }
        motionBytes -= strip.bytes;
        if (walk.frameMs - strip.rasterMs < kScrollRestaleMs) backing.live.push_back(strip.index);
    }
    backing.strips.resize(held);

    // the strips the frame's clip shows
    const SkIRect shown = canvas->getDeviceClipBounds();
    if (shown.isEmpty()) return false;
    scrollCensus(kScrollReached);
    const double base = originA - backing.phase;
    const double shownLow = vertical ? shown.top() : shown.left();
    const double shownHigh = vertical ? shown.bottom() : shown.right();
    const int first = static_cast<int>(std::floor((shownLow - base) / backing.length));
    const int last = static_cast<int>(std::floor((shownHigh - 1 - base) / backing.length));
    const auto stripAt = [&](int index) -> ScrollStrip* {
        for (ScrollStrip& strip : backing.strips)
            if (strip.index == index) return &strip;
        return nullptr;
    };
    const auto liveAt = [&](int index) {
        return std::find(backing.live.begin(), backing.live.end(), index) != backing.live.end();
    };
    const double crossStart = originC + backing.crossOrigin;
    const auto raster = [&](int index) -> int {
        const double bytes = static_cast<double>(canvas->imageInfo().bytesPerPixel()) *
                             backing.breadth * extent;
        if (!backings.makeRoom(bytes, motionMaxBytes)) {
            scrollCensus(kScrollBudget);
            return 0;
        }
        const int width = vertical ? backing.breadth : extent;
        const int height = vertical ? extent : backing.breadth;
        sk_sp<SkSurface> surface = canvas->makeSurface(canvas->imageInfo().makeWH(width, height));
        if (!surface) return 0;
        SkCanvas* strip = surface->getCanvas();
        strip->clear(opaque ? background : SkColors::kTransparent);
        const double stripStart =
                base + static_cast<double>(index) * backing.length - backing.margin;
        const double stripLeft = vertical ? crossStart : stripStart;
        const double stripTop = vertical ? stripStart : crossStart;
        const SkMatrix stripMatrix = SkMatrix(matrix).postTranslate(static_cast<float>(-stripLeft),
                                                                    static_cast<float>(-stripTop));
        strip->setMatrix(stripMatrix);
        const double bandLow = (stripStart - ta) / sa + offA;
        const double bandHigh = (stripStart + extent - ta) / sa + offA;
        const Clip band = vertical ? Clip{clip->left, bandLow, clip->right, bandHigh}
                                   : Clip{bandLow, clip->top, bandHigh, clip->bottom};
        // the strip is the content's motion image, so nothing under it makes
        // one (scrollRaster), while its records still replay offset in motion
        Walk rastering = walk;
        rastering.canvas = strip;
        rastering.damage = nullptr;
        rastering.scissored = false;
        rastering.damageId = 0;
        rastering.collect = false;
        ScrollRaster state;
        state.canvas = strip;
        state.device = SkCanvasPriv::TopDevice(strip);
        state.scroll = slot;
        state.pixels = SkIRect::MakeWH(width, height);
        state.target = SkIRect::MakeXYWH(static_cast<int>(std::floor(-stripLeft)),
                                         static_cast<int>(std::floor(-stripTop)),
                                         target->imageInfo().width(), target->imageInfo().height());
        state.opaque = opaque;
        state.localCapture = !vertical;
        scrollRaster = &state;
        Walk* previous = retainedWalk;
        retainedWalk = &rastering;
        const auto imageBase = paintedImages.size();
        {
            peach_replay::Scope observation(walk.frameMs, slot, false);
            if (!vertical) {
                peach_glass::GlassPrograms::LocalCapture capture(glassPrograms, surface.get(),
                                                                walk.dpr, walk.frameMs);
                walkChildren(rastering, slot, childX, childY, txOffX, txOffY, &band, pathGen);
            } else {
                walkChildren(rastering, slot, childX, childY, txOffX, txOffY, &band, pathGen);
            }
        }
        retainedWalk = previous;
        scrollRaster = nullptr;
        const SkIRect visibleBand = vertical
                ? SkIRect::MakeXYWH(0, backing.margin, width, backing.length)
                : SkIRect::MakeXYWH(backing.margin, 0, backing.length, height);
        if (state.uncertain.intersects(visibleBand)) state.aborted = true;
        if (state.aborted && !state.whole) {
            backing.live.push_back(index);
            return 2;
        }
        if (state.aborted) {
            scrollCensus(kScrollRefused);
            backing.release();
            backing.refused = true;
            return -1;
        }
        sk_sp<SkImage> image = peach_surface_snapshot::take(std::move(surface));
        if (!image) return 0;
        motionBytes += bytes;
        scrollCensus(kScrollRastered);
        backing.strips.push_back({index, std::move(image), bytes, std::move(state.visits),
                                  std::vector<int32_t>(paintedImages.begin() + imageBase,
                                                       paintedImages.end()),
                                  walk.frameMs});
        return 1;
    };
    for (int index = first; index <= last; index++) {
        if (stripAt(index) || liveAt(index)) continue;
        const int made = raster(index);
        if (made < 0) return false;
        if (made == 0) return false;
    }
    // one strip past the shown ones ahead of the content, and the strips well
    // past them released
    if (!stripAt(last + 1) && !liveAt(last + 1)) raster(last + 1);
    else if (!stripAt(first - 1) && !liveAt(first - 1)) raster(first - 1);
    if (backing.refused) return false;
    size_t kept = 0;
    for (ScrollStrip& strip : backing.strips) {
        if (strip.index >= first - 2 && strip.index <= last + 2) {
            // self-moving a strip clears its dependency and image vectors
            if (&backing.strips[kept] != &strip) backing.strips[kept] = std::move(strip);
            kept++;
        }
        else motionBytes -= strip.bytes;
    }
    backing.strips.resize(kept);

    canvas->save();
    canvas->setMatrix(SkMatrix::I());
    const bool grid = std::abs(crossStart - std::round(crossStart)) < 1e-4 &&
                      std::abs(base - std::round(base)) < 1e-4;
    const SkSamplingOptions sampling(grid ? SkFilterMode::kNearest : SkFilterMode::kLinear);
    const float cross = static_cast<float>(grid ? std::round(crossStart) : crossStart);
    for (int index = first; index <= last; index++) {
        const ScrollStrip* strip = stripAt(index);
        if (!strip) continue;
        const double start = base + static_cast<double>(index) * backing.length;
        const float along = static_cast<float>(grid ? std::round(start) : start);
        const float drawX = vertical ? cross : along;
        const float drawY = vertical ? along : cross;
        const float width = static_cast<float>(vertical ? backing.breadth : backing.length);
        const float height = static_cast<float>(vertical ? backing.length : backing.breadth);
        const SkRect src = vertical ? SkRect::MakeXYWH(0, backing.margin, width, height)
                                    : SkRect::MakeXYWH(backing.margin, 0, width, height);
        const SkRect dst = SkRect::MakeXYWH(drawX, drawY, width, height);
        peach_replay::observe(canvas, slot, "scroll-strip", strip->image, dst);
        scrollCensus(kScrollComposited);
        canvas->drawImageRect(strip->image, src, dst, sampling, nullptr,
                              SkCanvas::kFast_SrcRectConstraint);
        noteMotion(canvas, walk.damageId, walk.dpr, drawX, drawY, width, height);
        for (int image : strip->images) {
            paintedImages.push_back(image);
        }
    }
    canvas->restore();
    // each run of live bands in one walk, so a reader across a band edge draws once
    for (int index = first; index <= last; index++) {
        if (!liveAt(index)) continue;
        int end = index;
        while (end < last && liveAt(end + 1)) end++;
        const double from = (base + static_cast<double>(index) * backing.length - ta) / sa;
        const double to = (base + static_cast<double>(end + 1) * backing.length - ta) / sa;
        const Clip band = vertical ? Clip{clip->left, std::max(clip->top, from + offA), clip->right,
                                          std::min(clip->bottom, to + offA)}
                                   : Clip{std::max(clip->left, from + offA), clip->top,
                                          std::min(clip->right, to + offA), clip->bottom};
        canvas->save();
        const SkRect bandRect =
                vertical ? SkRect::MakeLTRB(static_cast<float>(clip->left - txOffX),
                                            static_cast<float>(from),
                                            static_cast<float>(clip->right - txOffX),
                                            static_cast<float>(to))
                         : SkRect::MakeLTRB(static_cast<float>(from),
                                            static_cast<float>(clip->top - txOffY),
                                            static_cast<float>(to),
                                            static_cast<float>(clip->bottom - txOffY));
        canvas->clipRect(bandRect);
        scrollCensus(kScrollLive);
        walkChildren(walk, slot, childX, childY, txOffX, txOffY, &band, pathGen);
        canvas->restore();
        index = end;
    }
    walk.unrecorded++;
    walk.drawn++;
    return true;
}

TableGeometry tableGeometry(int at) {
    const double* a = doubles(at);
    return {a[kX], a[kY], a[kWidth], a[kHeight], a[kTranslateX], a[kTranslateY],
            a[kMatrix], a[kMatrix + 1], a[kMatrix + 2], a[kMatrix + 3], a[kMatrix + 4],
            a[kMatrix + 5], a[kMatrix + 6], a[kMatrix + 7], a[kMatrix + 8],
            a[kZoomScale], a[kStickyHidden],
            static_cast<double>(ints(at)[kFlags] & (kTransform | kLayoutTransform)),
            peach_animation::slotWritten(at)};
}

// a frame table: an unchanged motion frame composites without walking the
// scene. one walk records the static paint between what changes each frame
// (a glass node's glass, other backdrop readers, animated, scrolled, pinned
// nodes, group opacity around them, volatile javascript paint) as device-space runs,
// rasters each run once on the device pixel grid, and records those nodes
// with the canvas state the walk reached them under. a frame whose walk
// inputs and visited nodes hold draws the runs unsampled and visits only the
// live nodes, which may still draw from their own backings. a run is drawn
// apart from what lies under it, so the surface repaints exactly once the
// app's motion ends
constexpr int kTableKeys = 29;
constexpr int kTableLayoutKey = 15;
// the tables a walk may drop for changed nodes within a few frames of
// recording them before it refuses them
constexpr int kTableDropLimit = 4;
constexpr int kTableSettledUses = 3;
struct FrameTable {
    double key[kTableKeys] = {};
    double lastKey[kTableKeys] = {};
    bool hasLast = false;
    bool valid = false;
    bool refused = false;
    int drops = 0;
    int drawn = 0;
    int uses = 0;
    std::vector<TableRun> runs;
    std::vector<TableOp> ops;
    std::vector<ScrollVisit> visits;
    std::vector<TableGeometry> geometries;
    // each visit's kind stamp, which a reclassification moves, and where each
    // visited node's visit is
    std::vector<double> stamps;
    std::unordered_map<int, size_t> visited;
    std::vector<int32_t> images;
    // visited nodes seen changing themselves, which the next recordings draw live
    std::vector<int> changedLive;
    // the root's bounds generation, subtree generation and child order when
    // the table recorded, and the hosted portals its walk reaches, which lay
    // out under other roots
    double rootBounds = 0;
    double rootSubGen = 0;
    uint64_t rootRevision = 0;
    uint64_t rootOrder = 0;
    double outputVersion = 0;
    std::vector<int> portals;

    void release() {
        for (const TableRun& run : runs) motionBytes -= run.bytes;
        runs.clear();
        ops.clear();
        visits.clear();
        geometries.clear();
        stamps.clear();
        visited.clear();
        images.clear();
        valid = false;
    }
};
std::map<std::tuple<uintptr_t, int, int>, FrameTable> frameTables;

void releaseFrameTables(uintptr_t target) {
    for (auto at = frameTables.begin(); at != frameTables.end();) {
        if (target && std::get<0>(at->first) != target) {
            ++at;
            continue;
        }
        at->second.release();
        at = frameTables.erase(at);
    }
}

bool tableAbort(int reason) {
    if (!tableRaster) return false;
    if (tableRaster->abort < 0) tableRaster->abort = reason;
    return true;
}

// ends the run before a live op and starts the next under the canvas's state.
// false when a layer is open, which cannot stand apart from the runs
bool tableSplit(TableOp op) {
    TableRaster& table = *tableRaster;
    TableCanvas& canvas = *table.canvas;
    if (canvas.layers > 0) {
        tableAbort(kTableAbortLayer);
        return false;
    }
    table.runs.push_back({table.recorder.finishRecordingAsPicture()});
    table.ops.push_back(std::move(op));
    SkCanvas* next = table.recorder.beginRecording(table.cull, &table.bbh);
    canvas.removeAll();
    applyClipLevels(next, canvas.levels, canvas.getTotalMatrix());
    canvas.addCanvas(next);
    return true;
}

// backdrop reading, driven, sticky, presented, dynamic z and volatile
// javascript nodes draw live. a glass node outside a
// layer of its own draws only its glass live (paintBox). any other node draws
// into the runs until the table sees it change
bool tableSelfLive(const TableRaster& table, int slot) {
    const int32_t* i = ints(slot);
    const int bits = i[kPaintBits];
    const bool glassLayer =
            (bits & kPaintGlass) &&
            (filterRecord(slot) ||
             (slot < static_cast<int>(shadows.size()) &&
              std::any_of(shadows[slot].begin(), shadows[slot].end(),
                          [](const ShadowOp& op) { return op.kind >= kShadowContentLayer; })));
    return peach_paint::nodeFacts(slot).noteScale != peach_paint::CanvasNoteScale::none ||
           mirrorChildren(slot) || peach_paint::surfaceFrameDraws(slot) || doubles(slot)[kScrollX] != 0 ||
           (i[kFlags] & (kStickyHeader | kPresentedBox | kZDynamic)) ||
           (bits & (kPaintMaterial | kPaintBlendLayer | kPaintMixBlend |
                    kPaintMaskSamplesBackdrop | kPaintMaskSeedsBackdrop)) ||
           peach_style_store::backdropRecord(slot).warpReadsBackdrop() ||
           peach_paint::nodeFacts(slot).cssBlendIsolation ||
           glassLayer || castsFromSilhouette(slot) || glassEdge(slot) || androidRipple(slot) ||
           peach_glass_container::live(slot) ||
           androidSwitch(slot) || peach_activity_indicator::hasPaint(slot) ||
           (slot < static_cast<int>(inks.size()) && inks[slot].glass >= 0) ||
           peach_classic_layout::active(slot) || peach_animation::drivesSlot(slot) ||
           std::find(table.changedLive->begin(), table.changedLive->end(), slot) !=
                   table.changedLive->end() ||
           peach_text_input::holdsCaret(slot) ||
           // javascript paint has no native proof that it can draw apart from
           // its destination (for example, a vibrancy runtime blender).
           i[kPaintKind] == kKindJs;
}

// a frame table recording's visit of `slot`: true when the node draws live
// each frame, which ends the run before it and records the node in its place
bool tableVisit(Walk& walk, int slot, double childX, double childY, double txOffX,
                double txOffY, const Clip* clip, double pathGen, bool chunk) {
    TableRaster& table = *tableRaster;
    // decide isolation from the paint this visit will draw, before it can
    // enter a run. a fresh or stale kind may classify as a backdrop reader.
    if (!classificationCurrent(walk, slot, pathGen)) classifyNative(walk, slot, pathGen);
    const int32_t* i = ints(slot);
    const double* d = doubles(slot);
    if (i[kFlags] & kSourceLayerProjection) {
        tableAbort(kTableAbortFlags);
        return true;
    }
    // recording a layer in device space would capture its children's coordinates.
    // an overview still filling cells needs the GPU recorder on the destination.
    const bool live = tableSelfLive(table, slot) || fillingOverview(slot, walk.flags) ||
                      ((i[kPaintBits] & kPaintLayer) && d[kOpacity] < 1);
    // a portal view draws only as its walk's root or its host's hosted portal
    if (live && (i[kFlags] & kPortalView) && slot != walk.hosted) {
        tableAbort(kTableAbortFlags);
        return true;
    }
    if (!live) {
        const Layer* layer = layers.find(slot);
        table.visited[slot] = table.visits.size();
        table.geometries.push_back(tableGeometry(slot));
        table.stamps.push_back(d[kKindStamp]);
        table.visits.push_back(
                {slot, i[kTag], layer ? layer->generation : 0,
                 slot < static_cast<int>(retainedRevisions.size()) ? retainedRevisions[slot] : 0,
                 d[kBoundsGen], d[kSelfGen], d[kSubGen], d[kOpacity], d[kScrollX], d[kScrollY]});
        return false;
    }
    // a retained program's own descendants draw inside it unvisited, and a
    // change among them moves the program's revision
    for (int at = i[kParent]; at >= 0; at = ints(at)[kParent]) {
        const auto found = table.visited.find(at);
        if (found == table.visited.end()) continue;
        ScrollVisit& ancestor = table.visits[found->second];
        if (ancestor.boundsGen < 0) break;
        ancestor.boundsGen = -1;
    }
    const TableCanvas& canvas = *table.canvas;
    TableOp op = {slot, i[kTag], childX, childY, txOffX, txOffY, pathGen, walk.retainedTx,
                  walk.retainedTy, clip != nullptr, chunk, clip ? *clip : Clip{0, 0, 0, 0},
                  walk.pathAlpha, walk.flags, canvas.getTotalMatrix(), canvas.levels};
    op.hosted = walk.hosted;
    tableSplit(std::move(op));
    return true;
}

// whether everything that changed under `slot` since generation `gen` is
// drawn apart from the runs: by a visited node's own visit, a live op, or a
// portal view's own pass. any other changed node misses
std::vector<int> tableSubtreePending;
bool tableSubtreeHolds(const FrameTable& table, int slot, double gen, uint64_t revision) {
    std::vector<int>& pending = tableSubtreePending;
    pending.clear();
    for (int child = ints(slot)[kFirstChild]; child >= 0; child = ints(child)[kNextSibling])
        pending.push_back(child);
    while (!pending.empty()) {
        const int at = pending.back();
        pending.pop_back();
        const double* d = doubles(at);
        if ((d[kSubGen] <= gen && peach_paint::retainedSubtreeRevision(at) <= revision) ||
            (ints(at)[kFlags] & kPortalView) || table.visited.count(at) ||
            std::any_of(table.ops.begin(), table.ops.end(),
                        [at](const TableOp& op) { return op.slot == at; }))
            continue;
        if (d[kSelfGen] > gen || peach_backdrop::ownOutputVersion(at) > table.outputVersion)
            return false;
        for (int child = ints(at)[kFirstChild]; child >= 0; child = ints(child)[kNextSibling])
            pending.push_back(child);
    }
    return true;
}

bool tableVisitCurrent(const FrameTable& table, size_t at) {
    // a presented node holds while its values do: each write moves its bounds
    // generation and its write generation
    ScrollVisit visit = table.visits[at];
    if (peach_classic_layout::active(visit.slot)) return false;
    // a change under the node holds while its own classification does
    const double* d = doubles(visit.slot);
    const auto revision = peach_paint::retainedSubtreeRevision(visit.slot);
    if (d[kSubGen] != visit.subGen || revision != visit.revision) {
        if (d[kKindStamp] != table.stamps[at] ||
            peach_backdrop::ownOutputVersion(visit.slot) > table.outputVersion ||
            !tableSubtreeHolds(table, visit.slot, visit.subGen, visit.revision))
            return false;
        visit.subGen = d[kSubGen];
        visit.revision = revision;
    }
    if (visit.boundsGen >= 0) return visitHolds(visit);
    visit.boundsGen = doubles(visit.slot)[kBoundsGen];
    return visitHolds(visit) && tableGeometry(visit.slot) == table.geometries[at];
}

// a visit that misses for its own state rather than only for what changed
// under it, which moves its subtree and bounds generations
bool tableVisitChangedItself(const FrameTable& table, size_t at) {
    ScrollVisit visit = table.visits[at];
    visit.subGen = doubles(visit.slot)[kSubGen];
    visit.boundsGen = doubles(visit.slot)[kBoundsGen];
    visit.revision = peach_paint::retainedSubtreeRevision(visit.slot);
    return peach_backdrop::ownOutputVersion(visit.slot) > table.outputVersion ||
           !visitHolds(visit) || tableGeometry(visit.slot) != table.geometries[at];
}

// whether a layout change under the table's root since it recorded moved only
// nodes the table answers for: a visit checks its own bounds and geometry, a
// live op draws where its node now is, and a node the table did not draw
// misses once its bounds move, as it may now be in view
bool tableLayoutHolds(const FrameTable& table, int slot) {
    if (orderRevisionAt(slot) != table.rootOrder) return false;
    std::vector<int>& pending = tableSubtreePending;
    pending.assign(table.portals.begin(), table.portals.end());
    pending.push_back(slot);
    while (!pending.empty()) {
        const int at = pending.back();
        pending.pop_back();
        if (!(doubles(at)[kBoundsGen] > table.rootBounds) ||
            std::any_of(table.ops.begin(), table.ops.end(),
                        [at](const TableOp& op) { return op.slot == at; }))
            continue;
        const auto found = table.visited.find(at);
        // a node its parent's program baked moves that program's revision,
        // which the visit of the program's node checks
        if (found == table.visited.end() && at != slot && at < static_cast<int>(retainedSites.size()) &&
            retainedSites[at].tag == ints(at)[kTag] && !retainedSites[at].live)
            continue;
        if (found == table.visited.end() && at != slot) return false;
        if (found != table.visited.end() && table.visits[found->second].boundsGen >= 0) continue;
        for (int child = ints(at)[kFirstChild]; child >= 0; child = ints(child)[kNextSibling])
            pending.push_back(child);
    }
    return true;
}

// a key holds when it differs at most in the global layout version and the
// layout under the root holds
bool tableKeyHolds(FrameTable& table, const double* key, int slot) {
    for (int at = 0; at < kTableKeys; at++)
        if (key[at] != table.key[at] && at != kTableLayoutKey) return false;
    if (key[kTableLayoutKey] != table.key[kTableLayoutKey] && !tableLayoutHolds(table, slot))
        return false;
    table.key[kTableLayoutKey] = key[kTableLayoutKey];
    return true;
}

bool tableVisitsCurrent(const FrameTable& table, int slot) {
    // a walk of the root's children alone never visits the root, so a child
    // that joins or shows under it moves only the root's subtree generation
    if (!table.visited.count(slot) &&
        (doubles(slot)[kSubGen] != table.rootSubGen ||
         peach_paint::retainedSubtreeRevision(slot) != table.rootRevision) &&
        !tableSubtreeHolds(table, slot, table.rootSubGen, table.rootRevision))
        return false;
    for (size_t at = 0; at < table.visits.size(); at++)
        if (!tableVisitCurrent(table, at)) return false;
    for (const TableOp& op : table.ops)
        if (ints(op.slot)[kTag] != op.tag) return false;
    return true;
}

// the live nodes on the canvas at their recorded state, between the runs
int compositeTable(Walk& walk, FrameTable& table) {
    SkCanvas* canvas = walk.canvas;
    const int base = walk.drawn;
    double* stats = walk.retainedStats ? walk.retainedStats + kTableStats : nullptr;
    const SkIRect clipBounds = canvas->getDeviceClipBounds();
    for (size_t at = 0; at < table.runs.size(); at++) {
        TableRun& run = table.runs[at];
        if (table.uses >= 1 && !run.image && run.picture && run.rasterizable &&
            SkIRect::Intersects(run.bounds, clipBounds)) {
            const double size = 4.0 * run.bounds.width() * run.bounds.height();
            sk_sp<SkSurface> surface =
                    backings.makeRoom(size, motionMaxBytes)
                            ? canvas->makeSurface(canvas->imageInfo().makeWH(
                                      run.bounds.width(), run.bounds.height()))
                            : nullptr;
            if (surface) {
                SkCanvas* raster = surface->getCanvas();
                raster->clear(SK_ColorTRANSPARENT);
                raster->translate(static_cast<float>(-run.bounds.left()),
                                  static_cast<float>(-run.bounds.top()));
                peach_recorded::draw(raster, run.picture.get());
                run.image = peach_surface_snapshot::take(std::move(surface));
                if (run.image) {
                    run.picture.reset();
                    run.at = {run.bounds.left(), run.bounds.top()};
                    run.bytes = size;
                    motionBytes += size;
                    if (stats) stats[kTableRasterBytes] += size;
                }
            }
            if (!run.image) run.rasterizable = false;
        }
        if (run.image) {
            canvas->save();
            canvas->resetMatrix();
            canvas->drawImage(run.image, static_cast<float>(run.at.x()),
                              static_cast<float>(run.at.y()),
                              SkSamplingOptions(SkFilterMode::kNearest));
            noteMotion(canvas, walk.damageId, walk.dpr, run.at.x(), run.at.y(),
                       run.image->width(), run.image->height());
            canvas->restore();
        } else if (run.picture) {
            canvas->save();
            canvas->resetMatrix();
            peach_recorded::draw(canvas, run.picture.get());
            canvas->restore();
        }
        if (at >= table.ops.size()) continue;
        const TableOp& op = table.ops[at];
        const int saved = canvas->save();
        applyClipLevels(canvas, op.levels, op.matrix);
        const int flags = walk.flags;
        walk.flags = (op.flags & ~kRetainedFrameFlags) | (flags & kRetainedFrameFlags);
        walk.pathAlpha = op.pathAlpha;
        walk.retainedTx = op.retainedTx;
        walk.retainedTy = op.retainedTy;
        if (op.glass) {
            if (!glassPrograms.hasProgram(op.slot, ints(op.slot)[kTag]))
                peach_glass_author::author(op.slot);
            glassPrograms.draw(canvas, op.slot,
                               glassKey(walk, op.slot, op.x, op.y, op.w, op.h, op.pathGen));
            if (glassPrograms.lastMoved() && !glassPrograms.lastMovedDev().isEmpty()) {
                const SkRect& r = glassPrograms.lastMovedDev();
                canvas->save();
                canvas->resetMatrix();
                noteMotion(canvas, walk.damageId, walk.dpr, r.left(), r.top(), r.width(),
                           r.height());
                canvas->restore();
            }
        } else {
            const int hosted = walk.hosted;
            walk.hosted = op.hosted;
            visit(walk, op.slot, op.childX, op.childY, op.txOffX, op.txOffY,
                  op.hasClip ? &op.clip : nullptr, op.pathGen, op.chunk);
            walk.hosted = hosted;
        }
        walk.flags = flags;
        walk.pathAlpha = 1;
        walk.retainedTx = walk.retainedTy = 0;
        canvas->restoreToCount(saved);
    }
    for (int image : table.images) {
        paintedImages.push_back(image);
    }
    return table.drawn + walk.drawn - base;
}

// records the walk's table and rasters its runs; false when some paint cannot
// stand apart from its runs, which refuses the table until the motion ends
bool recordTable(Walk& walk, FrameTable& table, int slot, bool self, int level, double childX,
                 double childY, double txOffX, double txOffY, const Clip* clip,
                 double pathGen) {
    if constexpr (!kClientPaintWalk) return false;
    const double outputVersion = peach_backdrop::currentOutputVersion();
    double* stats = walk.retainedStats ? walk.retainedStats + kTableStats : nullptr;
    SkCanvas* target = walk.canvas;
    // record the whole surface so damage changes only clip the replay. a
    // damage-bounded recording cannot stand for a later, different damage rect.
    const SkIRect device = SkIRect::MakeWH(target->imageInfo().width(),
                                          target->imageInfo().height());
    if (device.isEmpty()) return false;
    TableRaster state;
    state.cull = SkRect::Make(device);
    TableCanvas canvas(target->imageInfo().width(), target->imageInfo().height());
    canvas.clipRect(state.cull);
    canvas.setMatrix(target->getTotalMatrix());
    SkCanvas* first = state.recorder.beginRecording(state.cull, &state.bbh);
    applyClipLevels(first, canvas.levels, canvas.getTotalMatrix());
    canvas.addCanvas(first);
    state.canvas = &canvas;
    Walk recording = walk;
    recording.canvas = &canvas;
    recording.damage = nullptr;
    recording.scissored = false;
    recording.damageId = 0;
    recording.retainedStats = nullptr;
    recording.drawn = 0;
    state.changedLive = &table.changedLive;
    tableRaster = &state;
    Walk* previous = retainedWalk;
    retainedWalk = &recording;
    const auto imageBase = paintedImages.size();
    if (self) visit(recording, slot, childX, childY, txOffX, txOffY, clip, pathGen, true);
    else walkLevel(recording, slot, level, childX, childY, txOffX, txOffY, clip, pathGen);
    retainedWalk = previous;
    tableRaster = nullptr;
    canvas.removeAll();
    state.runs.push_back({state.recorder.finishRecordingAsPicture()});
    std::vector<int32_t> images(paintedImages.begin() + imageBase,
                                paintedImages.end());
    paintedImages.resize(imageBase);
    if (state.abort < 0 && canvas.unsupported) state.abort = kTableAbortCanvas;
    table.release();
    for (TableRun& run : state.runs) {
        if (state.abort >= 0) break;
        SkIRect pixels = run.picture->cullRect().roundOut();
        if (!pixels.intersect(device)) {
            run.picture.reset();
            continue;
        }
        const int ops = run.picture->approximateOpCount(true);
        const double size = 4.0 * pixels.width() * pixels.height();
        run.bounds = pixels;
        // defer offscreen surface rasterization until the first reuse so
        // one-frame tables never allocate surfaces that are never composited.
        run.rasterizable = ops > 24 && !(size > 4.0 * 1024.0 * 1024.0 && ops <= 96);
    }
    if (state.abort >= 0) {
        table.refused = true;
        if (stats) {
            stats[kTableAborted]++;
            stats[kTableAbortReasons + state.abort]++;
        }
        return false;
    }
    table.runs = std::move(state.runs);
    table.ops = std::move(state.ops);
    table.visits = std::move(state.visits);
    table.geometries = std::move(state.geometries);
    table.stamps = std::move(state.stamps);
    table.visited = std::move(state.visited);
    // a host under the root or under a portal it reaches draws its portals.
    // a change to any host's portals releases every table
    table.portals.clear();
    for (size_t before = SIZE_MAX; before != table.portals.size();) {
        before = table.portals.size();
        for (const auto& [host, hosted] : hostedPortals) {
            bool reached = false;
            for (int at = host; at >= 0 && !reached; at = ints(at)[kParent])
                reached = at == slot || std::find(table.portals.begin(), table.portals.end(),
                                                  at) != table.portals.end();
            for (const int32_t portal : hosted)
                if (reached && portal >= 0 &&
                    std::find(table.portals.begin(), table.portals.end(), portal) ==
                            table.portals.end())
                    table.portals.push_back(portal);
        }
    }
    table.rootBounds = doubles(slot)[kBoundsGen];
    table.rootSubGen = doubles(slot)[kSubGen];
    table.rootRevision = peach_paint::retainedSubtreeRevision(slot);
    table.rootOrder = orderRevisionAt(slot);
    table.outputVersion = outputVersion;
    table.images = std::move(images);
    table.drawn = recording.drawn;
    table.valid = true;
    if (stats) {
        stats[kTableRecorded]++;
        stats[kTableRuns] += static_cast<double>(table.runs.size());
        stats[kTableOps] += static_cast<double>(table.ops.size());
    }
    return true;
}

// a refresh control draws every frame it shows, so no strip, ink record or
// retained program holds it; true while its spinner turns
bool scrollRefresh(Walk& walk, int slot, double x, double y, double w, double h) {
    if (!kClientPaintWalk || !peach_paint::refreshShows(slot)) return false;
    walk.unrecorded++;
    if (scrollAbort(kStripAbortVolatile)) return false;
    return peach_paint::drawScrollRefresh(walk.canvas, slot, x, y, w, h, refreshFrame(walk));
}

bool stretches(int slot) {
    const auto& facts = peach_paint::nodeFacts(slot);
    return (facts.flags & peach_paint::kNodeEdgeEffect) && (facts.stretchX != 0 || facts.stretchY != 0);
}

// the children drawn alone onto an offscreen canvas the caller composites
void walkOffscreen(Walk& walk, int slot, SkCanvas* offscreen, double childX, double childY,
                   double txOffX, double txOffY, const Clip* clip, double pathGen) {
    Walk inner = walk;
    inner.canvas = offscreen;
    inner.damage = nullptr;
    inner.damageId = 0;
    inner.scissored = false;
    inner.retaining = false;
    inner.collect = false;
    inner.drawn = 0;
    ScrollRaster* scroll = scrollRaster;
    TableRaster* table = tableRaster;
    SkCanvas* mask = maskRecordingCanvas;
    SkCanvas* maskOuter = maskOuterCanvas;
    Walk* retained = retainedWalk;
    scrollRaster = nullptr;
    tableRaster = nullptr;
    maskRecordingCanvas = nullptr;
    maskOuterCanvas = nullptr;
    retainedWalk = &inner;
    walkChildren(inner, slot, childX, childY, txOffX, txOffY, clip, pathGen);
    scrollRaster = scroll;
    tableRaster = table;
    maskRecordingCanvas = mask;
    maskOuterCanvas = maskOuter;
    retainedWalk = retained;
    walk.drawn += inner.drawn;
    walk.flatDep |= inner.flatDep;
}

// an android overscroll stretch: the children once into a surface of their
// own, without damage or the rasters the frame records, then through the
// stretch shader
bool walkStretched(Walk& walk, int slot, double x, double y, double w, double h, double childX,
                   double childY, double txOffX, double txOffY, const Clip* clip, double pathGen) {
    if (!stretches(slot)) return false;
    const double stretchX = peach_paint::nodeFacts(slot).stretchX;
    const double stretchY = peach_paint::nodeFacts(slot).stretchY;
    walk.unrecorded++;
    if (scrollAbort(kStripAbortVolatile)) return true;
    SkSurface* parent = walk.canvas->getSurface();
    return peach::stretch::paint(walk.canvas, parent ? parent : walk.surface, x, y,
                                 w, h, walk.dpr, stretchX, stretchY,
                                 [&](SkCanvas* offscreen) {
        walkOffscreen(walk, slot, offscreen, childX, childY, txOffX, txOffY, clip, pathGen);
    });
}

// _sdfDisplacement draws the children offscreen and back through the union
// field of its two shapes
bool walkDisplaced(Walk& walk, int slot, double x, double y, double w, double h, double childX,
                   double childY, double txOffX, double txOffY, const Clip* clip, double pathGen) {
    if (!peach_paint::nodeFacts(slot).displaced) return false;
    double v[13];
    if (!peach_glass_author::displacement(slot, w, h, v)) return false;
    walk.unrecorded++;
    if (scrollAbort(kStripAbortVolatile) || w <= 0 || h <= 0) return true;
    SkSurface* parent = walk.canvas->getSurface();
    // as the stretch, a surface the device cannot give draws the children plainly
    peach_uikit_glass::SdfDisplacementDraw scope(
        parent ? parent : walk.surface, w, h, walk.dpr,
        v[0], v[1], v[2], v[3], v[5], v[6], v[7], v[8], v[12]);
    SkCanvas* offscreen = scope.prepare(x, y, walk.dpr);
    if (!offscreen) return false;
    glassPrograms.pushCaptureSpace(walk.canvas, offscreen, false);
    walkOffscreen(walk, slot, offscreen, childX, childY, txOffX, txOffY, clip, pathGen);
    glassPrograms.popCaptureSpace();
    float uniforms[13];
    for (int i = 0; i < 13; ++i) uniforms[i] = static_cast<float>(v[i]);
    scope.draw(walk.canvas, slot, uniforms);
    return true;
}


bool runFrameTableWalk(Walk& walk, SkCanvas* canvas, SkCanvas* target, uintptr_t targetId,
                       int slot, int self, int level, double childX, double childY,
                       double txOffX, double txOffY, int flags, int hasClip,
                       double clipLeft, double clipTop, double clipRight, double clipBottom,
                       double dpr, int surfaceWidth, int surfaceHeight, double layoutVersion,
                       double floor, double paintEpoch, double fontGeneration, bool isolated,
                       const Clip* walkClip, double pathGen, int& outDrawn) {
    // a table stands for an app motion frame the walk draws to its surface
    FrameTable* table = nullptr;
    double key[kTableKeys] = {};
    if ((flags & kWalkAppMotion) && (flags & kWalkGpuBacked) &&
        !(walk.flags & (kWalkRecording | kWalkNoReplay | kWalkPortal | kWalkNoViewportCull)) &&
        !isolated &&
        target == canvas && canvas->getSurface() && !scrollRaster && !tableRaster &&
        !drawingSourceProjections) {
        double* stats = walk.retainedStats ? walk.retainedStats + kTableStats : nullptr;
        const SkMatrix matrix = canvas->getTotalMatrix();
        const double inputs[kTableKeys] = {
                static_cast<double>(slot), static_cast<double>(self), childX, childY,
                static_cast<double>(flags), txOffX, txOffY,
                static_cast<double>(hasClip), clipLeft, clipTop, clipRight, clipBottom, dpr,
                static_cast<double>(surfaceWidth), static_cast<double>(surfaceHeight),
                layoutVersion, floor, paintEpoch, fontGeneration, static_cast<double>(paintsAndroid),
                matrix[0], matrix[1], matrix[2], matrix[3], matrix[4], matrix[5], matrix[6],
                matrix[7], matrix[8]};
        std::copy(inputs, inputs + kTableKeys, key);
        FrameTable& entry = frameTables[{targetId, slot, self}];
        bool layoutOnly = entry.hasLast;
        for (int at = 0; at < kTableKeys && layoutOnly; at++)
            if (at != kTableLayoutKey && key[at] != entry.lastKey[at]) layoutOnly = false;
        if (entry.valid && !tableKeyHolds(entry, key, slot)) {
            entry.release();
            if (stats) stats[kTableKeyMiss]++;
            if (layoutOnly) {
                if (entry.uses >= kTableSettledUses) entry.drops = 0;
                else if (++entry.drops > kTableDropLimit) entry.refused = true;
            }
        } else if (entry.valid && !tableVisitsCurrent(entry, slot)) {
            for (size_t at = 0; at < entry.visits.size(); at++) {
                const int moved = entry.visits[at].slot;
                if (!tableVisitCurrent(entry, at) && tableVisitChangedItself(entry, at) &&
                    std::find(entry.changedLive.begin(), entry.changedLive.end(), moved) ==
                            entry.changedLive.end())
                    entry.changedLive.push_back(moved);
            }
            entry.release();
            if (stats) stats[kTableVisitMiss]++;
            if (entry.uses >= kTableSettledUses) entry.drops = 0;
            else if (++entry.drops > kTableDropLimit) entry.refused = true;
        }
        if (entry.valid) {
            entry.uses++;
            if (stats) stats[kTableComposited]++;
            { outDrawn = compositeTable(walk, entry); return true; }
        }
        // a table records once a frame repeats the walk inputs of the frame
        // before it
        const bool repeated = layoutOnly;
        std::copy(key, key + kTableKeys, entry.lastKey);
        entry.hasLast = true;
        if (entry.refused) {
            if (stats) stats[kTableRefused]++;
        } else if (repeated) {
            table = &entry;
        }
    }
    if (table && recordTable(walk, *table, slot, self != 0, level, childX, childY, txOffX, txOffY,
                             walkClip, pathGen)) {
        std::copy(key, key + kTableKeys, table->key);
        table->uses = 0;
        { outDrawn = compositeTable(walk, *table); return true; }
    }
    return false;
}

}  // namespace peach_walk

namespace peach_paint {
namespace {
// what a box and its children put over an area: nothing, one solid color, or anything else
struct Cover {
    bool paints = false;
    std::optional<SkColor4f> solid;
};

// a box whose own paint is at most a flat fill, drawn where its layout says
bool drawsFlat(int slot) {
    using namespace peach_scene;
    constexpr int ink = kPaintBlendLayer | kPaintFillBlend | kPaintMixBlend | kPaintGlass | kPaintMaterial |
                        kPaintViewMask | kPaintMaskSamplesBackdrop | kPaintMaskSeedsBackdrop | kPaintShadow |
                        kPaintOutline | kPaintBorder | kPaintGradient;
    constexpr int special = kPortalView | kPortalHost | kSourceLayerProjection | kTransformStyle |
                            kPresentedBox | kHoisted | kStickyHeader | kSwiftUIOpacity;
    const auto* i = ints(slot);
    const auto* d = doubles(slot);
    const auto& facts = nodeFacts(slot);
    const auto* m = d + kMatrix;
    return !(i[kFlags] & special) && !(i[kPaintBits] & ink) && d[kOpacity] == 1 &&
           (d[kZoomScale] == 0 || d[kZoomScale] == 1) && !filterRecord(slot) && !facts.gradientMask &&
           !facts.cssClip && !facts.flatten && !facts.displaced && !hostedPortalViews(slot) &&
           !peach_style_store::transformActive(slot) &&
           (!(i[kFlags] & kTransform) || (m[0] == 1 && !m[1] && !m[3] && m[4] == 1 && !m[6] && !m[7] && m[8] == 1));
}

SkPoint originInParent(int slot) {
    using namespace peach_scene;
    const auto* d = doubles(slot);
    const auto* parent = doubles(ints(slot)[kParent]);
    const bool moved = ints(slot)[kFlags] & kTransform;
    return SkPoint::Make(d[kX] - parent[kScrollX] + (moved ? d[kMatrix + 2] : 0),
                         d[kY] - parent[kScrollY] + (moved ? d[kMatrix + 5] : 0));
}

Cover ownFill(int slot, const SkRect& area) {
    using namespace peach_scene;
    SkColor4f fill;
    if (peach_walk::opaqueBackground(slot, fill))
        return {true, SkRect::MakeWH(doubles(slot)[kWidth], doubles(slot)[kHeight]).contains(area)
                          ? std::optional(fill) : std::nullopt};
    return {(ints(slot)[kPaintBits] & kPaintFill) && floats(slot)[kFill + 3] > 0, std::nullopt};
}

// `area` is in the parent's coordinates
Cover coverOf(int slot, SkRect area) {
    using namespace peach_scene;
    const auto* i = ints(slot);
    const auto* d = doubles(slot);
    if (i[kPaintKind] == kKindSkip) return {};
    const auto ink = peach_walk::paintExtent(slot, d[kX] - doubles(i[kParent])[kScrollX],
                                             d[kY] - doubles(i[kParent])[kScrollY], d[kWidth], d[kHeight], false, true);
    if (ink.known && !peach_style_store::backdropSubtreeReads(slot) &&
        !SkRect::Intersects(area, SkRect::MakeLTRB(ink.left, ink.top, ink.right, ink.bottom))) return {};
    const bool text = i[kPaintKind] == kKindText;
    if ((!text && i[kPaintKind] != kKindBox && i[kPaintKind] != kKindHost) || !drawsFlat(slot)) return {true, {}};
    area.offset(-originInParent(slot));
    if (text) {
        const auto* record = peach_walk::textRecord(slot);
        if (!record || (!record->paragraph && !record->attributed) || i[kFirstChild] >= 0) return {true, {}};
        auto letters = peach_walk::measureTextInk(*record, true);
        letters.join(SkRect::MakeWH(d[kWidth], d[kHeight]));
        return {SkRect::Intersects(area, letters), {}};
    }
    if ((i[kPaintBits] & kPaintClip) &&
        (!SkRect::MakeWH(d[kWidth], d[kHeight]).contains(area) ||
         !std::all_of(d + kRadii, d + kRadii + 4, [](double radius) { return radius == 0; }))) return {true, {}};
    const auto& order = paintOrder(slot);
    for (auto child = order.rbegin(); child != order.rend(); ++child)
        if (const auto over = coverOf(*child, area); over.paints) return over;
    return ownFill(slot, area);
}
}  // namespace

// the one solid color directly beneath everything `slot` shows, or none when that is
// anything else. it goes up from the slot, through what each parent painted before it.
std::optional<SkColor4f> solidColorBehind(int slot) {
    using namespace peach_scene;
    if (slot < 0) return std::nullopt;
    auto shown = SkRect::MakeWH(doubles(slot)[kWidth], doubles(slot)[kHeight]);
    for (int at = slot; !shown.isEmpty();) {
        const auto* i = ints(at);
        if ((at != slot && i[kPaintKind] != kKindBox && i[kPaintKind] != kKindHost) || !drawsFlat(at))
            return std::nullopt;
        if (const auto own = ownFill(at, shown); own.paints) return own.solid;
        if ((i[kPaintBits] & kPaintClip) &&
            !shown.intersect(SkRect::MakeWH(doubles(at)[kWidth], doubles(at)[kHeight]))) return std::nullopt;
        const int parent = i[kParent];
        if (parent < 0) return std::nullopt;
        shown.offset(originInParent(at));
        const auto& order = paintOrder(parent);
        auto under = std::find(order.rbegin(), order.rend(), at);
        if (under == order.rend()) return std::nullopt;
        while (++under != order.rend())
            if (const auto beneath = coverOf(*under, shown); beneath.paints) return beneath.solid;
        at = parent;
    }
    return std::nullopt;
}

#if defined(PEACH_CORE_GPU)
static bool paintedChildren(int slot, double x, double y, PaintedBox* was, PaintedBox& now,
                            std::vector<std::array<double, 4>>* areas);

static bool paintedBox(int slot, double x, double y, PaintedBox* was, PaintedBox& now,
                       std::vector<std::array<double, 4>>* areas) {
    using namespace peach_scene;
    constexpr int special = kPortalView | kPortalHost | kSourceLayerProjection | kTransformStyle |
                            kPresentedBox | kHoisted | kStickyHeader | kSwiftUIOpacity;
    constexpr int reads = kPaintBlendLayer | kPaintFillBlend | kPaintMixBlend | kPaintGlass |
                          kPaintMaterial | kPaintViewMask;
    const auto* i = ints(slot);
    const auto* d = doubles(slot);
    now.slot = slot;
    now.tag = i[kTag];
    now.self = d[kSelfGen];
    now.sub = d[kSubGen];
    now.bounds = d[kBoundsGen];
    if ((i[kFlags] & special) || (i[kPaintBits] & reads) || (d[kZoomScale] != 0 && d[kZoomScale] != 1))
        return false;
    x += d[kX];
    y += d[kY];
    if (i[kFlags] & kTransform) {
        const auto* matrix = d + kMatrix;
        if (matrix[0] != 1 || matrix[1] || matrix[3] || matrix[4] != 1 || matrix[6] || matrix[7] || matrix[8] != 1)
            return false;
        x += matrix[2];
        y += matrix[5];
    }
    now.frame = {x, y, d[kWidth], d[kHeight]};
    const bool placed = was && was->frame == now.frame;
    if (placed && was->sub == now.sub && was->bounds == now.bounds) {
        now = std::move(*was);
        return true;
    }
    const auto ink = computePaintExtent(slot, x, y, d[kWidth], d[kHeight], true, true, false);
    if (!ink.known || ink.positionDependent || ink.keep || ink.ancestorDependent) return false;
    now.ink = {ink.left, ink.top, ink.right, ink.bottom};
    // a box whose own paint stands only changes where its children do
    constexpr int inkless = kPaintAntialias | kPaintFold | kPaintLayer | kPaintSizeFree;
    now.plain = i[kPaintKind] == kKindBox && !(i[kPaintBits] & ~inkless) && d[kOpacity] == 1 && !filterRecord(slot);
    const bool stands = was && ((was->plain && now.plain) ||
        (placed && was->self == now.self && i[kPaintKind] == kKindBox));
    if (!stands && areas) {
        if (was) areas->push_back(was->ink);
        areas->push_back(now.ink);
        areas = nullptr;
    }
    if (d[kScrollX] || d[kScrollY]) {
        if (stands && areas) areas->insert(areas->end(), {was->ink, now.ink});
        return true;
    }
    return paintedChildren(slot, x, y, stands ? was : nullptr, now, areas);
}

// `was` is the same box when its own paint stands. its boxes match in paint order, so one that
// moved among its siblings leaves its old place and enters the new one
static bool paintedChildren(int slot, double x, double y, PaintedBox* was, PaintedBox& now,
                            std::vector<std::array<double, 4>>* areas) {
    using namespace peach_scene;
    size_t from = 0;
    for (int child = ints(slot)[kFirstChild]; child >= 0; child = ints(child)[kNextSibling]) {
        PaintedBox* prior = nullptr;
        for (size_t at = from; was && at < was->children.size() && !prior; ++at)
            if (was->children[at].slot == child && was->children[at].tag == ints(child)[kTag]) {
                prior = &was->children[at];
                from = at + 1;
            }
        PaintedBox next;
        if (!paintedBox(child, x, y, prior, next, areas)) return false;
        if (prior) prior->slot = -1;
        now.children.push_back(std::move(next));
    }
    if (was && areas)
        for (const auto& gone : was->children)
            if (gone.slot >= 0) areas->push_back(gone.ink);
    return true;
}

bool paintedChanges(int root, PaintedBox& last, std::vector<std::array<double, 4>>& areas) {
    PaintedBox now;
    const bool known = paintedChildren(root, 0, 0, &last, now, &areas);
    last = known ? std::move(now) : PaintedBox{};
    return known;
}

bool retainedScrollViewport(int root, int slot, int width, int height, double scale, bool paintRoot,
                            bool allowForeground, bool compositedScroll, std::span<const int32_t> excluded,
                            ScrollViewport& viewport) {
    using namespace peach_scene;
    constexpr int effects = kPaintBlendLayer | kPaintFillBlend | kPaintMixBlend | kPaintGlass |
                            kPaintMaterial | kPaintViewMask | kPaintBorderOver;
    constexpr int otherInk = kPaintShadow | kPaintOutline | kPaintBorder | kPaintGradient;
    constexpr int special = kPortalView | kPortalHost | kSourceLayerProjection | kTransformStyle |
                            kPresentedBox | kHoisted | kStickyHeader | kSwiftUIOpacity;
    const auto skipped = [&](int at) {
        return at != root && std::binary_search(excluded.begin(), excluded.end(), at);
    };
    const auto simple = [&](int at) {
        const auto* i = ints(at);
        const auto& facts = nodeFacts(at);
        // a relative box hoisted into an ancestor keeps its dom clips and origin; the ordering below reads its host
        const bool relative = compositedScroll && (i[kFlags] & kHoisted) && cssPaintProjection(at).containing < 0;
        const int inherited = (at == root && paintRoot) || relative ? special & ~kHoisted : special;
        return i[kPaintKind] == kKindBox && !(i[kFlags] & inherited) && !(i[kPaintBits] & effects) &&
               doubles(at)[kOpacity] == 1 && !doubles(at)[kZoomScale] && !filterRecord(at) &&
               !facts.gradientMask && !facts.cssClip && !facts.flatten && !facts.displaced &&
               !facts.pixelSnapped && !mirrorChildren(at) && !peach_glass_tint::at(at) &&
               !peach_style_store::visualInterfaceStyle(at);
    };
    const auto rectangular = [](int at) {
        const auto* d = doubles(at);
        return ints(at)[kOverflowClipAxis] == ClipBoth &&
               std::all_of(d + kRadii, d + kRadii + 4, [](double r) { return r == 0; }) &&
               std::all_of(d + kBorderWidths, d + kBorderWidths + 4, [](double w) { return w == 0; }) &&
               overflowClipStyle(at).margin == 0;
    };
    const auto* i = ints(slot);
    const auto* d = doubles(slot);
    if (!rectangular(slot) || !(i[kPaintBits] & kPaintClip) || (i[kPaintBits] & otherInk) ||
        refreshShows(slot) ||
        (slot < static_cast<int>(fadingEdges.size()) && fadingEdges[slot].edges) ||
        (slot < static_cast<int>(scrollIndicators.size()) && scrollIndicators[slot].track))
        return false;
    std::vector<int> path{slot};
    while (path.back() != root) {
        const int parent = ints(path.back())[kParent];
        if (parent < 0) return false;
        path.push_back(parent);
    }
    SkRect clip = SkRect::MakeWH(width / scale, height / scale);
    SkRect rootClip = clip;
    const auto pixelAligned = [scale](const SkRect& rect, SkIRect& pixels) {
        pixels = SkIRect::MakeLTRB(std::lround(rect.left() * scale), std::lround(rect.top() * scale),
                                  std::lround(rect.right() * scale), std::lround(rect.bottom() * scale));
        return !pixels.isEmpty() && std::abs(pixels.left() - rect.left() * scale) <= 0.001 &&
            std::abs(pixels.top() - rect.top() * scale) <= 0.001 &&
            std::abs(pixels.right() - rect.right() * scale) <= 0.001 &&
            std::abs(pixels.bottom() - rect.bottom() * scale) <= 0.001;
    };
    double x = 0, y = 0;
    std::vector<std::array<double, 2>> origins;
    for (auto at = path.rbegin(); at != path.rend(); ++at) {
        if (*at == root && !paintRoot) {
            origins.push_back({0, 0});
            continue;
        }
        const auto* geometry = doubles(*at);
        const auto* lanes = ints(*at);
        if (!simple(*at) || skipped(*at) || (*at != slot && (geometry[kScrollX] || geometry[kScrollY])))
            return false;
        if (*at != root) {
            x += geometry[kX];
            y += geometry[kY];
        }
        if (lanes[kFlags] & kTransform) {
            const auto* matrix = geometry + kMatrix;
            if (matrix[0] != 1 || matrix[1] || matrix[3] || matrix[4] != 1 ||
                matrix[6] || matrix[7] || matrix[8] != 1)
                return false;
            x += matrix[2];
            y += matrix[5];
        }
        if ((lanes[kPaintBits] & kPaintClip) &&
            (!rectangular(*at) || !clip.intersect(SkRect::MakeXYWH(x, y, geometry[kWidth], geometry[kHeight]))))
            return false;
        if (*at == root) rootClip = clip;
        origins.push_back({x, y});
    }
    size_t ground = path.size();
    SkColor4f fill;
    for (size_t at = 0; at < path.size(); ++at) {
        if (path[at] == root && !paintRoot) break;
        const auto& origin = origins[path.size() - 1 - at];
        const auto* geometry = doubles(path[at]);
        if (!(ints(path[at])[kPaintBits] & otherInk) &&
            opaqueBackground(path[at], fill) &&
            SkRect::MakeXYWH(origin[0], origin[1], geometry[kWidth], geometry[kHeight]).contains(clip)) {
            ground = at;
            break;
        }
        // a declared transparent background paints nothing
        const int bits = ints(path[at])[kPaintBits];
        if ((bits & otherInk) || ((bits & kPaintFill) && floats(path[at])[kFill + 3] > 0)) return false;
    }
    if (ground == path.size()) return false;
    std::optional<ScrollForeground> foreground;
    bool transparent = false;
    // the scroll paints at its entry in each paint parent's order, from the slot to the root:
    // a hoisted box enters its css host, every other box its dom parent.
    const auto pathIndex = [&](int node) {
        return static_cast<size_t>(std::find(path.begin(), path.end(), node) - path.begin());
    };
    // a later sibling that draws independently can keep its own backing above the scroll window.
    for (size_t entry = 0; entry + 1 < path.size();) {
        const int child = path[entry];
        const int host = ints(child)[kFlags] & kHoisted ? cssPaintParent(child) : ints(child)[kParent];
        const size_t at = pathIndex(host);
        if (at == path.size() || at <= entry) return false;
        const auto& origin = origins[path.size() - 1 - at];
        const auto& children = paintOrder(host);
        const auto position = std::find(children.begin(), children.end(), child);
        if (position == children.end() || hostedPortalViews(host)) return false;
        const auto crossesViewport = [&](int other, bool canSeparate, bool earlier = false) {
            if (skipped(other) || ints(other)[kPaintKind] == kKindSkip) return false;
            double left = origin[0], top = origin[1];
            double generation = 0;
            entryOrigin(host, other, left, top, generation);
            const auto* sibling = doubles(other);
            const auto ink = paintExtent(other, left + sibling[kX], top + sibling[kY],
                                         sibling[kWidth], sibling[kHeight], false, true);
            if (!ink.known || peach_style_store::backdropSubtreeReads(other)) return true;
            auto bounds = SkRect::MakeLTRB(ink.left, ink.top, ink.right, ink.bottom);
            // a separated foreground composites above everything the frame paints
            if (foreground && !earlier &&
                SkRect::Intersects(SkRect::MakeXYWH(foreground->x / scale, foreground->y / scale,
                                                    foreground->width / scale, foreground->height / scale), bounds))
                return true;
            if (!SkRect::Intersects(clip, bounds)) return false;
            if (earlier && compositedScroll) {
                // the frame backing still paints this ink below the viewport.
                transparent = true;
                return false;
            }
            if (!canSeparate || foreground || ink.keep || ink.positionDependent) return true;
            // the foreground paints alone, so nothing between it and its host may clip it
            for (int up = ints(other)[kParent]; up != host; up = ints(up)[kParent])
                if (up < 0 || (ints(up)[kPaintBits] & kPaintClip)) return true;
            // a box hoisted into the foreground's own subtree paints with it
            const auto paintsInside = [&](int node) {
                int up = cssPaintParent(node);
                while (up >= 0 && up != other) up = ints(up)[kParent];
                return up == other;
            };
            for (int node = other; node >= 0;) {
                const auto* lanes = ints(node);
                if ((lanes[kFlags] & (kPortalView | kPortalHost | kSourceLayerProjection)) ||
                    (node != other && (lanes[kFlags] & kHoisted) && !paintsInside(node)) ||
                    (lanes[kPaintBits] & (effects | kPaintMaskSamplesBackdrop | kPaintMaskSeedsBackdrop)) ||
                    lanes[kPaintKind] == kKindHost || lanes[kPaintKind] == kKindJs ||
                    (nodeFacts(node).flags & (kNodeExternalPaint | kNodeLiveCapture)))
                    return true;
                if (lanes[kFirstChild] >= 0) {
                    node = lanes[kFirstChild];
                    continue;
                }
                while (node != other && ints(node)[kNextSibling] < 0) node = ints(node)[kParent];
                node = node == other ? -1 : ints(node)[kNextSibling];
            }
            bounds.outset(1 / scale, 1 / scale);
            SkIRect parentPixels;
            if (!pixelAligned(rootClip, parentPixels)) return true;
            auto pixels = SkRect::MakeLTRB(bounds.left() * scale, bounds.top() * scale,
                                           bounds.right() * scale, bounds.bottom() * scale).roundOut();
            if (!pixels.intersect(parentPixels)) return true;
            foreground = ScrollForeground{other, pixels.left(), pixels.top(), pixels.width(),
                                          pixels.height(), left, top};
            return false;
        };
        const bool separateTop = (allowForeground && paintRoot && host == root) || compositedScroll;
        for (auto later = position + 1; later != children.end(); ++later)
            // an ancestor that paints above its hoisted descendant covers the scroll
            if (pathIndex(*later) < path.size() ||
                crossesViewport(*later, separateTop && later + 1 == children.end()))
                return false;
        if (entry < ground)
            for (auto earlier = children.begin(); earlier != position; ++earlier)
                if (crossesViewport(*earlier, false, true)) return false;
        entry = at;
    }
    std::vector<uint8_t> paints{true};
    for (int at = i[kFirstChild]; at >= 0;) {
        const auto* child = ints(at);
        bool visible = paints.back();
        bool escapes = false;
        if (child[kFlags] & kHoisted) {
            // a projection takes the exclusions of its paint host.
            visible = true;
            int host = cssPaintParent(at);
            while (host >= 0 && host != slot) {
                const auto* parent = ints(host);
                visible &= !skipped(host) && parent[kPaintKind] != kKindSkip;
                host = parent[kFlags] & kHoisted ? cssPaintParent(host) : parent[kParent];
            }
            // a box that escapes the scroll stays in the frame, which is only safe while it paints nothing
            if (host != slot) {
                const auto* g = doubles(at);
                const auto ink = paintExtent(at, 0, 0, g[kWidth], g[kHeight], false, true);
                if (!compositedScroll || !ink.known || ink.keep || (ink.right > ink.left && ink.bottom > ink.top))
                    return false;
                escapes = true;
            }
        }
        if (!escapes && (child[kFlags] & (kPortalView | kPortalHost | kSourceLayerProjection))) return false;
        visible &= !escapes && !skipped(at) && child[kPaintKind] != kKindSkip;
        if (visible) {
            const auto& facts = nodeFacts(at);
            if ((child[kFlags] & ((special & ~kHoisted) | kVerticalScroll | kStickyInverted)) ||
                (child[kPaintBits] & effects) || facts.uikitScroll ||
                (facts.flags & (kNodeExternalPaint | kNodeLiveCapture)))
                return false;
        }
        if (!escapes && child[kFirstChild] >= 0) {
            paints.push_back(visible);
            at = child[kFirstChild];
            continue;
        }
        while (at != slot && ints(at)[kNextSibling] < 0) {
            paints.pop_back();
            at = ints(at)[kParent];
        }
        at = at == slot ? -1 : ints(at)[kNextSibling];
    }
    SkIRect pixels;
    if (!compositedScroll && !pixelAligned(clip, pixels)) return false;
    const double left = compositedScroll ? clip.left() * scale : pixels.left();
    const double top = compositedScroll ? clip.top() * scale : pixels.top();
    const double w = compositedScroll ? clip.width() * scale : pixels.width();
    const double h = compositedScroll ? clip.height() * scale : pixels.height();
    const auto clear = transparent ? std::array<float, 4>{}
                                   : std::array<float, 4>{fill.fR, fill.fG, fill.fB, 1};
    viewport = {left, top, w, h, left - x * scale, top - y * scale, clear, foreground};
    return true;
}
#endif
}  // namespace peach_paint

namespace {
bool scrollViewInvisible(int slot) {
    if (slot < 0) return true;
    for (int at = slot; at >= 0; at = ints(at)[kParent]) {
        if (doubles(at)[kOpacity] <= 0 ||
            (peach_paint::nodeFacts(at).flags &
             (peach_paint::kNodeHidden | peach_paint::kNodeSingularTransform)) ||
            peach_style_store::visualDisplay(at) == 1)
            return true;
        if (ints(at)[kFlags] & kPortalView) break;
    }
    return false;
}

InkExtent scrollChildrenExtent(int slot) {
    const auto hosted = hostedPortals.find(slot);
    if (hosted != hostedPortals.end() && !hosted->second.empty()) return {false};
    InkExtent content;
    for (int child = ints(slot)[kFirstChild]; child >= 0; child = ints(child)[kNextSibling]) {
        if ((ints(child)[kFlags] & kPortalView) || ints(child)[kTextRole] == kTextFragment) continue;
        if (doubles(child)[kOpacity] <= 0 ||
            (peach_paint::nodeFacts(child).flags &
             (peach_paint::kNodeHidden | peach_paint::kNodeSingularTransform)) ||
            peach_style_store::visualDisplay(child) == 1)
            continue;
        const double* cd = doubles(child);
        const InkExtent ce = paintExtent(child, cd[kX], cd[kY], cd[kWidth], cd[kHeight], true, true);
        if (!ce.known) return {false};
        if (ce.left < ce.right && ce.top < ce.bottom) content.join(ce);
    }
    return content;
}
}  // namespace

extern "C" int peach_scroll_view_invisible(int slot) {
    return scrollViewInvisible(slot) ? 1 : 0;
}

extern "C" int peach_scroll_has_drawn_content(int slot) {
    if (scrollViewInvisible(slot)) return 0;
    const InkExtent content = scrollChildrenExtent(slot);
    if (!content.known) return 1;
    return content.left < content.right && content.top < content.bottom ? 1 : 0;
}

// -1: unknown (caller falls back to nodeBounds), 0: empty, 1: finite box in out[0..3], 2: full
extern "C" int peach_scroll_content_damage(int slot, double prevX, double prevY, double* out) {
    if (scrollViewInvisible(slot)) return 0;
    const InkExtent content = scrollChildrenExtent(slot);
    if (!content.known) return -1;
    if (!(content.left < content.right && content.top < content.bottom)) return 0;
    if (peach_style_store::effectRecord(slot).glass ||
        !peach_core_scene::controllerGlass(slot).empty() || filterRecord(slot))
        return -1;
    const double* d = doubles(slot);
    const double curX = d[kScrollX], curY = d[kScrollY];
    double left = std::min(content.left - prevX, content.left - curX);
    double top = std::min(content.top - prevY, content.top - curY);
    double right = std::max(content.right - prevX, content.right - curX);
    double bottom = std::max(content.bottom - prevY, content.bottom - curY);
    if (extentClipsChildren(slot, d[kWidth], d[kHeight])) {
        left = std::max(left, 0.0);
        top = std::max(top, 0.0);
        right = std::min(right, d[kWidth]);
        bottom = std::min(bottom, d[kHeight]);
        if (!(right > left && bottom > top)) return 0;
    }
    const auto damage = peach_scene::visualDamage(slot, left, top, right, bottom);
    if (damage.none) return 0;
    if (damage.full) return 2;
    out[0] = damage.left;
    out[1] = damage.top;
    out[2] = damage.right;
    out[3] = damage.bottom;
    return 1;
}

// a live scroll view's indicator track, from its layout and props
extern "C" void peach_scene_set_scroll_indicator(
        int slot, int horizontal, int personality, double minOffset, double scrollRange, double viewport,
        double startInset, double endInset, double minLength, double trackMargin, double margin,
        double thickness, double radius, double alphaScale, double idleOpacity, double scale,
        int white, int rtl) {
    if (slot >= static_cast<int>(scrollIndicators.size())) scrollIndicators.resize(slot + 1);
    ScrollIndicatorRecord& s = scrollIndicators[slot];
    const bool resetLast = std::isnan(s.lastScroll) || s.horizontal != horizontal;
    s.track = true;
    s.horizontal = horizontal;
    // seed from the live scroll offset so mounting or re-mounting a view with a
    // non-zero contentInset or preserved offset does not flash its scrollbar.
    if (resetLast) s.lastScroll = indicatorOffset(slot, s);
    // peach_core.h PEACH_PERSONALITY_IOS; its peach_surface typedef collides here
    s.ios = personality == 1;
    s.minOffset = minOffset;
    s.scrollRange = scrollRange;
    s.viewport = viewport;
    s.startInset = startInset;
    s.endInset = endInset;
    s.minLength = minLength;
    s.trackMargin = trackMargin;
    s.margin = margin;
    s.thickness = thickness;
    s.radius = radius;
    s.alphaScale = alphaScale;
    s.idleOpacity = idleOpacity;
    s.scale = scale;
    s.white = white;
    s.rtl = rtl;
}

// the indicator hides and leaves the live slots: it rests (0), or its node
// let go of the slot (1)
extern "C" void peach_scroll_indicator_drop(int slot, int release) {
    dropIndicator(slot, release != 0);
}

// a scroll write: the slot ticks until its indicator settles
extern "C" void peach_scroll_indicator_scrolled(int slot) {
    if (slot < 0) return;
    if (std::find(liveIndicators.begin(), liveIndicators.end(), slot) == liveIndicators.end())
        liveIndicators.push_back(slot);
}

extern "C" int peach_scroll_indicators_live_count() {
    return static_cast<int>(liveIndicators.size());
}
extern "C" int32_t* peach_scroll_indicators_live() {
    return liveIndicators.data();
}

// scroll-indicator-state.ts's events on a slot with a track
constexpr int kIndicatorClear = 0;
constexpr int kIndicatorFlash = 1;
constexpr int kIndicatorHold = 2;
constexpr int kIndicatorSync = 3;
constexpr int kIndicatorRestartDwell = 4;
constexpr int kIndicatorProgrammaticHide = 5;

extern "C" EMSCRIPTEN_KEEPALIVE void peach_scroll_indicator_event(int slot, int kind, double now) {
    if (slot < 0) return;
    if (kind == kIndicatorClear) {
        if (slot < static_cast<int>(scrollIndicators.size())) {
            ScrollIndicatorRecord& s = scrollIndicators[slot];
            s.lastScroll = indicatorOffset(slot, s);
            s.opacity = 0;
            s.lastActive = 0;
            s.flashStart = NAN;
            // keep the slot live for one advanceChrome tick if an indicator is still
            // drawn or promoted so its layer opacity / damage clears to 0
            if (s.drawnAlpha > 0) {
                peach_scroll_indicator_scrolled(slot);
                return;
            }
        }
        liveIndicators.erase(std::remove(liveIndicators.begin(), liveIndicators.end(), slot),
                             liveIndicators.end());
        return;
    }
    if (slot >= static_cast<int>(scrollIndicators.size())) return;
    ScrollIndicatorRecord& s = scrollIndicators[slot];
    switch (kind) {
        case kIndicatorFlash:
            // the command reveals the current track without manufacturing a scroll
            s.lastScroll = indicatorOffset(slot, s);
            s.flashStart = now;
            s.opacity = 0;
            s.lastActive = now;
            s.hideMs = kIndicatorFadeMs;
            break;
        case kIndicatorHold:
            s.opacity = 1;
            s.lastActive = now;
            s.flashStart = NAN;
            s.hideMs = kIndicatorFadeMs;
            break;
        case kIndicatorSync:
            s.lastScroll = indicatorOffset(slot, s);
            return;
        case kIndicatorRestartDwell:
            if (s.opacity <= 0) return;
            s.lastActive = now;
            break;
        case kIndicatorProgrammaticHide:
            if (s.opacity <= 0) return;
            s.lastActive = now - kIndicatorFadeDelayMs;
            s.hideMs = kIndicatorProgrammaticHideMs;
            break;
    }
    peach_scroll_indicator_scrolled(slot);
}

bool peach::scroll::indicatorPaint(int slot, IndicatorPaint& out) {
    if (slot < 0 || slot >= static_cast<int>(scrollIndicators.size())) return false;
    const auto& s = scrollIndicators[slot];
    out = {s.track, s.horizontal, s.white, s.rtl, s.drawnPos, s.drawnLength, s.drawnAlpha,
           s.thickness, s.margin, s.radius};
    return s.track && s.drawnAlpha > 0 && s.drawnLength > 0 && s.thickness > 0;
}

bool peach::scroll::indicatorPromoted(int slot) {
    return slot >= 0 && slot < static_cast<int>(scrollIndicators.size()) &&
           scrollIndicators[slot].promotedLayer;
}

void peach::scroll::setIndicatorPromoted(int slot, bool promoted) {
    if (slot < 0) return;
    if (slot >= static_cast<int>(scrollIndicators.size())) {
        if (!promoted) return;
        scrollIndicators.resize(slot + 1);
    }
    auto& s = scrollIndicators[slot];
    if (s.promotedLayer == promoted) return;
    s.promotedLayer = promoted;
    if (s.drawnAlpha > 0) peach_paint::retainedChanged(slot);
}

void peach::scroll::advanceIndicators(double now, const ChromeDamage& damage,
                                      const ChromeIndicator& indicator) {
    static std::vector<int32_t> snapshot;
    snapshot = liveIndicators;
    for (const int32_t slot : snapshot) {
        if (!peach_core_scene::sceneSlots().handle(slot)) {
            dropIndicator(slot, true);
            continue;
        }
        const auto paint = peach::scroll::prepare_chrome(slot, now);
        const bool ticked = paint.track && tickIndicator(slot, now);
        const bool indicatorMoved = ticked || paint.indicatorChanged;
        if (indicatorMoved || paint.fadingChanged) {
#if defined(__EMSCRIPTEN__) && !defined(PEACH_GUEST) && !defined(PEACH_STANDALONE_CORE)
            peach_core_scene::recordPresentedStyle(slot);
#endif
            const bool owned = indicator && indicator(slot);
            if (paint.fadingChanged) {
                damage(slot, peach_damage::kFullDamage);
            } else if (!owned) {
                damage(slot, indicatorDamage(slot, paint.indicatorChanged || !paint.track));
            } else if (slot < static_cast<int>(scrollIndicators.size())) {
                scrollIndicators[slot].drawnBox = peach_damage::kNoDamage;
            }
        }
    }
    liveIndicators.erase(std::remove_if(liveIndicators.begin(), liveIndicators.end(), [now](int slot) {
        if (slot >= static_cast<int>(scrollIndicators.size())) return true;
        const auto& state = scrollIndicators[slot];
        return !state.track || (state.opacity <= 0 && !indicatorAnimating(state, now));
    }), liveIndicators.end());
}

void peach::scroll::advanceChrome(double now, double frameMs, const ChromeDamage& damage,
                                  const ChromeIndicator& indicator) {
    advanceIndicators(now, damage, indicator);
    peach_paint::advanceRefreshPaint(now, damage);
    peach_activity_indicator::advancePaint(frameMs, [&](int slot) { damage(slot, peach_damage::kFullDamage); });
}


bool peach_scroll_has_fading_edges(int slot) {
    return slot >= 0 && slot < static_cast<int>(fadingEdges.size()) && fadingEdges[slot].edges != 0;
}

bool peach_scroll_paint_visual_changed(int slot, const peach_scene_scroll_paint_record& paint) {
    const bool hadIndicator = slot >= 0 && slot < static_cast<int>(scrollIndicators.size()) &&
        scrollIndicators[slot].drawnAlpha > 0;
    if (hadIndicator != (paint.alpha > 0)) return true;
    if (paint.alpha > 0 && !peach::scroll::indicatorPromoted(slot)) {
        const auto& s = scrollIndicators[slot];
        if (s.horizontal != bool(paint.flags & PEACH_SCROLL_INDICATOR_HORIZONTAL) ||
            s.white != bool(paint.flags & PEACH_SCROLL_INDICATOR_WHITE) ||
            s.rtl != bool(paint.flags & PEACH_SCROLL_INDICATOR_RTL) ||
            s.drawnPos != paint.pos || s.drawnLength != paint.length ||
            s.drawnAlpha != paint.alpha || s.thickness != paint.thickness ||
            s.margin != paint.margin || s.radius != paint.radius)
            return true;
    }
    const bool nextHoriz = bool(paint.flags & PEACH_SCROLL_FADING_HORIZONTAL);
    const int nextEdges = static_cast<int>(paint.fadingEdges);
    if (slot >= 0 && slot < static_cast<int>(fadingEdges.size())) {
        const auto& f = fadingEdges[slot];
        return f.edges != nextEdges || f.horizontal != nextHoriz || f.length != paint.fadingLength;
    }
    return nextEdges != 0;
}

bool peach_scroll_paint_adopt(int slot, const peach_scene_scroll_paint_record& paint) {
    bool visChanged = false;
    if (paint.alpha > 0 && slot >= static_cast<int>(scrollIndicators.size()))
        scrollIndicators.resize(slot + 1);
    if (slot < static_cast<int>(scrollIndicators.size())) {
        auto& s = scrollIndicators[slot];
        if ((s.drawnAlpha > 0) != (paint.alpha > 0)) visChanged = true;
        s.horizontal = bool(paint.flags & PEACH_SCROLL_INDICATOR_HORIZONTAL);
        s.white = bool(paint.flags & PEACH_SCROLL_INDICATOR_WHITE);
        s.rtl = bool(paint.flags & PEACH_SCROLL_INDICATOR_RTL);
        s.drawnPos = paint.pos;
        s.drawnLength = paint.length;
        s.drawnAlpha = paint.alpha;
        s.thickness = paint.thickness;
        s.margin = paint.margin;
        s.radius = paint.radius;
    }
    if (paint.fadingEdges && slot >= static_cast<int>(fadingEdges.size())) fadingEdges.resize(slot + 1);
    if (slot < static_cast<int>(fadingEdges.size())) {
        auto& f = fadingEdges[slot];
        const bool nextHoriz = bool(paint.flags & PEACH_SCROLL_FADING_HORIZONTAL);
        const int nextEdges = static_cast<int>(paint.fadingEdges);
        if (f.edges != nextEdges || f.horizontal != nextHoriz || f.length != paint.fadingLength)
            visChanged = true;
        f = {nextHoriz, paint.fadingLength, nextEdges};
    }
    return visChanged;
}

extern "C" void peach_scene_set_fading_edges(int slot, int horizontal,
                                                                  double length, int edges) {
    if (slot < 0) return;
    if (slot >= static_cast<int>(fadingEdges.size())) {
        if (!edges) return;
        fadingEdges.resize(slot + 1);
    }
    if ((fadingEdges[slot].edges != 0) != (edges != 0)) peach_paint::retainedChanged(slot);
    fadingEdges[slot] = {horizontal, length, edges};
}

// the node's leaf record no longer holds: its next paint publishes again. an
// image or picture record lets go of its image or picture
