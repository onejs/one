#include "walk_internal.h"
#include "../core/style/style_entries.h"

using namespace peach_walk;
using namespace peach_scene;

namespace peach_walk {

sk_sp<SkImage> blurMaterialImage(SkSurface* parent, sk_sp<SkImage> image, float sigmaX, float sigmaY,
                                 SkTileMode tile) {
    if (!image) return nullptr;
    const int kx = static_cast<int>(std::round(sigmaX * 20));
    const int ky = static_cast<int>(std::round(sigmaY * 20));
    if (kx <= 0 && ky <= 0) return image;
#if defined(SK_GRAPHITE)
    // small isotropic sigmas fit inside smallGaussian's [-6,6] 2D kernel in one pass
    // instead of Graphite's two-pass separable blur.
    if (sigmaX <= 2.0f && sigmaY <= 2.0f && std::fabs(sigmaX - sigmaY) <= 0.15f) {
        const float s = std::max(0.01f, 0.5f * (sigmaX + sigmaY));
        SkRuntimeEffect::ChildPtr child[] = {image->makeShader(
                tile, tile, SkSamplingOptions(SkFilterMode::kNearest, SkMipmapMode::kNone))};
        sk_sp<SkShader> shader = peach_glass::smallGaussian()->makeShader(
                SkData::MakeWithCopy(&s, sizeof(s)), child);
        if (shader)
            return peach_uikit_glass::drawInto(parent, image->width(), image->height(),
                                               std::move(shader));
    }
#endif
    auto filter = glassBlurSurfaces.blurFilter(std::max(0.01f, static_cast<float>(kx) / 20.0f),
                                               std::max(0.01f, static_cast<float>(ky) / 20.0f), tile);
    if (!filter) return nullptr;
    const SkIRect bounds = SkIRect::MakeWH(image->width(), image->height());
    SkIRect out;
    SkIPoint offset;
    sk_sp<SkImage> blurred;
#if defined(SK_GRAPHITE)
    if (auto* recorder = parent->recorder())
        blurred = SkImages::MakeWithFilter(recorder, image, filter.get(), bounds, bounds, &out,
                                           &offset);
    else
#endif
        blurred = SkImages::MakeWithFilter(image, filter.get(), bounds, bounds, &out, &offset);
    if (!blurred) return nullptr;
    if (out == SkIRect::MakeWH(blurred->width(), blurred->height())) return blurred;
    return blurred->makeSubset(parent->baseRecorder(), out, {});
}

// the box under the canvas matrix as a backdrop sample within the canvas's
// surface, the whole surface where it does not project
void sampleBackdrop(SkCanvas* canvas, int damageId, double dpr, const SkMatrix& total, double x,
                    double y, double w, double h) {
    if (!damageId || !(w > 0) || !(h > 0)) return;
    double device[9];
    for (int i = 0; i < 9; i++) device[i] = total.get(i);
    auto& damage = damages.at(damageId);
    Rect projected;
    if (!projectedBounds(device, x, y, w, h, projected)) {
        damage.addBackdropSample(peach_damage::fullRect());
        return;
    }
    if (!dpr) dpr = 1;
    const SkISize size = canvas->getBaseLayerSize();
    damage.addBackdropSample(peach_damage::clamp(
            peach_damage::box(projected.x / dpr, projected.y / dpr,
                              (projected.x + projected.w) / dpr, (projected.y + projected.h) / dpr),
            size.width() / dpr, size.height() / dpr));
}

// a backdrop blur's filter: the sigma quantized to eighths of a point below
// four points and whole points above, and a large sigma blurred at a quarter
// of the density, an eighth in motion, as core animation's backdrop layer
// blurs at reduced scale
sk_sp<SkImageFilter> backdropBlurFilter(double sigma, bool motion, bool quarterResolution) {
    if (!(sigma > 0)) return nullptr;
    const double sigmaKey = sigma < 4 ? jsRound(sigma * 8) : jsRound(sigma) * 8;
    const double quantized = jsMax(0.01, sigmaKey / 8);
    const bool downsample = quarterResolution || quantized >= (motion ? 3 : 6);
    const uint32_t factor = downsample ? (motion && !quarterResolution ? 8 : 4) : 1;
    const float reduced = static_cast<float>(quantized / factor);
    return glassBlurSurfaces.blurFilter(reduced, reduced, SkTileMode::kClamp, factor);
}

// the backdrop blurred under the box's clip, from a layer that starts from
// the backdrop unless a masked view's content layer already holds it. a
// sample inset clamps a snapshot of the interior past the corners it insets
// from across the whole box instead
void paintBackdropBlur(SkCanvas* canvas, int damageId, double dpr, bool seeded,
                       const SkRect& box, float radius, double insetX, double sigma, bool motion,
                       bool quarterResolution) {
    if (!(sigma > 0) || canvas->quickReject(box)) return;
    sk_sp<SkImageFilter> blur = backdropBlurFilter(sigma, motion, quarterResolution);
    if (!blur) return;
    SkSurface* surface = canvas->getSurface();
    const double x = box.left(), y = box.top();
    const double w = static_cast<double>(box.right()) - x;
    const double h = static_cast<double>(box.bottom()) - y;
    const double outset = jsMax(1, std::ceil(sigma * 3));
    const SkRect reach = SkRect::MakeLTRB(
            static_cast<float>(x - outset), static_cast<float>(y - outset),
            static_cast<float>(x + w + outset), static_cast<float>(y + h + outset));
    const auto clip = [&] {
        if (radius) canvas->clipRRect(SkRRect::MakeRectXY(box, radius, radius), true);
        else canvas->clipRect(box, true);
    };
    if (surface && insetX > 0 && w > insetX * 2) {
        const SkMatrix total = canvas->getTotalMatrix();
        const double sx = total.getScaleX(), sy = total.getScaleY();
        const double tx = total.getTranslateX(), ty = total.getTranslateY();
        const double left = jsMax(0, jsRound((x + insetX) * sx + tx));
        const double top = jsMax(0, jsRound(y * sy + ty));
        const double right = jsMin(surface->width(), jsRound((x + w - insetX) * sx + tx));
        const double bottom = jsMin(surface->height(), jsRound((y + h + outset) * sy + ty));
        if (right > left && bottom > top) {
            if (damageId) {
                const double density = dpr ? dpr : 1;
                damages.at(damageId).addBackdropSample(peach_damage::box(
                        left / density, top / density, right / density, bottom / density));
            }
            const int cropW = static_cast<int>(right - left);
            const int cropH = static_cast<int>(bottom - top);
            const SkIRect crop = SkIRect::MakeXYWH(static_cast<int>(left), static_cast<int>(top),
                                                   cropW, cropH);
            sk_sp<SkImage> snapshot;
#if defined(__EMSCRIPTEN__) && defined(SK_GRAPHITE)
            if (peach_graphite_reuses_glass_captures(surface->recorder()) &&
                peach_backdrop::persistentDevice(canvas, SkCanvasPriv::TopDevice(canvas)))
                snapshot = peach_backdrop::snapshot(canvas, crop);
#endif
            if (!snapshot) snapshot = peach_surface_snapshot::snapshot(surface, crop);
            if (snapshot) {
                const SkMatrix local = SkMatrix::MakeAll(
                        static_cast<float>(1 / sx), 0, static_cast<float>(x + insetX), 0,
                        static_cast<float>(1 / sy), static_cast<float>(y), 0, 0, 1);
                SkPaint paint;
                paint.setShader(SkImageShader::MakeSubset(
                        snapshot, SkRect::MakeIWH(cropW, cropH), SkTileMode::kClamp,
                        SkTileMode::kClamp,
                        SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kNone), &local));
                paint.setImageFilter(std::move(blur));
                canvas->save();
                clip();
                canvas->drawRect(reach, paint);
                canvas->restore();
                return;
            }
        }
    }
    SkPaint layer;
    layer.setBlendMode(SkBlendMode::kSrc);
    canvas->save();
    clip();
    sampleBackdrop(canvas, damageId, dpr, canvas->getTotalMatrix(), x - outset, y - outset,
                   w + 2 * outset, h + 2 * outset);
    SkCanvas::SaveLayerFlags flags = seeded ? 0 : SkCanvas::kInitWithPrevious_SaveLayerFlag;
#if defined(SK_GRAPHITE)
    flags |= peach_uikit_glass::backdropF16Flag(canvas);
#endif
    canvas->saveLayer(SkCanvas::SaveLayerRec(&reach, &layer, blur.get(), flags));
    canvas->restore();
    canvas->restore();
}

bool canFuseBlendedBackdropBlur(const Walk& walk, int slot) {
#if !defined(SK_GRAPHITE)
    (void)walk;
    (void)slot;
    return false;
#else
    if (!walk.canvas || walk.swiftUIOpacity < 1 ||
        (walk.flags & (kWalkBackdropMask | kWalkRecording | kWalkBackdropSeeded | kWalkNoBackdrop |
                       kWalkPrewarm)) ||
        glassPrograms.capturing())
        return false;
    const int32_t* i = ints(slot);
    if (i[kPaintKind] != kKindBox || i[kFirstChild] >= 0 || peach_text_input::isField(slot))
        return false;
#ifndef PEACH_GUEST
    if (peach_tenant_blur::read(slot)) return false;
#endif
    const int bits = i[kPaintBits];
    const int required = kPaintMaterial | kPaintFill | kPaintFillBlend;
    const int forbidden = kPaintGradient | kPaintBorder | kPaintShadow | kPaintOutline |
                          kPaintGlass | kPaintBlendLayer | kPaintClip;
    if ((bits & (required | forbidden)) != required) return false;
    if (slot >= static_cast<int>(slotBackdropMatrix.size()) || !slotBackdropMatrix[slot] ||
        !slotBlender(slot))
        return false;
    if (floats(slot)[kFill + 3] < 0.9999f) return false;
    if (slot < static_cast<int>(inlineFragments.size()) && !inlineFragments[slot].empty())
        return false;
    const MaterialRecord* mat = materialRecord(slot);
    if (!mat || mat->cssBackdrop || mat->captureOnly || mat->unevenCorners || !(mat->flags & kMaterialBlur) ||
        (mat->flags & (kMaterialCapture | kMaterialVariable)) || mat->insetX > 0 ||
        !(mat->lightSigma > 0))
        return false;
    SkCanvas* canvas = walk.canvas;
    SkSurface* surface = canvas->getSurface();
    if (!surface || !peach_backdrop::persistentDevice(canvas, SkCanvasPriv::TopDevice(canvas)))
        return false;
    const SkMatrix total = canvas->getTotalMatrix();
    if (!total.isScaleTranslate()) return false;
    const double sx = total.getScaleX(), sy = total.getScaleY();
    if (!(sx > 0) || !(sy > 0)) return false;
    const bool motion = (walk.flags & kWalkAppMotion) != 0;
    const bool quarterResolution = peach_style_store::backdropRecord(slot).quarterResolution;
    const double sigma = mat->lightSigma;
    const double sigmaKey = sigma < 4 ? jsRound(sigma * 8) : jsRound(sigma) * 8;
    const double quantized = jsMax(0.01, sigmaKey / 8);
    const double factor = (quarterResolution || quantized >= (motion ? 3 : 6))
                                  ? (motion && !quarterResolution ? 8.0 : 4.0)
                                  : 1.0;
    const float bx = static_cast<float>(quantized * sx / factor);
    const float by = static_cast<float>(quantized * sy / factor);
    return bx <= 2.0f && by <= 2.0f && std::fabs(bx - by) <= 0.15f;
#endif
}

