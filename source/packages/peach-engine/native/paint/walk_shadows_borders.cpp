#include "walk_internal.h"

#include "include/core/SkBitmap.h"
#include "include/core/SkPixmap.h"
#include "include/core/SkVertices.h"
#include "src/core/SkLatticeIter.h"

using namespace peach_walk;
using namespace peach_scene;

namespace peach_walk {

const SkGradient& littleGlowProfile() {
    static const auto profile = [] {
        constexpr int kStops = 49, kSteps = 96;
        std::array<SkColor4f, kStops> colors{};
        std::array<float, kStops> positions{};
        for (int stop = 0; stop < kStops; ++stop) {
            const double r = kLittleGlowReach * stop / (kStops - 1);
            // simpson over the disc's radius u of u e^-(r^2+u^2)/2 I0(r u)
            const auto term = [r](double u) {
                double bessel = 1, power = 1, x = r * u / 2;
                for (int k = 1; k < 40; ++k) {
                    power *= x * x / (double(k) * k);
                    bessel += power;
                }
                return u * std::exp(-(r * r + u * u) / 2) * bessel;
            };
            double sum = term(0) + term(1);
            for (int step = 1; step < kSteps; ++step) sum += (step % 2 ? 4 : 2) * term(double(step) / kSteps);
            colors[stop] = {1, 1, 1, float(sum / (3 * kSteps))};
            positions[stop] = float(stop) / (kStops - 1);
        }
        return std::pair{colors, positions};
    }();
    static const SkGradient gradient({{profile.first.data(), profile.first.size()},
                                      {profile.second.data(), profile.second.size()}, SkTileMode::kClamp},
                                     {});
    return gradient;
}

// during motion the shadow's blur spans this many coarse mask texels.
constexpr double kShadowMotionMaskSigma = 8;
constexpr double kShadowMotionHoldMs = 80;

// by scene slot: the geometry its layer shadow last drew and the instant its
// exact mask is due
struct ShadowMotion {
    int tag = -1;
    double w, h, tl, tr, br, bl, sigma;
    double until;
};
std::vector<ShadowMotion> shadowMotions;

// the divisor a layer shadow's mask draws coarser by this frame, or 0 for an
// exact draw; motionMs is the frame instant when the walk may draw approximate
// motion, else negative
double shadowMotionDivisor(int slot, int tag, double w, double h, const double* radii,
                           double sigma, double motionMs) {
    // an exact walk (a recording, a retained program, a settled surface) has
    // no frame instant, so it leaves the motion walk's record alone
    if (motionMs < 0) return 0;
    if (slot >= static_cast<int>(shadowMotions.size())) shadowMotions.resize(slot + 1);
    ShadowMotion& m = shadowMotions[slot];
    if (m.tag != tag || m.w != w || m.h != h || m.tl != radii[0] || m.tr != radii[1] ||
        m.br != radii[2] || m.bl != radii[3] || m.sigma != sigma) {
        // a first draw is a settled one
        const double until = m.tag != tag ? motionMs : motionMs + kShadowMotionHoldMs;
        m = {tag, w, h, radii[0], radii[1], radii[2], radii[3], sigma, until};
    }
    if (!(motionMs < m.until)) return 0;
    return std::max(1.0, sigma / kShadowMotionMaskSigma);
}

void paintSilhouetteShadow(const Walk& walk, SkCanvas* canvas, int caster, double childX,
                           double childY, double opacity) {
    struct Level {
        int slot;
        double x, y, alpha;
        bool saved;
    };
    // a caster draws before what is in it, which learns its corners as it classifies. classifying
    // one may grow the tables the caster's own links live in
    std::vector<int> members;
    for (const SilhouetteLink& link : silhouettes[caster]) members.push_back(link.slot);
    for (const int member : members) {
        double pathGen = 0;
        for (int at = ints(member)[kParent]; at >= 0; at = ints(at)[kParent])
            pathGen = std::max(pathGen, doubles(at)[kSelfGen]);
        if (!classificationCurrent(walk, member, pathGen)) classifyNative(walk, member, pathGen);
    }
    Level levels[16];
    const auto trace = [&](bool hole) {
        levels[0] = {caster, childX, childY, 1, false};
        int open = 0;
        for (const SilhouetteLink& link : silhouettes[caster]) {
            if (link.depth < 1 || link.depth > open + 1 || link.depth >= 16) break;
            for (; open >= link.depth; open--)
                if (levels[open].saved) canvas->restore();
            const Level parent = levels[link.depth - 1];
            Level& level = levels[link.depth];
            level = {link.slot, 0, 0, 0, false};
            open = link.depth;
            // entryOrigin's offsets, through the views the scene skips
            double originX = parent.x, originY = parent.y;
            int above = ints(link.slot)[kParent];
            for (; above >= 0 && above != parent.slot; above = ints(above)[kParent]) {
                originX += doubles(above)[kX];
                originY += doubles(above)[kY];
            }
            if (above < 0 || parent.alpha <= 0) continue;
            double x, y, w, h;
            const bool area = paintedBox(walk, link.slot, originX, originY, x, y, w, h);
            const double* d = doubles(link.slot);
            level.alpha = parent.alpha * d[kOpacity];
            if (ints(link.slot)[kFlags] & kTransform) {
                double m[9];
                paintMatrix(link.slot, x, y, m);
                canvas->save();
                canvas->concat(SkMatrix::MakeAll(
                        static_cast<float>(m[0]), static_cast<float>(m[1]), static_cast<float>(m[2]),
                        static_cast<float>(m[3]), static_cast<float>(m[4]), static_cast<float>(m[5]),
                        static_cast<float>(m[6]), static_cast<float>(m[7]), static_cast<float>(m[8])));
                level.saved = true;
            }
            level.x = x - d[kScrollX];
            level.y = y - d[kScrollY];
            const bool filled = link.clip && area && peach_paint::filledToClip(link.slot);
            if (link.clip && area && !filled) {
                if (!level.saved) canvas->save();
                level.saved = true;
                const SkVector corners[4] = {
                    {static_cast<float>(d[kRadii]), static_cast<float>(d[kRadii])},
                    {static_cast<float>(d[kRadii + 1]), static_cast<float>(d[kRadii + 1])},
                    {static_cast<float>(d[kRadii + 2]), static_cast<float>(d[kRadii + 2])},
                    {static_cast<float>(d[kRadii + 3]), static_cast<float>(d[kRadii + 3])}};
                SkRRect clip;
                clip.setRectRadii(SkRect::MakeXYWH(static_cast<float>(x), static_cast<float>(y),
                                                   static_cast<float>(w), static_cast<float>(h)), corners);
                canvas->clipRRect(clip, true);
            }
            if (hole) {
                // half a point inside its edge, so the two edges leave no seam
                if (link.material && area && level.alpha >= 1 && w > 1 && h > 1)
                    peach_box_fill(canvas, 0, 0, 0, 1, x + 0.5, y + 0.5, w - 1, h - 1,
                                   std::max(0.0, d[kRadii] - 0.5), std::max(0.0, d[kRadii + 1] - 0.5),
                                   std::max(0.0, d[kRadii + 2] - 0.5), std::max(0.0, d[kRadii + 3] - 0.5),
                                   d[kFillShape], 1, static_cast<int>(SkBlendMode::kDstOut), nullptr,
                                   nullptr, 0, 1);
            } else if ((link.member || filled) && area && level.alpha > 0)
                peach_box_fill(canvas, 0, 0, 0, static_cast<float>(level.alpha), x, y, w, h,
                               d[kRadii], d[kRadii + 1], d[kRadii + 2], d[kRadii + 3],
                               link.material ? d[kFillShape] : d[kShape],
                               1, -1, nullptr, nullptr, 0, 1);
            // the outline covers everything the clip holds
            if (filled) level.alpha = 0;
        }
        for (; open > 0; open--)
            if (levels[open].saved) canvas->restore();
    };
    // an opaque material hides the shadow under it and does not sample it; a faded one shows it
    const std::vector<SilhouetteLink>& links = silhouettes[caster];
    const bool holes = opacity >= 1 && walk.swiftUIOpacity >= 1 &&
                       std::any_of(links.begin(), links.end(), [](const auto& link) { return link.material; });
    for (const ShadowOp& op : shadows[caster]) {
        if (op.kind != kShadowLayer) continue;
        const float alpha = static_cast<float>(op.fold ? op.color[3] * opacity : op.color[3]);
        if (alpha <= 0) continue;
        // a layer shadow keeps its sigma in mask texels, grid of them per point
        const float sigma = static_cast<float>(op.sigma / op.grid);
        SkPaint layer;
        layer.setImageFilter(SkImageFilters::DropShadowOnly(
                static_cast<float>(op.offsetX), static_cast<float>(op.offsetY), sigma, sigma,
                SkColor4f{op.color[0], op.color[1], op.color[2], alpha}.toSkColor(), nullptr));
        if (holes) canvas->saveLayer(nullptr, nullptr);
        canvas->saveLayer(nullptr, &layer);
        trace(false);
        canvas->restore();
        if (holes) {
            trace(true);
            canvas->restore();
        }
    }
}


sk_sp<SkRuntimeEffect> inkEffect() {
    static const sk_sp<SkRuntimeEffect> effect = [] {
        auto [made, error] = SkRuntimeEffect::MakeForColorFilter(SkString(R"(
uniform shader ink;
half4 main(half4 color) {
  return ink.eval(float2(0)) * color.a;
}
)"));
        if (!made) SkDebugf("peach: the adaptive ink filter did not compile: %s\n", error.c_str());
        return made;
    }();
    return effect;
}

// drawAdaptiveForegroundLeaf's ink with no layer: every paint of the leaf
// takes the ink after its own color filter, and a picture plays back op by op
// so its paints take it too. a picture drawn with a paint keeps that paint on
// its layer, whose content takes the ink.
//
// skia folds the color filter of a paint that nothing else colors (no shader
// but a constant one, no image, no vertex colors) into the paint's color on
// the cpu, and the cpu cannot sample the ink's backdrop, a gpu texture under
// graphite: the fold reads transparent and the leaf draws nothing. so such a
// paint takes the ink as its shader instead, at the alpha its own color
// leaves, which is the filter's ink at color.a. an image, atlas, lattice,
// vertices or patch draw colors its paint itself and keeps the filter
// backdrop matrix shader, avoiding per-icon saveLayer + DstCopy blits.
class MatrixInkInspect final : public SkPaintFilterCanvas {
public:
    MatrixInkInspect(SkCanvas* target) : SkPaintFilterCanvas(target) {}
    bool safe() const { return fSafe; }

protected:
    bool onFilter(SkPaint& paint) const override {
        const SkShader* shader = paint.getShader();
        SkColor4f constant;
        if (paint.asBlendMode() != SkBlendMode::kSrcOver ||
            paint.getImageFilter() || paint.getMaskFilter() ||
            (shader && !as_SB(shader)->isConstant(&constant))) {
            fSafe = false;
        }
        return false;
    }
    void onDrawPicture(const SkPicture* picture, const SkMatrix* matrix,
                       const SkPaint* paint) override {
        if (paint) { fSafe = false; return; }
        SkAutoCanvasRestore restore(this, true);
        if (matrix) this->concat(*matrix);
        picture->playback(this);
    }
    SaveLayerStrategy getSaveLayerStrategy(const SaveLayerRec& rec) override {
        fSafe = false;
        return SkPaintFilterCanvas::getSaveLayerStrategy(rec);
    }
    static bool safeImagePaint(const SkPaint* paint) {
        if (!paint) return true;
        if (paint->asBlendMode() != SkBlendMode::kSrcOver || paint->getImageFilter() ||
            paint->getMaskFilter() || paint->getShader())
            return false;
        if (const SkColorFilter* cf = paint->getColorFilter()) {
            SkColor color;
            SkBlendMode mode;
            if (!cf->asAColorMode(&color, &mode) || mode != SkBlendMode::kSrcIn) return false;
        }
        return true;
    }
    void onDrawImage2(const SkImage*, SkScalar, SkScalar, const SkSamplingOptions&,
                      const SkPaint* paint) override {
        if (!safeImagePaint(paint)) fSafe = false;
    }
    void onDrawImageRect2(const SkImage*, const SkRect&, const SkRect&, const SkSamplingOptions&,
                          const SkPaint* paint, SrcRectConstraint) override {
        if (!safeImagePaint(paint)) fSafe = false;
    }
    void onDrawImageLattice2(const SkImage*, const Lattice&, const SkRect&, SkFilterMode,
                             const SkPaint*) override { fSafe = false; }
    void onDrawAtlas2(const SkImage*, const SkRSXform[], const SkRect[], const SkColor[], int,
                      SkBlendMode, const SkSamplingOptions&, const SkRect*,
                      const SkPaint*) override { fSafe = false; }
    void onDrawEdgeAAImageSet2(const ImageSetEntry[], int, const SkPoint[], const SkMatrix[],
                               const SkSamplingOptions&, const SkPaint*,
                               SrcRectConstraint) override { fSafe = false; }
    void onDrawVerticesObject(const SkVertices*, SkBlendMode, const SkPaint&) override {
        fSafe = false;
    }
    void onDrawPatch(const SkPoint[12], const SkColor[4], const SkPoint[4], SkBlendMode,
                     const SkPaint&) override { fSafe = false; }
    void onDrawShadowRec(const SkPath&, const SkDrawShadowRec&) override { fSafe = false; }

private:
    mutable bool fSafe = true;
};

std::unordered_map<uint32_t, bool> matrixInkPictureSafe;

bool pictureMatrixInkSafe(SkCanvas* target, const SkPicture* picture) {
    if (!picture) return true;
    const uint32_t id = picture->uniqueID();
    if (const auto found = matrixInkPictureSafe.find(id); found != matrixInkPictureSafe.end())
        return found->second;
    MatrixInkInspect inspect(target);
    picture->playback(&inspect);
    if (matrixInkPictureSafe.size() > 512) matrixInkPictureSafe.clear();
    matrixInkPictureSafe[id] = inspect.safe();
    return inspect.safe();
}


bool directTintSubtree(const Walk& walk, int slot, double pathGen, bool isRoot, int& budget) {
    if (--budget < 0) return false;
    const int32_t* i = ints(slot);
    const double* d = doubles(slot);
    const int kind = i[kPaintKind];
    if (kind == kKindSkip) return true;
    if (kind != kKindBox && kind != kKindPicture && kind != kKindText) return false;
    const double stamp = paintClassificationStamp(d);
    if (stamp < d[kSubGen] || stamp < pathGen || stamp < walk.floor) return false;
    if (d[kZoomScale] != 0 || mirrorChildren(slot) ||
        (i[kFlags] & (kPortalView | kPortalHost | kSourceLayerProjection | kSwiftUIOpacity |
                      kHoistHost)))
        return false;
    const int bits = i[kPaintBits];
    const int forbidden = kPaintGlass | kPaintMaterial | kPaintShadow |
                          kPaintBlendLayer | kPaintFillBlend | kPaintMixBlend;
    if (bits & forbidden) return false;
    if (!isRoot && peach_glass_tint::at(slot)) return false;
    if (d[kOpacity] < 1 && (bits & kPaintLayer)) return false;
    if (peach_paint::nodeFacts(slot).gradientMask || peach_paint::nodeFacts(slot).cssClip ||
        peach_paint::nodeFacts(slot).cssBlendIsolation || glassEdge(slot) ||
        androidRipple(slot) || androidSwitch(slot) || peach_activity_indicator::hasPaint(slot) ||
        peach_text_input::isField(slot))
        return false;
    if (FilterRecord* f = filterRecord(slot); f && filterChain(*f, slot)) return false;
    if (kind == kKindPicture) {
        if (slot >= static_cast<int>(pictures.size()) || !pictures[slot].live ||
            !pictures[slot].picture)
            return false;
        if (!pictureMatrixInkSafe(walk.canvas, pictures[slot].picture.get())) return false;
    }
    const double childGen = std::max(pathGen, d[kSelfGen]);
    for (int child = i[kFirstChild]; child >= 0; child = ints(child)[kNextSibling]) {
        if (!directTintSubtree(walk, child, childGen, false, budget)) return false;
    }
    return true;
}

bool directMatrixInkSubtree(const Walk& walk, int slot, double pathGen, bool isRoot, int& budget) {
    if (--budget < 0) return false;
    const int32_t* i = ints(slot);
    const double* d = doubles(slot);
    const int kind = i[kPaintKind];
    if (kind == kKindSkip) return true;
    if (kind != kKindBox && kind != kKindPicture && kind != kKindText) return false;
    const double stamp = paintClassificationStamp(d);
    if (stamp < d[kSubGen] || stamp < pathGen || stamp < walk.floor) return false;
    if (d[kZoomScale] != 0 || mirrorChildren(slot) ||
        (i[kFlags] & (kPortalView | kPortalHost | kSourceLayerProjection | kSwiftUIOpacity |
                      kHoistHost)))
        return false;
    const int bits = i[kPaintBits];
    const int forbidden = isRoot
            ? (kPaintGradient | kPaintGlass | kPaintMaterial | kPaintShadow | kPaintOutline)
            : (kPaintGradient | kPaintGlass | kPaintMaterial | kPaintShadow | kPaintOutline |
               kPaintBlendLayer | kPaintFillBlend | kPaintMixBlend);
    if (bits & forbidden) return false;
    if (d[kOpacity] < 1 && (bits & kPaintLayer)) return false;
    if (peach_paint::nodeFacts(slot).gradientMask || peach_paint::nodeFacts(slot).cssClip ||
        peach_paint::nodeFacts(slot).cssBlendIsolation || glassEdge(slot) ||
        androidRipple(slot) || androidSwitch(slot) || peach_activity_indicator::hasPaint(slot) ||
        peach_glass_tint::at(slot) ||
        peach_text_input::isField(slot))
        return false;
    if (FilterRecord* f = filterRecord(slot); f && filterChain(*f, slot)) return false;
    if (kind == kKindPicture) {
        if (slot >= static_cast<int>(pictures.size()) || !pictures[slot].live ||
            !pictures[slot].picture)
            return false;
        if (!pictureMatrixInkSafe(walk.canvas, pictures[slot].picture.get())) return false;
    }
    const double childGen = std::max(pathGen, d[kSelfGen]);
    for (int child = i[kFirstChild]; child >= 0; child = ints(child)[kNextSibling]) {
        if (!directMatrixInkSubtree(walk, child, childGen, false, budget)) return false;
    }
    return true;
}

// inspect a recorded svg once, then filter its path paint at replay. a single
// source-over path has one coverage mask, including where its stroke crosses
// itself. text, effects, layers and every other draw keep group opacity.

sk_sp<SkColorFilter> inkFilter(sk_sp<SkShader> shader) {
    const sk_sp<SkRuntimeEffect> effect = inkEffect();
    if (!shader || !effect) return nullptr;
    SkRuntimeEffect::ChildPtr children[] = {std::move(shader)};
    return effect->makeColorFilter(SkData::MakeEmpty(), children);
}

// drawAdaptiveForegroundLeaf's ink over a leaf drawn to canvas(). a leaf
// holding text draws in a layer its ink maps with SrcIn over `textLayer`: a
// glyph mask takes its contrast from its paint's color, which the ink filter
// would replace. any other leaf draws through the ink filter, with no layer

// the frame's registered ink serves both native leaves and javascript's
// recorded leaves. the returned shader owns its data and backdrop child.
sk_sp<SkShader> glassInkShader(double id, double offsetX, double offsetY) {
    const auto found = glasses.inks().find(id);
    if (found == glasses.inks().end()) return nullptr;
    return found->second.shader(offsetX, offsetY);
}

// a native leaf supplies its offset from the glass's live scene geometry
sk_sp<SkShader> inkShader(const Walk& walk, int slot, double w, double h) {
    if (slot >= static_cast<int>(inks.size())) return nullptr;
    if (inks[slot].label) return SkShaders::Color(inks[slot].label);
    if (inks[slot].glass < 0) return nullptr;
    const auto found = glasses.inks().find(inks[slot].id);
    if (found == glasses.inks().end()) return nullptr;
    double nodeX, nodeY, glassX, glassY;
    absolutePosition(slot, true, nodeX, nodeY);
    absolutePosition(inks[slot].glass, true, glassX, glassY);
    return found->second.shader(nodeX - glassX + w / 2, nodeY - glassY + h / 2);
}

// a leaf links to its glass as it classifies, which its first visit does after
// the glass has drawn
bool unclassifiedContent(int slot) {
    for (int child = ints(slot)[kFirstChild]; child >= 0; child = ints(child)[kNextSibling]) {
        const int32_t* i = ints(child);
        if (i[kTextRole] == kTextFragment || (i[kFlags] & kPortalView)) continue;
        if (doubles(child)[kKindStamp] < 0) return true;
        if (i[kPaintKind] != kKindSkip && unclassifiedContent(child)) return true;
    }
    return false;
}

// what a glass box's record holds under at this visit (glass.h): the frame's
// surface and epoch, its generations, tag, density and paint epoch, its own
// opacity, the pass, whether it paints in a layer, the canvas matrix and its
// box. paintsInLayer's layers that no generation follows are an opacity
// below 1 or an android fading edge on the node or an ancestor, up to a
// portal view
peach_glass::Key glassKey(const Walk& walk, int slot, double x, double y, double w, double h,
                          double pathGen) {
    peach_glass::Key key;
    key.slot = slot;
    key.census = walk.retainedStats ? walk.retainedStats + kBackdropStats : nullptr;
    key.surface = glasses.surface();
    key.epoch = glasses.epoch();
    key.gen = std::max(pathGen, walk.floor);
    key.tag = ints(slot)[kTag];
    key.dpr = walk.dpr;
    key.paintEpoch = walk.paintEpoch;
    key.opacity = doubles(slot)[kOpacity];
    key.portal = walk.flags & kWalkPortal;
    for (int at = slot; at >= 0; at = ints(at)[kParent]) {
        if (doubles(at)[kOpacity] < 1 ||
            (at < static_cast<int>(fadingEdges.size()) && fadingEdges[at].edges)) {
            key.layered = 1;
            break;
        }
        if (ints(at)[kFlags] & kPortalView) break;
    }
    key.w = w;
    key.h = h;
    peach_glass::totalMatrix(walk.canvas, key.matrix);
    key.x = x;
    key.y = y;
    key.damaged = !walk.retaining && !(walk.flags & (kWalkRecording | kWalkPortal));
    key.appMotion = (walk.flags & kWalkAppMotion) != 0;
    key.contentUnclassified = glassPrograms.lacksInkReader(slot, key.tag) && unclassifiedContent(slot);
    return key;
}

// a glass box samples its backdrop before casting its own box shadow.
// legacy and elevation shadows keep their pre-fill order; inset shadows
// follow the border. a folded opacity scales the shadows that fold it
// makeLegacyContentShadowFilter or makeContentBoxShadowFilter over the
// content shadow ops, with canvaskit's 8 bit shadow color. null without them
sk_sp<SkImageFilter> contentShadowFilter(int slot) {
    if (slot >= static_cast<int>(shadows.size())) return nullptr;
    sk_sp<SkImageFilter> combined;
    for (const ShadowOp& op : shadows[slot]) {
        if (op.kind < kShadowContentLayer) continue;
        const float dx = static_cast<float>(op.offsetX), dy = static_cast<float>(op.offsetY);
        const float sigma = static_cast<float>(op.sigma);
        const SkColor color =
                SkColor4f{op.color[0], op.color[1], op.color[2], op.color[3]}.toSkColor();
        if (op.kind == kShadowContentLayer)
            return SkImageFilters::DropShadow(dx, dy, sigma, sigma, color, nullptr);
        sk_sp<SkImageFilter> shadow =
                SkImageFilters::DropShadowOnly(dx, dy, sigma, sigma, color, nullptr);
        combined = combined ? SkImageFilters::Blend(SkBlendMode::kSrcOver, std::move(combined),
                                                    std::move(shadow))
                            : std::move(shadow);
    }
    return combined ? SkImageFilters::Blend(SkBlendMode::kSrcOver, std::move(combined), nullptr)
                    : nullptr;
}

double contentShadowReach(int slot) {
    double reach = 0;
    if (slot < static_cast<int>(shadows.size()))
        for (const ShadowOp& op : shadows[slot])
            if (op.kind >= kShadowContentLayer)
                reach = std::max(reach, 3 * op.sigma + std::max(std::abs(op.offsetX), std::abs(op.offsetY)));
    return reach;
}

bool castsLayerShadow(int slot) {
    return (ints(slot)[kPaintBits] & kPaintShadow) && slot < static_cast<int>(shadows.size()) &&
           std::any_of(shadows[slot].begin(), shadows[slot].end(),
                       [](const ShadowOp& op) { return op.kind == kShadowContentLayer; });
}

void clipOverflowBox(SkCanvas* canvas, int slot, double x, double y, double w, double h,
                     const double* radii, double shape, const double* widths, int axis);

// artboards that differ only in the length of a straight edge share the
// compact shadow mask. only the mesh stretches to the full artboard.
struct RimShadowImage {
    std::vector<double> key;
    sk_sp<SkShader> mask;
    std::vector<sk_sp<SkVertices>> meshes;
    size_t bytes;
};
static std::vector<RimShadowImage> rimShadowImages;

void clearRimShadowImages() {
    rimShadowImages.clear();
}

static int rimMaskApron(float at, int first, int last, int extent) {
    return (first > 0 && at >= first ? 2 : 0) + (last < extent && at >= last ? 2 : 0);
}

static sk_sp<SkImage> padRimMask(const SkBitmap& mask, const SkIRect& center) {
    if (center == mask.bounds()) return SkImages::RasterFromBitmap(mask);
    const int width = mask.width(), height = mask.height();
    const int paddedW = width + rimMaskApron(width, center.left(), center.right(), width);
    const int paddedH = height + rimMaskApron(height, center.top(), center.bottom(), height);
    SkBitmap padded;
    if (!padded.tryAllocPixels(SkImageInfo::MakeA8(paddedW, paddedH))) return nullptr;
    const int edges[] = {0, center.left(), center.right(), width};
    for (int y = 0; y < height; ++y) {
        const int outY = y + rimMaskApron(y, center.top(), center.bottom(), height);
        const uint8_t* src = mask.getAddr8(0, y);
        uint8_t* dst = padded.getAddr8(0, outY);
        for (int i = 0; i < 3; ++i) {
            const int first = edges[i], count = edges[i + 1] - first;
            if (!count) continue;
            // duplicate each side of a seam so bilinear sampling clamps within its patch.
            if (first > 0) {
                *dst++ = src[first - 1];
                *dst++ = src[first];
            }
            dst = std::copy_n(src + first, count, dst);
        }
        if (y > 0 && (y == center.top() || y == center.bottom())) {
            std::copy_n(padded.getAddr8(0, outY - 3), paddedW, padded.getAddr8(0, outY - 2));
            std::copy_n(padded.getAddr8(0, outY), paddedW, padded.getAddr8(0, outY - 1));
        }
    }
    padded.setImmutable();
    return SkImages::RasterFromBitmap(padded);
}

static sk_sp<SkVertices> rimShadowVertices(const SkRect& bounds, const SkIRect& center,
                                          int width, int height) {
    if (!SkLatticeIter::Valid(width, height, center)) return nullptr;
    struct Patch {
        SkRect source;
        SkRect dest;
    };
    std::array<Patch, 9> patches;
    int count = 0;
    SkLatticeIter lattice(width, height, center, bounds);
    for (SkRect source, dest; lattice.next(&source, &dest);) {
        if (!source.isEmpty() && !dest.isEmpty()) patches[count++] = {source, dest};
    }

    SkVertices::Builder mesh(SkVertices::kTriangles_VertexMode, count * 4, count * 6,
                             SkVertices::kHasTexCoords_BuilderFlag);
    if (!mesh.isValid()) return nullptr;
    auto* positions = mesh.positions();
    auto* samples = mesh.texCoords();
    auto* indices = mesh.indices();
    for (int i = 0; i < count; ++i) {
        const auto& [src, dst] = patches[i];
        const SkRect padded = src.makeOffset(
                rimMaskApron(src.left(), center.left(), center.right(), width),
                rimMaskApron(src.top(), center.top(), center.bottom(), height));
        *positions++ = {dst.left(), dst.top()};
        *positions++ = {dst.right(), dst.top()};
        *positions++ = {dst.left(), dst.bottom()};
        *positions++ = {dst.right(), dst.bottom()};
        *samples++ = {padded.left(), padded.top()};
        *samples++ = {padded.right(), padded.top()};
        *samples++ = {padded.left(), padded.bottom()};
        *samples++ = {padded.right(), padded.bottom()};
        const uint16_t corner = i * 4;
        *indices++ = corner;
        *indices++ = corner + 1;
        *indices++ = corner + 2;
        *indices++ = corner + 1;
        *indices++ = corner + 3;
        *indices++ = corner + 2;
    }
    return mesh.detach();
}

static bool drawRimShadowImage(SkCanvas* canvas, int slot,
                               const std::optional<peach_paint::CssRoundedBox>& cssBox, double x,
                               double y, double w, double h, const double* radii,
                               double opacity) {
    struct Layer {
        SkRect rect;
        double radii[4];
        double shape;
        const ShadowOp* op;
    };
    std::vector<Layer> layers;
    const double shadowOpacity = doubles(slot)[kShadowOpacity];
    const bool opaqueFill = floats(slot)[kFill + 3] == 1;
    const float* rgb = nullptr;
    SkRect bounds = SkRect::MakeEmpty();
    for (const ShadowOp& op : shadows[slot]) {
        if (op.kind != kShadowOuter) continue;
        if (!op.hole || !(op.sigma > 0)) return false;
        if (rgb && (rgb[0] != op.color[0] || rgb[1] != op.color[1] || rgb[2] != op.color[2]))
            return false;
        rgb = op.color;
        Layer layer{SkRect::MakeEmpty(), {}, -1, &op};
        if (cssBox) {
            if (cssBox->curves) return false;
            const auto shadow = cssBox->spread(op.spread, op.offsetX, op.offsetY);
            if (shadow.rect.isEmpty() || shadow.curves) return false;
            layer.rect = shadow.rect;
            for (int corner = 0; corner < 4; corner++) {
                if (shadow.corners[corner].width != shadow.corners[corner].height) return false;
                layer.radii[corner] = shadow.corners[corner].width;
            }
        } else {
            layer.shape = op.shapeMode == 1 ? op.shape
                          : op.shapeMode == 2 && peach_box::radiiCircular(radii, w, h) ? 1 : -1;
            if (!layers.empty() && layers[0].shape != layer.shape) return false;
            const double sw = w + op.spread * 2, sh = h + op.spread * 2;
            if (sw <= 0 || sh <= 0) return false;
            layer.rect = SkRect::MakeXYWH(static_cast<float>(x + op.offsetX - op.spread),
                                          static_cast<float>(y + op.offsetY - op.spread),
                                          static_cast<float>(sw), static_cast<float>(sh));
            for (int corner = 0; corner < 4; corner++)
                layer.radii[corner] = layer.shape < 0
                        ? peach_box::spreadRadius(radii[corner], op.spread)
                        : radii[corner];
        }
        const auto reach = static_cast<float>(3 * op.sigma + 2);
        const SkRect local = layer.rect.makeOffset(static_cast<float>(-x), static_cast<float>(-y));
        bounds.join(local.makeOutset(reach, reach));
        layers.push_back(layer);
    }
    if (!rgb) return false;
    bounds = SkRect::Make(bounds.roundOut());
    // every layer is constant along the middle of each edge, so the mask is
    // composited over a box shrunk to the span where all of them are, and that
    // two-pixel band stretches back over the full box
    float flatLeft = -INFINITY, flatRight = INFINITY, flatTop = -INFINITY, flatBottom = INFINITY;
    for (const Layer& layer : layers) {
        const auto reach = static_cast<float>(3 * layer.op->sigma + 2);
        const SkRect r = layer.rect.makeOffset(static_cast<float>(-x - bounds.left()),
                                               static_cast<float>(-y - bounds.top()));
        const auto radius = [&](int a, int b) {
            return static_cast<float>(std::max(layer.radii[a], layer.radii[b])) + reach;
        };
        flatLeft = std::max(flatLeft, r.left() + radius(0, 3));
        flatRight = std::min(flatRight, r.right() - radius(1, 2));
        flatTop = std::max(flatTop, r.top() + radius(0, 1));
        flatBottom = std::min(flatBottom, r.bottom() - radius(2, 3));
    }
    const int cx = static_cast<int>(std::ceil(flatLeft)), cy = static_cast<int>(std::ceil(flatTop));
    const int shrinkX = std::max(0, static_cast<int>(std::floor(flatRight)) - cx - 2);
    const int shrinkY = std::max(0, static_cast<int>(std::floor(flatBottom)) - cy - 2);
    const int maskW = static_cast<int>(bounds.width()) - shrinkX;
    const int maskH = static_cast<int>(bounds.height()) - shrinkY;
    if (maskW <= 0 || maskH <= 0 || 1.0 * maskW * maskH > 4096.0 * 1024) return false;
    const auto center = SkIRect::MakeXYWH(shrinkX ? cx : 0, shrinkY ? cy : 0,
                                          shrinkX ? 2 : maskW, shrinkY ? 2 : maskH);
    std::vector<double> key;
    key.reserve(7 + layers.size() * 11);
    key.insert(key.end(), {shadowOpacity, bounds.left(), bounds.top(), double(maskW), double(maskH),
                           shrinkX ? double(cx) : -1, shrinkY ? double(cy) : -1});
    for (const Layer& layer : layers) {
        const auto& rect = layer.rect;
        key.insert(key.end(), {rect.left() - float(x), rect.top() - float(y),
                               rect.width() - shrinkX, rect.height() - shrinkY,
                               layer.radii[0], layer.radii[1], layer.radii[2], layer.radii[3],
                               layer.shape, layer.op->sigma, layer.op->color[3]});
    }
    auto cached = std::find_if(rimShadowImages.begin(), rimShadowImages.end(),
                               [&](const RimShadowImage& entry) { return entry.key == key; });
    if (cached == rimShadowImages.end()) {
        SkBitmap bitmap;
        if (!bitmap.tryAllocPixels(SkImageInfo::MakeA8(maskW, maskH))) return false;
        SkCanvas mask(bitmap);
        mask.translate(static_cast<float>(-(x + bounds.left())),
                       static_cast<float>(-(y + bounds.top())));
        const SkPixmap* composite = nullptr;
#ifdef __EMSCRIPTEN__
        // skia uses a scalar raster pipeline on wasm. native simd has its own rounding.
        composite = &bitmap.pixmap();
#endif
        for (const Layer& layer : layers) {
            const ShadowOp& op = *layer.op;
            peach_box_cached_outer_shadow(
                    &mask, op.color[0], op.color[1], op.color[2],
                    static_cast<float>(op.color[3] * shadowOpacity), layer.shape, op.sigma,
                    layer.rect.x(), layer.rect.y(), layer.rect.width() - shrinkX,
                    layer.rect.height() - shrinkY, layer.radii[0], layer.radii[1],
                    layer.radii[2], layer.radii[3], composite);
        }
        bitmap.setImmutable();
        auto image = padRimMask(bitmap, center);
        if (!image) return false;
        auto shader = image->makeShader(SkTileMode::kClamp, SkTileMode::kClamp,
                                        SkSamplingOptions(SkFilterMode::kLinear));
        if (!shader) return false;
        // a mixed board revisits the same sizes in order each frame. budget the
        // padded a8 images by area so compact masks can stay resident together.
        constexpr size_t budget = 8 << 20;
        const size_t bytes = static_cast<size_t>(image->width()) * image->height();
        size_t used = bytes;
        for (const auto& entry : rimShadowImages) used += entry.bytes;
        while (!rimShadowImages.empty() &&
               (rimShadowImages.size() >= kRimShadowImages || used > budget)) {
            used -= rimShadowImages.back().bytes;
            rimShadowImages.pop_back();
        }
        rimShadowImages.insert(rimShadowImages.begin(),
                               {std::move(key), std::move(shader), {}, bytes});
    } else {
        std::rotate(rimShadowImages.begin(), cached, cached + 1);
    }
    auto& image = rimShadowImages.front();
    auto& meshes = image.meshes;
    auto mesh = std::find_if(meshes.begin(), meshes.end(),
                             [&](const auto& item) { return item->bounds() == bounds; });
    if (mesh == meshes.end()) {
        auto vertices = rimShadowVertices(bounds, center, maskW, maskH);
        if (!vertices) return false;
        if (meshes.size() >= kRimShadowImages) meshes.pop_back();
        mesh = meshes.insert(meshes.begin(), std::move(vertices));
    }
    SkAutoCanvasRestore restore(canvas, true);
    if (cssBox) {
        constexpr double pixel[] = {1, 1, 1, 1};
        const auto hole = opaqueFill ? cssBox->inset(pixel) : *cssBox;
        if (!hole.rect.isEmpty()) canvas->clipRRect(hole.rrect(), SkClipOp::kDifference, true);
    } else {
        peach_box_clip_difference(canvas, x, y, w, h, radii[0], radii[1], radii[2], radii[3],
                                  layers[0].shape);
    }
    SkPaint paint;
    paint.setColor4f({rgb[0], rgb[1], rgb[2], static_cast<float>(opacity)}, nullptr);
    paint.setShader(image.mask);
    canvas->translate(static_cast<float>(x), static_cast<float>(y));
    canvas->drawVertices(*mesh, SkBlendMode::kSrcOver, paint);
    return true;
}

void paintShadows(SkCanvas* canvas, int damageId, int slot, int kind, double x, double y, double w, double h,
                  const double* radii, double opacity, double rootScale, double motionMs, bool glass) {
    if (slot >= static_cast<int>(shadows.size())) return;
    auto cssBox = peach_paint::cssRoundedBox(slot, x, y, w, h);
    if (!cssBox && doubles(slot)[kShape] < 0 && peach_layout::usesCssLayout(slot) && w > 0 && h > 0) {
        cssBox = peach_paint::CssRoundedBox{SkRect::MakeXYWH(x, y, w, h), {}};
        for (size_t i = 0; i < cssBox->corners.size(); ++i) {
            const double radius = std::min(radii[i], std::min(w, h) / 2);
            cssBox->corners[i] = {radius, radius};
        }
    }
    const bool cachedRimShadow =
            kind == kShadowOuter && peach_paint::canvasProps(slot).rimShadowZoom > 0;
    if (cachedRimShadow && !glass &&
        drawRimShadowImage(canvas, slot, cssBox, x, y, w, h, radii, opacity))
        return;
    struct HoleClipGuard {
        SkCanvas* canvas;
        int save = -1;
        bool css = false;
        double shape = -2;
        void reset() {
            if (save >= 0) {
                canvas->restoreToCount(save);
                save = -1;
                css = false;
                shape = -2;
            }
        }
        ~HoleClipGuard() { reset(); }
    } holeClip{canvas};
    for (const ShadowOp& op : shadows[slot]) {
        const int phase = op.kind == kShadowInset ? kShadowInset
                          : op.kind >= kShadowContentLayer ? kShadowContent
                          : op.kind == kShadowOuter && glass ? kShadowAfterGlass
                                                            : kShadowOuter;
        if (phase != kind) continue;
        const float alpha = (op.fold || cachedRimShadow)
                ? static_cast<float>(op.color[3] * opacity)
                : op.color[3];
        // a css box shadow paints the share of its alpha the node's shadow
        // opacity holds
        const float boxAlpha = static_cast<float>(alpha * doubles(slot)[kShadowOpacity]);
        if (op.kind == kShadowOuter && boxAlpha <= 0.0001f) continue;
        const double shape = op.shapeMode == 1 ? op.shape
                             : op.shapeMode == 2 && peach_box::radiiCircular(radii, w, h) ? 1 : -1;
        const bool keepsCssHole = cssBox && op.kind == kShadowOuter && op.hole;
        const bool keepsBoxHole = !cssBox && op.kind == kShadowOuter && op.sigma > 0 && op.hole &&
                (cachedRimShadow || shape >= 0);
        if (!keepsCssHole && !keepsBoxHole) holeClip.reset();
        else if (holeClip.save >= 0 &&
                 (holeClip.css != keepsCssHole || (!keepsCssHole && holeClip.shape != shape)))
            holeClip.reset();
        if (op.kind == kShadowElevation) {
            peach_box_elevation_shadow(
                    canvas, op.color[0], op.color[1], op.color[2], alpha, rootScale,
                    op.sigma, op.offsetX, op.offsetY, op.spread,
                    x, y, w, h, radii[0], radii[1], radii[2], radii[3], shape);
            continue;
        }
        if (op.kind == kShadowLayer && op.pathed) {
            SkAutoCanvasRestore restore(canvas, op.clipped || op.outline != nullptr);
            if (op.clipped) {
                const double widths[4]{};
                clipOverflowBox(canvas, slot, x, y, w, h, radii, doubles(slot)[kShape], widths);
            }
            if (op.outline) {
                SkPaint paint;
                paint.setAntiAlias(true);
                paint.setColor4f({op.color[0], op.color[1], op.color[2], alpha});
                paint.setImageFilter(op.imageBlur);
                canvas->translate(x + op.offsetX, y + op.offsetY);
                canvas->drawPath(*op.outline, paint);
                continue;
            }
            const int tag = ints(slot)[kTag];
            const auto& moved = peach_animated_reach::table();
            double path[4];
            for (int i = 0; i < 4; i++)
                path[i] = moved.value(slot, tag, peach_animated_reach::kShadowPathX + i, op.path[i]);
            const SkMatrix m = canvas->getLocalToDeviceAs3x3();
            const bool wide = op.sigma * std::sqrt(std::hypot(m.getScaleX(), m.getSkewY()) *
                                                   std::hypot(m.getSkewX(), m.getScaleY())) >
                              kMaskBlurMaxDeviceSigma;
            const double px = x + path[0] + op.offsetX, py = y + path[1] + op.offsetY;
            if (wide) {
                const double pad = std::ceil(3 * op.sigma);
                const float sigma = static_cast<float>(op.sigma);
                SkPaint layer;
                layer.setImageFilter(SkImageFilters::Blur(sigma, sigma, SkTileMode::kDecal, nullptr));
                const SkRect bounds = SkRect::MakeXYWH(px - pad, py - pad, path[2] + 2 * pad,
                                                       path[3] + 2 * pad);
                canvas->saveLayer(&bounds, &layer);
            }
            const double r = op.path[4];
            peach_box_shadow(canvas, op.color[0], op.color[1], op.color[2], alpha,
                             wide ? nullptr : op.blur.get(), 1, -1, 0, x, y, w, h, 0, 0, 0, 0, 1,
                             px, py, path[2], path[3], r, r, r, r);
            if (wide) canvas->restore();
            continue;
        }
        if (op.kind == kShadowLayer) {
            const double motion = shadowMotionDivisor(slot, ints(slot)[kTag], w, h, radii,
                                                      op.sigma, motionMs);
            const double divisor = std::max(1.0, motion);
            if (op.sampledDivisor != divisor) {
                op.sampledDivisor = divisor;
                peach_backdrop::invalidate(slot, true);
            }
            // the native mask is one texel per unit of the canvas it draws on, so
            // the canvas scales by the points per texel: the mask's grid, coarser
            // by the divisor during motion
            const double s = op.grid / divisor;
            // the mask's ink: its padded texels around the offset box, in
            // the canvas's points
            if (motion > 0) {
                const double pad = (std::ceil(3 * op.sigma / divisor) + 2) / s;
                const double left = jsMin(x, x + op.offsetX) - pad;
                const double top = jsMin(y, y + op.offsetY) - pad;
                noteMotion(canvas, damageId, rootScale, left, top,
                           w + std::abs(op.offsetX) + 2 * pad, h + std::abs(op.offsetY) + 2 * pad);
            }
            if (s != 1) {
                canvas->save();
                canvas->scale(static_cast<float>(1 / s), static_cast<float>(1 / s));
            }
            peach_box_layer_shadow(canvas, op.color[0], op.color[1], op.color[2], alpha, shape,
                                   op.sigma / divisor, x * s, y * s, w * s, h * s, radii[0] * s,
                                   radii[1] * s, radii[2] * s, radii[3] * s, op.offsetX * s,
                                   op.offsetY * s, motion > 0 ? 1 : 0, s);
            if (s != 1) canvas->restore();
            continue;
        }
        if (cssBox && (op.kind == kShadowOuter || op.kind == kShadowInset)) {
            if (op.kind == kShadowInset) {
                SkPaint paint;
                paint.setColor(SkColor4f{op.color[0], op.color[1], op.color[2], boxAlpha}, nullptr);
                paint.setAntiAlias(true);
                paint.setMaskFilter(op.blur);
                SkAutoCanvasRestore restore(canvas, true);
                const auto padding = cssBox->inset(doubles(slot) + kBorderWidths);
                if (padding.rect.isEmpty()) continue;
                const auto hole = padding.spread(-op.spread, 0, 0);
                if (hole.rect.isEmpty()) {
                    paint.setMaskFilter(nullptr);
                    padding.draw(canvas, paint);
                    continue;
                }
                const float pad = op.radii[0] + std::max(0.0, -op.spread);
                auto outside = padding.rect.makeOutset(pad, pad);
                outside.join(outside.makeOffset(-op.offsetX, -op.offsetY));
                padding.clip(canvas);
                canvas->translate(op.offsetX, op.offsetY);
                if (hole.curves || !hole.fits()) {
                    SkPathBuilder ring(SkPathFillType::kEvenOdd);
                    ring.addRect(outside).addPath(hole.path());
                    canvas->drawPath(ring.detach(), paint);
                } else {
                    canvas->drawDRRect(SkRRect::MakeRect(outside), hole.rrect(), paint);
                }
            } else {
                const auto shadow = cssBox->spread(op.spread, op.offsetX, op.offsetY);
                if (shadow.rect.isEmpty()) continue;
                if (op.hole && holeClip.save < 0) {
                    constexpr double pixel[] = {1, 1, 1, 1};
                    const auto hole = floats(slot)[kFill + 3] == 1 ? cssBox->inset(pixel) : *cssBox;
                    if (!hole.rect.isEmpty()) {
                        holeClip.save = canvas->save();
                        holeClip.css = true;
                        if (hole.curves) hole.clip(canvas, SkClipOp::kDifference);
                        else canvas->clipRRect(hole.rrect(), SkClipOp::kDifference, true);
                    }
                }
                const bool circularShadow = !shadow.curves &&
                        shadow.corners[0].width == shadow.corners[0].height &&
                        shadow.corners[1].width == shadow.corners[1].height &&
                        shadow.corners[2].width == shadow.corners[2].height &&
                        shadow.corners[3].width == shadow.corners[3].height;
                if (cachedRimShadow && op.sigma > 0 && circularShadow) {
                    peach_box_cached_outer_shadow(
                            canvas, op.color[0], op.color[1], op.color[2], boxAlpha, -1, op.sigma,
                            shadow.rect.x(), shadow.rect.y(), shadow.rect.width(),
                            shadow.rect.height(), shadow.corners[0].width, shadow.corners[1].width,
                            shadow.corners[2].width, shadow.corners[3].width);
                } else {
                    SkPaint paint;
                    paint.setColor(SkColor4f{op.color[0], op.color[1], op.color[2], boxAlpha},
                                   nullptr);
                    paint.setAntiAlias(true);
                    paint.setMaskFilter(op.blur);
                    shadow.draw(canvas, paint);
                }
            }
            continue;
        }
        if (kind == kShadowInset) {
            const float insetAlpha = static_cast<float>(op.color[3] * doubles(slot)[kShadowOpacity]);
            if (op.sigma > 0 &&
                peach_box_cached_inset_shadow(canvas, op.color[0], op.color[1], op.color[2],
                                              insetAlpha, op.sigma, shape, x, y, w, h, radii[0],
                                              radii[1], radii[2], radii[3],
                                              doubles(slot) + kBorderWidths, op.offsetX,
                                              op.offsetY, op.spread, motionMs >= 0 ? 1 : 0)) {
                continue;
            }
            peach_box_shadow_inset(canvas, op.color[0], op.color[1], op.color[2],
                                   insetAlpha, op.blur.get(), shape, x, y, w, h, radii[0],
                                   radii[1], radii[2], radii[3], doubles(slot) + kBorderWidths,
                                   op.offsetX, op.offsetY, op.spread,
                                   op.radii[0]);
            continue;
        }
        const double sw = w + op.spread * 2;
        const double sh = h + op.spread * 2;
        if (op.skipEmpty && (sw <= 0 || sh <= 0)) continue;
        double shadowRadii[4];
        for (int corner = 0; corner < 4; corner++)
            shadowRadii[corner] = shape < 0 ? peach_box::spreadRadius(radii[corner], op.spread) : radii[corner];
        const double motion = !cachedRimShadow && op.sigma > 0 && shape >= 0
                ? shadowMotionDivisor(slot, ints(slot)[kTag], sw, sh, shadowRadii, op.sigma,
                                      motionMs)
                : 0;
        if (op.sigma > 0 && (cachedRimShadow || shape >= 0)) {
            const double sx = x + op.offsetX - op.spread;
            const double sy = y + op.offsetY - op.spread;
            // during motion keep the coarse 9-patch blur mask around 2.5 texels sigma so
            // animated zoom/sheet shadows rasterize in <0.1ms and hit the mask cache.
            const double coarseDivisor = motion > 0 ? std::max(1.0, op.sigma / 2.5) : 0;
            if (motion > 0) {
                const double pad = std::ceil(3 * op.sigma) + 2 * coarseDivisor;
                noteMotion(canvas, damageId, rootScale, sx - pad, sy - pad, sw + 2 * pad,
                           sh + 2 * pad);
            }
            if (op.hole && holeClip.save < 0) {
                holeClip.save = canvas->save();
                holeClip.css = false;
                holeClip.shape = shape;
                peach_box_clip_difference(canvas, x, y, w, h, radii[0], radii[1], radii[2],
                                          radii[3], shape);
            }
            peach_box_cached_outer_shadow(
                    canvas, op.color[0], op.color[1], op.color[2], boxAlpha, shape, op.sigma,
                    sx, sy, sw, sh, shadowRadii[0], shadowRadii[1], shadowRadii[2],
                    shadowRadii[3], nullptr, motion > 0 ? 1 : 0, coarseDivisor);
            continue;
        }
        peach_box_shadow(canvas, op.color[0], op.color[1], op.color[2], boxAlpha, op.blur.get(),
                         op.antiAlias ? 1 : 0, shape, op.hole ? 1 : 0, x, y, w, h, radii[0],
                         radii[1], radii[2], radii[3], op.alwaysRRect ? 1 : 0,
                         x + op.offsetX - op.spread, y + op.offsetY - op.spread, sw, sh,
                         shadowRadii[0], shadowRadii[1], shadowRadii[2], shadowRadii[3]);
    }
}

[[clang::noinline]] peach_gradient::Background& ensureGradientPainter(int slot) {
    auto& painter = peach_style_store::gradientPainter(slot);
    if (!painter) painter = std::make_shared<peach_gradient::Background>();
    return *painter;
}

sk_sp<SkShader> limitMaskShader(sk_sp<SkShader> shader, const SkRect& rect) {
    if (!shader || rect.isEmpty()) return nullptr;
    const SkColor4f white[]{{1, 1, 1, 1}, {1, 1, 1, 1}};
    const SkGradient gradient({{white, 2}, {}, SkTileMode::kDecal, nullptr}, {});
    const SkPoint x[]{{rect.left(), 0}, {rect.right(), 0}};
    const SkPoint y[]{{0, rect.top()}, {0, rect.bottom()}};
    return SkShaders::Blend(SkBlendMode::kDstIn,
        SkShaders::Blend(SkBlendMode::kDstIn, std::move(shader),
            SkShaders::LinearGradient(x, gradient, nullptr)),
        SkShaders::LinearGradient(y, gradient, nullptr));
}

SkRect prepareGradientMask(SkCanvas* canvas, int slot, double x, double y, double w, double h,
                           const SkRect* overflow = nullptr) {
    namespace style = peach_style_store;
    auto& painter = *style::gradientMaskPainter(slot);
    const size_t count = style::gradientMaskCount(slot);
    const SkRect box = SkRect::MakeXYWH(x, y, w, h);
    const auto viewport = SkSize::Make(w, h);
    SkRect bounds = SkRect::MakeEmpty();
    const auto vector = [&](size_t i) -> peach_paint::SvgImage* {
        if (i >= painter.vectors.size() || !painter.vectors[i] || !painter.vectors[i]->hasMaskSource)
            return nullptr;
        return painter.vectors[i].get();
    };
    double content[4]{}, border[4]{};
    std::array<SkRect, 4> boxes{box, box, box, box};
    for (size_t i = 0; i < count; ++i) {
        const auto options = style::gradientMaskOptions(slot, i);
        if (options.origin || (options.clip && options.clip != 3)) {
            peach_layout::contentInsets(slot, content, border);
            const auto inset = [&](const double* edges) {
                return SkRect::MakeLTRB(x + edges[3], y + edges[0], x + w - edges[1], y + h - edges[2]);
            };
            boxes[1] = inset(border);
            boxes[2] = inset(content);
            break;
        }
    }
    for (size_t i = 0; i < count; ++i) {
        if (auto* mask = vector(i)) {
            if (auto picture = mask->maskPicture(viewport)) bounds.join(picture->cullRect().makeOffset(x, y));
            continue;
        }
        const auto clip = style::gradientMaskOptions(slot, i).clip;
        if (clip == 3) boxes[3] = canvas ? canvas->getLocalClipBounds() : *overflow;
        bounds.join(boxes[clip]);
    }
    if (!painter.valid || painter.boxes != boxes) {
        painter.valid = true;
        painter.layers.resize(count);
        painter.boxes = boxes;
        sk_sp<SkShader> combined;
        for (size_t i = count; i-- > 0;) {
            auto& layer = painter.layers[i];
            const auto options = style::gradientMaskOptions(slot, i);
            const auto& origin = boxes[options.origin];
            const auto& clip = boxes[options.clip];
            const auto* image = painter.images.empty() ? nullptr : painter.images[i].get();
            style::GradientTilePlan plan;
            sk_sp<SkShader> source;
            bool luminance = options.mode == style::MaskMode::Luminance;
            if (auto* mask = vector(i)) {
                if (auto picture = mask->maskPicture(viewport)) {
                    const auto offset = SkMatrix::Translate(x, y);
                    source = picture->makeShader(SkTileMode::kDecal, SkTileMode::kDecal,
                                                 SkFilterMode::kLinear, &offset, nullptr);
                }
                luminance |= options.mode == style::MaskMode::MatchSource && !mask->alphaMaskSource;
            } else if (style::gradientTilePlan(slot, i, clip.left(), clip.top(), clip.width(), clip.height(),
                    origin.left() - clip.left(), origin.top() - clip.top(),
                    clip.right() - origin.right(), clip.bottom() - origin.bottom(), plan, true,
                    image ? image->width() : 0, image ? image->height() : 0)) {
                const auto tileShader = [&](float x, float y) {
                    if (!image) {
                        layer.prepare(x, y, plan.tileW, plan.tileH, slot, false, i, true);
                        return layer.shader;
                    }
                    SkMatrix matrix = SkMatrix::Scale(plan.tileW / image->width(), plan.tileH / image->height());
                    matrix.postTranslate(x, y);
                    return image->makeShader(SkTileMode::kClamp, SkTileMode::kClamp,
                                             SkSamplingOptions(SkFilterMode::kLinear), &matrix);
                };
                const SkRect tile = SkRect::MakeXYWH(plan.firstX, plan.firstY, plan.tileW, plan.tileH);
                if (plan.countX == 1 && plan.countY == 1) {
                    source = tileShader(tile.left(), tile.top());
                    if (clip != bounds || !tile.contains(clip)) {
                        auto visible = clip;
                        if (visible.intersect(tile)) source = limitMaskShader(std::move(source), visible);
                        else source.reset();
                    }
                } else {
                    if (auto shader = tileShader(0, 0)) {
                        SkPaint paint;
                        paint.setShader(std::move(shader));
                        source = peach_gradient::recordedTiles(plan, paint, SkFilterMode::kNearest);
                        if (clip != bounds) source = limitMaskShader(std::move(source), clip);
                    }
                }
            }
            if (!source) source = SkShaders::Color(SK_ColorTRANSPARENT);
            else if (luminance) source = source->makeWithColorFilter(SkLumaColorFilter::Make());
            constexpr SkBlendMode modes[] = {
                SkBlendMode::kSrcOver, SkBlendMode::kSrcOut, SkBlendMode::kSrcIn, SkBlendMode::kXor,
            };
            combined = combined ? SkShaders::Blend(modes[options.composite], std::move(combined), std::move(source))
                                : std::move(source);
        }
        painter.shader = std::move(combined);
    }
    return bounds;
}

void clipBackgroundBox(SkCanvas* canvas, const double* edges, double x, double y, double w,
                       double h, const double* radii, double shape,
                       const std::optional<peach_paint::CssRoundedBox>& cssBox) {
    if (cssBox) {
        (edges ? cssBox->inset(edges) : *cssBox).clip(canvas);
    } else if (!edges) {
        peach_box_clip(canvas, x, y, w, h, radii[0], radii[1], radii[2], radii[3], shape);
    } else if (shape < 0) {
        peach_box_clip_background(canvas, x, y, w, h, radii, edges);
    } else {
        peach_box_clip_padding(canvas, x, y, w, h, radii[0], radii[1], radii[2], radii[3], shape,
                               edges[0], edges[1], edges[2], edges[3]);
    }
}

void clipOverflowBox(SkCanvas* canvas, int slot, double x, double y, double w, double h,
                     const double* radii, double shape, const double* widths, int axis) {
    if (axis != ClipBoth) {
        auto rect = canvas->getLocalClipBounds();
        if (axis == ClipX) {
            rect.fLeft = x + widths[3];
            rect.fRight = x + w - widths[1];
        } else {
            rect.fTop = y + widths[0];
            rect.fBottom = y + h - widths[2];
        }
        canvas->clipRect(rect);
    } else if (const auto cssBox = peach_paint::cssRoundedBox(slot, x, y, w, h))
        cssBox->inset(widths, true).clip(canvas);
    else if (std::any_of(widths, widths + 4, [](double width) { return width < 0; })) {
        peach_paint::CssRoundedBox box{SkRect::MakeXYWH(x, y, w, h), {}};
        for (size_t corner = 0; corner < box.corners.size(); ++corner) {
            const double radius = std::min(radii[corner], std::min(w, h) / 2);
            box.corners[corner] = {radius, radius};
        }
        box.inset(widths, true).clip(canvas);
    } else if (shape < 0 && std::any_of(radii, radii + 4, [](double radius) { return radius > 0; }) &&
               peach_layout::usesCssLayout(slot))
        peach_box_clip_background(canvas, x, y, w, h, radii, widths);
    else
        peach_box_clip_padding(canvas, x, y, w, h, radii[0], radii[1], radii[2], radii[3],
                               shape, widths[0], widths[1], widths[2], widths[3]);
}

void paintNodeBorder(SkCanvas* canvas, int slot, double x, double y,
                     double w, double h, double shape, int bits, double dpr, bool android,
                     bool mask);

void paintBorderArea(SkCanvas* canvas, int slot, double x, double y, double w, double h,
                     double dpr, bool includeGlyphs) {
    const auto* d = doubles(slot);
    paintNodeBorder(canvas, slot, x, y, w, h, d[kShape], ints(slot)[kPaintBits], dpr,
                    paintsAndroid, true);
    if (includeGlyphs) {
        const auto& background = peach_style_store::gradientPainter(slot);
        if (!background) return;
        SkPaint paint;
        paint.setAntiAlias(true);
        canvas->drawPath(background->textClip.makeOffset(x - d[kScrollX], y - d[kScrollY]), paint);
    }
}

void clipBorderArea(SkCanvas* canvas, int slot, double x, double y, double w, double h,
                     double dpr, bool includeGlyphs, sk_sp<SkShader>& cached) {
    if (!cached) {
        SkPictureRecorder recorder;
        paintBorderArea(recorder.beginRecording(SkRect::MakeWH(w, h)), slot, 0, 0, w, h, dpr,
                        includeGlyphs);
        const auto origin = SkMatrix::Translate(x, y);
        cached = recorder.finishRecordingAsPicture()->makeShader(SkTileMode::kDecal,
            SkTileMode::kDecal, SkFilterMode::kLinear, &origin, nullptr);
    }
    if (cached) canvas->clipShader(cached);
    else canvas->clipRect(SkRect::MakeEmpty());
}

static std::array<float, 4> symbolGradientBounds(int slot, double width, double height) {
    const int host = ints(slot)[kParent];
    if (host < 0) return {};
    const int mask = ints(host)[kFirstChild];
    if (mask < 0 || !(ints(mask)[kFlags] & kMaskSlot)) return {};
    const int glyph = ints(mask)[kFirstChild];
    if (glyph < 0) return {};
    const auto& bounds = paintStyleValue(glyph, "sfSymbolPaletteBounds").elements;
    if (bounds.size() == 4)
        return {float(bounds[0].number * width), float(bounds[1].number * height),
                float(bounds[2].number * width), float(bounds[3].number * height)};
    return {float(paintStyleValue(glyph, "sfSymbolGlyphX").number),
            float(paintStyleValue(glyph, "sfSymbolGlyphY").number),
            float(paintStyleValue(glyph, "sfSymbolGlyphWidth").number),
            float(paintStyleValue(glyph, "sfSymbolGlyphHeight").number)};
}

// the box of the view a fill sits behind, from the fill that grew past it into the safe area
static std::array<float, 4> parentGradientBounds(int slot) {
    const int host = ints(slot)[kParent];
    if (host < 0) return {};
    return {float(-doubles(slot)[kX]), float(-doubles(slot)[kY]),
            float(doubles(host)[kWidth]), float(doubles(host)[kHeight])};
}

bool paintGradient(Walk& walk, int slot, double x, double y, double w, double h,
                   const double* radii, double shape, bool antiAlias, bool shareInsetClip) {
    const auto& gradient = peach_style_store::gradientPainter(slot);
    if (!gradient) return false;
    gradient->set(slot, (static_cast<int64_t>(walk.paintEpoch) & 1) != 0);
    const double* d = doubles(slot);
    const auto* border = d + kBorderWidths;
    double content[4]{};
    if (gradient->hasBoxes) peach_layout::contentInsets(slot, content, nullptr);
    if (!gradient->layers.empty() && (gradient->layers.front().style.symbolBounds ||
                                      gradient->layers.front().style.parentBounds)) {
        auto& layer = gradient->layers.front();
        const auto bounds = layer.style.symbolBounds ? symbolGradientBounds(slot, w, h) : parentGradientBounds(slot);
        if (layer.style.bounds != bounds) {
            layer.style.bounds = bounds;
            layer.built = false;
        }
    }
    const float* bg = floats(slot) + kFill;
    const auto cssBox = peach_paint::cssRoundedBox(slot, x, y, w, h);
    std::array<sk_sp<SkShader>, 2> masks;
    bool paintedInsets = false;
    gradient->draw(
        walk.canvas, (walk.flags & kWalkGpuBacked) != 0, x, y, w, h, border, content,
        SkColor4f{bg[0], bg[1], bg[2], bg[3]}, d + kScrollX,
        peach_style_store::fixedBackgroundViewport(slot, paintDevice.width, paintDevice.height),
        [&](const double* edges, peach_style_store::BackgroundBox box) {
            if (peach_style_store::backgroundClipsBorderArea(box)) {
                const bool glyphs = peach_style_store::backgroundClipsText(box);
                clipBorderArea(walk.canvas, slot, x, y, w, h, walk.dpr, glyphs, masks[glyphs]);
            } else clipBackgroundBox(walk.canvas, edges, x, y, w, h, radii, d[kShape], cssBox);
        },
        [&](const SkColor4f& color, SkShader* shader) {
            if (cssBox) {
                paintFill(walk, color.fR, color.fG, color.fB, color.fA, x, y, w, h,
                          0, 0, 0, 0, shape, 1, -1, shader, nullptr, 0, &*cssBox);
            } else if (!shader) {
                const bool layered = gradient->tiled &&
                        !gradient->layers.empty() &&
                        gradient->layers.front().style.type != peach_style_store::kGradMesh;
                SkPaint paint;
                paint.setColor(color, nullptr);
                paint.setAntiAlias(peach_style_store::borderSquircle(slot) ||
                        std::any_of(radii, radii + 4, [](double r) { return r > 0.001; }) ||
                        (layered && peach_style_store::transformActive(slot)));
                peach_box_draw(walk.canvas, &paint, x, y, w, h, radii[0], radii[1], radii[2],
                               radii[3], shape);
                return;
            }
            paintFill(walk, color.fR, color.fG, color.fB, color.fA, x, y, w, h, radii[0],
                      radii[1], radii[2], radii[3], shape, antiAlias ? 1 : 0, -1, shader,
                      nullptr, 0);
        },
        false, [&] {
            if (shareInsetClip && (cssBox || d[kShape] < 0) && peach_layout::usesCssLayout(slot) &&
                std::all_of(border, border + 4, [](double width) { return width == 0; })) {
                paintShadows(walk.canvas, walk.damageId, slot, kShadowInset, x, y, w, h, radii, 1,
                             (walk.flags & kWalkRecording) ? 1 : walk.dpr);
                paintedInsets = true;
            }
        });
    return paintedInsets;
}

void paintOwnBackground(SkCanvas* canvas, bool gpu, bool dark, int slot, double x, double y,
                        bool firstOnly) {
    namespace style = peach_style_store;
    const auto box = style::borderBox(slot, dark);
    const double* d = doubles(slot);
    const bool presented = (ints(slot)[kFlags] & kPresentedBox) != 0;
    const double w = d[presented ? kPresentedWidth : kWidth];
    const double h = d[presented ? kPresentedHeight : kHeight];
    const double fillShape = style::borderSquircleShape(slot, 0, box.radii, w, h, dark);
    const double clipShape = style::borderSquircleShape(slot, 2, box.radii, w, h, dark);
    auto& gradient = ensureGradientPainter(slot);
    gradient.set(slot, dark);
    const bool aa = style::borderSquircle(slot) ||
                    std::any_of(box.radii, box.radii + 4, [](double r) { return r > 0.001; });
    const auto cssBox = peach_paint::cssRoundedBox(slot, x, y, w, h);
    const auto fill = [&](const SkColor4f& color, SkShader* shader) {
        const bool layered = gradient.tiled && !firstOnly && !gradient.layers.empty() &&
                             gradient.layers.front().style.type != style::kGradMesh;
        SkPaint paint;
        paint.setColor(color, nullptr);
        paint.setShader(sk_ref_sp(shader));
        paint.setAntiAlias(cssBox || aa || ((!shader && (layered || gradient.layers.empty())) &&
                                 style::transformActive(slot)));
        if (cssBox) cssBox->draw(canvas, paint);
        else peach_box_draw(canvas, &paint, x, y, w, h, box.radii[0], box.radii[1],
                            box.radii[2], box.radii[3], fillShape);
    };
    double content[4]{};
    if (gradient.hasBoxes) peach_layout::contentInsets(slot, content, nullptr);
    std::array<sk_sp<SkShader>, 2> masks;
    gradient.draw(
        canvas, gpu, x, y, w, h, box.widths, content,
        SkColor4f{box.fill[0], box.fill[1], box.fill[2], box.fill[3]}, d + kScrollX,
        style::fixedBackgroundViewport(slot, paintDevice.width, paintDevice.height),
        [&](const double* edges, style::BackgroundBox clipping) {
            if (style::backgroundClipsBorderArea(clipping)) {
                const bool glyphs = style::backgroundClipsText(clipping);
                clipBorderArea(canvas, slot, x, y, w, h, paintDevice.scale, glyphs, masks[glyphs]);
            } else clipBackgroundBox(canvas, edges, x, y, w, h, box.radii, clipShape, cssBox);
        }, fill, firstOnly);
}

void paintOwnBackground(Walk& walk, int slot, double x, double y, bool firstOnly) {
    paintOwnBackground(walk.canvas, (walk.flags & kWalkGpuBacked) != 0,
                       (static_cast<int64_t>(walk.paintEpoch) & 1) != 0, slot, x, y, firstOnly);
}

void paintNodeBorder(SkCanvas* canvas, int slot, double x, double y,
                     double w, double h, double shape, int bits, double dpr, bool android, bool mask) {
    if (peach_layout::collapsesTableBorder(slot)) return;
    const double* r = doubles(slot) + kRadii;
    const double* bw = doubles(slot) + kBorderWidths;
    const auto end = peach_paint::cssBorderImages.end();
    const auto it = mask ? end : peach_paint::cssBorderImagePosition(slot);
    if (it != end && it->slot == slot) peach_paint::resolveBorderImage(*it, w, h, bw, dpr);
    if (it != end && it->slot == slot && it->image) {
        const auto& border = *it;
        const double imageWidth = border.generated() ? border.sourceSize.width() : border.image->width();
        const double imageHeight = border.generated() ? border.sourceSize.height() : border.image->height();
        const double scaleX = border.image->width() / imageWidth, scaleY = border.image->height() / imageHeight;
        const auto filter = !border.generated() && peach_style_store::visualPixelatedImages(slot)
            ? SkFilterMode::kNearest : SkFilterMode::kLinear;
        const SkSamplingOptions sampling(filter);
        border.pieces(imageWidth, imageHeight, SkRect::MakeXYWH(x, y, w, h), bw,
            [&](const SkRect& slice, const SkRect& dest, const auto& tx, const auto& ty) {
                const SkRect source = SkRect::MakeLTRB(slice.left() * scaleX, slice.top() * scaleY,
                    slice.right() * scaleX, slice.bottom() * scaleY);
                if (tx.first == 0 && tx.size == dest.width() && ty.first == 0 && ty.size == dest.height()) {
                    canvas->drawImageRect(border.image, source, dest, sampling, nullptr,
                                          SkCanvas::kStrict_SrcRectConstraint);
                    return;
                }
                SkPictureRecorder tile;
                SkPaint imagePaint;
                imagePaint.setAntiAlias(tx.step != tx.size || ty.step != ty.size);
                tile.beginRecording(SkRect::MakeWH(tx.step, ty.step))->drawImageRect(
                    border.image, source, SkRect::MakeWH(tx.size, ty.size), sampling, &imagePaint,
                    SkCanvas::kStrict_SrcRectConstraint);
                const SkMatrix origin = SkMatrix::Translate(dest.x() + tx.first, dest.y() + ty.first);
                SkPaint paint;
                paint.setShader(tile.finishRecordingAsPicture()->makeShader(
                    tx.count > 1 || tx.step != tx.size ? SkTileMode::kRepeat : SkTileMode::kClamp,
                    ty.count > 1 || ty.step != ty.size ? SkTileMode::kRepeat : SkTileMode::kClamp,
                    filter, &origin, nullptr));
                if (!paint.getShader()) return;
                canvas->drawRect(dest, paint);
            });
        return;
    }
    static constexpr float opaque[] = {0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1};
    const float* c = mask ? opaque : floats(slot) + kBorderColors;
    const int style = (bits >> kPaintBorderStyleShift) & kPaintBorderStyleMask;
    const auto cssBox = peach_paint::cssRoundedBox(slot, x, y, w, h);
    if (slot < static_cast<int>(inlineFragments.size()) && !inlineFragments[slot].empty()) {
        const auto& pieces = inlineFragments[slot];
        for (size_t at = 0; at < pieces.size(); at++) {
            const bool first = at == 0;
            const bool last = at + 1 == pieces.size();
            const auto& p = pieces[at];
            if (auto fragment = peach_paint::cssRoundedBox(slot, x + p[0], y + p[1], p[2], p[3])) {
                if (!first) fragment->corners[0] = fragment->corners[3] = {};
                if (!last) fragment->corners[1] = fragment->corners[2] = {};
                const double widths[] = {bw[0], last ? bw[1] : 0, bw[2], first ? bw[3] : 0};
                peach_paint::drawCssRoundedBorder(canvas, *fragment, dpr, widths, c, style,
                                                  (bits & kPaintBorderUniform) != 0);
                continue;
            }
            peach_box_border(canvas, dpr, x + p[0], y + p[1], p[2], p[3], first ? r[0] : 0,
                             last ? r[1] : 0, last ? r[2] : 0, first ? r[3] : 0, shape,
                             (bits >> kPaintBorderStyleShift) & kPaintBorderStyleMask,
                             (bits & kPaintBorderUniform) && pieces.size() == 1 ? 1 : 0,
                             0, (bits & kPaintCaRounded) ? 1 : 0, android ? 1 : 0, bw[0],
                             last ? bw[1] : 0, bw[2], first ? bw[3] : 0, c[0], c[1], c[2],
                             c[3], c[4], c[5], c[6], c[7], c[8], c[9], c[10], c[11], c[12],
                             c[13], c[14], c[15]);
        }
        return;
    }
    if (cssBox) {
        peach_paint::drawCssRoundedBorder(canvas, *cssBox, dpr, bw, c, style,
                                          (bits & kPaintBorderUniform) != 0);
        return;
    }
    if (style == 0 && (bits & kPaintBorderUniform) && shape < 0 && peach_layout::usesCssLayout(slot) &&
        !std::all_of(bw + 1, bw + 4, [bw](double width) { return width == bw[0]; })) {
        peach_paint::CssRoundedBox box{SkRect::MakeXYWH(x, y, w, h), {}};
        for (size_t corner = 0; corner < box.corners.size(); ++corner)
            box.corners[corner] = {r[corner], r[corner]};
        peach_paint::drawCssRoundedBorder(canvas, box, dpr, bw, c, style, true);
        return;
    }
    const int squareStroke = peach_paint::cssSquareBorderStroke(style, bw);
    if (squareStroke != style && (bits & kPaintBorderUniform) && shape < 0 &&
        peach_layout::usesCssLayout(slot) && peach_paint::hasUniformSquareBorder(bw, r)) {
        if (c[3] <= 0) return;
        const double width = bw[0];
        const double inset = width / 2;
        SkAutoCanvasRestore restore(canvas, false);
        if (c[3] < 1) canvas->saveLayerAlphaf(nullptr, c[3]);
        SkPaint paint;
        paint.setColor4f({c[0], c[1], c[2], 1});
        paint.setAntiAlias(true);
        paint.setStyle(SkPaint::kStroke_Style);
        paint.setStrokeWidth(width);
        const bool dotted = squareStroke == peach_paint::kCssDottedBorderStroke;
        const double end = dotted ? inset : 0;
        if (dotted) paint.setStrokeCap(SkPaint::kRound_Cap);
        const auto pattern = [&](double extent) {
            const auto dash = dotted ? peach_paint::BorderDash{0, peach_paint::cssBorderDotStep(extent, width)}
                                     : peach_paint::cssBorderDash(extent, width);
            const SkScalar intervals[] = {float(dash.length), float(dash.gap)};
            paint.setPathEffect(dash.gap > 0 ? SkDashPathEffect::Make(intervals, 0) : nullptr);
        };
        pattern(w);
        canvas->drawLine(x + end, y + inset, x + w - end, y + inset, paint);
        canvas->drawLine(x + end, y + h - inset, x + w - end, y + h - inset, paint);
        pattern(h);
        canvas->drawLine(x + inset, y + end, x + inset, y + h - end, paint);
        canvas->drawLine(x + w - inset, y + end, x + w - inset, y + h - end, paint);
        return;
    }
    const bool caRounded = (bits & kPaintCaRounded) ||
        (paintPersonality == 1 && r[0] == r[1] && r[0] == r[2] && r[0] == r[3] &&
         !peach_style_store::borderCurveContinuous(slot));
    peach_box_border(canvas, dpr, x, y, w, h, r[0], r[1], r[2], r[3], shape, style,
                     (bits & kPaintBorderUniform) ? 1 : 0,
                     (bits & kPaintBorderImage) ? 1 : 0, caRounded ? 1 : 0,
                     android ? 1 : 0, bw[0], bw[1], bw[2], bw[3], c[0], c[1], c[2], c[3], c[4], c[5], c[6],
                     c[7], c[8], c[9], c[10], c[11], c[12], c[13], c[14], c[15]);
}

void paintTableBorders(Walk& walk, int slot, double x, double y) {
    const auto* edges = peach_layout::collapsedTableBorders(slot);
    if (!edges) return;
    SkPaint paint;
    for (const auto& edge : *edges) {
        const float* color = floats(edge.owner) + kBorderColors + edge.side * 4;
        if (!color[3]) continue;
        const auto& r = edge.rect;
        const SkRect rect = SkRect::MakeXYWH(x + r.x, y + r.y, r.width, r.height);
        paint.setColor(SkColor4f{color[0], color[1], color[2], color[3]}, nullptr);
        const auto style = (ints(edge.owner)[kPaintBits] >> kPaintBorderStyleShift) & kPaintBorderStyleMask;
        if (style == 0) {
            paint.setStyle(SkPaint::kFill_Style);
            paint.setPathEffect(nullptr);
            walk.canvas->drawRect(rect, paint);
        } else {
            const bool vertical = edge.side == peach_block::kLeft || edge.side == peach_block::kRight;
            const auto width = vertical ? rect.width() : rect.height();
            const float period = width * (style == 1 ? 3 : 1);
            const float intervals[]{period, period};
            paint.setStyle(SkPaint::kStroke_Style);
            paint.setStrokeWidth(width);
            paint.setPathEffect(SkDashPathEffect::Make(intervals, 0));
            if (vertical) walk.canvas->drawLine(rect.centerX(), rect.top(), rect.centerX(), rect.bottom(), paint);
            else walk.canvas->drawLine(rect.left(), rect.centerY(), rect.right(), rect.centerY(), paint);
        }
        addInk(walk, rect);
    }
}

SkM44 depthTransform(const double* matrix, double x, double y) {
    float values[16];
    std::copy_n(matrix, 16, values);
    return SkM44::Translate(x, y) * SkM44::ColMajor(values) * SkM44::Translate(-x, -y);
}

#if defined(__APPLE__)
bool drawCssBlurredCircle(Walk& walk, int slot, double x, double y, double w, double h, bool transformed) {
    constexpr int plain = kPaintAntialias | kPaintFold | kPaintLayer | kPaintSizeFree;
    const auto* i = ints(slot);
    const auto* d = doubles(slot);
    const auto& facts = peach_paint::nodeFacts(slot);
    if ((i[kPaintBits] & ~(plain | kPaintClip | kPaintClipBorderBox)) ||
        (i[kFlags] & (kPortalHost | kSourceLayerProjection | kTransformStyle | kSwiftUIOpacity)) ||
        d[kScrollX] || d[kScrollY] || d[kZoomScale] || facts.pixelSnapped || facts.displaced ||
        peach_glass_tint::at(slot) || peach_paint::surfaceFrameDraws(slot) ||
        !std::all_of(d + kRadii, d + kRadii + 4, [](double radius) { return radius == 0; }))
        return false;
    const auto* filter = filterRecord(slot);
    if (!filter || !filter->css || filter->ops.size() != 2 ||
        filter->ops[0].code != peach_filter_ops::kBlur || filter->ops[1].code != peach_filter_ops::kOpacity)
        return false;
    const double sigma = filterSigma(filter->ops[0], slot);
    const auto alpha = filter->ops[1].in[1];
    const auto matrix = walk.canvas->getTotalMatrix();
    const float scale = matrix.getScaleX();
    if (!(sigma * scale >= 3 && alpha > 0 && alpha <= 1) || matrix.hasPerspective() ||
        scale != matrix.getScaleY() || matrix.getSkewX() || matrix.getSkewY())
        return false;
    const int child = i[kFirstChild];
    if (child < 0) return false;
    const auto* c = ints(child);
    const auto* geom = doubles(child);
    const auto& childFacts = peach_paint::nodeFacts(child);
    if (c[kPaintKind] != kKindBox || c[kNextSibling] >= 0 || c[kFirstChild] >= 0 ||
        (c[kPaintBits] & ~(plain | kPaintFill)) || !(c[kPaintBits] & kPaintFill) ||
        (c[kFlags] & (kTransform | kTransformStyle | kPresentedBox | kDisplayContents |
                      kStickyHeader | kPortalHost | kSourceLayerProjection)) ||
        geom[kOpacity] != 1 || geom[kZoomScale] || childFacts.pixelSnapped || childFacts.flatten ||
        childFacts.displaced || childFacts.cssClip || childFacts.gradientMask || filterRecord(child) ||
        peach_glass_tint::at(child) || peach_paint::surfaceFrameDraws(child))
        return false;
    double cx, cy, cw, ch;
    if (!paintedBox(walk, child, x, y, cx, cy, cw, ch) || std::abs(cw - ch) > 1e-6 ||
        cx < x || cy < y || cx + cw > x + w || cy + ch > y + h)
        return false;
    const auto rounded = peach_paint::cssRoundedBox(child, cx, cy, cw, ch);
    if (!rounded || rounded->curves || !rounded->fits() || !rounded->rrect().isOval()) return false;
    SkAutoCanvasRestore frame(walk.canvas, transformed);
    if (transformed) {
        double transform[9];
        paintMatrix(slot, x, y, transform);
        if (transform[0] != 1 || transform[1] || transform[3] || transform[4] != 1 ||
            transform[6] || transform[7] || transform[8] != 1) return false;
        concat(walk.canvas, transform);
    }
    const auto* rgba = floats(child) + kFill;
    const auto& circle = rounded->rect;
    auto shader = peach_paint::cssCircleBlur({circle.centerX(), circle.centerY()}, circle.width() / 2,
        sigma, {rgba[0], rgba[1], rgba[2], float(rgba[3] * alpha)});
    if (!shader) return false;
    SkPaint ink;
    ink.setShader(std::move(shader));
    const auto area = circle.makeOutset(3 * sigma, 3 * sigma);
    addInk(walk, area);
    walk.canvas->drawRect(area, ink);
    return true;
}
#endif

}  // namespace peach_walk

void peach_wireframe_own_background(SkCanvas* canvas, bool gpu, bool dark, int slot, double x,
                                    double y) {
    paintOwnBackground(canvas, gpu, dark, slot, x, y, true);
}

namespace peach_paint {

sk_sp<SkImage> rasterCssBackground(int slot, double scale, bool dark) {
    if (slot < 0 || peach_style_store::backgroundBlendModes(slot).empty()) return {};
    const auto* d = doubles(slot);
    const auto width = d[kWidth], height = d[kHeight];
    if (!(width > 0 && height > 0 && scale > 0)) return {};
    scale = std::min(scale, 4096 / std::max(width, height));
    const auto info = SkImageInfo::Make(std::ceil(width * scale), std::ceil(height * scale),
        kRGBA_8888_SkColorType, kPremul_SkAlphaType, SkColorSpace::MakeSRGB());
    auto surface = SkSurfaces::Raster(info);
    if (!surface) return {};
    auto* canvas = surface->getCanvas();
    canvas->scale(info.width() / width, info.height() / height);
    paintOwnBackground(canvas, false, dark, slot, 0, 0, false);
    return surface->makeImageSnapshot();
}

void resolveBorderImage(BorderImage& image, double width, double height, const double* border, double density) {
    if (!image.generated()) return;
    const auto bounds = image.area(SkRect::MakeWH(width, height), border);
    double sourceWidth = bounds.width(), sourceHeight = bounds.height();
    if (image.vector) {
        const auto& size = image.vector->intrinsic;
        if (size.width) sourceWidth = *size.width;
        if (size.height) sourceHeight = *size.height;
        if (size.ratio > 0) {
            if (size.width && !size.height) sourceHeight = sourceWidth / size.ratio;
            if (!size.width && size.height) sourceWidth = sourceHeight * size.ratio;
            if (!size.width && !size.height) {
                sourceWidth = std::min(sourceWidth, sourceHeight * size.ratio);
                sourceHeight = sourceWidth / size.ratio;
            }
        }
    }
    if (!(sourceWidth > 0 && sourceHeight > 0) || !std::isfinite(sourceWidth + sourceHeight)) {
        image.image.reset();
        return;
    }
    constexpr double maxPixels = 4096;
    const double scale = std::min(std::max(1.0, density), maxPixels / std::max(sourceWidth, sourceHeight));
    const std::array<double, 3> key{sourceWidth, sourceHeight, scale};
    if (image.rasterKey == key && image.image) return;
    image.rasterKey = key;
    image.sourceSize = SkSize::Make(sourceWidth, sourceHeight);
    if (image.vector) {
        image.image = image.vector->raster(image.sourceSize, scale);
        return;
    }
    peach_gradient::Layer layer(peach_style_store::gradientImagePaint(image.gradient, sourceWidth, sourceHeight));
    layer.prepare(0, 0, sourceWidth, sourceHeight, image.slot, false, 0);
    if (!layer.shader) {
        image.image.reset();
        return;
    }
    const auto info = SkImageInfo::Make(std::ceil(sourceWidth * scale), std::ceil(sourceHeight * scale),
        kRGBA_8888_SkColorType, kPremul_SkAlphaType, SkColorSpace::MakeSRGB());
    auto surface = SkSurfaces::Raster(info);
    if (!surface) {
        image.image.reset();
        return;
    }
    auto* canvas = surface->getCanvas();
    canvas->scale(info.width() / sourceWidth, info.height() / sourceHeight);
    SkPaint fill;
    fill.setShader(layer.shader);
    canvas->drawPaint(fill);
    image.image = surface->makeImageSnapshot();
}

sk_sp<SkImage> rasterCssBorderArea(int slot, double scale, bool text) {
    if (slot < 0 || !peach_style_store::backgroundHasBorderAreaClip(slot)) return {};
    const auto* d = doubles(slot);
    const auto width = d[kWidth], height = d[kHeight];
    if (!(width > 0 && height > 0 && scale > 0)) return {};
    scale = std::min(scale, 4096 / std::max(width, height));
    const auto info = SkImageInfo::Make(std::ceil(width * scale), std::ceil(height * scale),
        kRGBA_8888_SkColorType, kPremul_SkAlphaType, SkColorSpace::MakeSRGB());
    auto surface = SkSurfaces::Raster(info);
    if (!surface) return {};
    auto* canvas = surface->getCanvas();
    canvas->scale(info.width() / width, info.height() / height);
    paintBorderArea(canvas, slot, 0, 0, width, height, scale, text);
    return surface->makeImageSnapshot();
}

}  // namespace peach_paint

SkRect peach_paint::clipCssMask(SkCanvas& canvas, int slot, double x, double y, double width, double height) {
    const auto bounds = prepareGradientMask(&canvas, slot, x, y, width, height);
    const auto& mask = peach_style_store::gradientMaskPainter(slot);
    canvas.clipRect(bounds, SkClipOp::kIntersect, true);
    if (mask->shader) canvas.clipShader(mask->shader);
    return bounds;
}

#if defined(__APPLE__) || defined(__ANDROID__)
bool peach_paint::rasterCssMask(int slot, double scale, CssMaskRaster& raster) {
    namespace style = peach_style_store;
    const auto* geometry = doubles(slot);
    const double width = geometry[kWidth], height = geometry[kHeight];
    const size_t count = style::gradientMaskCount(slot);
    SkRect overflow = SkRect::MakeWH(width, height);
    for (size_t i = 0; i < count; ++i) {
        if (style::gradientMaskOptions(slot, i).clip != 3) continue;
        SkIRect extent;
        if (cssForegroundExtent(slot, scale, extent))
            overflow = SkMatrix::Scale(1 / scale, 1 / scale).mapRect(SkRect::Make(extent));
        break;
    }
    const SkRect bounds = prepareGradientMask(nullptr, slot, 0, 0, width, height, &overflow);
    const SkIRect pixels = SkMatrix::Scale(scale, scale).mapRect(bounds).roundOut();
    auto shader = style::gradientMaskPainter(slot)->shader;
    if (shader == raster.shader && pixels == raster.pixels && scale == raster.scale) return false;
    raster = {std::move(shader), nullptr, pixels, scale};
    if (pixels.isEmpty() || !raster.shader) return true;
    // the hosts stretch the image to raster.pixels. cap only the oversized axis of a long strip.
    const int side = static_cast<int>(hosts.params.maxSidePx);
    int w = std::min(pixels.width(), side), h = std::min(pixels.height(), side);
    const double budget = std::min(motionMaxBytes / 4, 4096.0 * 4096);
    if (double(w) * h > budget) {
        const double fit = std::sqrt(budget / (double(w) * h));
        w = std::max(1, int(w * fit));
        h = std::max(1, int(h * fit));
    }
    auto surface = SkSurfaces::Raster(SkImageInfo::Make(w, h,
        kRGBA_8888_SkColorType, kPremul_SkAlphaType, SkColorSpace::MakeSRGB()));
    if (!surface) return true;
    auto* canvas = surface->getCanvas();
    canvas->scale(float(w) / pixels.width(), float(h) / pixels.height());
    canvas->translate(-pixels.left(), -pixels.top());
    canvas->scale(scale, scale);
    SkPaint paint;
    paint.setShader(raster.shader);
    paint.setAntiAlias(true);
    canvas->drawRect(bounds, paint);
    raster.image = surface->makeImageSnapshot();
    return true;
}

bool peach_paint::cssForegroundExtent(int slot, double scale, SkIRect& localPixels) {
    const auto* geometry = doubles(slot);
    const auto extent = computePaintExtent(slot, 0, 0, geometry[kWidth], geometry[kHeight], true, true, false);
    if (!extent.known) return false;
    const auto bounds = SkRect::MakeLTRB(extent.left * scale, extent.top * scale,
                                       extent.right * scale, extent.bottom * scale);
    if (!bounds.isFinite() || bounds.isEmpty() ||
        bounds.width() > hosts.params.maxSidePx || bounds.height() > hosts.params.maxSidePx)
        return false;
    localPixels = bounds.roundOut();
    return !localPixels.isEmpty() && localPixels.width() <= hosts.params.maxSidePx &&
        localPixels.height() <= hosts.params.maxSidePx &&
        double(localPixels.width()) * localPixels.height() * 4 <= motionMaxBytes;
}
#endif

static bool emptyBoxStyle(int borderSlot, int visualSlot) {
    if (borderSlot < 0 || borderSlot != visualSlot) return false;
    const auto* derived = peach_style_store::authoredDerivedStyles(borderSlot);
    // a presentation can still paint a fill or corners after the model cleared them.
    return (!derived || (!derived->border && !derived->visual)) &&
        !(peach_style_store::slotStyleFamilyMask(borderSlot) & peach_style_store::kStyleFamilyPresentedBorder);
}

// write a w by h box's corner radii, border widths and colors and its
// continuous-corner shapes from its border style record (-1 for the scratch
// one), returning its border bits and on ios drawNodeImpl's clipsBorderBox and
// borderOverChildren, the layer's rounding and drawNodeBorders's borderImage.
// kBoxClips is a box that clips its content, kBoxClipsOwnLayer one whose
// layer clips nothing of its own outline or box shadow
extern "C" int peach_scene_build_box(int slot, int borderSlot, int visualSlot,
                                                          int transformSlot, int flags, double w,
                                                          double h) {
    namespace store = peach_style_store;
    if (slot < 0) return 0;
    const bool clips = (flags & kBoxClips) != 0;
    const bool dark = (flags & kBoxDark) != 0;
    const bool usesCss = peach_layout::hasAnyNode() && peach_layout::usesCssLayout(slot);
    const auto clipMode = peach_paint::nodeFacts(slot).clipMode;
    const bool borderClip = clipMode == DerivedClip ? !usesCss : clipMode == ClipBorderBox;
    if (emptyBoxStyle(borderSlot, visualSlot)) {
        int bits = 0;
        if (!paintsAndroid && clips && borderClip) bits |= kPaintClipBorderBox;
        if (!paintsAndroid) bits |= kPaintCaRounded;
        if ((flags & (kBoxGradient | kBoxTransform)) == kBoxTransform &&
            store::transformActive(transformSlot))
            bits |= kPaintAntialias;
        double* d = const_cast<double*>(scene_doubles) + slot * kF64Stride;
        std::fill_n(d + kRadii, 4, 0.0);
        d[kShape] = -1.0;
        d[kFillShape] = -1.0;
        std::fill_n(d + kBorderWidths, 4, 0.0);
        float* f = const_cast<float*>(scene_floats) + slot * kF32Stride;
        std::fill_n(f + kFill, 4, 0.0f);
        std::fill_n(f + kBorderColors, 16, 0.0f);
        return bits;
    }
    store::BorderBox box = store::borderBox(borderSlot, dark);
    const auto cssRadii = store::cssCornerRadii(borderSlot, w, h, usesCss);
    if (cssRadii)
        for (size_t i = 0; i < cssRadii->size(); ++i)
            box.radii[i] = std::min((*cssRadii)[i].width, (*cssRadii)[i].height);
    const bool border =
        box.widths[0] > 0 || box.widths[1] > 0 || box.widths[2] > 0 || box.widths[3] > 0;
    int bits = border ? kPaintBorder | (box.strokeCode << kPaintBorderStyleShift) |
                            (box.uniformColor ? kPaintBorderUniform : 0)
                      : 0;
    // swiftui borders never use react native's RCTGetSolidBorderImage pixel rounding.
    const bool swiftBorder = peach_paint::nodeFacts(slot).swiftLayout ||
                             peach_style_store::layoutSwiftStyle(slot).present ||
                             peach_paint::policyTrue(peach_paint::policyStyle(slot, "_swiftUILayout"));
    const double fillShape = store::borderSquircleShape(borderSlot, 0, box.radii, w, h, dark);
    const double shape = border || clips ? store::borderSquircleShape(borderSlot, (clips || swiftBorder) ? 2 : 1,
                                                                      box.radii, w, h, dark)
                                         : fillShape;
    if (!paintsAndroid && clips && borderClip) bits |= kPaintClipBorderBox;
    if (!paintsAndroid && !cssRadii) {
        if (shape < 0 && peach_box::radiiCircular(box.radii, w, h)) bits |= kPaintCaRounded;
        if (border) {
            if (!store::borderCoreAnimationDraws(borderSlot, clips || swiftBorder, box.radii, w, h, dark))
                bits |= kPaintBorderImage;
            else if (clips)
                bits |= kPaintBorderOver;
            // core animation masks a clipped layer's content and border once;
            // an opaque border hides everything past its centerline
            if ((flags & kBoxClipsOwnLayer) && box.widths[0] > 0 && box.topRawAlpha == 255 &&
                store::borderCoreAnimationDraws(borderSlot, true, box.radii, w, h, dark))
                bits |= kPaintBorderClipsContent;
        }
    }
    // drawOutline's stroke, which the walk takes from the visual record
    const store::OutlineStroke outline = store::visualOutline(visualSlot, dark);
    if (outline.width > 0 && static_cast<double>(outline.color[3]) > 0.001) bits |= kPaintOutline;
    // a squircle or rounded fill antialiases its edge, and a plain fill under a
    // transform that may rotate it (kBoxTransform passes its record)
    const bool rect = box.radii[0] <= 0.001 && box.radii[1] <= 0.001 && box.radii[2] <= 0.001 &&
                      box.radii[3] <= 0.001;
    if (store::borderSquircle(borderSlot) || !rect ||
        ((flags & (kBoxGradient | kBoxTransform)) == kBoxTransform &&
         store::transformActive(transformSlot)))
        bits |= kPaintAntialias;
    double* d = const_cast<double*>(scene_doubles) + slot * kF64Stride;
    std::copy_n(box.radii, 4, d + kRadii);
    d[kShape] = shape;
    d[kFillShape] = fillShape;
    std::copy_n(box.widths, 4, d + kBorderWidths);
    float* f = const_cast<float*>(scene_floats) + slot * kF32Stride;
    std::copy_n(box.fill, 4, f + kFill);
    float* colors = f + kBorderColors;
    for (int side = 0; side < 4; side++)
        if (border)
            std::copy_n(box.colors[side], 4, colors + side * 4);
        else
            std::fill_n(colors + side * 4, 4, 0.0f);
    return bits;
}

// a normal blur mask filter at the sigma to a tenth, which keeps a sweeping
// shadow radius to a few filters
sk_sp<SkMaskFilter> shadowBlur(double sigma) {
    static std::map<double, sk_sp<SkMaskFilter>> filters;
    const double key = std::round(sigma * 10) / 10;
    sk_sp<SkMaskFilter>& filter = filters[key];
    if (!filter) filter = SkMaskFilter::MakeBlur(kNormal_SkBlurStyle, static_cast<float>(key), true);
    return filter;
}



// build a w by h box's shadows from its shadow and border style records (-1
// for their scratch records) and the corner radii writePaintBox wrote, in
// drawNodeImpl's draw order: css box shadows over the legacy shadow, which
// kShadowsLegacy casts, the elevation shadow, then the inset box shadows;
// with kShadowsContent a content shadow's layer filter takes the outer ones'
// place. the first `links` in the silhouette buffer become its silhouette.
// returns how many, setting them when there are any
extern "C" int peach_scene_build_shadows(int slot, int shadowSlot,
                                                              int borderSlot, int flags, double w,
                                                              double h, int links) {
    namespace store = peach_style_store;
    if (slot < 0) return 0;
    const bool dark = (flags & kShadowsDark) != 0;
    const double elevation = paintsAndroid ? store::shadowReach(shadowSlot).elevation : 0;
    const size_t boxCount = store::boxShadowCount(shadowSlot);
    const bool legacy = (flags & kShadowsLegacy) != 0;
    if (!boxCount && !legacy && elevation <= 0) return 0;
    const double* r = doubles(slot) + kRadii;
    const double shadowShape = store::borderSquircleShape(borderSlot, 3, r, w, h, dark);
    const double boxShadowShape = store::borderSquircleShape(borderSlot, 4, r, w, h, dark);
    const int squircleMode = store::borderSquircle(borderSlot) ? 1 : 0;
    const int layerMode = squircleMode ? 1
                          : store::borderCurveContinuous(borderSlot) &&
                                  !store::shadowCastsFromPath(borderSlot, dark)
                              ? 2
                              : 0;
    std::vector<ShadowOp> built;
    const auto push = [&](ShadowOp op) {
        op.shapeMode = op.kind == kShadowLayer || op.kind == kShadowElevation ? layerMode
                                                                              : squircleMode;
        built.push_back(std::move(op));
    };
    const auto boxShadowPass = [&](bool inset) {
        // drawBoxShadows: the first shadow in the list draws on top
        for (size_t i = boxCount; i-- > 0;) {
            const store::BoxShadow s = store::boxShadow(shadowSlot, i, dark);
            if (s.inset != inset || static_cast<double>(s.color[3]) <= 0.001) continue;
            ShadowOp op = {};
            op.kind = inset ? kShadowInset : kShadowOuter;
            std::copy_n(s.color, 4, op.color);
            if (s.blurRadius > 0) {
                op.sigma = s.blurRadius / 2;
                op.blur = shadowBlur(op.sigma);
            }
            op.antiAlias = true;
            op.hole = op.alwaysRRect = op.skipEmpty = !inset;
            op.offsetX = s.offsetX;
            op.offsetY = s.offsetY;
            op.spread = s.spread;
            if (inset)
                op.radii[0] = s.blurRadius;
            else
                for (int c = 0; c < 4; c++)
                    op.radii[c] = boxShadowShape < 0 ? std::max(0.0, r[c] + s.spread) : r[c];
            op.shape = boxShadowShape;
            push(std::move(op));
        }
    };
    const store::LegacyShadow shadow = store::legacyShadow(shadowSlot, dark);
    if (flags & kShadowsContent) {
        // the inputs of makeContentBoxShadowFilter or makeLegacyContentShadowFilter
        for (size_t i = boxCount; i-- > 0;) {
            const store::BoxShadow s = store::boxShadow(shadowSlot, i, dark);
            if (s.inset) continue;
            const double alpha = std::clamp(
                shadow.hasOpacity ? shadow.opacity : static_cast<double>(s.color[3]), 0.0, 1.0);
            if (alpha <= 0.001) continue;
            ShadowOp op = {};
            op.kind = kShadowContentBox;
            std::copy_n(shadow.hasColor ? shadow.color : s.color, 3, op.color);
            op.color[3] = static_cast<float>(alpha);
            op.offsetX = shadow.hasOffsetWidth ? shadow.offsetX : s.offsetX;
            op.offsetY = shadow.hasOffsetHeight ? shadow.offsetY : s.offsetY;
            op.sigma = s.blurRadius > 0 ? s.blurRadius / 2 : 0;
            op.shape = -1;
            if (op.sigma <= 0 && op.offsetX == 0 && op.offsetY == 0) continue;
            push(std::move(op));
        }
        if (!boxCount) {
            ShadowOp op = {};
            op.kind = kShadowContentLayer;
            std::copy_n(shadow.color, 4, op.color);
            op.color[3] = static_cast<float>(static_cast<double>(shadow.color[3]) *
                                             std::min(1.0, shadow.hasOpacity ? shadow.opacity : 0));
            op.sigma = shadow.radius;
            op.offsetX = shadow.offsetX;
            op.offsetY = shadow.offsetY;
            op.shape = -1;
            op.clipped = (flags & kShadowsClipped) != 0;
            push(std::move(op));
        }
    } else {
        boxShadowPass(false);
        if (legacy) {
            // drawShadow: core animation's layer shadow through its mask grid
            ShadowOp op = {};
            op.kind = kShadowLayer;
            std::copy_n(shadow.color, 4, op.color);
            op.color[3] = static_cast<float>(static_cast<double>(shadow.color[3]) *
                                             std::min(1.0, shadow.hasOpacity ? shadow.opacity : 0));
            op.sigma = shadow.radius;
            op.hole = op.fold = true;
            op.offsetX = shadow.offsetX;
            op.offsetY = shadow.offsetY;
            std::copy_n(r, 4, op.radii);
            op.shape = shadowShape;
            if (store::borderShadowPath(borderSlot, op.path) == 2) {
                op.pathed = true;
                op.hole = false;
                op.clipped = (flags & kShadowsOwnClip) != 0;
                const auto& outline = peach_paint::policyStyle(slot, "_coreAnimationShadowPath").get("outline");
                if (outline.kind == peach_paint::kString && !outline.text.empty()) {
                    auto path = SkParsePath::FromSVGString(outline.text.c_str());
                    if (!path) peach_fatal("invalid Core Animation shadow outline");
                    op.outline = std::make_unique<SkPath>(std::move(*path));
                    if (op.sigma > 0)
                        op.imageBlur = SkImageFilters::Blur(op.sigma, op.sigma, SkTileMode::kDecal, nullptr);
                } else if (op.sigma > 0) op.blur = shadowBlur(op.sigma);
            } else {
                // layerShadowMask: the grid and sigma halve together while the
                // sigma exceeds 8, 4 or 2, and a mask sigma of at most 0.6 does not blur
                const double limit = op.sigma > 8 ? 8 : op.sigma > 4 ? 4 : 2;
                while (op.sigma > limit) {
                    op.grid /= 2;
                    op.sigma /= 2;
                }
                if (static_cast<double>(static_cast<float>(op.sigma)) <= 0.6) op.sigma = 0;
            }
            push(std::move(op));
        }
    }
    // inside a content shadow's layer, which casts from it too
    if (elevation > 0) {
        ShadowOp op = {};
        op.kind = kShadowElevation;
        std::copy_n(shadow.color, 4, op.color);
        op.sigma = elevation;
        op.offsetX = paintDevice.width / 2;
        op.offsetY = (500 * (std::min(paintDevice.width, paintDevice.height) / 450 + 2)) / 3;
        op.spread = 800;
        std::copy_n(r, 4, op.radii);
        op.shape = shadowShape;
        push(std::move(op));
    }
    boxShadowPass(true);
    if (built.empty()) return 0;
    peach_paint::retainedChanged(slot);
    if (slot >= static_cast<int>(shadows.size())) shadows.resize(slot + 1);
    if (slot >= static_cast<int>(silhouettes.size())) silhouettes.resize(slot + 1);
    std::vector<SilhouetteLink>& silhouette = silhouettes[slot];
    silhouette.clear();
    for (int i = 0; links > 0 && links <= kSilhouetteCapacity && i < links; i++) {
        const int* in = silhouetteInput + i * 3;
        silhouette.push_back({in[0], in[1], in[2] == 1 || in[2] == 2 || in[2] == 4, in[2] == 2, in[2] >= 3});
    }
    shadows[slot] = std::move(built);
    return static_cast<int>(shadows[slot].size());
}

extern "C" void peach_scene_build_gradient(int slot, int gradientSlot,
                                                               int dark) {
    if (slot < 0) return;
    peach_paint::retainedChanged(slot);
    ensureGradientPainter(slot).set(gradientSlot, dark != 0);
}

extern "C" EMSCRIPTEN_KEEPALIVE int peach_blend_source_linear(int mode) {
    return sourceLinearBlendMode(mode);
}

bool peach_paint::setViewBlend(SkPaint& paint, unsigned mode) {
    if (mode >= std::size(viewBlendModes)) return false;
    const int effect = viewBlendEffect(mode);
    if (effect >= 0) paint.setBlender(blendEffect(effect)->makeBlender(nullptr));
    else paint.setBlendMode(viewBlendModes[mode]);
    return true;
}

// flags: childless view, potentially visible fill, gradient, clips, dark scheme.
extern "C" int peach_scene_build_blend(
        int slot, int borderSlot, int visualSlot, int shadowSlot, int effectSlot,
        int backdropSlot, int flags) {
    namespace store = peach_style_store;
    if (emptyBoxStyle(borderSlot, visualSlot)) {
        const auto& backdrop = store::backdropRecord(backdropSlot);
        if (!backdrop.legacy && !backdrop.plus && !backdrop.matrix) {
            if (slot < static_cast<int>(slotBlenders.size())) slotBlenders[slot].reset();
            if (slot < static_cast<int>(slotBackdropMatrix.size())) slotBackdropMatrix[slot] = false;
            return kPaintLayer;
        }
    }
    const int admission = ((flags & 8) ? 1 : 0) | (paintsAndroid ? 16 : 8) |
                          ((flags & 16) ? 32 : 0);
    const bool fillOnly = (flags & 3) == 3 && !(flags & 4);
    int bits = fillOnly && store::boxPaintsAtMostFill(borderSlot, visualSlot, shadowSlot,
                                                    effectSlot, backdropSlot, admission | 2)
                       ? kPaintFold : kPaintLayer;
    const auto& backdrop = store::backdropRecord(backdropSlot);
    const int mode = store::visualBlendMode(visualSlot);
    if (slot < static_cast<int>(slotBlenders.size())) slotBlenders[slot].reset();
    if (slot < static_cast<int>(slotBackdropMatrix.size())) slotBackdropMatrix[slot] = false;
    if (!backdrop.legacy && !backdrop.plus && !backdrop.matrix && mode == 0) {
        if (store::visualIsolation(visualSlot))
            bits |= kPaintBlendLayer | (static_cast<int>(SkBlendMode::kSrcOver) << kPaintBlendShift);
        return bits;
    }
    bits |= kPaintMixBlend;
    const bool backgroundOnly = (flags & 1) && !(flags & 4) &&
            store::boxPaintsAtMostFill(borderSlot, visualSlot, shadowSlot, effectSlot,
                                      backdropSlot, admission);
    const auto setBlender = [&](sk_sp<SkRuntimeEffect> effect, sk_sp<SkData> uniforms) {
        if (slot >= static_cast<int>(slotBlenders.size())) slotBlenders.resize(slot + 1);
        slotBlenders[slot] = effect->makeBlender(std::move(uniforms));
    };
    if (backdrop.legacy) {
        setBlender(legacyVibrancyEffect(backdrop.legacy == 2), nullptr);
        return bits | kPaintBlendLayer | (kPaintBlendRuntime << kPaintBlendShift);
    }
    if (backdrop.plus) {
        const auto uniforms = backdrop.plusUniforms((flags & 16) != 0);
        setBlender(blendEffect(3), SkData::MakeWithCopy(uniforms.data(), uniforms.size() * sizeof(float)));
        return bits | kPaintBlendLayer | (kPaintBlendRuntime << kPaintBlendShift);
    }
    if (backdrop.matrix) {
        if (slot >= static_cast<int>(slotBlenders.size())) slotBlenders.resize(slot + 1);
        slotBlenders[slot] = backdropColorMatrixBlender(backdrop.colorMatrix.data(),
                                                      backdrop.matrixCoverage.data());
        if (slot >= static_cast<int>(slotBackdropMatrix.size())) slotBackdropMatrix.resize(slot + 1);
        slotBackdropMatrix[slot] = true;
        const bool matrixFill = fillOnly && store::boxPaintsAtMostFill(
                borderSlot, visualSlot, shadowSlot, effectSlot, backdropSlot, admission | 4);
        if ((backgroundOnly && fillOnly) || matrixFill)
            bits |= kPaintFillBlend | (kPaintBlendMatrix << kPaintBlendShift);
        else if (!backgroundOnly)
            bits |= kPaintBlendLayer | (kPaintBlendMatrix << kPaintBlendShift);
        return bits;
    }
    if (backgroundOnly && fillOnly && sourceLinearBlendMode(mode)) {
        if (viewBlendModes[mode] == SkBlendMode::kMultiply) {
            const auto box = store::borderBox(borderSlot, (flags & 16) != 0);
            if (box.fill[0] > 1.0f || box.fill[1] > 1.0f || box.fill[2] > 1.0f) {
                const float multiplier[3] = {box.fill[0], box.fill[1], box.fill[2]};
                setBlender(blendEffect(4), SkData::MakeWithCopy(multiplier, sizeof(multiplier)));
                return bits | kPaintFillBlend | (kPaintBlendRuntime << kPaintBlendShift);
            }
        }
        return bits | kPaintFillBlend | (static_cast<int>(viewBlendModes[mode]) << kPaintBlendShift);
    }
    if (backgroundOnly && !fillOnly) return bits;
    if (const int effect = viewBlendEffect(mode); effect >= 0) {
        setBlender(blendEffect(effect), nullptr);
        return bits | kPaintBlendLayer | (kPaintBlendRuntime << kPaintBlendShift);
    }
    return bits | kPaintBlendLayer | (static_cast<int>(viewBlendModes[mode]) << kPaintBlendShift);
}