bool paintBlendedBackdropBlur(Walk& walk, int slot, double x, double y, double w, double h,
                              const double* radii, double shape, bool antialias, bool caRounded) {
#if !defined(SK_GRAPHITE)
    (void)walk;
    (void)slot;
    (void)x;
    (void)y;
    (void)w;
    (void)h;
    (void)radii;
    (void)shape;
    (void)antialias;
    (void)caRounded;
    return false;
#else
    if (!canFuseBlendedBackdropBlur(walk, slot)) return false;
    SkCanvas* canvas = walk.canvas;
    const SkRect box = SkRect::MakeLTRB(static_cast<float>(x), static_cast<float>(y),
                                        static_cast<float>(x + w), static_cast<float>(y + h));
    if (canvas->quickReject(box)) return true;
    SkSurface* surface = canvas->getSurface();
    MaterialRecord& m = *materialRecord(slot);
    if (m.laneRadius) {
        const double radius = doubles(slot)[kRadii];
        m.radius = std::isfinite(radius) ? radius : 0;
    }
    const SkMatrix total = canvas->getTotalMatrix();
    const double sx = total.getScaleX(), sy = total.getScaleY();
    const double tx = total.getTranslateX(), ty = total.getTranslateY();
    const bool motion = (walk.flags & kWalkAppMotion) != 0;
    const bool quarterResolution = peach_style_store::backdropRecord(slot).quarterResolution;
    const double sigma = m.lightSigma;
    const double sigmaKey = sigma < 4 ? jsRound(sigma * 8) : jsRound(sigma) * 8;
    const double quantized = jsMax(0.01, sigmaKey / 8);
    const double outset = jsMax(1, std::ceil(sigma * 3));
    const double left = jsMax(0, std::floor((x - outset) * sx + tx));
    const double top = jsMax(0, std::floor((y - outset) * sy + ty));
    const double right = jsMin(surface->width(), std::ceil((x + w + outset) * sx + tx));
    const double bottom = jsMin(surface->height(), std::ceil((y + h + outset) * sy + ty));
    if (!(right > left) || !(bottom > top)) return true;
    const int cropW = static_cast<int>(right - left);
    const int cropH = static_cast<int>(bottom - top);
    const double factor = (quarterResolution || quantized >= (motion ? 3 : 6))
                                  ? (motion && !quarterResolution ? 8.0 : 4.0)
                                  : 1.0;
    const int blurW = std::max(1, static_cast<int>(std::round(cropW / factor)));
    const int blurH = std::max(1, static_cast<int>(std::round(cropH / factor)));
    const double effX = static_cast<double>(blurW) / static_cast<double>(cropW);
    const double effY = static_cast<double>(blurH) / static_cast<double>(cropH);
    const float bx = static_cast<float>(quantized * sx * effX);
    const float by = static_cast<float>(quantized * sy * effY);
    if (bx > 2.0f || by > 2.0f || std::fabs(bx - by) > 0.15f) return false;

    const SkIRect crop = SkIRect::MakeXYWH(static_cast<int>(left), static_cast<int>(top), cropW,
                                           cropH);
    sk_sp<SkImage> snapshot;
#if defined(__EMSCRIPTEN__)
    if (peach_graphite_reuses_glass_captures(surface->recorder()))
        snapshot = peach_backdrop::snapshot(canvas, crop);
#endif
    if (!snapshot) snapshot = peach_surface_snapshot::snapshot(surface, crop);
    if (!snapshot) return false;

    const float s = std::max(0.01f, 0.5f * (bx + by));
    const SkMatrix toBlur =
            SkMatrix::Scale(static_cast<float>(effX), static_cast<float>(effY));
    const SkSamplingOptions linear(SkFilterMode::kLinear, SkMipmapMode::kNone);
    SkRuntimeEffect::ChildPtr child[] = {SkImageShader::MakeSubset(
            snapshot, SkRect::MakeIWH(cropW, cropH), SkTileMode::kClamp, SkTileMode::kClamp,
            linear, &toBlur)};
    sk_sp<SkShader> blurShader = peach_glass::smallGaussian()->makeShader(
            SkData::MakeWithCopy(&s, sizeof(s)), child);
    sk_sp<SkImage> blurred = blurShader
                                     ? peach_uikit_glass::drawInto(surface, blurW, blurH,
                                                                   std::move(blurShader))
                                     : nullptr;
    if (!blurred) return false;

    walk.unrecorded++;
    // preserve backdrop signature tracking so damage clips track motion/opacity cleanly
    if (!(walk.flags & kWalkPortal)) {
        float matrix[9];
        total.get9(matrix);
        const double opacity = doubles(slot)[kOpacity];
        bool changed = opacity != m.signedOpacity &&
                       !(std::isnan(opacity) && std::isnan(m.signedOpacity));
        for (int idx = 0; idx < 9; idx++) {
            changed |= matrix[idx] != m.signedMatrix[idx] &&
                       !(std::isnan(matrix[idx]) && std::isnan(m.signedMatrix[idx]));
        }
        double devM[9];
        for (int idx = 0; idx < 9; idx++) devM[idx] = matrix[idx];
        const double pad = (m.flags & kMaterialWithinBounds)
                                   ? 0.0
                                   : std::ceil(std::max(m.lightSigma, m.darkSigma) * 3);
        Rect projected;
        peach_damage::Rect currentBounds;
        const double dpr = walk.dpr ? walk.dpr : 1.0;
        if (projectedBounds(devM, x - pad, y - pad, w + 2 * pad, h + 2 * pad, projected)) {
            currentBounds = peach_damage::box(
                    projected.x / dpr, projected.y / dpr,
                    (projected.x + projected.w) / dpr, (projected.y + projected.h) / dpr);
        } else {
            currentBounds = peach_damage::fullRect();
        }
        if (walk.damage && walk.damageId && m.signedOnce && changed) {
            if (!m.signedBounds.has || !peach_damage::isFinite(m.signedBounds) ||
                !currentBounds.has || !peach_damage::isFinite(currentBounds)) {
                glasses.moved(peach_damage::fullRect());
            } else {
                peach_damage::Rect combined = m.signedBounds;
                peach_damage::unite(combined, currentBounds);
                glasses.moved(combined);
            }
        }
        m.signedOnce = true;
        std::copy(matrix, matrix + 9, m.signedMatrix);
        m.signedOpacity = opacity;
        m.signedBounds = currentBounds;
    }
    if (motion) noteMotion(canvas, walk.damageId, walk.dpr, x, y, w, h);
    sampleBackdrop(canvas, walk.damageId, walk.dpr, total, x - outset, y - outset,
                   w + 2 * outset, h + 2 * outset);

    // when fading (pathAlpha < 1), combine the blurred backdrop and matrix blender
    // once in a tiny blurW x blurH BGRA8 scratch surface before blending onto the
    // root at pathAlpha so opacity matches a seeded opacity layer exactly. at full
    // opacity, drawing blurred then applying slotBlender on root is already exact.
    sk_sp<SkImage> toDraw = blurred;
    bool alreadyBlended = false;
    if (walk.pathAlpha < 0.9999f) {
        sk_sp<SkSurface> scratch = surface->makeSurface(
                SkImageInfo::Make(blurW, blurH, surface->imageInfo().colorType(),
                                  kPremul_SkAlphaType, SkColorSpace::MakeSRGB()));
        if (!scratch) return false;
        SkCanvas* sc = scratch->getCanvas();
        SkPaint copy;
        copy.setBlendMode(SkBlendMode::kSrc);
        sc->drawImage(blurred, 0, 0, SkSamplingOptions(), &copy);
        SkPaint blendPaint;
        blendPaint.setColor(SK_ColorWHITE);
        blendPaint.setBlender(sk_ref_sp(slotBlender(slot)));
        sc->drawRect(SkRect::MakeIWH(blurW, blurH), blendPaint);
        toDraw = peach_surface_snapshot::take(std::move(scratch));
        if (!toDraw) return false;
        alreadyBlended = true;
    }

    const SkRect dstRect = SkRect::MakeLTRB(
            static_cast<float>((left - tx) / sx), static_cast<float>((top - ty) / sy),
            static_cast<float>((right - tx) / sx), static_cast<float>((bottom - ty) / sy));
    SkPaint imgPaint;
    imgPaint.setAlphaf(walk.pathAlpha);
    imgPaint.setAntiAlias(antialias);
    canvas->save();
    if (shape >= 0) {
        peach_box_clip(canvas, x, y, w, h, radii[0], radii[1], radii[2], radii[3], shape);
    } else if (radii[0] > 0 || radii[1] > 0 || radii[2] > 0 || radii[3] > 0) {
        const SkVector corners[4] = {
                {static_cast<float>(radii[0]), static_cast<float>(radii[0])},
                {static_cast<float>(radii[1]), static_cast<float>(radii[1])},
                {static_cast<float>(radii[2]), static_cast<float>(radii[2])},
                {static_cast<float>(radii[3]), static_cast<float>(radii[3])},
        };
        SkRRect rr;
        rr.setRectRadii(box, corners);
        canvas->clipRRect(rr, true);
    } else {
        canvas->clipRect(box, true);
    }
    canvas->drawImageRect(toDraw, SkRect::MakeIWH(blurW, blurH), dstRect, linear, &imgPaint,
                          SkCanvas::kFast_SrcRectConstraint);
    canvas->restore();
    if (!alreadyBlended) {
        paintFill(walk, 1, 1, 1, 1, x, y, w, h, radii[0], radii[1], radii[2], radii[3], shape,
                  antialias ? 1 : 0, -1, nullptr, slotBlender(slot), caRounded ? 1 : 0, nullptr);
    }
    return true;
#endif
}

void addSurfaceSample(int damageId, double dpr, double left, double top, double right,
                      double bottom) {
    if (!damageId) return;
    if (!dpr) dpr = 1;
    damages.at(damageId).addBackdropSample(
            peach_damage::box(left / dpr, top / dpr, right / dpr, bottom / dpr));
}

// a target beside `parent` in its colour type
sk_sp<SkSurface> siblingSurface(SkSurface* parent, int width, int height) {
    return parent->makeSurface(SkImageInfo::Make(width, height, parent->imageInfo().colorType(),
                                                 kPremul_SkAlphaType, SkColorSpace::MakeSRGB()));
}

struct BackdropStreak {
    int misses = 0, skip = 0;
    std::string lastSnapshot;
};
std::unordered_map<std::string, BackdropStreak> backdropStreaks;

bool backdropStreakSkip(double surfaceId, const std::string& cacheKey, const std::string& snapshot,
                        bool appMotion, std::string& streakKey, bool& snapshotMiss) {
    snapshotMiss = false;
    uint64_t surfaceBits;
    std::memcpy(&surfaceBits, &surfaceId, sizeof surfaceBits);
    streakKey.clear();
    streakKey.reserve(22 + cacheKey.size());
    peach_glass::appendU64(streakKey, surfaceBits);
    streakKey.push_back(':');
    streakKey.append(cacheKey);
    auto found = backdropStreaks.find(streakKey);
    if (!appMotion) {
        if (found != backdropStreaks.end()) backdropStreaks.erase(found);
        return false;
    }
    if (found != backdropStreaks.end() && found->second.skip > 0) {
        if (found->second.lastSnapshot == snapshot) {
            backdropStreaks.erase(found);
            return false;
        }
        found->second.lastSnapshot = snapshot;
        found->second.skip--;
        return true;
    }
    if (found != backdropStreaks.end() && !found->second.lastSnapshot.empty()) {
        if (found->second.lastSnapshot == snapshot) {
            backdropStreaks.erase(found);
            return false;
        }
        snapshotMiss = true;
        BackdropStreak& run = found->second;
        run.misses = std::min(run.misses + 1, 4);
        run.lastSnapshot = snapshot;
        if (run.misses >= 2) {
            run.skip = 1 << (run.misses - 2);
            return true;
        }
        return false;
    }
    if (glassBackdropCache.snapshotMismatch(surfaceId, cacheKey, snapshot)) {
        snapshotMiss = true;
        if (backdropStreaks.size() > 256) backdropStreaks.clear();
        BackdropStreak& run = backdropStreaks[streakKey];
        run.misses = std::min(run.misses + 1, 4);
        run.lastSnapshot = snapshot;
        if (run.misses >= 2) {
            run.skip = 1 << (run.misses - 2);
            return true;
        }
    }
    return false;
}

bool backdropStreakRecord(const std::string& streakKey, const std::string& snapshot,
                          bool appMotion, bool hit, bool refused, bool snapshotMiss) {
    if (hit) {
        backdropStreaks.erase(streakKey);
        return false;
    }
    if (appMotion && refused && !snapshotMiss) {
        if (backdropStreaks.size() > 256) backdropStreaks.clear();
        BackdropStreak& run = backdropStreaks[streakKey];
        run.misses = std::min(run.misses + 1, 4);
        run.lastSnapshot = snapshot;
        if (run.misses >= 2) {
            run.skip = 1 << (run.misses - 2);
            return true;
        }
    }
    return false;
}

// records the surface under device bounds as `group`'s recording, replacing
// its last; bounds off the surface leave the group without one. returns the
// cached image uniqueID when reused without snapshotting, else 0.
uint32_t captureBackdropGroup(SkSurface* surface, int damageId, double dpr, const std::string& group,
                              double x0, double y0, double x1, double y1,
                              const Walk* walk, int slot, bool includeOwn) {
    const double left = jsMax(0, std::floor(x0));
    const double top = jsMax(0, std::floor(y0));
    const double right = jsMin(surface->width(), std::ceil(x1));
    const double bottom = jsMin(surface->height(), std::ceil(y1));
    auto& captures = backdropGroups[surface];
    if (captures.erase(group) > 0) ++backdropGroupVersion;
    if (!(right > left) || !(bottom > top)) return 0;
    addSurfaceSample(damageId, dpr, left, top, right, bottom);
    const int l = static_cast<int>(left), t = static_cast<int>(top);
    const int w = static_cast<int>(right - left), h = static_cast<int>(bottom - top);
    sk_sp<SkImage> image;
    std::string cacheKey, snapshot, streakKey;
    std::vector<double> inputs;
    bool proven = false;
    bool skipStore = false;
    bool reused = false;
    const double surfaceId = glassPrograms.surfaceId();
    const bool isPortal = walk && (walk->flags & kWalkPortal) != 0;
    const bool appMotion = walk && (walk->flags & kWalkAppMotion) != 0;
    if (walk && slot >= 0 && !walk->retaining && !(walk->flags & kWalkRecording) &&
        surface == glassPrograms.surface() && !glassPrograms.capturing() &&
        peach_backdrop::persistentDevice(walk->canvas, SkCanvasPriv::TopDevice(walk->canvas))) {
        cacheKey.reserve(16 + group.size());
        cacheKey.append("bggrp:");
        peach_glass::appendInt(cacheKey, slot);
        cacheKey.push_back(':');
        cacheKey.append(group);
        snapshot.reserve(40);
        peach_glass::appendInt(snapshot, ints(slot)[kTag]);
        snapshot.push_back(':');
        peach_glass::appendInt(snapshot, l); snapshot.push_back(',');
        peach_glass::appendInt(snapshot, t); snapshot.push_back(',');
        peach_glass::appendInt(snapshot, w); snapshot.push_back(',');
        peach_glass::appendInt(snapshot, h);
        bool snapshotMiss = false;
        if (!backdropStreakSkip(surfaceId, cacheKey, snapshot, appMotion, streakKey,
                                snapshotMiss)) {
            const peach_damage::Damage sourceCrop{left / dpr, top / dpr, right / dpr, bottom / dpr,
                                                  false, false};
            bool clean = glassBackdropCache.clean(surfaceId, cacheKey, snapshot, false);
            proven = peach_backdrop::captureDependencies(slot, sourceCrop, inputs, !clean, true,
                                                         includeOwn);
            if (proven && clean &&
                !glassBackdropCache.clean(surfaceId, cacheKey, snapshot, false, &inputs)) {
                clean = false;
                proven = peach_backdrop::captureDependencies(slot, sourceCrop, inputs, true, true,
                                                             includeOwn);
            }
            if (proven)
                image = glassBackdropCache.get(surfaceId, cacheKey, snapshot, false,
                                               clean ? nullptr : &inputs, !clean);
            reused = image != nullptr;
            skipStore = backdropStreakRecord(streakKey, snapshot, appMotion, reused,
                                             proven && glassBackdropCache.refused(), snapshotMiss);
        }
    }
    if (!image) {
        const auto pixels = SkIRect::MakeXYWH(l, t, w, h);
#if defined(__EMSCRIPTEN__) && defined(SK_GRAPHITE)
        if (peach_graphite_reuses_glass_captures(surface->recorder())) {
            SkCanvas* target = surface->getCanvas();
            if (peach_backdrop::persistentDevice(target, SkCanvasPriv::TopDevice(target)))
                image = peach_backdrop::snapshot(target, pixels);
        }
#endif
        if (!image) image = peach_surface_snapshot::snapshot(surface, pixels);
        if (!image) peach_fatal("backdrop group capture failed");
        if (proven && !skipStore)
            glassBackdropCache.store(surfaceId, cacheKey, snapshot,
                                     peach::pointerLane(image.get()), 1, l, t, w, h, isPortal,
                                     false, &inputs);
    }
    const uint32_t reusedId = reused ? image->uniqueID() : 0;
    captures[group] = {std::move(image), left, top, right, bottom};
    ++backdropGroupVersion;
    return reusedId;
}

// the group's recording for the member at `slot`, which samples exactly the
// recorded region; null when no capturer recorded one on `surface`
const BackdropGroupCapture* backdropGroupSample(SkSurface* surface, int damageId, double dpr,
                                                int slot, const std::string& group) {
    auto& captures = backdropGroups[surface];
    if (!peach_core_scene::sceneReplayed(slot)) {
        auto& inputs = backdropGroupInputs[slot];
        inputs[0] = (static_cast<int>(inputs[0]) & 2) |
            (peach_backdrop_group_sample(slot, inputs.data() + 1) ? 1 : 0);
    }
    const auto inputs = backdropGroupInputs.find(slot);
    if (inputs != backdropGroupInputs.end() && (static_cast<int>(inputs->second[0]) & 1)) {
        const double* synth = inputs->second.data() + 1;
        // both backdrop bands travel in points. the viewer can paint at a different scale from the host.
        const double left = jsMax(0, std::floor(synth[0] * dpr));
        const double top = jsMax(0, std::floor(synth[1] * dpr));
        const double right = jsMin(surface->width(), std::ceil(synth[2] * dpr));
        const double bottom = jsMin(surface->height(), std::ceil(synth[3] * dpr));
        const double w = right - left, h = bottom - top;
        if (!(w > 0) || !(h > 0)) return nullptr;
        addSurfaceSample(damageId, dpr, left, top, right, bottom);
        auto found = captures.find(group);
        if (found != captures.end() && found->second.synthesized &&
            std::equal(synth + 4, synth + 8, found->second.color) &&
            found->second.right - found->second.left == w &&
            found->second.bottom - found->second.top == h) {
            auto& capture = found->second;
            if (capture.left != left || capture.top != top || capture.right != right ||
                capture.bottom != bottom) {
                capture.left = left;
                capture.top = top;
                capture.right = right;
                capture.bottom = bottom;
                ++backdropGroupVersion;
            }
            return &capture;
        }
        sk_sp<SkSurface> scratch =
                siblingSurface(surface, static_cast<int>(w), static_cast<int>(h));
        if (!scratch) peach_fatal("backdrop group scratch unavailable");
        scratch->getCanvas()->clear(SkColor4f{static_cast<float>(synth[4]),
                                              static_cast<float>(synth[5]),
                                              static_cast<float>(synth[6]),
                                              static_cast<float>(synth[7])});
        sk_sp<SkImage> image = peach_surface_snapshot::take(std::move(scratch));
        if (!image) peach_fatal("backdrop group synthesized capture failed");
        BackdropGroupCapture capture{std::move(image), left, top, right, bottom, true};
        std::copy(synth + 4, synth + 8, capture.color);
        ++backdropGroupVersion;
        return &captures.insert_or_assign(group, std::move(capture)).first->second;
    }
    const auto found = captures.find(group);
    return found == captures.end() ? nullptr : &found->second;
}

// the rounded overflow clip a box fills: the first clipping ancestor with corners, when the
// box spans its width and reaches its top or bottom edge. the clip's box is relative to the
// box, in points; its radii and corner curve come from the border store, as the walk clips
struct FilledClip {
    double radii[4];
    double shape;
    double x, y, w, h;
    bool top, bottom;
};
bool filledRoundedClip(int slot, FilledClip& clip) {
    const double* d = doubles(slot);
    const double width = d[kWidth], height = d[kHeight];
    double left = d[kX], top = d[kY];
    for (int ancestor = ints(slot)[kParent]; ancestor >= 0; ancestor = ints(ancestor)[kParent]) {
        const double* box = doubles(ancestor);
        if (peach_paint::paintClips(ancestor)) {
            peach_border_read(ancestor, 0);
            const double* out = peach_style_store::outputBuffer();
            if (out[peach_style_store::kOutHasNonZeroRadius] != 0) {
                if (left > 0.5 || left + width < box[kWidth] - 0.5) return false;
                clip.top = top <= 0.5;
                clip.bottom = top + height >= box[kHeight] - 0.5;
                if (!clip.top && !clip.bottom) return false;
                for (int corner = 0; corner < 4; ++corner)
                    clip.radii[corner] = out[peach_style_store::kOutRadiusTL + corner];
                clip.shape = peach_style_store::borderSquircleShape(ancestor, 2, clip.radii,
                                                                    box[kWidth], box[kHeight], false);
                clip.x = -left;
                clip.y = -top;
                clip.w = box[kWidth];
                clip.h = box[kHeight];
                return true;
            }
        }
        left += box[kX];
        top += box[kY];
    }
    return false;
}

// each corner's square of a clip whose box starts at x, y
std::array<SkRect, 4> clipCornerZones(const FilledClip& clip, double x, double y, double scale) {
    const double w = clip.w * scale, h = clip.h * scale;
    std::array<SkRect, 4> zones;
    for (int corner = 0; corner < 4; ++corner) {
        const double reach = jsMin(clip.radii[corner] * scale * (clip.shape >= 0 ? 1.52866495 : 1),
                                   jsMin(w, h) / 2);
        const double zx = corner == 1 || corner == 2 ? x + w - reach : x;
        const double zy = corner >= 2 ? y + h - reach : y;
        zones[corner] = reach > 0 ? SkRect::MakeXYWH(zx, zy, reach, reach) : SkRect::MakeEmpty();
    }
    return zones;
}

// a variable blur over its box: the backdrop under the box inset by the
// sample inset, or its group's recording, through the mip pyramid under the
// material's radius mask and colour matrix
uint32_t paintVariableBlur(SkCanvas* canvas, SkSurface* surface, int damageId, double dpr, int slot,
                           const MaterialRecord& m, const VariableBlurRecord& v, bool dark, double x,
                           double y, double w, double h, const Walk* walk = nullptr) {
    if (peach_glass::effectOutsideClip(canvas, x, y, w, h)) return 0;
    // the capture and the member can animate independently. a member whose
    // group has no recording on this surface captures at its own depth, as
    // core animation's first member to draw does when no capturer rendered
    // beneath it (framework oracle: render_layers, capture_backdrop)
    const auto* capture =
            m.group.empty() ? nullptr : backdropGroupSample(surface, damageId, dpr, slot, m.group);
    // a recording lives on the root surface; a member's own capture reads the opacity group it draws in
    SkDevice* source = SkCanvasPriv::TopDevice(canvas);
    // a picture recorder has no pixels of its own to read
    const bool rootDevice = capture || !canvas->getSurface() ||
                            peach_backdrop::persistentDevice(canvas, source);
    const SkMatrix localToSample = rootDevice ? canvas->getTotalMatrix() : source->localToDevice();
    const SkMatrix sampleToGlobal = rootDevice ? SkMatrix::I() : source->deviceToGlobal().asM33();
    const int sampleWidth = rootDevice ? surface->width() : source->width();
    const int sampleHeight = rootDevice ? surface->height() : source->height();
    double matrix[9];
    for (int i = 0; i < 9; i++) matrix[i] = localToSample.get(i);
    Rect bounds;
    if (!projectedBounds(matrix, x + m.insetX, y, w - 2 * m.insetX, h, bounds)) return 0;
    const double factor = v.factor;
    const double* appearance = dark ? v.dark : v.light;
    const bool fillOn = std::fabs(appearance[0]) + std::fabs(appearance[1]) + std::fabs(appearance[2]) > 0;
    const bool baseOn = appearance[2] < 1.0;
    const double divisor = !baseOn && fillOn && factor == 2 ? 2 : 1;
    // the backdrop grid stays fixed to the physical panel when a layer moves or the interface turns,
    // and the texels on the blur's edge hold what lies just outside it
    const double step = factor * divisor;
    const auto grid = [step](double anchor) {
        return [step, anchor](double edge) { return anchor + std::floor((edge - anchor) / step) * step; };
    };
    const auto gridX = grid((paintInterfaceOrientation == 4 ? surface->width() : 0) - sampleToGlobal.getTranslateX());
    const auto gridY = grid((paintInterfaceOrientation == 3 ? surface->height() : 0) - sampleToGlobal.getTranslateY());
    double left = jsMax(0, std::floor(gridX(bounds.x)));
    double top = jsMax(0, std::floor(gridY(bounds.y)));
    double right = jsMin(sampleWidth, std::ceil(gridX(bounds.x + bounds.w + step - 1e-3)));
    double bottom = jsMin(sampleHeight, std::ceil(gridY(bounds.y + bounds.h + step - 1e-3)));
    if (!(right > left) || !(bottom > top)) return 0;
    sk_sp<SkImage> snapshot;
    if (capture) {
        left = capture->left;
        top = capture->top;
        right = capture->right;
        bottom = capture->bottom;
        snapshot = capture->image;
    } else {
        const SkRect global = sampleToGlobal.mapRect(SkRect::MakeLTRB(left, top, right, bottom));
        addSurfaceSample(damageId, dpr, global.left(), global.top(), global.right(), global.bottom());
        const int l = static_cast<int>(left), t = static_cast<int>(top);
        const int cw = static_cast<int>(right - left), ch = static_cast<int>(bottom - top);
        std::string cacheKey, snapKey, streakKey;
        std::vector<double> inputs;
        bool proven = false;
        bool skipStore = false;
        const double surfaceId = glassPrograms.surfaceId();
        const bool isPortal = walk && (walk->flags & kWalkPortal) != 0;
        const bool appMotion = walk && (walk->flags & kWalkAppMotion) != 0;
        if (walk && slot >= 0 && !v.clipInset && !walk->retaining &&
            !(walk->flags & kWalkRecording) &&
            surface == glassPrograms.surface() && !glassPrograms.capturing() &&
            rootDevice) {
            cacheKey.reserve(16);
            cacheKey.append("vblur:");
            peach_glass::appendInt(cacheKey, slot);
            snapKey.reserve(40);
            peach_glass::appendInt(snapKey, ints(slot)[kTag]);
            snapKey.push_back(':');
            peach_glass::appendInt(snapKey, l); snapKey.push_back(',');
            peach_glass::appendInt(snapKey, t); snapKey.push_back(',');
            peach_glass::appendInt(snapKey, cw); snapKey.push_back(',');
            peach_glass::appendInt(snapKey, ch);
            bool snapshotMiss = false;
            if (!backdropStreakSkip(surfaceId, cacheKey, snapKey, appMotion, streakKey,
                                    snapshotMiss)) {
                const peach_damage::Damage sourceCrop{left / dpr, top / dpr, right / dpr,
                                                      bottom / dpr, false, false};
                bool clean = glassBackdropCache.clean(surfaceId, cacheKey, snapKey, false);
                proven = peach_backdrop::captureDependencies(slot, sourceCrop, inputs, !clean, true);
                if (proven && clean &&
                    !glassBackdropCache.clean(surfaceId, cacheKey, snapKey, false, &inputs)) {
                    clean = false;
                    proven = peach_backdrop::captureDependencies(slot, sourceCrop, inputs, true, true);
                }
                if (proven)
                    snapshot = glassBackdropCache.get(surfaceId, cacheKey, snapKey, false,
                                                      clean ? nullptr : &inputs, !clean);
                skipStore = backdropStreakRecord(streakKey, snapKey, appMotion, snapshot != nullptr,
                                                 proven && glassBackdropCache.refused(),
                                                 snapshotMiss);
            }
        }
        if (!snapshot) {
            const auto pixels = SkIRect::MakeXYWH(l, t, cw, ch);
#if defined(__EMSCRIPTEN__) && defined(SK_GRAPHITE)
            if (rootDevice && peach_graphite_reuses_glass_captures(surface->recorder()))
                snapshot = peach_backdrop::snapshot(canvas, pixels);
#endif
            if (!snapshot)
                snapshot = rootDevice ? peach_surface_snapshot::snapshot(surface, pixels)
                                      : peach_backdrop::snapshot(canvas, pixels);
            if (proven && !skipStore && snapshot)
                glassBackdropCache.store(surfaceId, cacheKey, snapKey,
                                         peach::pointerLane(snapshot.get()), 1, l, t, cw, ch,
                                         isPortal, false, &inputs);
        }
    }
    const int cropWidth = static_cast<int>(right - left);
    const int cropHeight = static_cast<int>(bottom - top);
    if (!snapshot) peach_fatal("variable blur backdrop capture failed");
    // the arcs leave transparent pixels, which the edge-normalized pyramid
    // drops instead of reading what lies behind the rounded clip
    FilledClip clip;
    const bool rounded = slot >= 0 && filledRoundedClip(slot, clip);
    if (rounded && v.clipInset && !capture) {
        sk_sp<SkSurface> scratch = siblingSurface(surface, cropWidth, cropHeight);
        if (!scratch) peach_fatal("variable blur clip scratch unavailable");
        const double scale = std::hypot(matrix[0], matrix[3]);
        const double x = bounds.x - left + clip.x * scale, y = bounds.y - top + clip.y * scale;
        const double w = clip.w * scale, h = clip.h * scale;
        // only each corner's zone loses what lies outside the clip's outline; past the
        // clip's straight edges the capture keeps what is behind
        SkIRect zones[4];
        std::ranges::transform(clipCornerZones(clip, x, y, scale), zones,
                               [](const SkRect& zone) { return zone.roundOut(); });
        SkCanvas* scratchCanvas = scratch->getCanvas();
        scratchCanvas->clear(SK_ColorTRANSPARENT);
        scratchCanvas->save();
        for (const SkIRect& zone : zones) scratchCanvas->clipIRect(zone, SkClipOp::kDifference);
        scratchCanvas->drawImage(snapshot, 0, 0);
        scratchCanvas->restore();
        for (const SkIRect& zone : zones) {
            if (zone.isEmpty()) continue;
            scratchCanvas->save();
            scratchCanvas->clipIRect(zone);
            peach_box_clip(scratchCanvas, x, y, w, h, clip.radii[0] * scale, clip.radii[1] * scale,
                           clip.radii[2] * scale, clip.radii[3] * scale, clip.shape);
            scratchCanvas->drawImage(snapshot, 0, 0);
            scratchCanvas->restore();
        }
        snapshot = peach_surface_snapshot::take(std::move(scratch));
        if (!snapshot) peach_fatal("variable blur clipped capture failed");
    }
    const double originX = gridX(left) - left, originY = gridY(top) - top;
    const double captureWidth =
            std::pow(2, std::ceil(std::log2(jsMax(1, (right - left - originX) / factor))));
    const double captureHeight = std::pow(
            2, std::ceil(std::log2(jsMax((bottom - top - originY) / factor, v.fillRadius * 16))));
    const double deviceScale =
            jsMin(std::hypot(matrix[0], matrix[3]), std::hypot(matrix[1], matrix[4]));
    // siblings reading the same backdrop group share one pyramid at their deepest level.
    int minDepth = 0, minMaxW = 0, minMaxH = 0;
    if (capture && !m.group.empty()) {
        if (divisor == 1.0) {
            for (const auto& [otherSlot, ov] : variableBlurs) {
                const auto* omPtr = otherSlot == slot ? nullptr : materialRecord(otherSlot);
                if (!omPtr) continue;
                const auto& om = *omPtr;
                if (om.group != m.group || ov.factor != factor) continue;
                const double* oa = dark ? ov.dark : ov.light;
                const bool oFillOn = std::fabs(oa[0]) + std::fabs(oa[1]) + std::fabs(oa[2]) > 0;
                const bool oBaseOn = oa[2] < 1.0;
                if ((!oBaseOn && oFillOn && ov.factor == 2)) continue;
                const double oRadius = (ov.radius * deviceScale * 1.2) / factor;
                const double oFillRadius = (ov.fillRadius * deviceScale * 1.8) / factor;
                const double oBound = (oBaseOn && oFillOn)
                        ? std::max(std::fabs(oRadius), std::fabs(oFillRadius))
                        : oFillOn ? std::fabs(oFillRadius) : std::fabs(oRadius);
                minDepth = std::max(minDepth, peach_glass_input::sampledDepthFor(oBound));
                minMaxW = std::max(minMaxW, static_cast<int>(std::pow(
                        2, std::ceil(std::log2(jsMax(1, (right - left - originX) / factor))))));
                minMaxH = std::max(minMaxH, static_cast<int>(std::pow(
                        2, std::ceil(std::log2(jsMax((bottom - top - originY) / factor, ov.fillRadius * 16))))));
            }
        }
    }
    double* in = variableBlur.input();
    in[0] = originX;
    in[1] = originY;
    in[2] = factor;
    in[3] = factor == 1 ? 0 : 0.5;
    in[4] = captureWidth;
    in[5] = captureHeight;
    in[6] = x;
    in[7] = y;
    in[8] = w;
    in[9] = h;
    in[10] = matrix[0] / (captureWidth * factor);
    in[11] = matrix[3] / (captureHeight * factor);
    in[12] = matrix[1] / (captureWidth * factor);
    in[13] = matrix[4] / (captureHeight * factor);
    in[14] = (matrix[2] - left - originX) / (captureWidth * factor);
    in[15] = (matrix[5] - top - originY) / (captureHeight * factor);
    in[16] = y;
    in[17] = h;
    in[18] = (v.radius * deviceScale * 1.2) / factor;
    in[19] = (v.fillRadius * deviceScale * 1.8) / factor;
    std::copy(appearance, appearance + 7, in + 20);
    std::copy(v.matrix, v.matrix + 20, in + 27);
    const auto draw = [&] {
        if (!variableBlur.draw(canvas, surface, snapshot.get(), v.mask, minDepth, minMaxW, minMaxH,
                               walk ? walk->pathAlpha : 1.0f, v.maskImage.get()))
            peach_fatal("variable blur native draw failed");
    };
    if (rounded && deviceScale > 0) {
        // the clip's edge pixels already hold their coverage, and a second layer under the
        // same clip would cover them twice, so the blur ends one pixel inside each arc
        const double clipX = x + clip.x, clipY = y + clip.y, pixel = 1 / deviceScale;
        const auto zones = clipCornerZones(clip, clipX, clipY, 1);
        const SkRect box = SkRect::MakeXYWH(x, y, w, h);
        canvas->save();
        for (const SkRect& zone : zones) canvas->clipRect(zone, SkClipOp::kDifference, false);
        draw();
        canvas->restore();
        for (const SkRect& zone : zones) {
            if (!SkRect::Intersects(zone, box)) continue;
            canvas->save();
            canvas->clipRect(zone, SkClipOp::kIntersect, false);
            peach_box_clip(canvas, clipX + pixel, clipY + pixel, clip.w - 2 * pixel,
                           clip.h - 2 * pixel, jsMax(0, clip.radii[0] - pixel),
                           jsMax(0, clip.radii[1] - pixel), jsMax(0, clip.radii[2] - pixel),
                           jsMax(0, clip.radii[3] - pixel), clip.shape);
            draw();
            canvas->restore();
        }
    } else {
        draw();
    }
    if (walk && slot >= 0 && surface == glassPrograms.surface() && !walk->retaining &&
        !(walk->flags & kWalkRecording))
        frameVariableBlurImages[slot] = snapshot->uniqueID();
    return snapshot->uniqueID();
}

void eraseBackdropStreaksForPrefix(const std::string& prefix) {
    std::erase_if(backdropStreaks, [&](const auto& entry) {
        return entry.first.starts_with(prefix);
    });
}
sk_sp<SkImageFilter> isolatedCssBackdrop(const CssBlendBackdrop* isolation,
                                       const SkRect& area, const SkMatrix& total) {
    sk_sp<SkShader> content;
    for (SkDevice* device = isolation->layer;;) {
        const SkMatrix toDevice = device->globalToDevice().asM33() * total;
        auto bounds = toDevice.mapRect(area).makeOutset(1, 1).roundOut();
        if (bounds.intersect(SkIRect::MakeSize(device->imageInfo().dimensions()))) {
            SkMatrix toLocal;
            auto sample = device->snapSpecial(bounds);
            if (!sample || !toDevice.invert(&toLocal)) return nullptr;
            toLocal.preTranslate(bounds.x(), bounds.y());
            auto ink = sample->asShader(SkTileMode::kDecal, SkSamplingOptions(SkFilterMode::kLinear), toLocal);
            if (!ink) return nullptr;
            content = content ? SkShaders::Blend(SkBlendMode::kSrcOver, std::move(ink), std::move(content))
                              : std::move(ink);
        }
        if (!isolation || isolation->layer != device) break;
        device = isolation->parent;
        isolation = isolation->enclosing;
    }
    return content ? SkImageFilters::Shader(std::move(content)) : nullptr;
}

#if defined(__APPLE__)
// each pixel the mean of the four it stands for
static sk_sp<SkImage> halved(const SkImage& image) {
    const auto half = SkSurfaces::Raster(
            image.imageInfo().makeWH((image.width() + 1) / 2, (image.height() + 1) / 2));
    if (!half) return nullptr;
    const auto scale = SkMatrix::Scale(0.5f, 0.5f);
    SkPaint paint;
    paint.setBlendMode(SkBlendMode::kSrc);
    paint.setShader(image.makeShader(SkTileMode::kClamp, SkTileMode::kClamp,
                                     SkSamplingOptions(SkFilterMode::kLinear), &scale));
    half->getCanvas()->drawPaint(paint);
    return half->makeImageSnapshot();
}
#endif

// the material over its box as drawNodeImpl draws it after the shadows: the
// backdrop signature, a group member's capture, the sample bounds, then
// paintUIMaterial at the recipe's backdrop capture scale. it reads the
// live surface, so no record holds it
void paintMaterial(Walk& walk, int slot, double x, double y, double w, double h,
                   FilterRecord* foreground) {
    auto* mPtr = materialRecord(slot);
    if (!mPtr || (!mPtr->effect && !mPtr->cssBackdrop))
        peach_fatal("a material box without its record");
    MaterialRecord& m = *mPtr;
    if (m.laneRadius) {
        const double radius = doubles(slot)[kRadii];
        m.radius = std::isfinite(radius) ? radius : 0;
    }
    walk.unrecorded++;
    SkCanvas* canvas = walk.canvas;
    SkAutoCanvasRestore corners(canvas, m.unevenCorners);
    if (m.unevenCorners) {
        const double* d = doubles(slot);
        const double* radii = d + kRadii;
        peach_box_clip(canvas, x, y, w, h, radii[0], radii[1], radii[2], radii[3], d[kFillShape]);
    }
    const SkMatrix total = canvas->getTotalMatrix();
    bool signatureChanged = true;

    // trackBackdropSignature: a material that moved or faded under a damage
    // clip carries bounded old+new damage instead of forcing a full-surface redraw
    if (!(walk.flags & kWalkPortal)) {
        float matrix[9];
        total.get9(matrix);
        const double opacity = doubles(slot)[kOpacity];
        bool changed = opacity != m.signedOpacity &&
                       !(std::isnan(opacity) && std::isnan(m.signedOpacity));
        for (int i = 0; i < 9; i++) {
            changed |= matrix[i] != m.signedMatrix[i] &&
                       !(std::isnan(matrix[i]) && std::isnan(m.signedMatrix[i]));
        }
        signatureChanged = !m.signedOnce || changed;
        double devM[9];
        for (int i = 0; i < 9; i++) devM[i] = matrix[i];
        const double pad = m.cssBackdrop
                ? filterReach(*m.cssBackdrop, slot) + (foreground ? filterReach(*foreground, slot) : 0.0)
                : ((m.flags & kMaterialWithinBounds)
                           ? 0.0
                           : std::ceil(std::max(m.lightSigma, m.darkSigma) * 3));
        Rect projected;
        peach_damage::Rect currentBounds;
        const double dpr = walk.dpr ? walk.dpr : 1.0;
        if (projectedBounds(devM, x - pad, y - pad, w + 2 * pad, h + 2 * pad, projected)) {
            currentBounds = peach_damage::box(
                    projected.x / dpr, projected.y / dpr,
                    (projected.x + projected.w) / dpr, (projected.y + projected.h) / dpr);
        } else {
            currentBounds = peach_damage::fullRect();
        }
        if (walk.damage && walk.damageId && m.signedOnce && changed) {
            if (!m.signedBounds.has || !peach_damage::isFinite(m.signedBounds) ||
                !currentBounds.has || !peach_damage::isFinite(currentBounds)) {
                glasses.moved(peach_damage::fullRect());
            } else {
                peach_damage::Rect combined = m.signedBounds;
                peach_damage::unite(combined, currentBounds);
                glasses.moved(combined);
            }
        }
        m.signedOnce = true;
        std::copy(matrix, matrix + 9, m.signedMatrix);
        m.signedOpacity = opacity;
        m.signedBounds = currentBounds;
    }
    if (walk.flags & kWalkNoBackdrop) return;
    if (m.captureOnly && !(m.flags & kMaterialCapture)) return;
    SkSurface* surface = canvas->getSurface();
    if (!surface) return;
    const bool dark = (static_cast<int64_t>(walk.paintEpoch) & 1) != 0;
    const auto finishMaterialOutput = [&](uint32_t outputId) {
        const bool same = outputId != 0 && !signatureChanged &&
                          outputId == m.lastOutputImageId && dark == m.lastOutputDark &&
                          walk.pathAlpha == m.lastOutputAlpha && m.amount == m.lastOutputAmount &&
                          m.radius == m.lastOutputRadius;
        m.lastOutputImageId = outputId;
        m.lastOutputDark = dark;
        m.lastOutputAlpha = walk.pathAlpha;
        m.lastOutputAmount = m.amount;
        m.lastOutputRadius = m.radius;
        if (!same) peach_backdrop::invalidate(slot);
    };
    if (m.cssBackdrop) {
        peach_backdrop::invalidate(slot);
        m.lastOutputImageId = 0;
        if (peach_glass::effectOutsideClip(canvas, x, y, w, h)) return;
        auto filter = filterChain(*m.cssBackdrop, slot);
        if (!filter) return;
        SkRect area = SkRect::MakeXYWH(x, y, w, h);
        const auto* d = doubles(slot);
        const auto* radius = d + kRadii;
        const auto* isolation = cssBlendBackdrop && cssBlendBackdrop->layer == SkCanvasPriv::TopDevice(canvas)
            ? cssBlendBackdrop : nullptr;
#if defined(__APPLE__)
        auto* capture = peach_paint::cssBackdropCapture;
        const auto backing = SkIRect::MakeWH(surface->width(), surface->height());
        const bool capturedSurface = capture && capture->target == surface;
        const bool requested = capturedSurface && capture->slot == slot;
        const bool axisAligned = total.getSkewX() == 0 && total.getSkewY() == 0 &&
            total.getScaleX() > 0 && total.getScaleY() > 0;
        const auto output = requested ? total.mapRect(area) : SkRect::MakeEmpty();
        const auto outputPixels = output.roundOut();
        if (requested && (total.hasPerspective() || !outputPixels.contains(backing))) return;
        if (requested && axisAligned && outputPixels != backing) {
            SkMatrix inverse;
            SkRect visible;
            if (visible.intersect(output, SkRect::Make(backing)) && total.invert(&inverse))
                area = inverse.mapRect(visible);
        }
        auto inputFilter = requested ? filter : nullptr;
        auto clip = SkIRect::MakeEmpty();
        if (requested) {
            auto& cached = capture->cache;
            SkPixmap current;
            // filter samples and image updates can change without a layer transaction.
            if (!isolation && canvas->isClipRect() && !foreground && surface->peekPixels(&current)) {
                clip = canvas->getDeviceClipBounds();
                const auto bytes = current.info().minRowBytes();
                const bool sameSize = cached.source.dimensions() == current.dimensions();
                if (sameSize && cached.filter == filter && cached.area == area &&
                    cached.matrix == total && cached.clip == clip) {
                    int row = 0;
                    while (row < current.height() &&
                           !std::memcmp(cached.source.getAddr(0, row), current.addr(0, row), bytes))
                        row++;
                    if (row == current.height()) {
                        capture->image = cached.filtered;
                        return;
                    }
                }
                if (sameSize || cached.source.tryAllocPixels(current.info())) {
                    for (int row = 0; row < current.height(); row++)
                        std::memcpy(cached.source.getAddr(0, row), current.addr(0, row), bytes);
                } else cached.source.reset();
            } else cached.source.reset();
        }
#endif
        double reach = filterReach(*m.cssBackdrop, slot);
        auto input = isolation ? isolatedCssBackdrop(isolation, area, total) : nullptr;
        if (isolation && !input) return;
        if (reach > 0) input = SkImageFilters::Crop(area, SkTileMode::kMirror, std::move(input));
        if (input) {
            filter = SkImageFilters::Compose(std::move(filter), std::move(input));
        }
        if (foreground) {
            // the backdrop is filtered separately from the ink that casts the element's shadow.
            const bool castsShadow = std::any_of(foreground->ops.begin(), foreground->ops.end(),
                [](const FilterOp& op) { return op.code == peach_filter_ops::kDropShadow; });
            auto effect = castsShadow ? buildFilterChain(*foreground, slot, 1, 1, nullptr, true)
                                      : filterChain(*foreground, slot);
            if (effect) {
                reach += filterReach(*foreground, slot);
                filter = SkImageFilters::Compose(std::move(effect), std::move(filter));
            }
        }
#if defined(__APPLE__)
        if (capturedSurface) {
            auto input = surface->makeImageSnapshot();
            SkMatrix filtering = total;
            int reduction = 1;
            if (requested && !isolation && !foreground)
                for (double blur = peach_paint::cssBackdropBlur(slot) * total.getMinScale();
                     input && peach_paint::cssBackdropHalves(blur); blur /= 2) {
                    input = halved(*input);
                    filtering.postScale(0.5f, 0.5f);
                    reduction *= 2;
                }
            auto filtered = input ? SkSurfaces::Raster(input->imageInfo()) : nullptr;
            if (!filtered) {
                capture->failed = true;
                return;
            }
            SkCanvas* result = filtered->getCanvas();
            SkPaint source;
            source.setBlendMode(SkBlendMode::kSrc);
            result->drawImage(input, 0, 0, SkSamplingOptions{}, &source);
            result->setMatrix(filtering);
            result->saveLayer(SkCanvas::SaveLayerRec(&area, requested ? &source : nullptr, filter.get(),
                              SkTileMode::kMirror, nullptr, 0));
            result->restore();
            auto image = filtered->makeImageSnapshot();
            if (!requested || !canvas->isClipRect() || canvas->getDeviceClipBounds() != backing) {
                canvas->save();
                if (!requested)
                    peach_box_clip(canvas, x, y, w, h, radius[0], radius[1], radius[2], radius[3], d[kShape]);
                canvas->resetMatrix();
                canvas->scale(reduction, reduction);
                canvas->drawImage(image, 0, 0, SkSamplingOptions(SkFilterMode::kLinear), &source);
                canvas->restore();
                if (requested) image = surface->makeImageSnapshot();
                reduction = 1;
            }
            if (requested) {
                capture->image = std::move(image);
                auto& cached = capture->cache;
                cached.filtered = capture->image;
                cached.reduction = capture->reduction * reduction;
                cached.filter = std::move(inputFilter);
                cached.area = area;
                cached.matrix = total;
                cached.clip = clip;
            }
            return;
        }
#endif
        sampleBackdrop(canvas, walk.damageId, walk.dpr, total,
                       x - reach, y - reach, w + 2 * reach, h + 2 * reach);
        canvas->save();
        peach_box_clip(canvas, x, y, w, h, radius[0], radius[1], radius[2], radius[3], d[kShape]);
        canvas->saveLayer(SkCanvas::SaveLayerRec(&area, nullptr, filter.get(),
                         SkTileMode::kMirror, nullptr, 0));
        canvas->restore();
        canvas->restore();
        return;
    }

    double device[9];
    for (int i = 0; i < 9; i++) device[i] = total.get(i);
    if (m.flags & kMaterialCapture) {
        Rect bounds;
        uint32_t capReusedId = 0;
        if (m.flags & kMaterialScroll) {
        } else if (projectedBounds(device, x, y, w, h, bounds))
            capReusedId = captureBackdropGroup(surface, walk.damageId, walk.dpr, m.capture, bounds.x,
                                               bounds.y, bounds.x + bounds.w, bounds.y + bounds.h, &walk, slot);
        else if (backdropGroups[surface].erase(m.capture) > 0) ++backdropGroupVersion;
        if (m.captureOnly) {
            if (!(m.flags & kMaterialScroll)) finishMaterialOutput(capReusedId);
            return;
        }
    }
    sampleBackdrop(canvas, walk.damageId, walk.dpr, total, x, y, w, h);
    const bool motion = (walk.flags & kWalkAppMotion) != 0;
    if ((walk.flags & kWalkBackdropMask) || (m.flags & (kMaterialBlur | kMaterialVariable))) {
        if (motion) noteMotion(canvas, walk.damageId, walk.dpr, x, y, w, h);
        const SkRect box = SkRect::MakeLTRB(static_cast<float>(x), static_cast<float>(y),
                                            static_cast<float>(x + w), static_cast<float>(y + h));
        const float radius = static_cast<float>(m.radius);
        if (walk.flags & kWalkBackdropMask) {
            finishMaterialOutput(0);
            SkPaint paint;
            paint.setColor(SK_ColorWHITE);
            if (radius) canvas->drawRRect(SkRRect::MakeRectXY(box, radius, radius), paint);
            else canvas->drawRect(box, paint);
        } else if (m.flags & kMaterialVariable) {
            const uint32_t blurId = paintVariableBlur(canvas, surface, walk.damageId, walk.dpr, slot, m,
                                                      variableBlurs.at(slot), dark, x, y, w, h, &walk);
            finishMaterialOutput(blurId);
        } else {
            finishMaterialOutput(0);
            paintBackdropBlur(canvas, walk.damageId, walk.dpr,
                              (walk.flags & kWalkBackdropSeeded) != 0, box, radius, m.insetX,
                              m.lightSigma, motion,
                              peach_style_store::backdropRecord(slot).quarterResolution);
        }
        return;
    }

    const uint32_t matId = paintUIMaterial(canvas, surface, walk.damageId, walk.dpr, walk.retainedStats, m,
                                           dark, motion, m.radius, x, y, w, h, &walk, slot);
    finishMaterialOutput(matId);
}

// a uikit material's recipe over the backdrop under its box. the intensity runs
// every filter input from identity
uint32_t paintUIMaterial(SkCanvas* canvas, SkSurface* surface, int damageId, double dpr,
                         double* stats, const MaterialRecord& m, bool dark, bool motion,
                         double radius, double x, double y, double w, double h,
                         const Walk* walk, int slot) {
    const SkMatrix total = canvas->getTotalMatrix();
    SkDevice* source = SkCanvasPriv::TopDevice(canvas);
    const bool rootDevice = peach_backdrop::persistentDevice(canvas, source);
    const SkMatrix localToSample = rootDevice ? total : source->localToDevice();
    const int sampleWidth = rootDevice ? surface->width() : source->width();
    const int sampleHeight = rootDevice ? surface->height() : source->height();
    double device[9];
    for (int i = 0; i < 9; i++) device[i] = localToSample.get(i);
    const double fraction = jsMin(1, m.amount / 100);
    if (fraction <= 0) return 0;
    const float* appearance = dark ? m.dark : m.light;
    float recipe[kMaterialRecipe];
    std::copy(appearance, appearance + kMaterialRecipe, recipe);
    recipe[4] = static_cast<float>(recipe[4] * fraction);
    recipe[5] = static_cast<float>(1 + (recipe[5] - 1.0) * fraction);
    recipe[6] = static_cast<float>(recipe[6] * fraction);
    recipe[10] = static_cast<float>(recipe[10] * fraction);
    const double sigma = (dark ? m.darkSigma : m.lightSigma) * fraction;
    if (sigma <= 0) return 0;
    const bool mirror = (m.flags & kMaterialMirror) != 0;

    const double scaleX = device[0];
    const double scaleY = device[4];
    if (!(scaleX > 0) || !(scaleY > 0)) return 0;
    const SkTileMode tile = mirror ? SkTileMode::kMirror : SkTileMode::kClamp;
    const SkSamplingOptions sampling(SkFilterMode::kLinear, SkMipmapMode::kNone);
    const double outset = std::ceil(sigma * 3);
    if (peach_glass::effectOutsideClip(canvas, x, y, w, h)) return 0;
    if (motion)
        noteMotion(canvas, damageId, dpr, x - outset, y - outset, w + 2 * outset,
                   h + 2 * outset);
    // the input bounds and the convolution's draw outset are independent
    const double sampleOutset = (m.flags & kMaterialWithinBounds) ? 0 : outset;
    const double inset = m.insetX > 0 && w > m.insetX * 2 ? m.insetX : -sampleOutset;
    const double left = jsMax(0, std::floor((x + inset) * scaleX + device[2]));
    const double top = jsMax(0, std::floor((y - sampleOutset) * scaleY + device[5]));
    const double right = jsMin(sampleWidth, std::ceil((x + w - inset) * scaleX + device[2]));
    const double bottom =
            jsMin(sampleHeight, std::ceil((y + h + sampleOutset) * scaleY + device[5]));
    if (!(right > left) || !(bottom > top)) return 0;
    if (damageId) {
        const double density = dpr ? dpr : 1;
        const SkRect sample = SkRect::MakeLTRB(left, top, right, bottom);
        const auto global = rootDevice ? sample : source->deviceToGlobal().asM33().mapRect(sample);
        damages.at(damageId).addBackdropSample(
                peach_damage::box(global.left() / density, global.top() / density,
                                  global.right() / density, global.bottom() / density));
    }
    const int cropWidth = static_cast<int>(right - left);
    const int cropHeight = static_cast<int>(bottom - top);
    const auto snapshot = [&]() {
        const auto pixels = SkIRect::MakeXYWH(static_cast<int>(left), static_cast<int>(top),
                                              cropWidth, cropHeight);
        // an offscreen group holds only its own ink, so a material in it reads the page beneath as glass does
        if (glassPrograms.capturing()) {
            const SkMatrix toSample = SkMatrix::Concat(
                    SkMatrix::Translate(-pixels.x(), -pixels.y()), localToSample);
            SkMatrix fromSample;
            if (toSample.invert(&fromSample))
                if (auto behind = glassPrograms.captureBackdrop(
                            canvas, fromSample.mapRect(SkRect::MakeIWH(cropWidth, cropHeight))))
                    return peach_uikit_glass::drawInto(surface, cropWidth, cropHeight,
                                                       behind->makeWithLocalMatrix(toSample));
        }
#if defined(__EMSCRIPTEN__) && defined(SK_GRAPHITE)
        if (rootDevice && peach_graphite_reuses_glass_captures(surface->recorder()))
            return peach_backdrop::snapshot(canvas, pixels);
#endif
        return rootDevice ? peach_surface_snapshot::snapshot(surface, pixels)
                          : peach_backdrop::snapshot(canvas, pixels);
    };
    const auto sampleShader = [&](const sk_sp<SkImage>& img, const SkMatrix* m) {
        return SkImageShader::MakeSubset(img, SkRect::MakeIWH(cropWidth, cropHeight), tile, tile,
                                         sampling, m);
    };
    if (stats) {
        stats[kBackdropStats + peach_glass::kMaterialDraws]++;
        stats[kBackdropStats + peach_glass::kMaterialCropPixels] +=
                static_cast<double>(cropWidth) * cropHeight;
    }
    const bool eligible = walk && slot >= 0 && !walk->retaining &&
        !(walk->flags & kWalkRecording) && surface == glassPrograms.surface() &&
        !glassPrograms.capturing() && rootDevice;
    const double surfaceId = glassPrograms.surfaceId();
    const bool isPortal = walk && (walk->flags & kWalkPortal) != 0;
    const bool appMotion = walk && (walk->flags & kWalkAppMotion) != 0;
    const auto lookupCached = [&](const std::string& cacheKey, const std::string& snapKey,
                                  std::vector<double>& inputs, bool& proven) -> sk_sp<SkImage> {
        if (!eligible) return nullptr;
        std::string streakKey;
        bool snapshotMiss = false;
        if (backdropStreakSkip(surfaceId, cacheKey, snapKey, appMotion, streakKey, snapshotMiss))
            return nullptr;
        const double density = dpr ? dpr : 1;
        const peach_damage::Damage sourceCrop{left / density, top / density, right / density,
                                              bottom / density, false, false};
        bool clean = glassBackdropCache.clean(surfaceId, cacheKey, snapKey, false);
        proven = peach_backdrop::captureDependencies(slot, sourceCrop, inputs, !clean, true);
        if (proven && clean &&
            !glassBackdropCache.clean(surfaceId, cacheKey, snapKey, false, &inputs)) {
            clean = false;
            proven = peach_backdrop::captureDependencies(slot, sourceCrop, inputs, true, true);
        }
        auto hit = proven ? glassBackdropCache.get(surfaceId, cacheKey, snapKey, false,
                                                   clean ? nullptr : &inputs, !clean)
                          : nullptr;
        if (backdropStreakRecord(streakKey, snapKey, appMotion, hit != nullptr,
                                 proven && glassBackdropCache.refused(), snapshotMiss)) {
            proven = false;
        }
        return hit;
    };
    SkPaint paint;
    if (m.colorFilter) paint.setColorFilter(m.colorFilter);
    if (walk && walk->pathAlpha < 1.0f) paint.setAlphaf(walk->pathAlpha);
    sk_sp<SkImage> cachedResult;
    if (recipe[10] > 0) {
        const double sigmaPx = jsMax(0.01, jsRound(sigma * scaleX));
        const double baseFactor = std::fabs(appearance[10] - 0.3f) < 1e-4f  ? 4.0
                                : std::fabs(appearance[10] - 0.73f) < 1e-4f ? 3.0
                                                                             : 1.0;
        double factor = (motion && baseFactor > 1.0 && sigma * scaleX >= 3)
                                ? baseFactor * 2.0
                                : baseFactor;
        // during active motion, downsample directly to Graphite's single-pass blur
        // sigma threshold (<= 2) to skip multi-pass decimation and rescaling.
        if (motion && sigmaPx > 4.0)
            factor = std::max(factor, std::min(16.0, std::ceil(sigmaPx / 2.0)));
        const int blurW = std::max(1, static_cast<int>(std::ceil(cropWidth / factor)));
        const int blurH = std::max(1, static_cast<int>(std::ceil(cropHeight / factor)));
        const double effX = static_cast<double>(blurW) / cropWidth;
        const double effY = static_cast<double>(blurH) / cropHeight;
        std::string cacheKey;
        cacheKey.reserve(16);
        cacheKey.append("uimat:");
        peach_glass::appendInt(cacheKey, slot);
        std::string snapKey;
        snapKey.reserve(64);
        peach_glass::appendInt(snapKey, slot >= 0 ? ints(slot)[kTag] : 0);
        snapKey.append(":1:");
        peach_glass::appendInt(snapKey, static_cast<int>(left)); snapKey.push_back(',');
        peach_glass::appendInt(snapKey, static_cast<int>(top)); snapKey.push_back(',');
        peach_glass::appendInt(snapKey, cropWidth); snapKey.push_back(',');
        peach_glass::appendInt(snapKey, cropHeight); snapKey.push_back(',');
        peach_glass::appendInt(snapKey, blurW); snapKey.push_back(',');
        peach_glass::appendInt(snapKey, blurH); snapKey.push_back(',');
        peach_glass::appendInt(snapKey, static_cast<int>(std::round(sigmaPx * 100))); snapKey.push_back(',');
        snapKey.push_back(mirror ? '1' : '0');
        std::vector<double> inputs;
        bool proven = false;
        sk_sp<SkImage> sampled = lookupCached(cacheKey, snapKey, inputs, proven);
        if (!sampled) {
            sampled = snapshot();
            if (!sampled) return 0;
            const float bx = static_cast<float>(sigmaPx * effX);
            const float by = static_cast<float>(sigmaPx * effY);
#if defined(SK_GRAPHITE)
            const bool fuseSmall = (blurW != cropWidth || blurH != cropHeight) &&
                    (motion || factor <= 2.0) &&
                    bx <= 2.0f && by <= 2.0f && std::fabs(bx - by) <= 0.15f &&
                    (std::round(bx * 20) > 0 || std::round(by * 20) > 0);
#else
            constexpr bool fuseSmall = false;
#endif
            if (fuseSmall) {
                const float s = std::max(0.01f, 0.5f * (bx + by));
                const SkMatrix toBlur =
                        SkMatrix::Scale(static_cast<float>(effX), static_cast<float>(effY));
                SkRuntimeEffect::ChildPtr child[] = {sampleShader(sampled, &toBlur)};
                sk_sp<SkShader> shader = peach_glass::smallGaussian()->makeShader(
                        SkData::MakeWithCopy(&s, sizeof(s)), child);
                sampled = shader ? peach_uikit_glass::drawInto(surface, blurW, blurH,
                                                               std::move(shader))
                                 : nullptr;
                if (!sampled) return 0;
            } else {
                if (blurW != cropWidth || blurH != cropHeight ||
                    sampled->width() != cropWidth || sampled->height() != cropHeight) {
                    const SkMatrix toBlur =
                            SkMatrix::Scale(static_cast<float>(effX), static_cast<float>(effY));
                    sampled = peach_uikit_glass::drawInto(
                            surface, blurW, blurH, sampleShader(sampled, &toBlur));
                    if (!sampled) return 0;
                }
                sampled = blurMaterialImage(surface, std::move(sampled), bx, by, SkTileMode::kClamp);
                if (!sampled) return 0;
            }
            if (proven)
                glassBackdropCache.store(surfaceId, cacheKey, snapKey,
                                         peach::pointerLane(sampled.get()), 1,
                                         static_cast<int>(left), static_cast<int>(top),
                                         cropWidth, cropHeight, isPortal, false, &inputs);
        }
        cachedResult = sampled;
        const SkMatrix local = SkMatrix::MakeAll(
                static_cast<float>(1 / (scaleX * effX)), 0,
                static_cast<float>((left - device[2]) / scaleX), 0,
                static_cast<float>(1 / (scaleY * effY)),
                static_cast<float>((top - device[5]) / scaleY), 0, 0, 1);
        sk_sp<SkShader> children[] = {sampled->makeShader(tile, tile, sampling, &local)};
        sk_sp<SkShader> shader =
                m.effect->makeShader(SkData::MakeWithCopy(recipe, sizeof(recipe)), children, 1);
        if (!shader) peach_fatal("the material shader failed to build");
        paint.setShader(std::move(shader));
    } else {
        const double drawLeft = jsMax(0, std::floor((x - outset) * scaleX + device[2]));
        const double drawTop = jsMax(0, std::floor((y - outset) * scaleY + device[5]));
        const double drawRight =
                jsMin(sampleWidth, std::ceil((x + w + outset) * scaleX + device[2]));
        const double drawBottom =
                jsMin(sampleHeight, std::ceil((y + h + outset) * scaleY + device[5]));
        if (!(drawRight > drawLeft) || !(drawBottom > drawTop)) return 0;
        const double drawW = drawRight - drawLeft;
        const double drawH = drawBottom - drawTop;
        const double sigmaAt = jsMax(0.01, motion ? jsRound(sigma) : sigma);
        double factor = sigmaAt < (motion ? 3 : 6) ? 1.0 : (motion ? 8.0 : 4.0);
        if (motion && sigmaAt * std::max(scaleX, scaleY) > 4.0)
            factor = std::max(factor, std::min(16.0, std::ceil(sigmaAt * std::max(scaleX, scaleY) / 2.0)));
        const int scaledW = std::max(1, static_cast<int>(std::ceil(drawW / factor)));
        const int scaledH = std::max(1, static_cast<int>(std::ceil(drawH / factor)));
        const double effX = static_cast<double>(scaledW) / drawW;
        const double effY = static_cast<double>(scaledH) / drawH;
        const bool identity = recipe[4] == 0 && recipe[5] == 1 && recipe[6] == 0;
        const float blurX = static_cast<float>(sigmaAt * scaleX * effX);
        const float blurY = static_cast<float>(sigmaAt * scaleY * effY);
        std::string cacheKey;
        cacheKey.reserve(16);
        cacheKey.append("uimat:");
        peach_glass::appendInt(cacheKey, slot);
        std::string snapKey;
        snapKey.reserve(identity ? 80 : 180);
        peach_glass::appendInt(snapKey, slot >= 0 ? ints(slot)[kTag] : 0);
        snapKey.append(":0:");
        peach_glass::appendInt(snapKey, static_cast<int>(left)); snapKey.push_back(',');
        peach_glass::appendInt(snapKey, static_cast<int>(top)); snapKey.push_back(',');
        peach_glass::appendInt(snapKey, cropWidth); snapKey.push_back(',');
        peach_glass::appendInt(snapKey, cropHeight); snapKey.push_back(',');
        peach_glass::appendInt(snapKey, static_cast<int>(drawLeft)); snapKey.push_back(',');
        peach_glass::appendInt(snapKey, static_cast<int>(drawTop)); snapKey.push_back(',');
        peach_glass::appendInt(snapKey, scaledW); snapKey.push_back(',');
        peach_glass::appendInt(snapKey, scaledH); snapKey.push_back(',');
        peach_glass::appendInt(snapKey, static_cast<int>(std::round(blurX * 1000))); snapKey.push_back(',');
        peach_glass::appendInt(snapKey, static_cast<int>(std::round(blurY * 1000))); snapKey.push_back(',');
        snapKey.push_back(mirror ? '1' : '0'); snapKey.push_back(',');
        snapKey.push_back(identity ? '1' : '0');
        if (!identity) {
            for (int r = 0; r < kMaterialRecipe; r++) {
                snapKey.push_back(',');
                peach_glass::appendInt(snapKey, static_cast<int>(std::round(recipe[r] * 10000)));
            }
        }
        std::vector<double> inputs;
        bool proven = false;
        sk_sp<SkImage> blurred = lookupCached(cacheKey, snapKey, inputs, proven);
        if (!blurred) {
            sk_sp<SkImage> sampled = snapshot();
            if (!sampled) return 0;
#if defined(SK_GRAPHITE)
            const bool fuseSmall = identity && (motion || factor <= 2.0) &&
                    blurX <= 2.0f && blurY <= 2.0f && std::fabs(blurX - blurY) <= 0.15f &&
                    (std::round(blurX * 20) > 0 || std::round(blurY * 20) > 0);
#else
            constexpr bool fuseSmall = false;
#endif
            if (fuseSmall) {
                const float s = std::max(0.01f, 0.5f * (blurX + blurY));
                const SkMatrix toSmall = SkMatrix::MakeAll(
                        static_cast<float>(effX), 0, static_cast<float>((left - drawLeft) * effX),
                        0, static_cast<float>(effY), static_cast<float>((top - drawTop) * effY), 0,
                        0, 1);
                SkRuntimeEffect::ChildPtr child[] = {sampleShader(sampled, &toSmall)};
                sk_sp<SkShader> shader = peach_glass::smallGaussian()->makeShader(
                        SkData::MakeWithCopy(&s, sizeof(s)), child);
                blurred = shader ? peach_uikit_glass::drawInto(surface, scaledW, scaledH,
                                                               std::move(shader))
                                 : nullptr;
                if (!blurred) return 0;
            } else {
                sk_sp<SkImage> preblur;
                if (identity && left == drawLeft && top == drawTop && cropWidth == scaledW &&
                    cropHeight == scaledH && sampled->width() == cropWidth &&
                    sampled->height() == cropHeight) {
                    preblur = std::move(sampled);
                } else {
                    const SkMatrix toSmall = SkMatrix::MakeAll(
                            static_cast<float>(effX), 0, static_cast<float>((left - drawLeft) * effX),
                            0, static_cast<float>(effY), static_cast<float>((top - drawTop) * effY), 0,
                            0, 1);
                    sk_sp<SkShader> backdropShader = sampleShader(sampled, &toSmall);
                    sk_sp<SkShader> shader;
                    if (identity) {
                        shader = std::move(backdropShader);
                    } else {
                        sk_sp<SkShader> children[] = {std::move(backdropShader)};
                        shader = m.effect->makeShader(SkData::MakeWithCopy(recipe, sizeof(recipe)),
                                                      children, 1);
                        if (!shader) peach_fatal("the material shader failed to build");
                    }
                    preblur = peach_uikit_glass::drawInto(surface, scaledW, scaledH, std::move(shader));
                }
                if (!preblur) return 0;
                blurred = blurMaterialImage(surface, std::move(preblur), blurX, blurY, tile);
                if (!blurred) return 0;
            }
            if (proven)
                glassBackdropCache.store(surfaceId, cacheKey, snapKey,
                                         peach::pointerLane(blurred.get()), 1,
                                         static_cast<int>(left), static_cast<int>(top),
                                         cropWidth, cropHeight, isPortal, false, &inputs);
        }
        cachedResult = blurred;
        const SkMatrix toLocal = SkMatrix::MakeAll(
                static_cast<float>(1 / (scaleX * effX)), 0,
                static_cast<float>((drawLeft - device[2]) / scaleX), 0,
                static_cast<float>(1 / (scaleY * effY)),
                static_cast<float>((drawTop - device[5]) / scaleY), 0, 0, 1);
        paint.setShader(
                blurred->makeShader(SkTileMode::kClamp, SkTileMode::kClamp, sampling, &toLocal));
    }
    if (eligible && (m.flags & kMaterialWithinBounds) && cachedResult)
        frameMaterialImages[slot] = cachedResult->uniqueID();
    const SkRect rect = SkRect::MakeXYWH(static_cast<float>(x), static_cast<float>(y),
                                         static_cast<float>(w), static_cast<float>(h));
    canvas->save();
    const double shape = slot >= 0 ? doubles(slot)[kFillShape] : -1;
    if (radius > 0 && shape >= 0) {
        peach_box_clip(canvas, x, y, w, h, radius, radius, radius, radius, shape);
    // CanvasKit.RRectXY's twelve floats into SkRRect::setRectRadii
    } else if (radius != 0 && !std::isnan(radius)) {
        const float r = static_cast<float>(radius);
        const SkVector radii[4] = {{r, r}, {r, r}, {r, r}, {r, r}};
        SkRRect rrect;
        rrect.setRectRadii(rect, radii);
        canvas->clipRRect(rrect, SkClipOp::kIntersect, true);
    } else {
        canvas->clipRect(rect, SkClipOp::kIntersect, true);
    }
    canvas->drawRect(rect, paint);
    canvas->restore();
    return cachedResult ? cachedResult->uniqueID() : 0;
}

}  // namespace peach_walk

static void applyFilterInput(FilterRecord& record, int count) {
    auto ops = std::move(record.ops);
    ops.clear();
    count = std::min(count, peach_filter_ops::kMaxOps);
    record = {.ops = std::move(ops)};
    record.css = record.localOnly = true;
    record.active = count > 0;
    if (count > 0) record.ops.reserve(count);
    for (int at = 0; at < count; at++) {
        auto& op = record.ops.emplace_back();
        std::copy_n(peach_filter_ops::input() + at * peach_filter_ops::kStride,
                    peach_filter_ops::kStride, op.in);
        op.code = static_cast<int>(op.in[0]);
        float matrix[20];
        if (op.code == peach_filter_ops::kBlur && op.in[1] < 0) record.dynamicSigma = true;
        else if (peach_filter_ops::colorMatrix(op.in, matrix) &&
                 (matrix[4] != 0 || matrix[9] != 0 || matrix[14] != 0 || matrix[19] != 0))
            record.unbounded = true;
    }
}

static void setForegroundFilter(int slot, int count) {
    if (slot < 0) return;
    if (slot >= static_cast<int>(filters.size())) {
        if (!count) return;
        filters.resize(slot + 1);
    }
    auto& record = filters[slot];
    const float whiteMix = record.foregroundWhiteMix;
    if (count == 0) record = {};
    else applyFilterInput(record, count);
    record.foregroundWhiteMix = whiteMix;
}

namespace {
uint32_t liveForegroundWhiteMixCount = 0;
}

bool peach_paint::setForegroundWhiteMix(int slot, float amount) {
    if (slot < 0) return false;
    if (slot >= static_cast<int>(filters.size())) {
        if (amount == 0) return false;
        filters.resize(slot + 1);
    }
    auto& record = filters[slot];
    if (record.foregroundWhiteMix == amount) return false;
    const bool had = record.foregroundWhiteMix > 0;
    const bool has = amount > 0;
    if (had != has) liveForegroundWhiteMixCount += has ? 1u : static_cast<uint32_t>(-1);
    record.foregroundWhiteMix = amount;
    record.built = false;
    if (amount == 0 && !record.active) record.chain.reset();
    return true;
}

float peach_paint::foregroundWhiteMix(int slot) {
    return slot >= 0 && slot < static_cast<int>(filters.size()) ? filters[slot].foregroundWhiteMix : 0.0f;
}

bool peach_paint::hasAnyForegroundWhiteMix() {
    return liveForegroundWhiteMixCount != 0;
}

extern "C" void peach_scene_set_css_filter(int slot, int count) {
    setForegroundFilter(slot, count);
}

extern "C" void peach_scene_set_css_backdrop_filter(int slot, int count) {
    if (!count) {
        if (auto* mat = materialRecord(slot); mat && mat->cssBackdrop) clearMaterialRecord(slot);
        return;
    }
    auto& material = ensureMaterialRecord(slot);
    material = {};
    material.cssBackdrop = std::make_unique<FilterRecord>();
    applyFilterInput(*material.cssBackdrop, count);
    material.lightSigma = material.darkSigma = filterReach(*material.cssBackdrop, slot) / 3;
    material.amount = 100;
}

static FilterRecord* cssFilterPaintRecord(int32_t slot, bool backdrop) {
    if (backdrop) {
        auto* mat = materialRecord(slot);
        return mat ? mat->cssBackdrop.get() : nullptr;
    }
    return static_cast<size_t>(slot) < filters.size() && filters[slot].css ? &filters[slot] : nullptr;
}

static void installCssFilterMotion(int32_t slot, bool backdrop, FilterRecord&& record) {
    if (backdrop) {
        auto& material = ensureMaterialRecord(slot);
        material = {};
        material.cssBackdrop = std::make_unique<FilterRecord>(std::move(record));
        material.lightSigma = material.darkSigma = filterReach(*material.cssBackdrop, slot) / 3;
        material.amount = 100;
    } else {
        if (static_cast<size_t>(slot) >= filters.size()) filters.resize(slot + 1);
        record.css = record.localOnly = true;
        record.foregroundWhiteMix = filters[slot].foregroundWhiteMix;
        filters[slot] = std::move(record);
    }
}

static bool compatibleFilterOps(const std::vector<FilterOp>& from, const std::vector<FilterOp>& to) {
    for (size_t i = 0; i < std::min(from.size(), to.size()); ++i)
        if (from[i].code != to[i].code) return false;
    return true;
}

static void interpolateFilterOps(std::vector<FilterOp>& ops, const std::vector<FilterOp>& fromOps,
                                 const std::vector<FilterOp>& toOps, double fraction) {
    using namespace peach_filter_ops;
    ops.resize(std::max(fromOps.size(), toOps.size()));
    for (size_t i = 0; i < ops.size(); ++i) {
        auto& op = ops[i];
        const auto& existing = i < fromOps.size() ? fromOps[i] : toOps[i];
        op = existing;
        double identity[kStride]{};
        identity[1] = op.code == kBrightness || op.code == kContrast ||
                      op.code == peach_filter_ops::kOpacity || op.code == kSaturate;
        const double* from = i < fromOps.size() ? fromOps[i].in : identity;
        const double* to = i < toOps.size() ? toOps[i].in : identity;
        const auto mix = [&](int parameter) {
            return std::lerp(from[parameter], to[parameter], fraction);
        };
        const double amount = mix(1);
        if (op.code == kDropShadow) {
            op.in[1] = amount;
            op.in[2] = mix(2);
            op.in[3] = std::max(0.0, mix(3));
            const double alpha = mix(7);
            op.in[7] = std::clamp(alpha, 0.0, 1.0);
            for (int c = 4; c < 7; ++c)
                op.in[c] = alpha > 0 ? std::clamp(std::lerp(from[c] * from[7],
                    to[c] * to[7], fraction) / alpha, 0.0, 1.0) : 0;
        } else if (op.code == kHueRotate) {
            op.in[1] = amount;
        } else {
            const bool bounded = op.code == peach_filter_ops::kOpacity || op.code == kInvert ||
                                 op.code == kGrayscale || op.code == kSepia;
            op.in[1] = std::clamp(amount, 0.0, bounded ? 1.0 : std::numeric_limits<double>::infinity());
        }
    }
}

static bool filterMotionSampled(FilterRecord& record, int32_t slot, bool backdrop) {
    record.built = false;
    record.active = !record.ops.empty();
    if (backdrop) {
        if (auto* mat = materialRecord(slot))
            mat->lightSigma = mat->darkSigma = filterReach(record, slot) / 3;
    }
    return !record.ops.empty();
}

bool peach_paint::startCssFilterTransition(int32_t slot, bool backdrop, int count) {
    auto* old = cssFilterPaintRecord(slot, backdrop);
    auto from = old ? std::move(old->ops) : std::vector<FilterOp>{};
    FilterRecord target;
    applyFilterInput(target, count);
    if (!compatibleFilterOps(from, target.ops)) {
        if (backdrop) peach_scene_set_css_backdrop_filter(slot, count);
        else peach_scene_set_css_filter(slot, count);
        return count != 0;
    }
    if (from.empty() && target.ops.empty()) return false;
    target.transition = std::make_unique<FilterTransition>(FilterTransition{
        std::move(from), std::move(target.ops)});
    interpolateFilterOps(target.ops, target.transition->from, target.transition->to, 0);
    installCssFilterMotion(slot, backdrop, std::move(target));
    return true;
}

bool peach_paint::sampleCssFilterTransition(int32_t slot, bool backdrop, double fraction, bool complete) {
    auto* record = cssFilterPaintRecord(slot, backdrop);
    if (!record) return false;
    if (!record->transition) return !record->ops.empty();
    auto& transition = *record->transition;
    if (complete) {
        record->ops = std::move(transition.to);
        record->transition.reset();
        if (record->ops.empty()) {
            if (backdrop) clearMaterialRecord(slot);
            else setForegroundFilter(slot, 0);
            return false;
        }
    } else {
        interpolateFilterOps(record->ops, transition.from, transition.to, fraction);
    }
    return filterMotionSampled(*record, slot, backdrop);
}

void peach_paint::appendCssFilterKeyframe(int32_t slot, bool backdrop, int count, bool first,
                                          bool last, bool url) {
    if (first) {
        FilterRecord motion;
        motion.keyframes = std::make_unique<std::vector<FilterFrame>>();
        installCssFilterMotion(slot, backdrop, std::move(motion));
    }
    FilterRecord parsed;
    applyFilterInput(parsed, count);
    cssFilterPaintRecord(slot, backdrop)->keyframes->push_back({std::move(parsed.ops), last, url});
}

bool peach_paint::sampleCssFilterKeyframes(int32_t slot, bool backdrop, double position, double eased) {
    auto* record = cssFilterPaintRecord(slot, backdrop);
    if (!record) return false;
    if (!record->keyframes || !(position >= 0 && position < record->keyframes->size()))
        return !record->ops.empty();
    const auto& frames = *record->keyframes;
    size_t left = static_cast<size_t>(position);
    if (frames[left].last && left > 0 && eased != position) --left;
    const auto& a = frames[left];
    if (a.last || left + 1 == frames.size()) {
        record->ops = a.ops;
    } else {
        const auto& b = frames[left + 1];
        const double fraction = eased - left;
        if (a.url || b.url || !compatibleFilterOps(a.ops, b.ops))
            record->ops = fraction < 0.5 ? a.ops : b.ops;
        else
            interpolateFilterOps(record->ops, a.ops, b.ops, fraction);
    }
    return filterMotionSampled(*record, slot, backdrop);
}

bool peach_paint::cssHasForegroundFilter(int32_t slot) {
    const auto* foreground = filterRecord(slot);
    return foreground && foreground->css;
}

bool peach_paint::cssHasBackdropFilter(int32_t slot) {
    const auto* record = cssFilterPaintRecord(slot, true);
    return record && !record->ops.empty();
}

bool peach_paint::cssPaintEffects(int32_t slot) {
    return cssHasForegroundFilter(slot) ||
        cssHasBackdropFilter(slot) ||
        nodeFacts(slot).gradientMask || nodeFacts(slot).cssClip ||
        peach_style_store::visualIsolation(slot) ||
        peach_style_store::visualBlendMode(slot) != 0 ||
        (ints(slot)[kPaintBits] & (kPaintMixBlend | kPaintBlendLayer));
}

void peach_paint::appendCssFilterStyle(int32_t slot, std::vector<peach_style_entry>& entries) {
    using namespace peach_filter_ops;
    const auto* record = cssFilterPaintRecord(slot, false);
    if (!record || record->ops.empty()) {
        entries.push_back({paintField("_filter"), PEACH_STYLE_UNSET, {}});
        return;
    }
    std::vector<double> numbers(record->ops.size() * kStyleStride);
    double* out = numbers.data();
    for (const auto& op : record->ops) {
        std::copy_n(op.in, kStride, out);
        if (op.code == kDropShadow) std::copy_n(op.in + 4, 4, out + kStride);
        out += kStyleStride;
    }
    peach_style_store::appendStyleNumbers(entries, paintField("_filter"), numbers);
}

double peach_paint::cssBackdropBlur(int32_t slot) {
    double widest = 0;
    if (const auto* record = cssFilterPaintRecord(slot, true))
        for (const auto& op : record->ops)
            if (op.code == peach_filter_ops::kBlur) widest = std::max(widest, filterSigma(op, slot));
    return widest;
}

void peach_paint::appendCssBackdropFilters(int32_t slot, double item, std::vector<double>& words) {
    const auto* record = cssFilterPaintRecord(slot, true);
    if (!record) return;
    for (const auto& op : record->ops) {
        float matrix[20];
        if (op.code == peach_filter_ops::kBlur) {
            words.insert(words.end(), {item, 1.0, filterSigma(op, slot)});
        } else if (peach_filter_ops::colorMatrix(op.in, matrix)) {
            words.insert(words.end(), {item, 20.0});
            words.insert(words.end(), matrix, matrix + 20);
        }
    }
}

double peach_paint::cssFilterBlur(int32_t slot) {
    const auto* record = filterRecord(slot);
    if (!record || !record->css) return 0;
    for (const auto& op : record->ops)
        if (op.code == peach_filter_ops::kBlur) return filterSigma(op, slot);
    return 0;
}

bool peach_paint::cssFilterSolidFill(int32_t slot, const float* fill, float* result, double* shadow) {
    const auto* record = filterRecord(slot);
    if (!record || !record->css) return false;
    float matrix[20];
    sk_sp<SkColorFilter> chain;
    for (const auto& op : record->ops) {
        if (op.code == peach_filter_ops::kDropShadow && &op == &record->ops.back() &&
            op.in[3] == 0 && !(ints(slot)[kPaintBits] & kPaintClip)) {
            if (std::any_of(op.in + 4, op.in + 8, [](double channel) {
                    return channel < 0 || channel > 1;
                })) return false;
            shadow[0] = op.in[1];
            shadow[1] = op.in[2];
            std::copy_n(op.in + 4, 4, shadow + 2);
            break;
        }
        if (!peach_filter_ops::colorMatrix(op.in, matrix)) return false;
        chain = SkColorFilters::Compose(SkColorFilters::Matrix(matrix), std::move(chain));
    }
    auto* srgb = sk_srgb_singleton();
    const SkColor4f source{fill[0], fill[1], fill[2], fill[3]};
    const SkColor4f filtered = chain ? chain->filterColor4f(source, srgb, srgb) : source;
    if (!std::all_of(filtered.vec(), filtered.vec() + 4, [](float channel) {
            return channel >= 0 && channel <= 1;
        })) return false;
    std::copy_n(filtered.vec(), 4, result);
    return true;
}

// a surface going away takes the material targets made beside it
extern "C" void peach_material_dispose(double parent) {
    SkSurface* surface = peach::lanePointer<SkSurface>(parent);
    variableBlur.dispose(surface);
    if (backdropGroups.erase(surface) > 0) ++backdropGroupVersion;
}

namespace peach_paint {

void preparePaintDecorations(int slot);

void preparePaintFilter(int slot, bool dark) {
    using namespace peach_filter_ops;
    const auto& ops = peach_style_store::effectRecord(slot).filterOps;
    if (slot >= static_cast<int>(filters.size())) {
        if (ops.empty()) return;
        filters.resize(slot + 1);
    }
    FilterRecord& record = filters[slot];
    if (record.css) return;
    record = {.foregroundWhiteMix = record.foregroundWhiteMix};
    if (ops.empty()) return;
    record.active = true;
    record.dark = dark;
    const auto* key = styleFacts(slot).key(paintField("_filter"));
    record.lane = key && (key->flags & kKeyLane);
    for (const auto& op : ops) {
        const int code = static_cast<int>(op[0]);
        record.localOnly |= code == kDropShadow || code == kOpaqueBlur || code == kMetal ||
            code == kWireframe;
        record.opaque |= code == kOpaqueBlur;
        if (code == kBlur) record.dynamicSigma |= record.lane || op[1] < 0;
        if (code == kMetal) {
            record.metal = true;
            record.metalEnabled |= op[1] != 0;
        }
        float matrix[20];
        if ((code == peach_filter_ops::kMatrix || code == kInvert || code == kContrast) &&
            colorMatrix(op.data(), matrix) &&
            (matrix[4] != 0 || matrix[9] != 0 || matrix[14] != 0 || matrix[19] != 0))
            record.unbounded = true;
    }
}

sk_sp<SkRuntimeEffect> uiMaterialEffect() {
    static const sk_sp<SkRuntimeEffect> effect = [] {
        const char* source =
    R"(uniform shader backdrop;uniform float4 curve;uniform float amount;uniform float saturation;uniform float brightness;uniform float4 tint;
float f(float t){float u=1.-t;return dot(curve,float4(u*u*u,3.*u*u*t,3.*u*t*t,t*t*t));}
half4 main(float2 p){half4 s=backdrop.eval(p);float3 c=s.rgb;float l=dot(c,float3(.2126,.7152,.0722));float v=f(l);c=mix(c,float3(v),amount);l=mix(l,v,amount);c=l+saturation*(c-l)+brightness;if(tint.a>0.)c=clamp(c,0.,1.);return half4(mix(c,tint.rgb,tint.a),s.a);})";
        auto [made,error] = SkRuntimeEffect::MakeForShader(SkString(source));
        if (!made || made->uniformSize() != kMaterialRecipe * sizeof(float))
            peach_fatal("the material effect does not take its recipe");
        return made;
    }();
    return effect;
}

// the slot's material record from its style: a plain backdrop blur, a uikit
// material, a variable blur, and a backdrop group member's capture. false
// when the style asks for none
bool readPaintMaterial(int slot) {
    using namespace peach_scene;
    const double sigma = peach_style_store::backdropSigma(slot);
    const uint32_t pbits = styleFacts(slot).policyBits;
    const bool blurs = sigma > 0;
    auto* existingMat = materialRecord(slot);
    if (!blurs && !(pbits & (kPolicyBackdropGroupCapture | kPolicyTenantBlur)) &&
        (!existingMat || !(existingMat->flags & kMaterialVariable)))
        return false;
    const auto& material = policyStyle(slot,"_uiBlurMaterial");
    const auto& light = material.get("light");
    const auto& dark = material.get("dark");
    const auto& matrix = material.get("colorMatrix");
    const auto& variable = material.get("variableBlur");
    const auto* radiusKey = styleFacts(slot).key(paintField("borderRadius"));
    const auto& inset = policyStyle(slot,"_backdropSampleInsetX");
    const auto& capture = policyStyle(slot,"_backdropGroupCapture");
    const bool captures = (nodeFacts(slot).flags & kNodeLiveCapture) && capture.kind == kString &&
        !capture.text.empty();
    const bool plain = !material.truthy();
    const bool usesVariableBlur = blurs && !plain && variable.truthy();
    if (!usesVariableBlur && existingMat && (existingMat->flags & kMaterialVariable)) {
        if (!variableBlurs.empty()) variableBlurs.erase(slot);
        existingMat->flags &= ~kMaterialVariable;
    }
#ifdef PEACH_GUEST
    constexpr bool tenant = false;
#else
    const bool tenant = peach_tenant_blur::read(slot);
#endif
    if (!blurs && !captures && !tenant) return false;
    const auto appearance = [](const PaintValue& value) {
        const auto& plate = value.get("plateColor");
        return value.get("fillDarken").kind == kNumber && value.get("fillLighten").kind == kNumber &&
            value.get("fillNormal").kind == kNumber && value.get("plateOpacity").kind == kNumber &&
            plate.kind == kArray && plate.elements.size() == 3;
    };
    const auto& mask = variable.get("radiusMaskHex");
    const auto& group = variable.get("backdropGroup");
    const auto& factor = variable.get("captureFactor");
    if (usesVariableBlur) {
        if (mask.kind != kString || mask.text.size() != 768 ||
            mask.text.find_first_not_of("0123456789abcdef") != std::string::npos ||
            matrix.kind != kArray || matrix.elements.size() != 20 ||
            variable.get("radius").kind != kNumber || variable.get("fillRadius").kind != kNumber ||
            !appearance(variable.get("light")) || !appearance(variable.get("dark")) ||
            (factor.defined() && factor.kind != kNull && factor.kind != kNumber) ||
            (group.defined() && group.kind != kNull && group.kind != kString))
            peach_fatal("variable blur requires a 384-sample radius mask and a 4x5 color matrix");
    } else if (blurs && !plain &&
        (light.kind != kArray || light.elements.size() != kMaterialRecipe || dark.kind != kArray ||
         dark.elements.size() != kMaterialRecipe ||
         (matrix.defined() && (matrix.kind != kArray || matrix.elements.size() != 20))))
        peach_fatal("a blur material without its recipe");
    auto& record = ensureMaterialRecord(slot);
    record.lastOutputImageId = 0;
    record.effect = uiMaterialEffect();
    record.colorFilter = nullptr;
    record.captureOnly = !blurs;
    record.capture = captures ? capture.text : std::string();
    record.group.clear();
    record.insetX = inset.truthy() ? inset.numericValue() : 0;
    const double radius = plain && !radiusKey
        ? peach_style_store::borderBox(slot, policyContext.dark).radii[0]
        : policyStyle(slot,"borderRadius").numericValue();
    record.radius = std::isfinite(radius) ? radius : 0;
    record.laneRadius = radiusKey && (radiusKey->flags & kKeyLane);
    record.unevenCorners = !std::isfinite(radius) && paintHasRadius(slot);
    const int capturing = !captures ? 0 :
        policyKind(slot,"scrollview") ? kMaterialCapture | kMaterialScroll : kMaterialCapture;
    if (!blurs) {
        record.lightSigma = record.darkSigma = record.amount = 0;
        record.flags = capturing;
        return true;
    }
    if (plain) {
        record.lightSigma = record.darkSigma = sigma;
        record.amount = 100;
        record.flags = kMaterialBlur | capturing;
        return true;
    }
    record.lightSigma = material.get("lightSigma").numericValue();
    record.darkSigma = material.get("darkSigma").numericValue();
    record.amount = material.get("amount").numericValue();
    record.flags = (policyText(material.get("tileMode"),"mirror") ? kMaterialMirror : 0) |
        (material.get("sampleWithinBounds").truthy() ? kMaterialWithinBounds : 0) |
        (matrix.truthy() ? kMaterialColorMatrix : 0) | capturing;
    FilledClip clip;
    if (!record.insetX && (record.flags & kMaterialWithinBounds) &&
        policyStyle(slot,"_backdropSampleClipInset").truthy() && filledRoundedClip(slot, clip))
        record.insetX = clip.top ? jsMax(clip.radii[0], clip.radii[1])
                                 : jsMax(clip.radii[2], clip.radii[3]);
    if (usesVariableBlur) {
        record.flags |= kMaterialVariable;
        if (group.kind == kString) record.group = group.text;
        auto& blur = variableBlurs[slot];
        blur.factor = factor.kind == kNumber ? factor.number : 2;
        blur.radius = variable.get("radius").number;
        blur.fillRadius = variable.get("fillRadius").number;
        blur.clipInset = policyStyle(slot,"_backdropSampleClipInset").truthy();
        const auto fill = [](const PaintValue& value, double* out) {
            out[0] = value.get("fillDarken").number;
            out[1] = value.get("fillLighten").number;
            out[2] = value.get("fillNormal").number;
            out[3] = value.get("plateOpacity").number;
            for (int i = 0; i < 3; ++i) out[4 + i] = value.get("plateColor").elements[i].numericValue();
        };
        fill(variable.get("light"),blur.light);
        fill(variable.get("dark"),blur.dark);
        for (int i = 0; i < 20; ++i) blur.matrix[i] = matrix.elements[i].numericValue();
        const bool maskFill = variable.get("maskFill").truthy();
        if (blur.maskHex != mask.text || blur.maskFill != maskFill) {
            const auto nibble = [](char digit) { return digit <= '9' ? digit - '0' : digit - 'a' + 10; };
            auto pixels = SkData::MakeUninitialized(384 * 4);
            auto* rgba = static_cast<uint8_t*>(pixels->writable_data());
            for (int i = 0; i < 384; ++i) {
                rgba[i * 4] = nibble(mask.text[i * 2]) * 16 + nibble(mask.text[i * 2 + 1]);
                rgba[i * 4 + 1] = maskFill ? rgba[i * 4] : 255;
                rgba[i * 4 + 2] = 0;
                rgba[i * 4 + 3] = 255;
            }
            auto image = SkImages::RasterFromData(
                SkImageInfo::Make(1, 384, kRGBA_8888_SkColorType, kPremul_SkAlphaType), pixels, 4);
            if (!image) peach_fatal("variable blur radius mask unavailable");
            blur.maskImage = image;
            blur.mask = peach_uikit_glass::clampLinear(image);
            blur.maskHex = mask.text;
            blur.maskFill = maskFill;
        }
        return true;
    }
    for (int i = 0; i < kMaterialRecipe; ++i) {
        record.light[i] = light.elements[i].numericValue();
        record.dark[i] = dark.elements[i].numericValue();
    }
    for (int i = 0; i < 20; ++i)
        record.colorMatrix[i] = matrix.kind == kArray ? matrix.elements[i].numericValue() : 0;
    record.colorFilter = (record.flags & kMaterialColorMatrix) ? SkColorFilters::Matrix(record.colorMatrix) : nullptr;
    return true;
}

bool preparePaintMaterial(int slot) {
    if (!readPaintMaterial(slot)) return false;
    retainedChanged(slot);
    return true;
}

}  // namespace peach_paint
