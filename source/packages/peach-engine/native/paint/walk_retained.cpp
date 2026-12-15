#include "walk_internal.h"
#include <array>

using namespace peach_walk;
using namespace peach_scene;

namespace peach_walk {


void releaseStill(RetainedPaint& record) {
    motionBytes -= record.still.bytes;
    record.still = {};
    record.stillKey = {};
}

std::vector<std::unique_ptr<peach_backdrop::Key>> stillKeyStack;
size_t stillKeyDepth = 0;
struct StillKeyScope {
    peach_backdrop::Key& key;
    StillKeyScope() : key(acquire()) {}
    ~StillKeyScope() { stillKeyDepth--; }
    static peach_backdrop::Key& acquire() {
        const size_t depth = stillKeyDepth++;
        if (depth >= stillKeyStack.size())
            stillKeyStack.push_back(std::make_unique<peach_backdrop::Key>());
        return *stillKeyStack[depth];
    }
};

// retain the original destination pixels: a scratch surface can choose a
// different path coverage even at the same matrix. the backdrop key protects
// the source-over result before its device pixels replace the destination.
bool stillDraw(Walk& walk, SkCanvas* canvas, RetainedPaint& record) {
    if (record.live) return false;
    SkCanvas* device = peach_recorded::ProgramCanvas::target(canvas);
    StillKeyScope keyScope;
    peach_backdrop::Key& key = keyScope.key;
    peach_backdrop::Key::readInto(key, device, record.slot, 0, 0, false);
    // a destination that changes under a still picture every frame would be
    // snapshotted every frame and never blitted: its pixels are kept only once
    // the same destination holds for a second frame
    if (!record.stillKey.matches(key)) {
        if (record.still.image) releaseStill(record);
        record.stillKey.copyFrom(key, false);
        record.stillFrames = 1;
    }
    if (!key.valid || !key.matrix.isScaleTranslate()) return false;
    const SkIRect pixels = key.pixels(record.bounds.left(), record.bounds.top(),
                                      record.bounds.right(), record.bounds.bottom());
    if (pixels.isEmpty()) return false;
    if (!record.still.image) {
        if (record.stillFrames < 2) return false;
        const double estimate = 4.0 * pixels.width() * pixels.height();
        if (pixels.width() > hosts.params.maxSidePx || pixels.height() > hosts.params.maxSidePx ||
            !backings.makeRoom(estimate, motionMaxBytes))
            return false;
        peach_replay::observe(canvas, record.slot, "retained-picture", record.picture);
        canvas->drawPicture(record.picture);
        sk_sp<SkImage> image = peach_backdrop::snapshot(device, pixels);
        if (!image) return true;
        const double bytes = peach_backdrop::bytes(image.get());
        if (!backings.makeRoom(bytes, motionMaxBytes)) return true;
        record.still.image = std::move(image);
        record.still.bytes = bytes;
        record.stillKey.copyFrom(key, true);
        record.stillPixels = pixels;
        motionBytes += bytes;
        if (walk.retainedStats) {
            walk.retainedStats[6]++;
            walk.retainedStats[7] += bytes;
        }
        return true;
    }
    peach_backdrop::blit(device, record.still.image.get(), record.stillPixels);
    return true;
}

// a slot's records, one for each walk flag set that draws it. a frame visits a
// slot under more than one set (its own walk and a pass over the same content),
// and one record per slot made each pass rebuild the other's every frame
std::vector<std::vector<std::shared_ptr<RetainedPaint>>> retainedPaints;
double lastRetainedStats[kCensusStats] = {};

bool abiClassifiesImage(int slot) {
#if defined(PEACH_CORE_ABI)
    return (ints(slot)[kFlags] & kImageNode) &&
           !peach_paint::nodeFacts(slot).clientInputs && !peach_core_scene::sceneImported(slot);
#else
    return false;
#endif
}

// a box or a layer host classifies from itself, its ancestors (the path
// generation) and its child count, which a link or unlink marks on it;
// descendants change only what its children draw, and a host's layer judges
// those itself. a leaf or a masked view reads its subtree.
void classifyNative(const Walk& walk, int slot, double pathGen) {
    if (abiClassifiesImage(slot)) return;
    const auto previous = peach_paint::classificationContext;
    // a node javascript authors reads frame context and the canvaskit version
    // its leaf records build against
    const bool client = kClientPaintWalk && peach_paint::nodeFacts(slot).clientInputs;
    auto& policy = peach_paint::policyContext;
    const bool dark = policy.dark, android = policy.android, noBackdrop = policy.noBackdrop;
    policy.dark = (static_cast<int64_t>(walk.paintEpoch) & 1) != 0;
    policy.android = walk.android;
    policy.noBackdrop = walk.flags & kWalkNoBackdrop;
    const double* values = doubles(slot);
    peach_paint::classificationContext = {client ? previous.flags : 0, walk.paintEpoch,
        std::max({walk.floor, pathGen, values[kSelfGen], values[kSubGen]}),
        walk.fontGeneration, client ? previous.ckVersion : 0, walk.dpr};
    peach_paint_classify(slot);
    peach_paint::classificationContext = previous;
    policy.dark = dark;
    policy.android = android;
    policy.noBackdrop = noBackdrop;
}

bool classificationCurrent(const Walk& walk, int slot, double pathGen) {
#ifdef PEACH_CORE_ABI
    // core transactions publish their paint kind and bits before the walk.
    // imported scene nodes still use the portable paint classifier.
    if (!peach_core_scene::sceneImported(slot)) return true;
#endif
    if (ints(slot)[kTextRole] == kTextFragment) return true;
#if defined(PEACH_CORE_ABI)
    // abi text keeps the paint kind chosen by its text layout.
    if ((ints(slot)[kFlags] & kTextNode) && !peach_paint::nodeFacts(slot).clientInputs) return true;
#endif
    if (abiClassifiesImage(slot)) return true;
    const int kind = ints(slot)[kPaintKind];
    const double* d = doubles(slot);
    const bool box = kind == kKindBox || kind == kKindSkip || kind == kKindHost;
    const double stamp = paintClassificationStamp(d);
    return peach_paint::nodeFacts(slot).classifiedDark == bool(static_cast<int64_t>(walk.paintEpoch) & 1) &&
        stamp >= d[box ? kSelfGen : kSubGen] && stamp >= pathGen && stamp >= walk.floor &&
        !(peach_paint::shadowBackdropWatched(slot) && peach_paint::policySamplesBackdrop(slot, true));
}

static const OverviewCache* retainedOverview(int slot, int flags) {
    if (static_cast<size_t>(slot) >= retainedPaints.size()) return nullptr;
    for (const auto& record : retainedPaints[slot])
        if (record->key[13] == (flags & ~kRetainedFrameFlags)) return record->overview.get();
    return nullptr;
}

bool retainedStatic(const Walk& walk, int slot, double pathGen) {
    if (walk.pathAlpha != 1 || mirrorChildren(slot) || peach_paint::surfaceFrameDraws(slot)) return false;
    const int32_t* i = ints(slot);
    const double* d = doubles(slot);
    if (!classificationCurrent(walk, slot, pathGen)) return false;
    // a moving child stays live in its parent, but can replay its own overview.
    if (isChildMoving(slot) && (walk.retaining || !retainedOverview(slot, walk.flags)))
        return false;
    if (peach_animation::drivesSlot(slot) || presentedSite(slot) ||
        peach_classic_layout::active(slot) || stretches(slot) ||
        peach_paint::nodeFacts(slot).displaced || peach_style_store::backdropRecord(slot).warp ||
        peach_paint::nodeFacts(slot).noteScale == peach_paint::CanvasNoteScale::anchor ||
        peach_paint::nodeFacts(slot).canvasOutline ||
        peach_paint::refreshShows(slot))
        return false;
    if (i[kFlags] & (kPresentedBox | kStickyHeader | kHoisted | kZDynamic |
                     kSourceLayerProjection | kPortalHost))
        return false;
    if ((i[kFlags] & kHoistHost) && peach_paint::hasFabricHoistMembers(slot))
        return false;
    const int bits = i[kPaintBits];
    if (bits & (kPaintGlass | kPaintMaterial | kPaintBlendLayer | kPaintMixBlend)) return false;
    // backdrop membership can activate while an ancestor replays its paint program.
    if (peach_paint::styleFacts(slot).policyBits & peach_paint::kPolicyBackdropGroupCapture) return false;
    // a glass rim sizes its feather from the matrix it draws under
    if (filterRecord(slot) || glassEdge(slot) || peach_glass_container::live(slot) ||
        peach_paint::nodeFacts(slot).flatten == kFlattenWarp) return false;
    if ((bits & kPaintLayer) && d[kOpacity] < 1) return false;
    if (drawsIndicatorInWalk(slot) ||
        (slot < static_cast<int>(fadingEdges.size()) && fadingEdges[slot].edges)) return false;
    if (slot < static_cast<int>(inks.size()) && inks[slot].glass >= 0) return false;
    if (slot < static_cast<int>(shadows.size())) {
        if ((bits & kPaintShadow) && peach_paint::canvasProps(slot).rimShadowZoom > 0) return false;
        for (const ShadowOp& op : shadows[slot])
            if (op.kind == kShadowElevation) return false;
    }
    if (castsFromSilhouette(slot) || peach_paint::nodeFacts(slot).backface ||
        peach_paint::shadowBackdropWatched(slot) || peach_paint::surfaceFrameDraws(slot))
        return false;
    // scrolling content replays live, so its offset does not rebuild ancestor programs
    if ((i[kFlags] & kVerticalScroll) || d[kScrollX] != 0) return false;
    // a field draws its selection handles from its text's live record
    if (peach_text_input::isField(slot) ||
        (i[kPaintKind] != kKindText && peach_text_input::ownsString(slot) &&
         !(textCurrent(walk, slot) && !texts[slot]->direct)))
        return false;
    switch (i[kPaintKind]) {
        case kKindBox:
        case kKindSkip: return true;
        case kKindHost: return autoRetainedGpu(walk, slot);
        case kKindText: return textCurrent(walk, slot) && !texts[slot]->direct;
        case kKindImage:
            return imageCurrent(walk, slot) &&
                !(static_cast<int>(images[slot]->lanes[peach_image_paint::kFlags]) &
                  peach_image_paint::kLive);
        case kKindPicture: return pictureCurrent(walk, slot);
        default: return false;
    }
}

[[clang::noinline]] void ensureAnalyticPicture(const Walk& walk, RetainedPaint& record) {
    if (record.analyticPicture || ints(record.slot)[kTag] != record.key[0] ||
        ints(record.slot)[kPaintKind] == kKindSkip)
        return;
    SkPictureRecorder recorder;
    static SkRTreeFactory analyticBounds;
    const int recFlags = static_cast<int>(record.key[13]);
    Walk compiling = walk;
    compiling.canvas = recorder.beginRecording(
            SkRect::MakeLTRB(-1e6f, -1e6f, 1e6f, 1e6f), &analyticBounds);
    compiling.flags = recFlags | kWalkNoViewportCull;
    compiling.retainedFlags = recFlags;
    compiling.retaining = true;
    compiling.retainedLive = 0;
    compiling.retainedStatic = 0;
    compiling.retainedMoved = false;
    compiling.retainedMovedBounds = SkRect::MakeEmpty();
    compiling.retainedViewport = false;
    compiling.drawn = 0;
    compiling.collect = false;
    compiling.scissored = false;
    compiling.damage = nullptr;
    Walk* savedWalk = retainedWalk;
    retainedWalk = &compiling;
    const auto imageBase = paintedImages.size();
    const bool savedForce = peach_box::gForceAnalyticSquircle;
    const bool savedTrack = peach_box::gTrackRecordedSquircle;
    peach_box::gForceAnalyticSquircle = true;
    peach_box::gTrackRecordedSquircle = false;
    paintBox(compiling, record.slot, record.key[7], record.key[8], record.key[9],
             record.key[10], nullptr, record.key[2], ints(record.slot)[kPaintKind]);
    peach_box::gForceAnalyticSquircle = savedForce;
    peach_box::gTrackRecordedSquircle = savedTrack;
    paintedImages.resize(imageBase);
    retainedWalk = savedWalk;
    if (!compiling.retainedLive) record.analyticPicture = recorder.finishRecordingAsPicture();
}

void drawRetained(Walk& walk, SkCanvas* canvas, RetainedPaint& record, bool account,
                  double dx, double dy, double dtx, double dty) {
    if (!walk.retaining && record.hasProgram() && record.hasCullBounds && !scrollRaster &&
        !(walk.flags & (kWalkPrewarm | kWalkRecording | kWalkNoViewportCull))) {
        const double* sd = doubles(record.slot);
        if (ints(record.slot)[kTag] == record.key[0] && sd[kBoundsGen] == record.cullBoundsGen) {
            const SkMatrix matrix = canvas->getTotalMatrix();
            const SkIRect device = walk.scissored
                                           ? SkIRect::MakeSize(canvas->getBaseLayerSize())
                                           : canvas->getDeviceClipBounds();
            const int margin = std::max(1, static_cast<int>(std::ceil(walk.dpr)));
            SkRect local;
            bool inverted = false;
            if (matrix.isScaleTranslate() && matrix.getScaleX() > 0 && matrix.getScaleY() > 0) {
                const float invSx = 1.0f / matrix.getScaleX();
                const float invSy = 1.0f / matrix.getScaleY();
                const float tx = matrix.getTranslateX();
                const float ty = matrix.getTranslateY();
                local = SkRect::MakeLTRB(
                        (device.left() - margin - tx) * invSx, (device.top() - margin - ty) * invSy,
                        (device.right() + margin - tx) * invSx, (device.bottom() + margin - ty) * invSy);
                inverted = true;
            } else if (SkMatrix inverse; !matrix.hasPerspective() && matrix.invert(&inverse)) {
                local = inverse.mapRect(SkRect::Make(device.makeOutset(margin, margin)));
                inverted = true;
            }
            if (inverted) {
                const float ox = static_cast<float>(dx), oy = static_cast<float>(dy);
                if (record.cullBounds.right() + ox <= local.left() ||
                    record.cullBounds.left() + ox >= local.right() ||
                    record.cullBounds.bottom() + oy <= local.top() ||
                    record.cullBounds.top() + oy >= local.bottom()) {
                    walk.unrecorded++;
                    return;
                }
            }
        }
    }
    peach_replay::Scope observation(walk.frameMs, record.slot,
                                  !walk.retaining && !(walk.flags & kWalkRecording));
    SkAutoCanvasRestore placement(canvas, dx != 0 || dy != 0);
    const double savedTx = walk.retainedTx, savedTy = walk.retainedTy;
    struct RestorePlacement {
        Walk& walk;
        double x, y;
        ~RestorePlacement() { walk.retainedTx = x; walk.retainedTy = y; }
    } restorePlacement{walk, savedTx, savedTy};
    if (dx != 0 || dy != 0) canvas->translate(static_cast<SkScalar>(dx), static_cast<SkScalar>(dy));
    walk.retainedTx += dx + dtx;
    walk.retainedTy += dy + dty;
    if (!walk.retaining && account) {
        walk.drawn += record.nodes;
        walk.unrecorded++;
        for (int image : record.images) {
            paintedImages.push_back(image);
        }
    }
    // a program holding motion-placed descendants repaints exactly at settle
    if (!walk.retaining && record.moved && (walk.flags & kWalkAppMotion))
        noteMotion(canvas, walk.damageId, walk.dpr, record.movedBounds.left(),
                   record.movedBounds.top(), record.movedBounds.width(),
                   record.movedBounds.height());
    if (!record.directChildren.empty()) {
        const auto recording = peach_recorded::canvases.find(canvas);
        if (recording != peach_recorded::canvases.end()) {
            recording->second.live = true;
            for (const auto& child : record.directChildren) canvas->drawDrawable(child.get());
            return;
        }
        peach_recorded::PooledProgramCanvas forwarding(canvas);
        drawDirectChildren(walk, canvas, *forwarding.canvas, record);
        return;
    }
    if (record.program) {
        peach_recorded::draw(canvas, record.program.get());
        return;
    }
    if (!record.picture) return;
    const SkMatrix matrix = canvas->getTotalMatrix();
    bool moved = false;
    if (!walk.retaining) {
        moved = record.hasMatrix && record.lastMatrix != matrix;
        record.lastMatrix = matrix;
        record.hasMatrix = true;
        if (moved && (walk.flags & kWalkAppMotion)) {
            if (record.motionFrames < 2) ++record.motionFrames;
        } else if (!moved && !(walk.flags & kWalkAppMotion)) {
            record.motionFrames = 0;
        }
    }
    // another view's motion must not change a stationary picture's coverage.
    // a picture holding live nodes keeps them composited on the frame's own
    // canvas, as core animation composites sublayers apart from a backing
    // store: rastered offscreen, their hosts would settle under that matrix
    const bool liveDraw = !walk.retaining && !scrollRaster && !(walk.flags & kWalkRecording);
    bool directGpuLeaf = false;
    if ((walk.flags & kWalkGpuBacked) && record.slot >= 0) {
        const int32_t* si = ints(record.slot);
        if (si[kTag] == record.key[0] && si[kFirstChild] < 0) {
            const int bits = si[kPaintBits];
            // a single gpu-textured image or plain fill quad draws directly in the active pass
            // without allocating an offscreen BackingStore render pass and texture copy
            if (record.kind == kKindImage && !(bits & kPaintShadow))
                directGpuLeaf = true;
            else if (record.kind == kKindBox && record.nodes == 1 &&
                     !(bits & (kPaintShadow | kPaintBorder | kPaintOutline)))
                directGpuLeaf = true;
        }
    }
    const bool motion = liveDraw && !directGpuLeaf && (walk.flags & kWalkAppMotion) &&
                        !record.live &&
                        ((moved && record.motionFrames >= 2) ||
                         backingInMotion(walk, record.picture));
    if (motion && !matrix.hasPerspective()) {
        if (backingDraw(walk, record.slot, record.picture, record.bounds, 0, 0)) {
            if (walk.retainedStats) walk.retainedStats[3]++;
            return;
        }
    } else if (liveDraw) {
        if (backings.setMotion(walk.canvas, record.picture, walk.dpr, false))
            peach_backdrop::bumpSubtreeDataGen(record.slot);
    }
    // gpu-backed walks replay static pictures directly into the active pass;
    // stillDraw's destination snapshot splits the render pass and costs a
    // full backdrop-dependency key check per stationary picture during motion.
    if (!walk.retaining && !scrollRaster) {
        if ((walk.flags & kWalkGpuBacked) || moved || !(walk.flags & kWalkAppMotion) || motion) {
            record.stillFrames = 0;
            if (record.still.image) releaseStill(record);
            else if (record.stillKey.valid) record.stillKey = {};
        } else {
            record.stillFrames++;
            if (stillDraw(walk, canvas, record)) {
                if (walk.retainedStats) walk.retainedStats[3]++;
                return;
            }
        }
    }
    if (!walk.retaining && walk.retainedStats) walk.retainedStats[2]++;
    SkPicture* drawn = record.picture.get();
#ifdef SK_GRAPHITE
    const bool canAnalytic = (walk.flags & kWalkGpuBacked) && canvas->recorder();
#else
    const bool canAnalytic = canvas->getSurface() != nullptr;
#endif
    if (!walk.retaining && canAnalytic &&
        !(walk.flags & (kWalkRecording | kWalkBakedPass)) &&
        std::isfinite(record.squircleRadius) && record.squircleRadius > 0 &&
        matrix.isScaleTranslate()) {
        const double scale = std::max(std::abs(static_cast<double>(matrix.getScaleX())),
                                      std::abs(static_cast<double>(matrix.getScaleY())));
        if (peach_box::squircleFitsAnalyticScale(record.squircleRadius, scale)) {
            if (!record.analyticPicture) ensureAnalyticPicture(walk, record);
            if (record.analyticPicture) drawn = record.analyticPicture.get();
        }
    }
    if (ints(record.slot)[kTag] == record.key[0])
        peach_replay::observe(canvas, record.slot, "retained-picture",
                              drawn == record.analyticPicture.get() ? record.analyticPicture
                                                                    : record.picture);
    canvas->drawPicture(drawn);
}

struct OverviewAnchor;
struct OverviewOverlay;
struct OverviewItem;
class RetainedDraw final : public peach_recorded::WalkDrawable {
public:
    uint8_t walkKind() const override { return peach_recorded::kWalkDrawableRetained; }
    friend bool inspectOverviewDrawable(Walk&, peach_recorded::WalkDrawable*, double,
                                        double, double, double, double, int, uint32_t,
                                        OverviewItem&, std::vector<int32_t>&,
                                        std::vector<int32_t>&, std::vector<OverviewAnchor>&,
                                        std::vector<OverviewOverlay>&);
    friend void drawOverviewStaticItem(Walk&, peach_recorded::WalkDrawable*, SkCanvas*,
                                       peach_recorded::ProgramCanvas&,
                                       const std::vector<OverviewOverlay>&, uint32_t, uint32_t);
    RetainedDraw(std::shared_ptr<RetainedPaint> record, bool account, double dx, double dy,
                 double dtx, double dty)
        : fRecord(std::move(record)), fAccount(account), fDx(dx), fDy(dy), fDtx(dtx), fDty(dty) {}
    bool dispatchDirect(SkCanvas* target, peach_recorded::ProgramCanvas& pc) override {
        if (!retainedWalk) return false;
        Walk& walk = *retainedWalk;
        RetainedPaint& record = *fRecord;
        if (!walk.retaining && record.hasProgram() && record.hasCullBounds && !scrollRaster &&
            !(walk.flags & (kWalkPrewarm | kWalkRecording | kWalkNoViewportCull))) {
            const double* sd = doubles(record.slot);
            if (ints(record.slot)[kTag] == record.key[0] && sd[kBoundsGen] == record.cullBoundsGen) {
                SkRect local1, localDpr;
                if (pc.localCullBounds(target, walk.scissored, walk.dpr, local1, localDpr)) {
                    const float ox = static_cast<float>(fDx), oy = static_cast<float>(fDy);
                    if (record.cullBounds.right() + ox <= localDpr.left() ||
                        record.cullBounds.left() + ox >= localDpr.right() ||
                        record.cullBounds.bottom() + oy <= localDpr.top() ||
                        record.cullBounds.top() + oy >= localDpr.bottom()) {
                        walk.unrecorded++;
                        return true;
                    }
                }
            }
        }
        if (walk.retaining || !record.hasProgram()) return false;
        peach_replay::Scope observation(walk.frameMs, record.slot,
                                      !(walk.flags & kWalkRecording));
        peach_recorded::ProgramCanvas::TranslateScope translateScope(pc, fDx, fDy);
        const double savedTx = walk.retainedTx, savedTy = walk.retainedTy;
        walk.retainedTx += fDx + fDtx;
        walk.retainedTy += fDy + fDty;
        if (fAccount) {
            walk.drawn += record.nodes;
            walk.unrecorded++;
            for (int image : record.images) {
                paintedImages.push_back(image);
            }
        }
        if (record.moved && (walk.flags & kWalkAppMotion))
            noteMotion(target, walk.damageId, walk.dpr, record.movedBounds.left(),
                       record.movedBounds.top(), record.movedBounds.width(),
                       record.movedBounds.height());
        SkCanvas* previous = walk.canvas;
        walk.canvas = target;
        if (!record.directChildren.empty()) {
            drawDirectChildren(walk, target, pc, record);
        } else {
            pc.drawNested(record.program.get());
        }
        walk.canvas = previous;
        walk.retainedTx = savedTx;
        walk.retainedTy = savedTy;
        return true;
    }
private:
    SkRect onGetBounds() override {
        return fRecord->bounds.makeOffset(static_cast<float>(fDx), static_cast<float>(fDy));
    }
    void onDraw(SkCanvas* canvas) override {
        if (!retainedWalk) peach_fatal("a retained draw escaped its paint walk");
        SkCanvas* previous = retainedWalk->canvas;
        retainedWalk->canvas = canvas;
        drawRetained(*retainedWalk, canvas, *fRecord, fAccount, fDx, fDy, fDtx, fDty);
        retainedWalk->canvas = previous;
    }
    std::shared_ptr<RetainedPaint> fRecord;
    bool fAccount;
    double fDx, fDy, fDtx, fDty;
};



class LiveRetainedDraw final : public peach_recorded::WalkDrawable {
public:
    uint8_t walkKind() const override { return peach_recorded::kWalkDrawableLive; }
    friend bool inspectOverviewDrawable(Walk&, peach_recorded::WalkDrawable*, double,
                                        double, double, double, double, int, uint32_t,
                                        OverviewItem&, std::vector<int32_t>&,
                                        std::vector<int32_t>&, std::vector<OverviewAnchor>&,
                                        std::vector<OverviewOverlay>&);
    LiveRetainedDraw(const Walk& walk, int slot, double x, double y, double tx, double ty,
                     double pathGen)
        : fSlot(slot), fTag(ints(slot)[kTag]), fX(x), fY(y),
          fTx(tx - walk.retainedTx), fTy(ty - walk.retainedTy),
          fPathGen(pathGen), fAlpha(walk.pathAlpha), fFlags(walk.retainedFlags),
          fScheme(walk.scheme) {
        const auto p = peach_paint::projectedPlacement(slot);
        fX -= p.x;
        fY -= p.y;
    }
    bool dispatchDirect(SkCanvas* target, peach_recorded::ProgramCanvas& pc) override {
        if (!retainedWalk) return false;
        if (ints(fSlot)[kTag] != fTag) return true;
        Walk& walk = *retainedWalk;
        const auto& facts = peach_paint::nodeFacts(fSlot);
        const auto& cprops = peach_paint::canvasProps(fSlot);
        const bool isAnchor = facts.noteScale == peach_paint::CanvasNoteScale::anchor;
        if (isAnchor && overviewRasterizing) {
            walk.unrecorded++;
            return true;
        }
        const double camScale = isAnchor ? walkCameraScale(walk, fSlot) : 0;
        if (isAnchor && cprops.anchorOpacity(camScale) == 0) {
            walk.unrecorded++;
            return true;
        }
        const int liveFlags = (fFlags & ~kRetainedFrameFlags) | (walk.flags & kRetainedFrameFlags);
        if (scrollRaster || (liveFlags & (kWalkPrewarm | kWalkRecording | kWalkNoViewportCull)))
            return false;
        SkRect local1, localDpr;
        if (!pc.localCullBounds(target, walk.scissored, walk.dpr, local1, localDpr)) return false;
        const auto p = peach_paint::projectedPlacement(fSlot);
        const double x = fX + p.x, y = fY + p.y;
        bool outside = false;
        if (!isAnchor && !(overviewRasterizing && cprops.rimShadowZoom > 0) &&
            !hasViewportCullTransform(fSlot, ints(fSlot)[kFlags]) &&
            paintBounded(walk, fSlot)) {
            const double* d = doubles(fSlot);
            const bool presented = ints(fSlot)[kFlags] & kPresentedBox;
            outside = outsideClip(
                    x + d[presented ? kPresentedX : kX],
                    y + d[presented ? kPresentedY : kY],
                    d[presented ? kPresentedWidth : kWidth],
                    d[presented ? kPresentedHeight : kHeight],
                    {local1.left(), local1.top(), local1.right(), local1.bottom()});
        } else if (isAnchor && !(ints(fSlot)[kFlags] & kPresentedBox) && cprops.captionLift > 0 &&
                   camScale > 0) {
            const double* d = doubles(fSlot);
            const double nodeW = d[kWidth], nodeH = d[kHeight];
            if (nodeW > 0 && nodeH > 0) {
                const double nodeX = x + d[kX], nodeY = y + d[kY];
                const double* lm = d + kMatrix;
                const double scale = cprops.anchorScale(camScale);
                const double inv = 1.0 / scale;
                const double pad = 8.0 / camScale;
                if (lm[1] == 0 && lm[3] == 0 && lm[6] == 0 && lm[7] == 0 && lm[8] == 1) {
                    const double bx = nodeX + lm[2];
                    const double by = nodeY + lm[5] - cprops.anchorLift(scale) * inv;
                    outside = outsideClip(
                            bx - pad, by - pad, nodeW * inv + 2 * pad, nodeH * inv + 2 * pad,
                            {local1.left(), local1.top(), local1.right(), local1.bottom()});
                } else {
                    double m[9];
                    peach_scene::paintMatrix(fSlot, nodeX, nodeY, m);
                    Rect box;
                    if (projectedBounds(m, nodeX, nodeY, nodeW, nodeH, box)) {
                        outside = outsideClip(
                                box.x - pad, box.y - pad, box.w + 2 * pad, box.h + 2 * pad,
                                {local1.left(), local1.top(), local1.right(), local1.bottom()});
                    }
                }
            }
        } else if (isAnchor && !(ints(fSlot)[kFlags] & kPresentedBox) && cprops.minZoom == 0 &&
                   cprops.labelWidth < 0 && camScale > 0) {
            Rect local;
            if (anchorLocalBounds(fSlot, local)) {
                const double* d = doubles(fSlot);
                const double nodeX = x + d[kX], nodeY = y + d[kY];
                const double inv = 1.0 / cprops.anchorScale(camScale);
                double m[9];
                peach_scene::paintMatrix(fSlot, nodeX, nodeY, m);
                Rect box;
                if (projectedBounds(m, nodeX + local.x * inv, nodeY + local.y * inv,
                                    local.w * inv, local.h * inv, box)) {
                    const double pad = 24.0 / std::max(0.01, camScale);
                    outside = outsideClip(
                            box.x - pad, box.y - pad, box.w + 2 * pad, box.h + 2 * pad,
                            {local1.left(), local1.top(), local1.right(), local1.bottom()});
                }
            }
        }
        if (!outside) {
            // direct fast path for visible leaf canvas outlines and zero-shadow screen rims
            if (isAnchor || walk.retaining || walkTrace || tableRaster ||
                drawsWireframe() || walk.swiftUIOpacity < 1 || fAlpha < 1 ||
                target->isClipEmpty())
                return false;
#if defined(__APPLE__)
            if (peach_paint::cssBackdropCapture &&
                (peach_paint::cssBackdropCapture->image || peach_paint::cssBackdropCapture->failed))
                return false;
#endif
            const int32_t* i = ints(fSlot);
            const int bits = i[kPaintBits];
            const bool isCanvasOutline = facts.canvasOutline;
            const bool isScreenRim =
                    !isCanvasOutline && (bits & kPaintShadow) && cprops.rimShadowZoom > 0;
            if (!isCanvasOutline && !isScreenRim) return false;
            if (walk.excludedSlots && fSlot != walk.root &&
                std::binary_search(walk.excludedSlots->begin(), walk.excludedSlots->end(), fSlot))
                return true;
            if (walk.excluded &&
                std::binary_search(walk.excluded->begin(), walk.excluded->end(), fTag)) {
                walk.unrecorded++;
                return true;
            }
            if (i[kPaintKind] != kKindBox || i[kFirstChild] >= 0 ||
                i[kTextRole] == kTextFragment || peach_layout::inlineElided(fSlot) ||
                walk.preserveDepth || cssPreservesDepth(fSlot) || facts.backface)
                return false;
            const int nodeFlags = i[kFlags];
            if (nodeFlags & (kDisplayContents | kTransform | kTransformStyle | kPresentedBox |
                             kStickyHeader | kPortalView | kSourceLayerProjection |
                             kVerticalScroll))
                return false;
            if (!classificationCurrent(walk, fSlot, fPathGen)) return false;
            if (listRowMoving(fSlot)) return false;
            if (peach_paint::cssPaintProjection(fSlot).host >= 0 || mirrorChildren(fSlot) ||
                peach_paint::surfaceFrameDraws(fSlot) || peach_paint::refreshShows(fSlot))
                return false;
            const double* d = doubles(fSlot);
            if (d[kOpacity] != 1 || d[kZoomScale] != 0 || d[kScrollX] != 0) return false;
            if (facts.displaced || facts.gradientMask || facts.cssClip ||
                facts.cssBlendIsolation || facts.pixelSnapped || facts.flatten ||
                facts.coreAnimationLayer ||
                (facts.flags & (peach_paint::kNodeTextInput | peach_paint::kNodeTextContent |
                                peach_paint::kNodeExternalPaint)))
                return false;
            if (filterRecord(fSlot) || glassEdge(fSlot) || androidRipple(fSlot) ||
                androidSwitch(fSlot) || peach_glass_tint::at(fSlot) ||
                (!importedGlassContent.empty() && importedGlassContent.count(fSlot)) ||
                (!peach_glass_container::frames.empty() &&
                 peach_glass_container::container(fSlot)) ||
                drawsIndicatorInWalk(fSlot) ||
                (fSlot < static_cast<int>(fadingEdges.size()) && fadingEdges[fSlot].edges) ||
                (fSlot < static_cast<int>(inlineFragments.size()) &&
                 !inlineFragments[fSlot].empty()) ||
                (fSlot < static_cast<int>(inks.size()) && inks[fSlot].glass >= 0))
                return false;
            const double nodeX = x + d[kX], nodeY = y + d[kY];
            const double nodeW = d[kWidth], nodeH = d[kHeight];
            if (!(nodeW > 0 && nodeH > 0)) return false;
            if (peach_zoom::Backdrop backdrop;
                peach_zoom::backdropFor(fSlot, nodeW, nodeH, backdrop))
                return false;
            if (isCanvasOutline) {
                constexpr int outlineAllowedBits = kPaintAntialias | kPaintFold | kPaintLayer |
                                                   kPaintCaRounded | kPaintSizeFree;
                if (bits & ~outlineAllowedBits) return false;
                if (liveFlags & kWalkCullCounts) cullCounts[0]++;
                if (walk.collect) {
                    const SkMatrix total = target->getTotalMatrix();
                    if (!total.hasPerspective()) {
                        walk.ink.join(total.mapRect(SkRect::MakeLTRB(
                                static_cast<float>(nodeX), static_cast<float>(nodeY),
                                static_cast<float>(nodeX + nodeW),
                                static_cast<float>(nodeY + nodeH))));
                    }
                }
                const int savedFlags = walk.flags;
                walk.flags = liveFlags;
                {
                    const SchemePin pin(walk, fScheme);
                    const SchemePin nodePin(walk, peach_style_store::visualInterfaceStyle(fSlot));
                    drawCanvasOutline(walk, target, fSlot, nodeX, nodeY, nodeW, nodeH,
                                      d + kRadii, 1.0);
                }
                walk.drawn++;
                walk.flags = savedFlags;
                return true;
            }
#ifdef SK_GRAPHITE
            constexpr int rimAllowedBits = kPaintFill | kPaintShadow | kPaintAntialias |
                                           kPaintFold | kPaintLayer | kPaintCaRounded |
                                           kPaintSizeFree;
            if ((liveFlags & kWalkGpuBacked) && target->recorder() &&
                !(liveFlags & (kWalkRecording | kWalkBakedPass)) && (bits & kPaintFill) &&
                !(bits & ~rimAllowedBits) &&
                !peach_style_store::cssHasCornerGeometry(fSlot)) {
                if (fSlot < static_cast<int>(shadows.size())) {
                    for (const ShadowOp& op : shadows[fSlot])
                        if (op.kind == kShadowInset) return false;
                }
                const SkMatrix total = target->getTotalMatrix();
                if (!total.isScaleTranslate() || total.getScaleX() <= 0 || total.getScaleY() <= 0)
                    return false;
                const double zoom =
                        std::max(0.01, static_cast<double>(total.getScaleX()) / walk.dpr);
                if (zoom > cprops.rimShadowZoom) return false;
                const double* radii = d + kRadii;
                const double shape = d[kFillShape];
                if (!(radii[0] >= 0 && radii[1] == radii[0] &&
                      radii[2] == radii[0] && radii[3] == radii[0]))
                    return false;
                const double sx = 1.0 + 2.0 / (zoom * nodeW);
                const double sy = 1.0 + 2.0 / (zoom * nodeH);
                const double maxScale = std::max(static_cast<double>(total.getScaleX()) * sx,
                                                 static_cast<double>(total.getScaleY()) * sy);
                if (radii[0] > 0 && shape >= 0 && shape != 1 &&
                    !peach_box::squircleFitsAnalyticScale(radii[0], maxScale))
                    return false;
                if (liveFlags & kWalkCullCounts) cullCounts[0]++;
                const float dx = static_cast<float>(1.0 / zoom);
                const SkRect rect = SkRect::MakeXYWH(
                        static_cast<float>(nodeX) - dx, static_cast<float>(nodeY) - dx,
                        static_cast<float>(nodeW) + 2.0f * dx,
                        static_cast<float>(nodeH) + 2.0f * dx);
                if (walk.collect) walk.ink.join(total.mapRect(rect));
                const float* fill = floats(fSlot) + kFill;
                if (fill[3] > 0.001f) {
                    SkPaint paint;
                    paint.setColor4f({fill[0], fill[1], fill[2], fill[3]}, nullptr);
                    paint.setAntiAlias((bits & kPaintAntialias) != 0);
                    if (radii[0] > 0) {
                        target->drawRRect(
                                SkRRect::MakeRectXY(rect, static_cast<float>(radii[0] * sx),
                                                    static_cast<float>(radii[0] * sy)),
                                paint);
                    } else {
                        target->drawRect(rect, paint);
                    }
                }
                // pre-warm shared 9-patch shadow masks and Graphite difference-clip/A8-mask
                // pipeline while idle so the first zoom crossing past rimShadowZoom never stalls
                if (!overviewRasterizing && !(liveFlags & kWalkAppMotion) &&
                    fSlot < static_cast<int>(shadows.size()) && !shadows[fSlot].empty()) {
                    const void* recorder = target->recorder();
                    const int wKey = static_cast<int>(std::lround(nodeW));
                    const int hKey = static_cast<int>(std::lround(nodeH));
                    const int rKey = static_cast<int>(std::lround(radii[0]));
                    struct WarmedRimShadow {
                        const void* recorder = nullptr;
                        int w = 0, h = 0, r = 0;
                    };
                    static std::array<WarmedRimShadow, 4> warmedRimShadows{};
                    static size_t warmedRimShadowCount = 0;
                    if (warmedRimShadowCount > 0 && warmedRimShadows[0].recorder != recorder)
                        warmedRimShadowCount = 0;
                    bool alreadyWarmed = false;
                    for (size_t wi = 0; wi < warmedRimShadowCount; ++wi) {
                        if (warmedRimShadows[wi].w == wKey && warmedRimShadows[wi].h == hKey &&
                            warmedRimShadows[wi].r == rKey) {
                            alreadyWarmed = true;
                            break;
                        }
                    }
                    if (!alreadyWarmed && warmedRimShadowCount < warmedRimShadows.size()) {
                        warmedRimShadows[warmedRimShadowCount++] = {recorder, wKey, hKey, rKey};
                        const double shadowOp = doubles(fSlot)[kShadowOpacity];
                        if (shadowOp > 0) {
                            float minAlpha = 1.0f;
                            bool hasOuter = false;
                            for (const ShadowOp& op : shadows[fSlot]) {
                                if (op.kind == kShadowOuter && op.color[3] > 0) {
                                    hasOuter = true;
                                    minAlpha = std::min(minAlpha, op.color[3]);
                                }
                            }
                            if (hasOuter) {
                                const double warmOpacity = std::min(
                                        0.01, 0.00025 / (static_cast<double>(minAlpha) * shadowOp));
                                const float clipPad = static_cast<float>(2.0 / zoom);
                                SkAutoCanvasRestore warmRestore(target, true);
                                target->clipRect(SkRect::MakeXYWH(
                                        static_cast<float>(nodeX + nodeW) - clipPad,
                                        static_cast<float>(nodeY + nodeH) - clipPad,
                                        3.0f * clipPad, 3.0f * clipPad));
                                paintShadows(target, walk.damageId, fSlot, kShadowOuter,
                                             nodeX, nodeY, nodeW, nodeH, radii, warmOpacity,
                                             1.0, 0, false);
                            }
                        }
                    }
                }
                walk.unrecorded++;
                walk.drawn++;
                return true;
            }
#endif
            return false;
        }
        if (liveFlags & kWalkCullCounts) {
            cullCounts[0]++;
            cullCounts[1]++;
        }
        walk.unrecorded++;
        if (ints(fSlot)[kPaintKind] == kKindHost) {
            SkCanvas* previous = walk.canvas;
            const float alpha = walk.pathAlpha;
            const int savedFlags = walk.flags;
            walk.canvas = target;
            walk.pathAlpha = fAlpha;
            walk.flags = liveFlags;
            {
                const SchemePin pin(walk, fScheme);
                armCulledHost(walk, fSlot, x, y, fTx + walk.retainedTx, fTy + walk.retainedTy,
                              nullptr);
            }
            walk.flags = savedFlags;
            walk.pathAlpha = alpha;
            walk.canvas = previous;
        }
        return true;
    }
private:
    // no bbh may trim a live node to its compilation-time box.
    SkRect onGetBounds() override { return SkRect::MakeLTRB(-1e6f, -1e6f, 1e6f, 1e6f); }
    void onDraw(SkCanvas* canvas) override {
        if (!retainedWalk) peach_fatal("a live retained draw escaped its paint walk");
        if (ints(fSlot)[kTag] != fTag) return;
        Walk& walk = *retainedWalk;
        const auto& facts = peach_paint::nodeFacts(fSlot);
        const auto& cprops = peach_paint::canvasProps(fSlot);
        const bool isAnchor = facts.noteScale == peach_paint::CanvasNoteScale::anchor;
        if (isAnchor && overviewRasterizing) {
            walk.unrecorded++;
            return;
        }
        const double camScale = isAnchor ? walkCameraScale(walk, fSlot) : 0;
        if (isAnchor && cprops.anchorOpacity(camScale) == 0) {
            walk.unrecorded++;
            return;
        }
        SkCanvas* previous = walk.canvas;
        const float alpha = walk.pathAlpha;
        const int flags = walk.flags;
        walk.canvas = canvas;
        walk.pathAlpha = fAlpha;
        walk.flags = (fFlags & ~kRetainedFrameFlags) | (flags & kRetainedFrameFlags);
        // the overview has already culled against the scaled shadow, which can
        // reach a neighboring cell even when the entire box is outside it.
        if (overviewRasterizing && cprops.rimShadowZoom > 0) walk.flags |= kWalkNoViewportCull;
        if (walk.retainedStats) walk.retainedStats[4]++;
        // the program replays outside the visit that pinned its scheme
        const SchemePin pin(walk, fScheme);
        const double tx = fTx + walk.retainedTx, ty = fTy + walk.retainedTy;
        const auto p = peach_paint::projectedPlacement(fSlot);
        const double x = fX + p.x, y = fY + p.y;
        // the recorded canvas already holds every ancestor clip. layout cull
        // bounds from compilation would miss a node that moved into that clip,
        // so a frame tests the node's box against the clip the canvas has now,
        // and the node's descendants take no clip. a damage scissor narrows
        // that clip to what the frame repaints, which says nothing of where
        // the node sits, so under one the surface bounds it
        bool outside = false;
        const SkMatrix matrix = canvas->getTotalMatrix();
        if (!scrollRaster && !(walk.flags & (kWalkPrewarm | kWalkRecording | kWalkNoViewportCull))) {
            const auto invertDeviceClip = [&](SkRect& local) -> bool {
                const SkIRect device = walk.scissored
                                               ? SkIRect::MakeSize(canvas->getBaseLayerSize())
                                               : canvas->getDeviceClipBounds();
                if (matrix.isScaleTranslate() && matrix.getScaleX() > 0 && matrix.getScaleY() > 0) {
                    const float invSx = 1.0f / matrix.getScaleX();
                    const float invSy = 1.0f / matrix.getScaleY();
                    const float mtx = matrix.getTranslateX();
                    const float mty = matrix.getTranslateY();
                    local = SkRect::MakeLTRB(
                            (device.left() - 1 - mtx) * invSx, (device.top() - 1 - mty) * invSy,
                            (device.right() + 1 - mtx) * invSx,
                            (device.bottom() + 1 - mty) * invSy);
                    return true;
                }
                SkMatrix inverse;
                if (!matrix.hasPerspective() && matrix.invert(&inverse)) {
                    local = inverse.mapRect(SkRect::Make(device.makeOutset(1, 1)));
                    return true;
                }
                return false;
            };
            if (!isAnchor && !hasViewportCullTransform(fSlot, ints(fSlot)[kFlags]) &&
                paintBounded(walk, fSlot)) {
                SkRect local;
                if (invertDeviceClip(local)) {
                    const double* d = doubles(fSlot);
                    const bool presented = ints(fSlot)[kFlags] & kPresentedBox;
                    outside = outsideClip(
                            x + d[presented ? kPresentedX : kX],
                            y + d[presented ? kPresentedY : kY],
                            d[presented ? kPresentedWidth : kWidth],
                            d[presented ? kPresentedHeight : kHeight],
                            {local.left(), local.top(), local.right(), local.bottom()});
                }
            } else if (isAnchor && !(ints(fSlot)[kFlags] & kPresentedBox) &&
                       cprops.captionLift > 0 && camScale > 0) {
                const double* d = doubles(fSlot);
                const double nodeW = d[kWidth], nodeH = d[kHeight];
                SkRect local;
                if (nodeW > 0 && nodeH > 0 && invertDeviceClip(local)) {
                    const double nodeX = x + d[kX], nodeY = y + d[kY];
                    double m[9];
                    peach_scene::paintMatrix(fSlot, nodeX, nodeY, m);
                    Rect box;
                    if (projectedBounds(m, nodeX, nodeY, nodeW, nodeH, box)) {
                        const double pad = 8.0 / camScale;
                        outside = outsideClip(
                                box.x - pad, box.y - pad, box.w + 2 * pad, box.h + 2 * pad,
                                {local.left(), local.top(), local.right(), local.bottom()});
                    }
                }
            }
        }
        if (outside) {
            if (walk.flags & kWalkCullCounts) {
                cullCounts[0]++;
                cullCounts[1]++;
            }
            walk.unrecorded++;
            armCulledHost(walk, fSlot, x, y, tx, ty, nullptr);
        } else {
            // SkDrawable::draw saves the canvas once without changing its clip.
            const int depth = walk.portalScissorDepth;
            if (depth) ++walk.portalScissorDepth;
            visit(walk, fSlot, x, y, tx, ty, nullptr, fPathGen, true);
            walk.portalScissorDepth = depth;
        }
        walk.flags = flags;
        walk.pathAlpha = alpha;
        walk.canvas = previous;
    }
    int fSlot, fTag;
    double fX, fY, fTx, fTy, fPathGen;
    float fAlpha;
    int fFlags, fScheme;
};

struct OverviewAnchor {
    peach_recorded::WalkDrawable* drawable = nullptr;
    double ox = 0;
    double oy = 0;
    double dtx = 0;
    double dty = 0;
    uint32_t itemIdx = 0;
};

struct OverviewOverlay {
    peach_recorded::WalkDrawable* drawable = nullptr;
    double ox = 0;
    double oy = 0;
    double dtx = 0;
    double dty = 0;
    SkRect bounds = SkRect::MakeEmpty();
};

struct OverviewItem {
    SkRect bounds = SkRect::MakeEmpty();
    SkRect bodyBounds = SkRect::MakeEmpty();
    uint64_t hash = 0;
    int nodes = 0;
    uint32_t staticImgStart = 0;
    uint32_t staticImgCount = 0;
    uint32_t paintedImgStart = 0;
    uint32_t paintedImgCount = 0;
    uint32_t anchorStart = 0;
    uint32_t anchorCount = 0;
    uint32_t subOverlayStart = 0;
    uint32_t subOverlayCount = 0;
    bool eligible = false;
    bool empty = false;
    bool overlay = false;
};

void drawOverviewStaticItem(Walk& walk, peach_recorded::WalkDrawable* drawable,
                            SkCanvas* target, peach_recorded::ProgramCanvas& pc,
                            const std::vector<OverviewOverlay>& subOverlays,
                            uint32_t subStart, uint32_t subCount) {
    for (uint32_t k = 0; k < subCount; ++k) {
        if (subOverlays[subStart + k].drawable == drawable) return;
    }
    if (drawable->walkKind() == peach_recorded::kWalkDrawableRetained) {
        const auto* rd = static_cast<const RetainedDraw*>(drawable);
        if (rd->fRecord && !rd->fRecord->directChildren.empty()) {
            peach_recorded::ProgramCanvas::TranslateScope translateScope(pc, rd->fDx, rd->fDy);
            const double savedTx = walk.retainedTx, savedTy = walk.retainedTy;
            walk.retainedTx += rd->fDx + rd->fDtx;
            walk.retainedTy += rd->fDy + rd->fDty;
            for (const auto& child : rd->fRecord->directChildren) {
                drawOverviewStaticItem(walk, child.get(), target, pc,
                                       subOverlays, subStart, subCount);
            }
            walk.retainedTx = savedTx;
            walk.retainedTy = savedTy;
            return;
        }
    }
    if (!drawable->dispatchDirect(target, pc)) drawable->draw(target);
}

inline uint64_t overviewFnvMix(uint64_t h, uint64_t v) {
    h ^= v;
    h *= 1099511628211ull;
    return h;
}

inline uint64_t overviewFnvDouble(uint64_t h, double v) {
    uint64_t bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    return overviewFnvMix(h, bits);
}

inline uint64_t overviewFnvFloat(uint64_t h, float v) {
    uint32_t bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    return overviewFnvMix(h, bits);
}

inline bool overviewPlainImageRecord(const Walk& walk, int slot, const ImageRecord& rec,
                                     double recW, double recH) {
    if (!rec.live || !rec.image) return false;
    const int imgFlags = static_cast<int>(rec.lanes[peach_image_paint::kFlags]);
    if (imgFlags & (peach_image_paint::kBlurred | peach_image_paint::kCapPatches |
                    peach_image_paint::kWireframe | peach_image_paint::kContentsCenter |
                    peach_image_paint::kSwiftSnap | peach_image_paint::kMirrored |
                    peach_image_paint::kMultiply))
        return false;
    if (rec.lanes[peach_image_paint::kAlpha] != 1 ||
        rec.lanes[peach_image_paint::kBlurRadius] != 0 ||
        rec.lanes[peach_image_paint::kTint + 3] >= 0)
        return false;
    for (int j = 0; j < 4; ++j) {
        if (!std::isfinite(rec.lanes[peach_image_paint::kPad + j]) ||
            rec.lanes[peach_image_paint::kRadii + j] > 0 ||
            rec.lanes[peach_image_paint::kSlices + j] > 0)
            return false;
    }
    const double contentW =
            recW - rec.lanes[peach_image_paint::kPad] - rec.lanes[peach_image_paint::kPad + 2];
    const double contentH =
            recH - rec.lanes[peach_image_paint::kPad + 1] - rec.lanes[peach_image_paint::kPad + 3];
    if (!(contentW > 0 && contentH > 0)) return false;
    if (static_cast<int>(rec.lanes[peach_image_paint::kMode]) == peach_image::kRepeat)
        return false;
    if (!(rec.image->width() > 0 && rec.image->height() > 0)) return false;
    constexpr double kEps = 1e-3;
    if (rec.boxWidth > 0 && rec.boxHeight > 0 &&
        (std::abs(rec.boxWidth - recW) > kEps || std::abs(rec.boxHeight - recH) > kEps))
        return false;
    if (inkShader(walk, slot, recW, recH)) return false;
    return true;
}

inline bool overviewSlotImage(const Walk& walk, int slot, int tag, double recW, double recH,
                              const ImageRecord*& outRec, uint64_t& outRev,
                              bool& outActiveLive) {
    outRec = nullptr;
    outRev = 0;
    outActiveLive = false;
#ifndef PEACH_STANDALONE_CORE
    const bool hasLive = slot >= 0 && slot < static_cast<int>(liveImages.size()) &&
            liveImages[slot].tag == tag &&
            liveImages[slot].output != LiveImageCache::Output::Other;
    if (hasLive) {
        // live tile screens always draw as sub-overlays on top of baked static
        // overview cells so tiles waking, swapping, or settling never split runs
        // or churn subOverlayHash
        outActiveLive = true;
        return false;
    }
#endif
    if (ints(slot)[kPaintKind] != kKindImage || !imageCurrent(walk, slot)) return false;
    ImageRecord* mutableRec =
            slot >= 0 && slot < static_cast<int>(images.size()) ? images[slot].get() : nullptr;
    if (!mutableRec || !mutableRec->live || !mutableRec->image) return false;
    const bool isLive = (static_cast<int>(mutableRec->lanes[peach_image_paint::kFlags]) &
                         peach_image_paint::kLive) != 0;
    if (isLive) {
#ifndef PEACH_STANDALONE_CORE
        if (!peach_core_scene::sceneReplayed(slot)) return false;
        refreshReplayedLiveImage(slot, *mutableRec, walk.frameMs);
        outActiveLive = true;
        return false;
#else
        return false;
#endif
    }
    if (!overviewPlainImageRecord(walk, slot, *mutableRec, recW, recH)) return false;
    outRec = mutableRec;
    return true;
}

bool inspectOverviewDrawable(Walk& walk, peach_recorded::WalkDrawable* drawable,
                             double zoom, double ox, double oy, double dtx, double dty,
                             int depth, uint32_t itemIdx, OverviewItem& out,
                             std::vector<int32_t>& staticImgSlots,
                             std::vector<int32_t>& paintedImgSlots,
                             std::vector<OverviewAnchor>& anchors,
                             std::vector<OverviewOverlay>& subOverlays) {
    out = {};
    out.staticImgStart = static_cast<uint32_t>(staticImgSlots.size());
    out.paintedImgStart = static_cast<uint32_t>(paintedImgSlots.size());
    out.anchorStart = static_cast<uint32_t>(anchors.size());
    out.subOverlayStart = static_cast<uint32_t>(subOverlays.size());
    if (!drawable || depth > 3) return false;
    constexpr uint64_t kFnvOffset = 14695981039346656037ull;
    switch (drawable->walkKind()) {
        case peach_recorded::kWalkDrawableRetained: {
            const auto* rd = static_cast<const RetainedDraw*>(drawable);
            if (!rd->fRecord) return false;
            const RetainedPaint& rec = *rd->fRecord;
            if (rec.slot < 0 || ints(rec.slot)[kTag] != rec.key[0]) return false;
            auto clippedOverlay = [&]() -> bool {
                const int rFlags = ints(rec.slot)[kFlags];
                if ((rFlags & kOverflowClip) != 0 &&
                    !(rFlags & (kTransform | kTransformStyle | kPresentedBox | kStickyHeader |
                                kPortalView | kSourceLayerProjection)) &&
                    !(ints(rec.slot)[kPaintBits] & kPaintShadow)) {
                    const double* rdD = doubles(rec.slot);
                    const auto p = peach_paint::projectedPlacement(rec.slot);
                    const double bw = rdD[kWidth], bh = rdD[kHeight];
                    if (bw > 0 && bh > 0) {
                        const SkRect b = SkRect::MakeXYWH(
                                static_cast<float>(ox + rd->fDx + p.x + rdD[kX]),
                                static_cast<float>(oy + rd->fDy + p.y + rdD[kY]),
                                static_cast<float>(bw), static_cast<float>(bh));
                        if (b.isFinite() && !b.isEmpty()) {
                            out.bounds = b;
                            out.overlay = true;
                        }
                    }
                }
                return false;
            };
            if (rec.moved) return clippedOverlay();
            if (!rec.live && rec.picture) {
                if (!rec.bounds.isFinite()) return false;
                out.bounds = rec.bounds.makeOffset(static_cast<float>(ox + rd->fDx),
                                                   static_cast<float>(oy + rd->fDy));
                uint64_t h = overviewFnvMix(kFnvOffset, 1);
                h = overviewFnvMix(h, rec.revision);
                h = overviewFnvMix(h, rec.picture->uniqueID());
                h = overviewFnvDouble(h, ox + rd->fDx);
                h = overviewFnvDouble(h, oy + rd->fDy);
                if (rd->fAccount) {
                    for (int32_t img : rec.images) paintedImgSlots.push_back(img);
                }
                out.hash = h;
                out.nodes = rd->fAccount ? rec.nodes : 0;
                out.empty = out.bounds.isEmpty();
                out.eligible = true;
                out.staticImgCount = static_cast<uint32_t>(staticImgSlots.size()) - out.staticImgStart;
                out.paintedImgCount = static_cast<uint32_t>(paintedImgSlots.size()) - out.paintedImgStart;
                return true;
            }
            if (!rec.directChildren.empty()) {
                uint64_t h = overviewFnvMix(kFnvOffset, 2);
                h = overviewFnvMix(h, rec.revision);
                h = overviewFnvDouble(h, ox + rd->fDx);
                h = overviewFnvDouble(h, oy + rd->fDy);
                SkRect bounds = SkRect::MakeEmpty();
                SkRect bodyBounds = SkRect::MakeEmpty();
                int nodes = rd->fAccount ? rec.nodes : 0;
                if (rd->fAccount) {
                    for (int32_t img : rec.images) paintedImgSlots.push_back(img);
                }
                SkRect overlayBounds = SkRect::MakeEmpty();
                bool forceWholeOverlay = false;
                for (const auto& child : rec.directChildren) {
                    OverviewItem sub;
                    if (!inspectOverviewDrawable(walk, child.get(), zoom, ox + rd->fDx, oy + rd->fDy,
                                                 dtx + rd->fDtx, dty + rd->fDty, depth + 1, itemIdx,
                                                 sub, staticImgSlots, paintedImgSlots, anchors,
                                                 subOverlays)) {
                        if (sub.overlay && !sub.bounds.isEmpty() && sub.bounds.isFinite()) {
                            subOverlays.push_back({child.get(), ox + rd->fDx, oy + rd->fDy,
                                                   dtx + rd->fDtx, dty + rd->fDty, sub.bounds});
                            overlayBounds.join(sub.bounds);
                            continue;
                        }
                        staticImgSlots.resize(out.staticImgStart);
                        paintedImgSlots.resize(out.paintedImgStart);
                        anchors.resize(out.anchorStart);
                        subOverlays.resize(out.subOverlayStart);
                        return clippedOverlay();
                    }
                    if (!sub.empty) {
                        const SkRect& subBody =
                                sub.bodyBounds.isEmpty() ? sub.bounds : sub.bodyBounds;
                        if (!overlayBounds.isEmpty() &&
                            SkRect::Intersects(overlayBounds, subBody)) {
                            forceWholeOverlay = true;
                        }
                        bounds.join(sub.bounds);
                        bodyBounds.join(subBody);
                    }
                    h = overviewFnvMix(h, sub.hash);
                    nodes += sub.nodes;
                }
                const uint32_t subOverlayCount =
                        static_cast<uint32_t>(subOverlays.size()) - out.subOverlayStart;
                if (subOverlayCount > 0 && (forceWholeOverlay || bounds.isEmpty())) {
                    staticImgSlots.resize(out.staticImgStart);
                    paintedImgSlots.resize(out.paintedImgStart);
                    anchors.resize(out.anchorStart);
                    subOverlays.resize(out.subOverlayStart);
                    bounds.join(overlayBounds);
                    out.bounds = bounds;
                    out.overlay = !bounds.isEmpty() && bounds.isFinite();
                    return false;
                }
                out.bounds = bounds;
                out.bodyBounds = bodyBounds;
                out.hash = h;
                out.nodes = nodes;
                out.empty = bounds.isEmpty();
                out.eligible = true;
                out.staticImgCount = static_cast<uint32_t>(staticImgSlots.size()) - out.staticImgStart;
                out.paintedImgCount = static_cast<uint32_t>(paintedImgSlots.size()) - out.paintedImgStart;
                out.anchorCount = static_cast<uint32_t>(anchors.size()) - out.anchorStart;
                out.subOverlayCount = subOverlayCount;
                return true;
            }
            {
                const double* rdD = doubles(rec.slot);
                const auto p = peach_paint::projectedPlacement(rec.slot);
                const InkExtent ext = paintExtent(
                        rec.slot, ox + rd->fDx + p.x + rdD[kX], oy + rd->fDy + p.y + rdD[kY],
                        rdD[kWidth], rdD[kHeight], false, true);
                if (ext.known && !ext.keep && std::isfinite(ext.left) && std::isfinite(ext.top) &&
                    std::isfinite(ext.right) && std::isfinite(ext.bottom)) {
                    const SkRect b = SkRect::MakeLTRB(
                            static_cast<float>(ext.left), static_cast<float>(ext.top),
                            static_cast<float>(ext.right), static_cast<float>(ext.bottom));
                    if (b.isFinite() && !b.isEmpty()) {
                        out.bounds = b;
                        out.overlay = true;
                        return false;
                    }
                }
            }
            return clippedOverlay();
        }
        case peach_recorded::kWalkDrawableLive: {
            const auto* ld = static_cast<const LiveRetainedDraw*>(drawable);
            const int fSlot = ld->fSlot;
            if (ints(fSlot)[kTag] != ld->fTag) {
                out.empty = true;
                out.eligible = true;
                out.hash = overviewFnvMix(kFnvOffset, 3);
                return true;
            }
            const auto& facts = peach_paint::nodeFacts(fSlot);
            const auto& cprops = peach_paint::canvasProps(fSlot);
            if (facts.noteScale == peach_paint::CanvasNoteScale::anchor) {
                const double camScale = walkCameraScale(walk, fSlot);
                if (cprops.anchorOpacity(camScale) > 0) {
                    anchors.push_back({drawable, ox, oy, dtx, dty, itemIdx});
                    out.anchorCount = 1;
                }
                out.empty = true;
                out.eligible = true;
                out.hash = overviewFnvMix(kFnvOffset, 4);
                return true;
            }
            auto overlayFallback = [&]() -> bool {
                const double* ldD = doubles(fSlot);
                const auto p = peach_paint::projectedPlacement(fSlot);
                const InkExtent ext = paintExtent(
                        fSlot, ox + ld->fX + p.x + ldD[kX], oy + ld->fY + p.y + ldD[kY],
                        ldD[kWidth], ldD[kHeight], false, true);
                if (!ext.known || ext.keep || !std::isfinite(ext.left) || !std::isfinite(ext.top) ||
                    !std::isfinite(ext.right) || !std::isfinite(ext.bottom))
                    return false;
                const SkRect b = SkRect::MakeLTRB(
                        static_cast<float>(ext.left), static_cast<float>(ext.top),
                        static_cast<float>(ext.right), static_cast<float>(ext.bottom));
                if (!b.isFinite()) return false;
                if (b.isEmpty()) {
                    out.empty = true;
                    out.eligible = true;
                    out.hash = overviewFnvMix(kFnvOffset, 10);
                    return true;
                }
                out.bounds = b;
                out.overlay = true;
                return false;
            };
            if (ld->fAlpha < 1) return overlayFallback();
            if (!classificationCurrent(walk, fSlot, ld->fPathGen))
                classifyNative(walk, fSlot, ld->fPathGen);
            const int32_t* i = ints(fSlot);
            const int bits = i[kPaintBits];
            // static or quiet live image leaf
            if (i[kPaintKind] == kKindImage && i[kFirstChild] < 0 && !listRowMoving(fSlot) &&
                !(i[kFlags] & (kDisplayContents | kTransform | kTransformStyle | kPresentedBox |
                               kStickyHeader | kPortalView | kSourceLayerProjection |
                               kVerticalScroll))) {
                const double* d = doubles(fSlot);
                if (d[kOpacity] == 1 && d[kZoomScale] == 0 && d[kScrollX] == 0 &&
                    d[kWidth] > 0 && d[kHeight] > 0) {
                    const ImageRecord* rec = nullptr;
                    uint64_t liveRev = 0;
                    bool activeLive = false;
                    const auto p = peach_paint::projectedPlacement(fSlot);
                    const double nodeX = ox + ld->fX + p.x + d[kX];
                    const double nodeY = oy + ld->fY + p.y + d[kY];
                    const SkRect imgBounds = SkRect::MakeXYWH(static_cast<float>(nodeX),
                                                              static_cast<float>(nodeY),
                                                              static_cast<float>(d[kWidth]),
                                                              static_cast<float>(d[kHeight]));
                    if (overviewSlotImage(walk, fSlot, ld->fTag, d[kWidth], d[kHeight],
                                          rec, liveRev, activeLive)) {
                        out.bounds = imgBounds;
                        uint64_t h = overviewFnvMix(kFnvOffset, 9);
                        h = overviewFnvMix(h, static_cast<uint32_t>(ld->fTag));
                        h = overviewFnvDouble(h, d[kSelfGen]);
                        h = overviewFnvDouble(h, nodeX);
                        h = overviewFnvDouble(h, nodeY);
                        h = overviewFnvDouble(h, d[kWidth]);
                        h = overviewFnvDouble(h, d[kHeight]);
                        for (int j = 0; j < 4; ++j)
                            h = overviewFnvDouble(h, rec->lanes[peach_image_paint::kPad + j]);
                        h = overviewFnvMix(h, rec->image->uniqueID());
                        if (liveRev) h = overviewFnvMix(h, liveRev);
                        staticImgSlots.push_back(fSlot);
                        out.hash = h;
                        out.nodes = 1;
                        out.empty = false;
                        out.eligible = true;
                        out.staticImgCount = 1;
                        return true;
                    }
                    if (activeLive) {
                        out.bounds = imgBounds;
                        out.overlay = true;
                        return false;
                    }
                }
            }
            if (facts.canvasOutline || !(bits & kPaintShadow) || !(cprops.rimShadowZoom > 0))
                return overlayFallback();
            constexpr int rimAllowedBits = kPaintFill | kPaintShadow | kPaintAntialias |
                                           kPaintFold | kPaintLayer | kPaintCaRounded |
                                           kPaintSizeFree;
            if (!(bits & kPaintFill) || (bits & ~rimAllowedBits) ||
                peach_style_store::cssHasCornerGeometry(fSlot))
                return overlayFallback();
            if (i[kPaintKind] != kKindBox || i[kFirstChild] >= 0 ||
                i[kTextRole] == kTextFragment || peach_layout::inlineElided(fSlot) ||
                cssPreservesDepth(fSlot) || facts.backface)
                return overlayFallback();
            const int nodeFlags = i[kFlags];
            if (nodeFlags & (kDisplayContents | kTransform | kTransformStyle | kPresentedBox |
                             kStickyHeader | kPortalView | kSourceLayerProjection |
                             kVerticalScroll))
                return overlayFallback();
            if (listRowMoving(fSlot))
                return overlayFallback();
            if (peach_paint::cssPaintProjection(fSlot).host >= 0 || mirrorChildren(fSlot) ||
                peach_paint::surfaceFrameDraws(fSlot) || peach_paint::refreshShows(fSlot))
                return overlayFallback();
            const double* d = doubles(fSlot);
            if (d[kOpacity] != 1 || d[kZoomScale] != 0 || d[kScrollX] != 0) return overlayFallback();
            if (facts.displaced || facts.gradientMask || facts.cssClip ||
                facts.cssBlendIsolation || facts.pixelSnapped || facts.flatten ||
                facts.coreAnimationLayer ||
                (facts.flags & (peach_paint::kNodeTextInput | peach_paint::kNodeTextContent |
                                peach_paint::kNodeExternalPaint)))
                return overlayFallback();
            if (filterRecord(fSlot) || glassEdge(fSlot) || androidRipple(fSlot) ||
                androidSwitch(fSlot) || peach_glass_tint::at(fSlot) ||
                (!importedGlassContent.empty() && importedGlassContent.count(fSlot)) ||
                (!peach_glass_container::frames.empty() &&
                 peach_glass_container::container(fSlot)) ||
                drawsIndicatorInWalk(fSlot) ||
                (fSlot < static_cast<int>(fadingEdges.size()) && fadingEdges[fSlot].edges) ||
                (fSlot < static_cast<int>(inlineFragments.size()) &&
                 !inlineFragments[fSlot].empty()) ||
                (fSlot < static_cast<int>(inks.size()) && inks[fSlot].glass >= 0))
                return overlayFallback();
            if (fSlot < static_cast<int>(shadows.size())) {
                for (const ShadowOp& op : shadows[fSlot])
                    if (op.kind != kShadowOuter) return overlayFallback();
            }
            const double* radii = d + kRadii;
            if (!(radii[0] >= 0 && radii[1] == radii[0] &&
                  radii[2] == radii[0] && radii[3] == radii[0]))
                return overlayFallback();
            const auto p = peach_paint::projectedPlacement(fSlot);
            const double nodeX = ox + ld->fX + p.x + d[kX];
            const double nodeY = oy + ld->fY + p.y + d[kY];
            const double nodeW = d[kWidth], nodeH = d[kHeight];
            if (!(nodeW > 0 && nodeH > 0)) return overlayFallback();
            if (peach_zoom::Backdrop backdrop;
                peach_zoom::backdropFor(fSlot, nodeW, nodeH, backdrop))
                return overlayFallback();
            const double rimZoom = std::max(0.01, zoom);
            const float dx = static_cast<float>(1.0 / rimZoom);
            const SkRect bodyRect = SkRect::MakeXYWH(static_cast<float>(nodeX) - dx,
                                                     static_cast<float>(nodeY) - dx,
                                                     static_cast<float>(nodeW) + 2.0f * dx,
                                                     static_cast<float>(nodeH) + 2.0f * dx);
            SkRect rimBounds = bodyRect;
            const float* fill = floats(fSlot) + kFill;
            uint64_t h = overviewFnvMix(kFnvOffset, 5);
            h = overviewFnvMix(h, static_cast<uint32_t>(ld->fTag));
            h = overviewFnvDouble(h, d[kSelfGen]);
            h = overviewFnvDouble(h, nodeX);
            h = overviewFnvDouble(h, nodeY);
            h = overviewFnvDouble(h, nodeW);
            h = overviewFnvDouble(h, nodeH);
            h = overviewFnvDouble(h, radii[0]);
            h = overviewFnvMix(h, static_cast<uint32_t>(bits));
            for (int c = 0; c < 4; ++c) h = overviewFnvFloat(h, fill[c]);
            if (rimZoom > cprops.rimShadowZoom && d[kShadowOpacity] > 0 &&
                fSlot < static_cast<int>(shadows.size())) {
                h = overviewFnvFloat(h, cprops.rimShadowZoom);
                h = overviewFnvDouble(h, d[kShadowOpacity]);
                const double sx = 1.0 + 2.0 / (rimZoom * nodeW);
                const double sy = 1.0 + 2.0 / (rimZoom * nodeH);
                const double cx = nodeX + nodeW * 0.5;
                const double cy = nodeY + nodeH * 0.5;
                for (const ShadowOp& op : shadows[fSlot]) {
                    if (op.color[3] <= 0.0001f) continue;
                    const double pad = op.sigma > 0 ? std::ceil(3.2 * op.sigma) + 4.0 : 2.0;
                    const double spread = std::max(0.0, op.spread);
                    const double sl = nodeX + op.offsetX - spread - pad;
                    const double st = nodeY + op.offsetY - spread - pad;
                    const double sr = nodeX + nodeW + op.offsetX + spread + pad;
                    const double sb = nodeY + nodeH + op.offsetY + spread + pad;
                    rimBounds.join(SkRect::MakeLTRB(
                            static_cast<float>(cx + (sl - cx) * sx),
                            static_cast<float>(cy + (st - cy) * sy),
                            static_cast<float>(cx + (sr - cx) * sx),
                            static_cast<float>(cy + (sb - cy) * sy)));
                    for (int c = 0; c < 4; ++c) h = overviewFnvFloat(h, op.color[c]);
                    h = overviewFnvDouble(h, op.offsetX);
                    h = overviewFnvDouble(h, op.offsetY);
                    h = overviewFnvDouble(h, op.spread);
                    h = overviewFnvDouble(h, op.sigma);
                    h = overviewFnvMix(h, (op.hole ? 1u : 0u) | (op.fold ? 2u : 0u));
                }
            }
            out.bounds = rimBounds;
            out.bodyBounds = bodyRect;
            out.hash = h;
            out.nodes = 1;
            out.empty = false;
            out.eligible = true;
            return true;
        }
        case peach_recorded::kWalkDrawableClip: {
            const auto* cd = static_cast<const RetainedContinuousClipDraw*>(drawable);
            if (!(cd->fW > 0 && cd->fH > 0)) {
                out.empty = true;
                out.eligible = true;
                out.hash = overviewFnvMix(kFnvOffset, 6);
                return true;
            }
            const SkRect clipBounds = SkRect::MakeXYWH(static_cast<float>(ox + cd->fX),
                                                       static_cast<float>(oy + cd->fY),
                                                       static_cast<float>(cd->fW),
                                                       static_cast<float>(cd->fH));
            if (cd->fCover.soleLeaf && cd->fCover.len > 0) {
                const auto& cover = cd->fCover;
                if (cover.parentSlot < 0 || ints(cover.parentSlot)[kTag] != cover.parentTag ||
                    ints(cover.parentSlot)[kFirstChild] != cover.slots[0])
                    return false;
                for (int idx = 0; idx < cover.len; ++idx) {
                    const int s = cover.slots[idx];
                    if (s < 0 || ints(s)[kTag] != cover.tags[idx]) return false;
                    const int32_t* si = ints(s);
                    if (si[kNextSibling] >= 0) return false;
                    if (idx + 1 < cover.len) {
                        if (si[kFirstChild] != cover.slots[idx + 1]) return false;
                    } else if (si[kFirstChild] >= 0) {
                        return false;
                    }
                    const double* sd = doubles(s);
                    if (sd[kOpacity] != 1 || sd[kStickyHidden] != 0) return false;
                }
                const int leafSlot = cover.slots[cover.len - 1];
                const int32_t* li = ints(leafSlot);
                const double* ld = doubles(leafSlot);
                const ImageRecord* rec = nullptr;
                uint64_t liveRev = 0;
                bool activeLive = false;
                if (!overviewSlotImage(walk, leafSlot, li[kTag], ld[kWidth], ld[kHeight],
                                       rec, liveRev, activeLive)) {
                    if (activeLive) {
                        out.bounds = clipBounds;
                        out.overlay = true;
                    }
                    return false;
                }
                uint64_t h = overviewFnvMix(kFnvOffset, 7);
                h = overviewFnvDouble(h, ox + cd->fX);
                h = overviewFnvDouble(h, oy + cd->fY);
                h = overviewFnvDouble(h, cd->fW);
                h = overviewFnvDouble(h, cd->fH);
                h = overviewFnvDouble(h, cd->fRadii[0]);
                h = overviewFnvDouble(h, doubles(leafSlot)[kSelfGen]);
                h = overviewFnvDouble(h, ld[kWidth]);
                h = overviewFnvDouble(h, ld[kHeight]);
                for (int j = 0; j < 4; ++j)
                    h = overviewFnvDouble(h, rec->lanes[peach_image_paint::kPad + j]);
                h = overviewFnvMix(h, rec->image->uniqueID());
                if (liveRev) h = overviewFnvMix(h, liveRev);
                staticImgSlots.push_back(leafSlot);
                out.bounds = clipBounds;
                out.hash = h;
                out.nodes = 1;
                out.empty = false;
                out.eligible = true;
                out.staticImgCount = 1;
                return true;
            }
            if (!cd->fProgram && cd->fPicture) {
                uint64_t h = overviewFnvMix(kFnvOffset, 8);
                h = overviewFnvDouble(h, ox + cd->fX);
                h = overviewFnvDouble(h, oy + cd->fY);
                h = overviewFnvDouble(h, cd->fW);
                h = overviewFnvDouble(h, cd->fH);
                h = overviewFnvMix(h, cd->fPicture->uniqueID());
                out.bounds = clipBounds;
                out.hash = h;
                out.nodes = 1;
                out.empty = false;
                out.eligible = true;
                return true;
            }
            out.bounds = clipBounds;
            out.overlay = clipBounds.isFinite() && !clipBounds.isEmpty();
            return false;
        }
        default:
            return false;
    }
}

struct OverviewCache {
    struct CellKey {
        uint32_t runIdx;
        uint32_t scaleKey;
        int32_t gx;
        int32_t gy;
        bool operator==(const CellKey&) const = default;
    };
    struct CellKeyHash {
        size_t operator()(const CellKey& k) const {
            uint64_t h = 14695981039346656037ull;
            h = overviewFnvMix(h, k.runIdx);
            h = overviewFnvMix(h, k.scaleKey);
            h = overviewFnvMix(h, static_cast<uint32_t>(k.gx));
            h = overviewFnvMix(h, static_cast<uint32_t>(k.gy));
            return static_cast<size_t>(h);
        }
    };
    struct LiveMotionSnapshot {
        sk_sp<SkImage> image;
        SkRect srcRect = SkRect::MakeEmpty();
        SkRect dstRect = SkRect::MakeEmpty();
        double rasterScale = 0;
        uint64_t subOverlayHash = 0;
        uint32_t runIdx = 0;
        double bytes = 0;
        double capturedMs = -1e9;
    };
    struct Cell {
        sk_sp<SkImage> image;
        SkRect srcRect = SkRect::MakeEmpty();
        SkRect dstRect = SkRect::MakeEmpty();
        uint64_t contentHash = 0;
        uint64_t subOverlayHash = 0;
        double rasterScale = 0;
        double bytes = 0;
        double lastFrameMs = 0;
        int nodes = 0;
        std::vector<int32_t> staticImgSlots;
        std::vector<int32_t> paintedImgSlots;
    };
    struct Run {
        uint32_t start;
        uint32_t end;
        uint32_t nonEmptyCount;
        uint32_t anchorStart;
        uint32_t anchorEnd;
        uint32_t overlayStart;
        uint32_t overlayEnd;
        uint32_t subOverlayStart;
        uint32_t subOverlayEnd;
        bool hasEmptyAnchor;
        SkRect bounds;
    };
    struct FallbackCell {
        sk_sp<SkImage> image;
        SkRect srcRect = SkRect::MakeEmpty();
        SkRect dstRect = SkRect::MakeEmpty();
    };
    std::unordered_map<CellKey, Cell, CellKeyHash> cells;
    std::vector<FallbackCell> fallbackCells;
    LiveMotionSnapshot liveSnapshot;
    uint64_t boardSubOverlayHash = 0;
    uint64_t fallbackSubOverlayHash = 0;
    double bytes = 0;
    double fallbackBytes = 0;
    double rasterScale = 0;
    double dpr = 0;
    double paintEpoch = -1;
    // a cell may stand in for its changed content only while it is still on
    // screen from the previous overview frame, never after the board left it
    double drawMs = 0;
    bool drawing = false;
    bool filling = false;
    const void* owner = nullptr;
    const SkSurface* surface = nullptr;
    SkColorInfo colorInfo;
    SkMatrix lastMatrix;
    bool hasLastMatrix = false;
    std::vector<OverviewItem> items;
    std::vector<Run> runs;
    std::vector<int32_t> staticImgScratch;
    std::vector<int32_t> paintedImgScratch;
    std::vector<OverviewAnchor> anchorScratch;
    std::vector<uint32_t> liveOverlayScratch;
    std::vector<OverviewOverlay> subOverlayScratch;
    std::vector<uint32_t> cellItemScratch;
    std::vector<std::pair<int32_t, int32_t>> gridOrderScratch;
    std::array<std::vector<SkRect>, 256> overlayGrid;

    ~OverviewCache() { clear(); }

    void clearLiveSnapshot() {
        if (!liveSnapshot.image && liveSnapshot.bytes == 0) return;
        motionBytes -= liveSnapshot.bytes;
        bytes -= liveSnapshot.bytes;
        liveSnapshot = LiveMotionSnapshot{};
    }

    void clearFallback() {
        if (fallbackCells.empty() && fallbackBytes == 0) return;
        motionBytes -= fallbackBytes;
        bytes -= fallbackBytes;
        fallbackBytes = 0;
        fallbackCells.clear();
    }

    void clear() {
        clearLiveSnapshot();
        clearFallback();
        motionBytes -= bytes;
        bytes = 0;
        cells.clear();
        rasterScale = 0;
    }

    void clearFor(SkCanvas* canvas) {
        if (!canvas) {
            clear();
            return;
        }
        SkCanvas* target = peach_recorded::ProgramCanvas::target(canvas);
        SkSurface* targetSurface = target ? target->getSurface() : nullptr;
        if (targetSurface && surface == targetSurface) clear();
    }

    void eraseCell(decltype(cells)::iterator it) {
        const auto& cell = it->second;
        // a scale transition can still hold the image after its cache key is evicted.
        if (std::any_of(fallbackCells.begin(), fallbackCells.end(), [&](const auto& fb) {
                return fb.image.get() == cell.image.get();
            })) {
            fallbackBytes += cell.bytes;
        } else {
            bytes -= cell.bytes;
            motionBytes -= cell.bytes;
        }
        cells.erase(it);
    }

    bool evictToFit(double needBytes, double maxBytes, double frameMs) {
        while (bytes + needBytes > maxBytes) {
            auto victim = cells.end();
            for (auto it = cells.begin(); it != cells.end(); ++it) {
                if (it->second.lastFrameMs == frameMs) continue;
                if (victim == cells.end() || it->second.lastFrameMs < victim->second.lastFrameMs)
                    victim = it;
            }
            if (victim == cells.end()) {
                if (!fallbackCells.empty()) {
                    clearFallback();
                    continue;
                }
                if (liveSnapshot.image) {
                    clearLiveSnapshot();
                    continue;
                }
                return false;
            }
            eraseCell(victim);
        }
        return true;
    }
};

bool fillingOverview(int slot, int flags) {
    const auto* cache = retainedOverview(slot, flags);
    return cache && cache->drawing && cache->filling;
}

RetainedPaint::~RetainedPaint() {
    backings.release(picture);
    motionBytes -= still.bytes;
}

bool overviewRasterizing = false;

bool drawDirectChildrenOverview(Walk& walk, SkCanvas* target, peach_recorded::ProgramCanvas& pc,
                                RetainedPaint& record) {
#ifdef SK_GRAPHITE
    constexpr size_t kOverviewMinChildren = 16;
    constexpr uint32_t kOverviewMinRun = 12;
    constexpr int kOverviewCellPx = 1024;
    constexpr int kOverviewApronPx = 1;
    constexpr double kOverviewIdleMinZoom = 0.08;
    constexpr double kOverviewCreateMaxZoom = 0.12;
    constexpr double kOverviewReleaseZoom = 0.35;
    constexpr double kOverviewBudgetBytes = 64.0 * 1024.0 * 1024.0;

    if (record.directChildren.size() < kOverviewMinChildren || overviewRasterizing ||
        walk.retaining || scrollRaster || walkTrace || tableRaster || drawsWireframe() ||
        walk.swiftUIOpacity < 1 || walk.pathAlpha < 1 || walk.preserveDepth ||
        !(walk.flags & kWalkGpuBacked) || !target->recorder() ||
        (walk.flags & (kWalkPrewarm | kWalkRecording | kWalkBakedPass | kWalkNoViewportCull |
                       kWalkCullCounts)) ||
        (walk.excluded && !walk.excluded->empty()) ||
        (walk.excludedSlots && !walk.excludedSlots->empty()) ||
        target->isClipEmpty())
        return false;
#if defined(__APPLE__)
    if (peach_paint::cssBackdropCapture &&
        (peach_paint::cssBackdropCapture->image || peach_paint::cssBackdropCapture->failed))
        return false;
#endif
    const SkMatrix total = target->getTotalMatrix();
    if (!total.isScaleTranslate() || total.getScaleX() <= 0 || total.getScaleY() <= 0)
        return false;
    const double dpr = std::max(0.5, walk.dpr);
    const double totalScale = std::max(static_cast<double>(total.getScaleX()),
                                       static_cast<double>(total.getScaleY()));
    const double zoom = totalScale / dpr;
    if (zoom > kOverviewReleaseZoom) {
        if (record.overview) record.overview->drawing = false;
        return false;
    }
    if (!(zoom > 0.0005)) return false;

    SkCanvas* device = peach_recorded::ProgramCanvas::target(target);
    SkSurface* deviceSurface = device ? device->getSurface() : nullptr;
    const void* owner = deviceSurface && deviceSurface->recorder()
            ? static_cast<const void*>(deviceSurface->recorder())
            : nullptr;
    if (!owner) return false;

    SkRect local1, localDpr;
    if (!pc.localCullBounds(target, walk.scissored, walk.dpr, local1, localDpr)) return false;

    if (!record.overview && record.slot >= 0 &&
        static_cast<size_t>(record.slot) < retainedPaints.size()) {
        for (auto& existing : retainedPaints[record.slot]) {
            if (existing.get() != &record && existing->overview) {
                record.overview = std::move(existing->overview);
                break;
            }
        }
    }
    if (!record.overview) record.overview = std::make_unique<OverviewCache>();
    OverviewCache& cache = *record.overview;
    const bool continuous = cache.drawing;
    cache.drawing = false;
    auto onScreen = [&](const OverviewCache::Cell& c) {
        return continuous && c.lastFrameMs >= cache.drawMs;
    };
    const bool moved = cache.hasLastMatrix && cache.lastMatrix != total;
    const bool translating = moved &&
            cache.lastMatrix.getScaleX() == total.getScaleX() &&
            cache.lastMatrix.getScaleY() == total.getScaleY();
    cache.lastMatrix = total;
    cache.hasLastMatrix = true;
    // kWalkAppMotion stays true whenever agent cursors animate on the board;
    // overview cell caching and the live motion snapshot must gate on actual
    // camera motion so idle Fit warms both immediately and flights blit in 1 draw.
    const bool inMotion = cameraMotion || moved;

    const SkColorInfo colorInfo = target->imageInfo().colorInfo();
    if (cache.owner != owner || cache.colorInfo != colorInfo ||
        cache.paintEpoch != walk.paintEpoch || cache.dpr != walk.dpr) {
        cache.clear();
        cache.owner = owner;
        cache.colorInfo = colorInfo;
        cache.paintEpoch = walk.paintEpoch;
        cache.dpr = walk.dpr;
    }
    cache.surface = deviceSurface;

    // a rim is one screen pixel. magnifying the old overview during a pan
    // would expand it around the live image, which draws at display scale.
    // cells are keyed by scaleKey, so switch rasterScale without wiping cached
    // fit cells or the idle-warmed live motion snapshot needed on Return-to-Fit.
    if (translating && zoom > kOverviewCreateMaxZoom && cache.rasterScale != totalScale) {
        cache.clearFallback();
        cache.rasterScale = totalScale;
    }
    const bool hasCells = !cache.cells.empty();
    const double maxUsableScale = inMotion && hasCells
            ? kOverviewReleaseZoom * dpr
            : cache.rasterScale * (inMotion ? 1.85 : 1.02);
    const double minUsableScale = cache.rasterScale * (inMotion ? 0.20 : 0.45);
    const bool scaleUsable = cache.rasterScale > 0 &&
            totalScale <= maxUsableScale && totalScale >= minUsableScale;
    if (!scaleUsable) {
        if (zoom > kOverviewCreateMaxZoom) {
            cache.clearFallback();
            return false;
        }
        const double prevScale = cache.rasterScale;
        if (inMotion && hasCells) {
            cache.clearFallback();
            cache.fallbackSubOverlayHash = cache.boardSubOverlayHash;
            cache.fallbackCells.reserve(cache.cells.size());
            for (const auto& [k, c] : cache.cells) {
                if (!c.image || !onScreen(c)) continue;
                cache.fallbackCells.push_back({c.image, c.srcRect, c.dstRect});
            }
        } else {
            cache.clearFallback();
        }
        const double idleMinScale = kOverviewIdleMinZoom * dpr;
        // Bound rasterScale so the visible viewport's overview cells fit well inside
        // kOverviewBudgetBytes (~24 MB) on huge boards (800+ tiles) instead of thrashing
        // 500+ MB of 1024px cells and falling back to uncached direct draws every frame.
        const double visibleWorldArea =
                std::max(1.0, static_cast<double>(localDpr.width()) *
                                      static_cast<double>(localDpr.height()));
        const double budgetMaxScale =
                std::max(totalScale, std::sqrt(6.0e6 / visibleWorldArea));
        const double cappedIdleMinScale = std::min(idleMinScale, budgetMaxScale);
        const double desiredScale = inMotion
                ? ((prevScale > 0 && totalScale > prevScale)
                           ? std::min(kOverviewCreateMaxZoom * dpr, budgetMaxScale)
                           : std::max(totalScale * 1.35, cappedIdleMinScale))
                : std::max(totalScale * 1.35, cappedIdleMinScale);
        const double targetScale = std::clamp(
                desiredScale, totalScale,
                std::min(kOverviewCreateMaxZoom * dpr, budgetMaxScale));
        cache.rasterScale = targetScale;
    } else if (!inMotion && !cache.fallbackCells.empty()) {
        cache.clearFallback();
    }

    const double rasterScale = cache.rasterScale;
    const uint32_t scaleKey = static_cast<uint32_t>(std::lround(rasterScale * 10000.0));
    const double rasterZoom = rasterScale / dpr;
    const size_t childCount = record.directChildren.size();
    cache.items.resize(childCount);
    cache.runs.clear();
    cache.staticImgScratch.clear();
    cache.paintedImgScratch.clear();
    cache.anchorScratch.clear();
    cache.liveOverlayScratch.clear();
    cache.subOverlayScratch.clear();

    uint32_t runStart = 0;
    uint32_t runNonEmpty = 0;
    uint32_t runAnchorStart = 0;
    uint32_t runOverlayStart = 0;
    uint32_t runSubOverlayStart = 0;
    bool runHasEmptyAnchor = false;
    SkRect runBounds = SkRect::MakeEmpty();
    SkRect runOverlayBounds = SkRect::MakeEmpty();
    bool inRun = false;
    bool hasAnyBigRun = false;
    constexpr float kOverlayGridCell = 1024.0f;
    auto clearOverlayGrid = [&]() {
        for (auto& bucket : cache.overlayGrid) bucket.clear();
    };
    auto addOverlayRect = [&](const SkRect& r) {
        if (r.isEmpty() || !r.isFinite()) return;
        const int gx0 = static_cast<int>(std::floor(r.left() / kOverlayGridCell));
        const int gx1 = static_cast<int>(std::floor(r.right() / kOverlayGridCell));
        const int gy0 = static_cast<int>(std::floor(r.top() / kOverlayGridCell));
        const int gy1 = static_cast<int>(std::floor(r.bottom() / kOverlayGridCell));
        if (gx1 - gx0 > 15 || gy1 - gy0 > 15) {
            for (auto& bucket : cache.overlayGrid) bucket.push_back(r);
            return;
        }
        for (int gy = gy0; gy <= gy1; ++gy) {
            const uint32_t row = static_cast<uint32_t>(gy & 15) << 4;
            for (int gx = gx0; gx <= gx1; ++gx) {
                cache.overlayGrid[row | static_cast<uint32_t>(gx & 15)].push_back(r);
            }
        }
    };
    auto hitsOverlayGrid = [&](const SkRect& r) -> bool {
        const int gx0 = static_cast<int>(std::floor(r.left() / kOverlayGridCell));
        const int gx1 = static_cast<int>(std::floor(r.right() / kOverlayGridCell));
        const int gy0 = static_cast<int>(std::floor(r.top() / kOverlayGridCell));
        const int gy1 = static_cast<int>(std::floor(r.bottom() / kOverlayGridCell));
        const int xEnd = std::min(gx1, gx0 + 15);
        const int yEnd = std::min(gy1, gy0 + 15);
        for (int gy = gy0; gy <= yEnd; ++gy) {
            const uint32_t row = static_cast<uint32_t>(gy & 15) << 4;
            for (int gx = gx0; gx <= xEnd; ++gx) {
                for (const SkRect& ov : cache.overlayGrid[row | static_cast<uint32_t>(gx & 15)]) {
                    if (SkRect::Intersects(ov, r)) return true;
                }
            }
        }
        return false;
    };
    clearOverlayGrid();
    auto closeRun = [&](uint32_t end, uint32_t anchorEnd, uint32_t subOverlayEnd) {
        if (!inRun) return;
        if (runNonEmpty >= kOverviewMinRun && !runBounds.isEmpty() && runBounds.isFinite()) {
            const uint32_t runOverlayEnd = static_cast<uint32_t>(cache.liveOverlayScratch.size());
            cache.runs.push_back({runStart, end, runNonEmpty, runAnchorStart, anchorEnd,
                                  runOverlayStart, runOverlayEnd, runSubOverlayStart,
                                  subOverlayEnd, runHasEmptyAnchor, runBounds});
            hasAnyBigRun = true;
        }
        inRun = false;
        runNonEmpty = 0;
        runAnchorStart = 0;
        runOverlayStart = 0;
        runSubOverlayStart = 0;
        runHasEmptyAnchor = false;
        runBounds.setEmpty();
        runOverlayBounds.setEmpty();
        clearOverlayGrid();
    };
    for (uint32_t idx = 0; idx < childCount; ++idx) {
        OverviewItem& item = cache.items[idx];
        const bool ok = inspectOverviewDrawable(
                walk, record.directChildren[idx].get(), rasterZoom, 0, 0, 0, 0, 0, idx, item,
                cache.staticImgScratch, cache.paintedImgScratch, cache.anchorScratch,
                cache.subOverlayScratch);
        if (ok) {
            const SkRect& overlapBox =
                    item.bodyBounds.isEmpty() ? item.bounds : item.bodyBounds;
            if (inRun && !item.empty &&
                (runOverlayStart < cache.liveOverlayScratch.size() ||
                 runSubOverlayStart < item.subOverlayStart) &&
                SkRect::Intersects(runOverlayBounds, overlapBox) &&
                hitsOverlayGrid(overlapBox)) {
                closeRun(idx, item.anchorStart, item.subOverlayStart);
            }
            if (!inRun) {
                inRun = true;
                runStart = idx;
                runNonEmpty = 0;
                runAnchorStart = item.anchorStart;
                runOverlayStart = static_cast<uint32_t>(cache.liveOverlayScratch.size());
                runSubOverlayStart = item.subOverlayStart;
                runHasEmptyAnchor = false;
                runBounds.setEmpty();
                runOverlayBounds.setEmpty();
            }
            if (!item.empty) {
                ++runNonEmpty;
                runBounds.join(item.bounds);
            } else if (item.anchorCount > 0) {
                runHasEmptyAnchor = true;
            }
            for (uint32_t k = 0; k < item.subOverlayCount; ++k) {
                const SkRect& subBounds = cache.subOverlayScratch[item.subOverlayStart + k].bounds;
                runOverlayBounds.join(subBounds);
                addOverlayRect(subBounds);
            }
        } else if (inRun && item.overlay && !item.bounds.isEmpty() && item.bounds.isFinite()) {
            bool hitsEarlier = false;
            if (SkRect::Intersects(runBounds, item.bounds)) {
                for (uint32_t j = runStart; j < idx; ++j) {
                    const OverviewItem& prev = cache.items[j];
                    if (prev.eligible && !prev.empty &&
                        SkRect::Intersects(prev.bounds, item.bounds)) {
                        hitsEarlier = true;
                        break;
                    }
                }
            }
            if (!hitsEarlier) {
                cache.liveOverlayScratch.push_back(idx);
                runOverlayBounds.join(item.bounds);
                addOverlayRect(item.bounds);
            } else {
                closeRun(idx, item.anchorStart, item.subOverlayStart);
            }
        } else {
            closeRun(idx, item.anchorStart, item.subOverlayStart);
        }
    }
    closeRun(static_cast<uint32_t>(childCount), static_cast<uint32_t>(cache.anchorScratch.size()),
             static_cast<uint32_t>(cache.subOverlayScratch.size()));
    uint64_t currentBoardSubOverlayHash = 14695981039346656037ull;
    for (const auto& ov : cache.subOverlayScratch) {
        currentBoardSubOverlayHash = overviewFnvFloat(currentBoardSubOverlayHash, ov.bounds.left());
        currentBoardSubOverlayHash = overviewFnvFloat(currentBoardSubOverlayHash, ov.bounds.top());
        currentBoardSubOverlayHash = overviewFnvFloat(currentBoardSubOverlayHash, ov.bounds.right());
        currentBoardSubOverlayHash = overviewFnvFloat(currentBoardSubOverlayHash, ov.bounds.bottom());
    }
    cache.boardSubOverlayHash = currentBoardSubOverlayHash;
    if (!hasAnyBigRun) return false;
    if (inMotion && totalScale != rasterScale && zoom > kOverviewCreateMaxZoom * 1.85) {
        constexpr uint32_t kOverviewMotionHandoffItems = 14;
        uint32_t visibleRunItems = 0;
        for (const auto& run : cache.runs) {
            if (!SkRect::Intersects(run.bounds, localDpr)) continue;
            for (uint32_t idx = run.start; idx < run.end; ++idx) {
                const OverviewItem& item = cache.items[idx];
                if (!item.empty && SkRect::Intersects(item.bounds, localDpr)) {
                    if (++visibleRunItems > kOverviewMotionHandoffItems) break;
                }
            }
            if (visibleRunItems > kOverviewMotionHandoffItems) break;
        }
        if (visibleRunItems <= kOverviewMotionHandoffItems) return false;
    }

    const double cellWorld = static_cast<double>(kOverviewCellPx) / rasterScale;
    const float apronWorld = static_cast<float>(kOverviewApronPx / rasterScale);
    const bool upscaledInMotion = inMotion && totalScale > rasterScale * 1.02;
    const int maxSidePx = std::min(static_cast<int>(hosts.params.maxSidePx),
                                   kOverviewCellPx + 2 * kOverviewApronPx);

    auto drawRangeDirect = [&](uint32_t from, uint32_t to) {
        for (uint32_t i = from; i < to; ++i) {
            const auto& child = record.directChildren[i];
            if (!child->dispatchDirect(target, pc)) child->draw(target);
        }
    };

    constexpr int kOverviewMotionMaxCells = 1;
    int rasterizedCells = 0;
    bool usedFallback = false;
    uint32_t cursor = 0;
    const float anchorPad = static_cast<float>(256.0 / std::max(0.05, zoom));
    const SkRect anchorCull = localDpr.makeOutset(anchorPad, anchorPad);
    for (uint32_t runIdx = 0; runIdx < cache.runs.size(); ++runIdx) {
        const auto& run = cache.runs[runIdx];
        if (cursor < run.start) drawRangeDirect(cursor, run.start);
        cursor = run.end;

        SkRect visibleRun = run.bounds;
        if (visibleRun.intersect(localDpr)) {
        const int32_t gxMin = static_cast<int32_t>(std::floor(visibleRun.left() / cellWorld));
        const int32_t gyMin = static_cast<int32_t>(std::floor(visibleRun.top() / cellWorld));
        const int32_t gxMax = static_cast<int32_t>(std::floor(visibleRun.right() / cellWorld));
        const int32_t gyMax = static_cast<int32_t>(std::floor(visibleRun.bottom() / cellWorld));
        cache.gridOrderScratch.clear();
        for (int32_t gy = gyMin; gy <= gyMax; ++gy) {
            for (int32_t gx = gxMin; gx <= gxMax; ++gx) {
                cache.gridOrderScratch.emplace_back(gx, gy);
            }
        }
        if (inMotion && !cache.fallbackCells.empty() && cache.gridOrderScratch.size() > 1) {
            const double cx = localDpr.centerX() / cellWorld - 0.5;
            const double cy = localDpr.centerY() / cellWorld - 0.5;
            std::sort(cache.gridOrderScratch.begin(), cache.gridOrderScratch.end(),
                      [cx, cy](const std::pair<int32_t, int32_t>& a,
                               const std::pair<int32_t, int32_t>& b) {
                          const double adx = a.first - cx, ady = a.second - cy;
                          const double bdx = b.first - cx, bdy = b.second - cy;
                          return adx * adx + ady * ady < bdx * bdx + bdy * bdy;
                      });
        }
        for (const auto [gx, gy] : cache.gridOrderScratch) {
            {
                const double gridLeftPx = static_cast<double>(gx) * kOverviewCellPx;
                const double gridTopPx = static_cast<double>(gy) * kOverviewCellPx;
                const double gridRightPx = gridLeftPx + kOverviewCellPx;
                const double gridBottomPx = gridTopPx + kOverviewCellPx;
                const SkRect cellWorldRect = SkRect::MakeLTRB(
                        static_cast<float>(gridLeftPx / rasterScale),
                        static_cast<float>(gridTopPx / rasterScale),
                        static_cast<float>(gridRightPx / rasterScale),
                        static_cast<float>(gridBottomPx / rasterScale));
                if (!SkRect::Intersects(cellWorldRect, localDpr)) continue;
                const SkRect cellQuery = cellWorldRect.makeOutset(apronWorld, apronWorld);
                cache.cellItemScratch.clear();
                SkRect tight = SkRect::MakeEmpty();
                uint64_t contentHash = 14695981039346656037ull;
                uint64_t subOverlayHash = 14695981039346656037ull;
                contentHash = overviewFnvMix(contentHash, static_cast<uint32_t>(gx));
                contentHash = overviewFnvMix(contentHash, static_cast<uint32_t>(gy));
                contentHash = overviewFnvDouble(contentHash, rasterScale);
                int cellNodes = 0;
                for (uint32_t i = run.start; i < run.end; ++i) {
                    const OverviewItem& item = cache.items[i];
                    if (!item.eligible || item.empty || !SkRect::Intersects(item.bounds, cellQuery))
                        continue;
                    cache.cellItemScratch.push_back(i);
                    tight.join(item.bounds);
                    contentHash = overviewFnvMix(contentHash, item.hash);
                    for (uint32_t k = 0; k < item.subOverlayCount; ++k) {
                        const SkRect& b = cache.subOverlayScratch[item.subOverlayStart + k].bounds;
                        subOverlayHash = overviewFnvFloat(subOverlayHash, b.left());
                        subOverlayHash = overviewFnvFloat(subOverlayHash, b.top());
                        subOverlayHash = overviewFnvFloat(subOverlayHash, b.right());
                        subOverlayHash = overviewFnvFloat(subOverlayHash, b.bottom());
                    }
                    cellNodes += item.nodes;
                }
                if (cache.cellItemScratch.empty()) continue;

                const OverviewCache::CellKey key{runIdx, scaleKey, gx, gy};
                auto found = cache.cells.find(key);
                if (found != cache.cells.end() && found->second.image &&
                    found->second.contentHash == contentHash &&
                    found->second.subOverlayHash == subOverlayHash &&
                    found->second.rasterScale == rasterScale) {
                    auto& cell = found->second;
                    cell.lastFrameMs = walk.frameMs;
                    target->drawImageRect(cell.image.get(), cell.srcRect, cell.dstRect,
                                          SkSamplingOptions(SkFilterMode::kLinear), nullptr,
                                          SkCanvas::kFast_SrcRectConstraint);
                    if (upscaledInMotion) {
                        noteMotion(target, walk.damageId, walk.dpr, cell.dstRect.left(),
                                   cell.dstRect.top(), cell.dstRect.width(), cell.dstRect.height());
                    }
                    if (walk.collect) walk.ink.join(total.mapRect(cell.dstRect));
                    walk.unrecorded++;
                    walk.drawn += cell.nodes;
                    for (int32_t s : cell.staticImgSlots) recordStaticImagePainted(s);
                    for (int32_t p : cell.paintedImgSlots) paintedImages.push_back(p);
                    continue;
                }

                // during camera motion, reuse an already-cached cell at this scale and
                // sub-overlay layout instead of spending 15-20ms mid-flight re-rasterizing
                // static tile frames; it refreshes cleanly on the first settled frame.
                if (inMotion && found != cache.cells.end() && found->second.image &&
                    found->second.subOverlayHash == subOverlayHash &&
                    found->second.rasterScale == rasterScale) {
                    auto& cell = found->second;
                    cell.lastFrameMs = walk.frameMs;
                    target->drawImageRect(cell.image.get(), cell.srcRect, cell.dstRect,
                                          SkSamplingOptions(SkFilterMode::kLinear), nullptr,
                                          SkCanvas::kFast_SrcRectConstraint);
                    noteMotion(target, walk.damageId, walk.dpr, cell.dstRect.left(),
                               cell.dstRect.top(), cell.dstRect.width(), cell.dstRect.height());
                    if (walk.collect) walk.ink.join(total.mapRect(cell.dstRect));
                    walk.unrecorded++;
                    walk.drawn += cell.nodes;
                    for (int32_t s : cell.staticImgSlots) recordStaticImagePainted(s);
                    for (int32_t p : cell.paintedImgSlots) paintedImages.push_back(p);
                    usedFallback = true;
                    continue;
                }

                // pace missing overview cell builds during camera motion by blitting prior
                // scale fallback cells once the per-frame cell budget is spent
                if (inMotion && rasterizedCells >= kOverviewMotionMaxCells) {
                    if (!cache.fallbackCells.empty() &&
                        cache.fallbackSubOverlayHash == cache.boardSubOverlayHash) {
                        bool drewFb = false;
                        {
                            SkAutoCanvasRestore clipRestore(target, true);
                            target->clipRect(cellWorldRect);
                            for (const auto& fb : cache.fallbackCells) {
                                if (!SkRect::Intersects(fb.dstRect, cellWorldRect))
                                    continue;
                                target->drawImageRect(fb.image.get(), fb.srcRect, fb.dstRect,
                                                      SkSamplingOptions(SkFilterMode::kLinear), nullptr,
                                                      SkCanvas::kFast_SrcRectConstraint);
                                drewFb = true;
                            }
                        }
                        if (drewFb) {
                            noteMotion(target, walk.damageId, walk.dpr, cellWorldRect.left(),
                                       cellWorldRect.top(), cellWorldRect.width(),
                                       cellWorldRect.height());
                            if (walk.collect) walk.ink.join(total.mapRect(cellWorldRect));
                            walk.unrecorded++;
                            walk.drawn += cellNodes;
                            for (uint32_t itemIdx : cache.cellItemScratch) {
                                const OverviewItem& item = cache.items[itemIdx];
                                for (uint32_t k = 0; k < item.staticImgCount; ++k)
                                    recordStaticImagePainted(
                                            cache.staticImgScratch[item.staticImgStart + k]);
                                for (uint32_t k = 0; k < item.paintedImgCount; ++k)
                                    paintedImages.push_back(
                                            cache.paintedImgScratch[item.paintedImgStart + k]);
                            }
                            usedFallback = true;
                            continue;
                        }
                    }
                }

                // rasterize missing or updated cell
                const double cellLeftPx = std::max(gridLeftPx, std::floor(tight.left() * rasterScale));
                const double cellTopPx = std::max(gridTopPx, std::floor(tight.top() * rasterScale));
                const double cellRightPx = std::min(gridRightPx, std::ceil(tight.right() * rasterScale));
                const double cellBottomPx = std::min(gridBottomPx, std::ceil(tight.bottom() * rasterScale));
                const int pixW = static_cast<int>(cellRightPx - cellLeftPx);
                const int pixH = static_cast<int>(cellBottomPx - cellTopPx);
                const int surfW = pixW + 2 * kOverviewApronPx;
                const int surfH = pixH + 2 * kOverviewApronPx;
                bool drewFromCache = false;
                if ((!inMotion || rasterizedCells < kOverviewMotionMaxCells) &&
                    pixW > 0 && pixH > 0 && surfW <= maxSidePx && surfH <= maxSidePx) {
                    const SkImageInfo info = target->imageInfo().makeWH(surfW, surfH);
                    const double estimate = static_cast<double>(info.minRowBytes()) * surfH;
                    if (found != cache.cells.end()) {
                        cache.eraseCell(found);
                        found = cache.cells.end();
                    }
                    if (cache.evictToFit(estimate, kOverviewBudgetBytes, walk.frameMs) &&
                        backings.makeRoom(estimate, motionMaxBytes, walk.frameMs)) {
                        sk_sp<SkSurface> surface = target->makeSurface(info);
                        if (surface) {
                            SkCanvas* cellCanvas = surface->getCanvas();
                            cellCanvas->clear(SK_ColorTRANSPARENT);
                            cellCanvas->translate(
                                    static_cast<float>(kOverviewApronPx - cellLeftPx),
                                    static_cast<float>(kOverviewApronPx - cellTopPx));
                            cellCanvas->scale(static_cast<float>(rasterScale),
                                              static_cast<float>(rasterScale));
                            SkCanvas* savedCanvas = walk.canvas;
                            const bool savedScissored = walk.scissored;
                            const bool savedCollect = walk.collect;
                            const bool savedOverview = overviewRasterizing;
                            walk.canvas = cellCanvas;
                            walk.scissored = false;
                            walk.collect = false;
                            overviewRasterizing = true;
                            {
                                peach_recorded::PooledProgramCanvas cellPc(cellCanvas);
                                for (uint32_t itemIdx : cache.cellItemScratch) {
                                    const OverviewItem& item = cache.items[itemIdx];
                                    const auto& child = record.directChildren[itemIdx];
                                    if (item.subOverlayCount > 0) {
                                        drawOverviewStaticItem(walk, child.get(), cellCanvas,
                                                               *cellPc.canvas,
                                                               cache.subOverlayScratch,
                                                               item.subOverlayStart,
                                                               item.subOverlayCount);
                                    } else if (!child->dispatchDirect(cellCanvas, *cellPc.canvas)) {
                                        child->draw(cellCanvas);
                                    }
                                }
                            }
                            overviewRasterizing = savedOverview;
                            walk.collect = savedCollect;
                            walk.scissored = savedScissored;
                            walk.canvas = savedCanvas;
                            sk_sp<SkImage> img = peach_surface_snapshot::take(std::move(surface));
                            if (img) {
                                const double actualBytes = std::max(
                                        estimate, static_cast<double>(img->textureSize()));
                                const SkRect srcRect = SkRect::MakeXYWH(
                                        static_cast<float>(kOverviewApronPx),
                                        static_cast<float>(kOverviewApronPx),
                                        static_cast<float>(pixW), static_cast<float>(pixH));
                                const SkRect dstRect = SkRect::MakeLTRB(
                                        static_cast<float>(cellLeftPx / rasterScale),
                                        static_cast<float>(cellTopPx / rasterScale),
                                        static_cast<float>(cellRightPx / rasterScale),
                                        static_cast<float>(cellBottomPx / rasterScale));
                                target->drawImageRect(img.get(), srcRect, dstRect,
                                                      SkSamplingOptions(SkFilterMode::kLinear),
                                                      nullptr, SkCanvas::kFast_SrcRectConstraint);
                                if (upscaledInMotion) {
                                    noteMotion(target, walk.damageId, walk.dpr, dstRect.left(),
                                               dstRect.top(), dstRect.width(), dstRect.height());
                                }
                                if (walk.collect) walk.ink.join(total.mapRect(dstRect));
                                walk.unrecorded++;
                                walk.drawn += cellNodes;
                                OverviewCache::Cell cell;
                                cell.image = std::move(img);
                                cell.srcRect = srcRect;
                                cell.dstRect = dstRect;
                                cell.contentHash = contentHash;
                                cell.subOverlayHash = subOverlayHash;
                                cell.rasterScale = rasterScale;
                                cell.bytes = actualBytes;
                                cell.lastFrameMs = walk.frameMs;
                                cell.nodes = cellNodes;
                                for (uint32_t itemIdx : cache.cellItemScratch) {
                                    const OverviewItem& item = cache.items[itemIdx];
                                    for (uint32_t k = 0; k < item.staticImgCount; ++k)
                                        cell.staticImgSlots.push_back(
                                                cache.staticImgScratch[item.staticImgStart + k]);
                                    for (uint32_t k = 0; k < item.paintedImgCount; ++k)
                                        cell.paintedImgSlots.push_back(
                                                cache.paintedImgScratch[item.paintedImgStart + k]);
                                }
                                if (cache.evictToFit(actualBytes, kOverviewBudgetBytes, walk.frameMs) &&
                                    backings.makeRoom(actualBytes, motionMaxBytes, walk.frameMs)) {
                                    cache.bytes += actualBytes;
                                    motionBytes += actualBytes;
                                    cache.cells.emplace(key, std::move(cell));
                                }
                                drewFromCache = true;
                                ++rasterizedCells;
                            }
                        }
                    }
                }
                if (!drewFromCache) {
                    SkAutoCanvasRestore clipRestore(target, true);
                    target->clipRect(cellWorldRect);
                    peach_recorded::PooledProgramCanvas fallbackPc(target);
                    const bool savedOverview = overviewRasterizing;
                    overviewRasterizing = true;
                    for (uint32_t itemIdx : cache.cellItemScratch) {
                        const OverviewItem& item = cache.items[itemIdx];
                        const auto& child = record.directChildren[itemIdx];
                        if (item.subOverlayCount > 0) {
                            drawOverviewStaticItem(walk, child.get(), target, *fallbackPc.canvas,
                                                   cache.subOverlayScratch, item.subOverlayStart,
                                                   item.subOverlayCount);
                        } else if (!child->dispatchDirect(target, *fallbackPc.canvas)) {
                            child->draw(target);
                        }
                    }
                    overviewRasterizing = savedOverview;
                }
            }
        }
        } else {
            walk.unrecorded++;
        }
        if (run.overlayStart < run.overlayEnd) {
            for (uint32_t o = run.overlayStart; o < run.overlayEnd; ++o) {
                const uint32_t itemIdx = cache.liveOverlayScratch[o];
                const OverviewItem& item = cache.items[itemIdx];
                if (!SkRect::Intersects(item.bounds, localDpr)) continue;
                const auto& child = record.directChildren[itemIdx];
                if (!child->dispatchDirect(target, pc)) child->draw(target);
            }
        }
        if (run.subOverlayStart < run.subOverlayEnd) {
            uint32_t visibleSubCount = 0;
            SkRect visibleSubBounds = SkRect::MakeEmpty();
            for (uint32_t o = run.subOverlayStart; o < run.subOverlayEnd; ++o) {
                const auto& ov = cache.subOverlayScratch[o];
                if (!SkRect::Intersects(ov.bounds, localDpr)) continue;
                ++visibleSubCount;
                visibleSubBounds.join(ov.bounds);
            }
            auto& snap = cache.liveSnapshot;
            const bool snapMatchesBoard = snap.image &&
                    snap.subOverlayHash == cache.boardSubOverlayHash;
            // Warm the full-board live sub-overlay snapshot while idle at Fit/overview
            // (only for the full board when runs == 1, never overwriting with a partial run).
            if (!inMotion && cache.runs.size() == 1 && visibleSubCount >= 48 &&
                zoom <= kOverviewCreateMaxZoom &&
                !run.bounds.isEmpty() && run.bounds.isFinite() &&
                (!snapMatchesBoard || walk.frameMs - snap.capturedMs >= 2500.0)) {
                const int maxSnapSide = std::min(2048, static_cast<int>(hosts.params.maxSidePx));
                const double maxDim = std::max(static_cast<double>(run.bounds.width()),
                                               static_cast<double>(run.bounds.height()));
                if (maxDim > 0 && maxSnapSide > 0) {
                    const double snapScale = std::min(
                            std::max(totalScale * 1.45, rasterScale * 0.8),
                            static_cast<double>(maxSnapSide) / maxDim);
                    const int snapW = std::clamp(
                            static_cast<int>(std::ceil(run.bounds.width() * snapScale)), 1,
                            maxSnapSide);
                    const int snapH = std::clamp(
                            static_cast<int>(std::ceil(run.bounds.height() * snapScale)), 1,
                            maxSnapSide);
                    const SkImageInfo snapInfo = target->imageInfo().makeWH(snapW, snapH);
                    const double snapEst = static_cast<double>(snapInfo.minRowBytes()) * snapH;
                    cache.clearLiveSnapshot();
                    if (cache.evictToFit(snapEst, kOverviewBudgetBytes, walk.frameMs) &&
                        backings.makeRoom(snapEst, motionMaxBytes, walk.frameMs)) {
                        sk_sp<SkSurface> snapSurf = target->makeSurface(snapInfo);
                        if (snapSurf) {
                            SkCanvas* snapCanvas = snapSurf->getCanvas();
                            snapCanvas->clear(SK_ColorTRANSPARENT);
                            snapCanvas->scale(static_cast<float>(snapScale),
                                              static_cast<float>(snapScale));
                            snapCanvas->translate(-run.bounds.left(), -run.bounds.top());
                            SkCanvas* savedCanvas = walk.canvas;
                            const bool savedScissored = walk.scissored;
                            const bool savedCollect = walk.collect;
                            walk.canvas = snapCanvas;
                            walk.scissored = false;
                            walk.collect = false;
                            {
                                peach_recorded::PooledProgramCanvas snapPc(snapCanvas);
                                for (uint32_t o = run.subOverlayStart; o < run.subOverlayEnd; ++o) {
                                    const auto& ov = cache.subOverlayScratch[o];
                                    peach_recorded::ProgramCanvas::TranslateScope ts(
                                            *snapPc.canvas, ov.ox, ov.oy);
                                    const double savedTx = walk.retainedTx;
                                    const double savedTy = walk.retainedTy;
                                    walk.retainedTx += ov.ox + ov.dtx;
                                    walk.retainedTy += ov.oy + ov.dty;
                                    if (!ov.drawable->dispatchDirect(snapCanvas, *snapPc.canvas))
                                        ov.drawable->draw(snapCanvas);
                                    walk.retainedTx = savedTx;
                                    walk.retainedTy = savedTy;
                                }
                            }
                            walk.collect = savedCollect;
                            walk.scissored = savedScissored;
                            walk.canvas = savedCanvas;
                            sk_sp<SkImage> snapImg =
                                    peach_surface_snapshot::take(std::move(snapSurf));
                            if (snapImg) {
                                const double actualBytes = std::max(
                                        snapEst, static_cast<double>(snapImg->textureSize()));
                                snap.image = std::move(snapImg);
                                snap.srcRect = SkRect::MakeWH(static_cast<float>(snapW),
                                                              static_cast<float>(snapH));
                                snap.dstRect = SkRect::MakeXYWH(
                                        run.bounds.left(), run.bounds.top(),
                                        static_cast<float>(snapW / snapScale),
                                        static_cast<float>(snapH / snapScale));
                                snap.rasterScale = snapScale;
                                snap.subOverlayHash = cache.boardSubOverlayHash;
                                snap.runIdx = runIdx;
                                snap.bytes = actualBytes;
                                snap.capturedMs = walk.frameMs;
                                cache.bytes += actualBytes;
                                motionBytes += actualBytes;
                            }
                        }
                    }
                }
            }
            bool drewLiveSnapshot = false;
            SkRect snapCoverage = SkRect::MakeEmpty();
            if (inMotion && visibleSubCount >= 48 && zoom <= kOverviewCreateMaxZoom * 1.85 &&
                !visibleSubBounds.isEmpty() && visibleSubBounds.isFinite()) {
                const bool snapValid = snapMatchesBoard && snap.runIdx == runIdx &&
                        totalScale <= snap.rasterScale * 12.0 &&
                        totalScale >= snap.rasterScale * 0.20;
                if (snapValid) {
                    target->drawImageRect(snap.image.get(), snap.srcRect, snap.dstRect,
                                          SkSamplingOptions(SkFilterMode::kLinear), nullptr,
                                          SkCanvas::kFast_SrcRectConstraint);
                    noteMotion(target, walk.damageId, walk.dpr, visibleSubBounds.left(),
                               visibleSubBounds.top(), visibleSubBounds.width(),
                               visibleSubBounds.height());
                    if (walk.collect) walk.ink.join(total.mapRect(visibleSubBounds));
                    walk.unrecorded++;
                    walk.drawn += static_cast<int>(visibleSubCount);
                    drewLiveSnapshot = true;
                    snapCoverage = snap.dstRect.makeOutset(2.0f, 2.0f);
                }
            }
            if (!drewLiveSnapshot || !snapCoverage.contains(visibleSubBounds)) {
                for (uint32_t o = run.subOverlayStart; o < run.subOverlayEnd; ++o) {
                    const auto& ov = cache.subOverlayScratch[o];
                    if (!SkRect::Intersects(ov.bounds, localDpr)) continue;
                    if (drewLiveSnapshot && snapCoverage.contains(ov.bounds)) continue;
                    peach_recorded::ProgramCanvas::TranslateScope translateScope(pc, ov.ox, ov.oy);
                    const double savedTx = walk.retainedTx, savedTy = walk.retainedTy;
                    walk.retainedTx += ov.ox + ov.dtx;
                    walk.retainedTy += ov.oy + ov.dty;
                    if (!ov.drawable->dispatchDirect(target, pc)) ov.drawable->draw(target);
                    walk.retainedTx = savedTx;
                    walk.retainedTy = savedTy;
                }
            }
        }
        if (run.anchorStart < run.anchorEnd &&
            (run.hasEmptyAnchor || SkRect::Intersects(run.bounds, anchorCull))) {
            bool deferredAnchors = false;
            for (uint32_t a = run.anchorStart; a < run.anchorEnd; ++a) {
                const auto& ov = cache.anchorScratch[a];
                const OverviewItem& item = cache.items[ov.itemIdx];
                if (!item.empty && !SkRect::Intersects(item.bounds, anchorCull)) continue;
                if (inMotion && !item.empty) {
                    deferredAnchors = true;
                    continue;
                }
                peach_recorded::ProgramCanvas::TranslateScope translateScope(pc, ov.ox, ov.oy);
                const double savedTx = walk.retainedTx, savedTy = walk.retainedTy;
                walk.retainedTx += ov.ox + ov.dtx;
                walk.retainedTy += ov.oy + ov.dty;
                if (!ov.drawable->dispatchDirect(target, pc)) ov.drawable->draw(target);
                walk.retainedTx = savedTx;
                walk.retainedTy = savedTy;
            }
            if (deferredAnchors) {
                noteMotion(target, walk.damageId, walk.dpr, localDpr.left(), localDpr.top(),
                           localDpr.width(), localDpr.height());
            }
        }
    }
    if (!usedFallback && !cache.fallbackCells.empty()) cache.clearFallback();
    if (cursor < childCount) drawRangeDirect(cursor, static_cast<uint32_t>(childCount));
    cache.filling = inMotion && rasterizedCells == kOverviewMotionMaxCells;
    cache.drawing = true;
    cache.drawMs = walk.frameMs;
    return true;
#else
    (void)walk; (void)target; (void)pc; (void)record;
    return false;
#endif
}

void drawDirectChildren(Walk& walk, SkCanvas* target, peach_recorded::ProgramCanvas& pc,
                        RetainedPaint& record) {
    if (drawDirectChildrenOverview(walk, target, pc, record)) return;
    for (const auto& child : record.directChildren) {
        if (!child->dispatchDirect(target, pc)) child->draw(target);
    }
}

std::unordered_set<int> hostKindSlots;
std::vector<uint8_t> hostKindPresent;
uint64_t hostKindVersion = 1;
std::vector<uint32_t> hostAncestorMark;
uint32_t hostMarkEpoch = 0;
double lastHostTreeClock = -1;
uint64_t lastHostKindVersion = 0;

bool subtreeHasHost(int slot) {
    const double treeClock = peach_scene_bookkeeping_clock()[0];
    if (treeClock != lastHostTreeClock || hostKindVersion != lastHostKindVersion) {
        const size_t cap = peach_core_scene::sceneSlots().capacity();
        if (treeClock < lastHostTreeClock) {
            hostKindSlots.clear();
            hostKindPresent.clear();
            for (size_t s = 0; s < cap; ++s) {
                if (ints(static_cast<int>(s))[kPaintKind] == kKindHost) {
                    hostKindSlots.insert(static_cast<int>(s));
                    markHostKindSlot(static_cast<int>(s), true);
                }
            }
        }
        if (++hostMarkEpoch == 0) {
            hostMarkEpoch = 1;
            std::fill(hostAncestorMark.begin(), hostAncestorMark.end(), 0);
        }
        if (hostAncestorMark.size() < cap) hostAncestorMark.resize(cap, 0);
        for (auto it = hostKindSlots.begin(); it != hostKindSlots.end();) {
            const int hostSlot = *it;
            if (hostSlot < 0 || static_cast<size_t>(hostSlot) >= cap ||
                ints(hostSlot)[kPaintKind] != kKindHost) {
                markHostKindSlot(hostSlot, false);
                it = hostKindSlots.erase(it);
                continue;
            }
            for (int at = hostSlot; at >= 0 && static_cast<size_t>(at) < cap;
                 at = ints(at)[kParent]) {
                if (hostAncestorMark[at] == hostMarkEpoch) break;
                hostAncestorMark[at] = hostMarkEpoch;
            }
            ++it;
        }
        lastHostTreeClock = treeClock;
        lastHostKindVersion = hostKindVersion;
    }
    return slot >= 0 && static_cast<size_t>(slot) < hostAncestorMark.size() &&
           hostAncestorMark[slot] == hostMarkEpoch;
}

std::shared_ptr<RetainedPaint> findRetained(const Walk& walk, int slot, const double key[kRetainedKeys],
                                            uint64_t revision, bool motion) {
    if (slot < 0 || static_cast<size_t>(slot) >= retainedPaints.size()) return nullptr;
    const auto& existing = retainedPaints[slot];
    const auto hit = std::find_if(existing.begin(), existing.end(),
                                  [&](const auto& record) { return record->key[13] == key[13]; });
    if (hit == existing.end() || (*hit)->revision != revision ||
        (*hit)->kind != ints(slot)[kPaintKind] || (!motion && (*hit)->moved))
        return nullptr;
    const double* previous = (*hit)->key;
    for (int at = 0; at < kRetainedKeys; at++) {
        // ancestor transform offsets (txOffX/txOffY) never affect recorded local
        // draws and are forwarded through drawRetained's retainedTx/Ty delta
        if (at == 9 || at == 10) continue;
        // motion already samples retained pixels at the composed transform.
        // layout translation uses that same tier, in the frame and in a
        // program compiling around the record; settling records exact
        // point coordinates again unless the shift is an exact integer number
        // of device pixels (preserving hairline and glyph subpixel snapping).
        if (at == 7 || at == 8) {
            if (motion) continue;
            if (!(*hit)->viewport && walk.dpr > 0) {
                const double px = (key[at] - previous[at]) * walk.dpr;
                if (std::isfinite(px) && std::abs(px - std::round(px)) <= 1e-6) continue;
            }
        }
        if (!(*hit)->hasText && at == 5) continue;
        if (!(*hit)->viewport && (at == 11 || at == 12)) continue;
        if (previous[at] != key[at]) return nullptr;
    }
    return *hit;
}

std::shared_ptr<RetainedPaint> findDirectRetained(const Walk& walk, int slot, double parentX,
                                                  double parentY, double txOffX, double txOffY,
                                                  double pathGen) {
    const double* d = doubles(slot);
    const int flags = walk.retaining ? walk.retainedFlags : walk.flags;
    const double key[kRetainedKeys] = {
        static_cast<double>(ints(slot)[kTag]), d[kSelfGen], pathGen, walk.floor,
        walk.paintEpoch, walk.fontGeneration, walk.dpr, parentX, parentY, txOffX, txOffY,
        walk.viewRight, walk.viewBottom,
        static_cast<double>(flags & ~kRetainedFrameFlags),
        walk.pathAlpha};
    const uint64_t revision = slot < static_cast<int>(retainedProgramRevisions.size())
                                      ? retainedProgramRevisions[slot] : 0;
    const bool motion = (flags & kWalkAppMotion) != 0 || cameraMotion;
    auto hit = findRetained(walk, slot, key, revision, motion);
    return hit && !hit->directChildren.empty() ? hit : nullptr;
}

bool walkInStaticSubtree = false;

static bool isSmallPureStaticSubtree(const Walk& walk, int rootSlot, double rootPathGen) {
    if (walk.preserveDepth || walk.pathAlpha != 1 || ints(rootSlot)[kPaintKind] != kKindBox)
        return false;
    if (ints(rootSlot)[kFirstChild] < 0) return false;
    constexpr int kMaxNodes = 48;
    constexpr int kMaxDepth = 6;
    struct Frame {
        int slot;
        double pathGen;
        int depth;
    };
    Frame stack[kMaxNodes];
    int top = 0;
    int visited = 0;
    auto pushChildren = [&](int parent, double parentPathGen, int nextDepth) -> bool {
        const int pFlags = ints(parent)[kFlags];
        if (pFlags & (kPortalHost | kPortalView | kDisplayContents | kMaskSlot))
            return false;
        if ((pFlags & kHoistHost) && peach_paint::hasFabricHoistMembers(parent))
            return false;
        if (cssPreservesDepth(parent) || mirrorChildren(parent)) return false;
        const double childPathGen = std::max(parentPathGen, doubles(parent)[kSelfGen]);
        if (pFlags & kHoistHost) {
            for (const int child : peach_paint::paintOrder(parent)) {
                if (ints(child)[kTextRole] == kTextFragment) continue;
                if (ints(child)[kParent] != parent || (ints(child)[kFlags] & kHoisted)) return false;
                if (++visited > kMaxNodes || top >= kMaxNodes) return false;
                stack[top++] = {child, childPathGen, nextDepth};
            }
        } else {
            for (int child = ints(parent)[kFirstChild]; child >= 0;
                 child = ints(child)[kNextSibling]) {
                if (ints(child)[kTextRole] == kTextFragment) continue;
                if (ints(child)[kFlags] & kHoisted) return false;
                if (++visited > kMaxNodes || top >= kMaxNodes) return false;
                stack[top++] = {child, childPathGen, nextDepth};
            }
        }
        return true;
    };
    if (!pushChildren(rootSlot, rootPathGen, 1)) return false;
    while (top > 0) {
        const Frame cur = stack[--top];
        const int s = cur.slot;
        const int32_t* si = ints(s);
        if (si[kFlags] & (kPortalView | kPortalHost | kDisplayContents | kMaskSlot))
            return false;
        if ((si[kFlags] & kHoistHost) && peach_paint::hasFabricHoistMembers(s))
            return false;
        if (walk.excluded &&
            std::binary_search(walk.excluded->begin(), walk.excluded->end(), si[kTag]))
            return false;
        if (walk.excludedSlots && s != walk.root &&
            std::binary_search(walk.excludedSlots->begin(), walk.excludedSlots->end(), s))
            return false;
        const int sScheme = peach_style_store::visualInterfaceStyle(s);
        if (sScheme && sScheme != walk.scheme) return false;
        if (listRowMoving(s)) return false;
        if (!classificationCurrent(walk, s, cur.pathGen)) classifyNative(walk, s, cur.pathGen);
        if (!retainedStatic(walk, s, cur.pathGen)) return false;
        const int kind = si[kPaintKind];
        if (kind == kKindHost || kind == kKindMaskedView) return false;
        if (kind == kKindText) {
            int tStack[16];
            int tTop = 0;
            for (int c = si[kFirstChild]; c >= 0; c = ints(c)[kNextSibling]) {
                if (tTop >= 16) return false;
                tStack[tTop++] = c;
            }
            while (tTop > 0) {
                const int tc = tStack[--tTop];
                if (ints(tc)[kTextRole] != kTextFragment) return false;
                for (int gc = ints(tc)[kFirstChild]; gc >= 0; gc = ints(gc)[kNextSibling]) {
                    if (tTop >= 16) return false;
                    tStack[tTop++] = gc;
                }
            }
            continue;
        }
        if (kind == kKindImage || kind == kKindPicture) {
            if (si[kFirstChild] >= 0) return false;
            continue;
        }
        if (kind == kKindBox && si[kFirstChild] >= 0) {
            if (cur.depth >= kMaxDepth) return false;
            if (!pushChildren(s, cur.pathGen, cur.depth + 1)) return false;
        }
    }
    return true;
}

std::shared_ptr<RetainedPaint> retainPaint(Walk& walk, int slot, double parentX,
                                         double parentY, double txOffX, double txOffY,
                                         double pathGen) {
    paintInvalidationActive = true;
    const double* d = doubles(slot);
    const int flags = walk.retaining ? walk.retainedFlags : walk.flags;
    const double key[kRetainedKeys] = {
        static_cast<double>(ints(slot)[kTag]), d[kSelfGen], pathGen, walk.floor,
        walk.paintEpoch, walk.fontGeneration, walk.dpr, parentX, parentY, txOffX, txOffY,
        walk.viewRight, walk.viewBottom,
        static_cast<double>(flags & ~kRetainedFrameFlags),
        walk.pathAlpha};
    const uint64_t revision = slot < static_cast<int>(retainedProgramRevisions.size())
                                      ? retainedProgramRevisions[slot] : 0;
    // a moving camera places a record by its transform alone, as motion does
    const bool motion = (flags & kWalkAppMotion) != 0 || cameraMotion;
    if (auto hit = findRetained(walk, slot, key, revision, motion)) return hit;
    auto record = std::make_shared<RetainedPaint>();
    record->slot = slot;
    if (walk.retainedStats) walk.retainedStats[1]++;
    std::copy(key, key + kRetainedKeys, record->key);
    record->revision = revision;
    record->kind = ints(slot)[kPaintKind];
    static SkRTreeFactory bounds;
    Walk compiling = walk;
    peach_replay::Scope observation(walk.frameMs, slot, false);
    peach_recorded::PooledDirectListCanvas directCapture(
            SkRect::MakeLTRB(-1e6f, -1e6f, 1e6f, 1e6f), &bounds);
    compiling.canvas = directCapture.get();
    compiling.flags = flags | kWalkNoViewportCull;
    compiling.retainedFlags = flags;
    compiling.retaining = true;
    compiling.retainedLive = 0;
    compiling.retainedStatic = 0;
    compiling.retainedMoved = false;
    compiling.retainedMovedBounds = SkRect::MakeEmpty();
    compiling.retainedViewport = false;
    compiling.retainedHasText =
        ints(slot)[kPaintKind] == kKindText || peach_text_input::ownsString(slot);
    compiling.drawn = 0;
    compiling.collect = false;
    compiling.scissored = false;
    compiling.damage = nullptr;
    Walk* previous = retainedWalk;
    retainedWalk = &compiling;
    const auto imageBase = paintedImages.size();
    const bool savedForceAnalytic = peach_box::gForceAnalyticSquircle;
    const bool savedTrackSquircle = peach_box::gTrackRecordedSquircle;
    const double savedRecordingBaseScale = peach_box::gRecordingBaseScale;
    const double savedSquircleRadius = peach_box::gRecordedMaxSquircleRadius;
    peach_box::gForceAnalyticSquircle = false;
    peach_box::gTrackRecordedSquircle = true;
    peach_box::gRecordingBaseScale = walk.dpr;
    peach_box::gRecordedMaxSquircleRadius = 0;
    const bool savedInStaticSubtree = walkInStaticSubtree;
    walkInStaticSubtree = isSmallPureStaticSubtree(compiling, slot, pathGen);
    if (ints(slot)[kPaintKind] != kKindSkip) {
        paintBox(compiling, slot, parentX, parentY, txOffX, txOffY, nullptr, pathGen,
                 ints(slot)[kPaintKind]);
    }
    walkInStaticSubtree = savedInStaticSubtree;
    const double recordedSquircleRadius = peach_box::gRecordedMaxSquircleRadius;
    peach_box::gForceAnalyticSquircle = savedForceAnalytic;
    peach_box::gTrackRecordedSquircle = savedTrackSquircle;
    peach_box::gRecordingBaseScale = savedRecordingBaseScale;
    peach_box::gRecordedMaxSquircleRadius = savedSquircleRadius;
    record->nodes = 1 + compiling.drawn + compiling.retainedStatic;
    record->live = compiling.retainedLive;
    record->moved = compiling.retainedMoved;
    record->movedBounds = compiling.retainedMovedBounds;
    record->viewport = compiling.retainedViewport;
    record->hasText = compiling.retainedHasText;
    // only images appended by this compilation belong to the new record.
    record->images.assign(paintedImages.begin() + imageBase,
                          paintedImages.end());
    paintedImages.resize(imageBase);
    if (record->live) {
        // live bounds change independently of this program's retained state.
        // a drawable retains the insertion sites, while a picture snapshots them.
        if (directCapture->directOnly) {
            if (!directCapture->drawables.empty())
                record->directChildren = std::move(directCapture->drawables);
        } else {
            record->program = directCapture->finishAsDrawable();
        }
        record->bounds = SkRect::MakeLTRB(-1e6f, -1e6f, 1e6f, 1e6f);
        const int slotFlags = ints(slot)[kFlags];
        if (!record->moved &&
            !(slotFlags & (kPresentedBox | kStickyHeader | kTransform | kTransformStyle | kHoistHost)) &&
            !subtreeHasHost(slot)) {
            const double* sd = doubles(slot);
            const InkExtent ext = computePaintExtent(
                    slot, parentX + sd[kX], parentY + sd[kY], sd[kWidth], sd[kHeight],
                    false, true, false);
            if (ext.known && !ext.keep && !ext.positionDependent &&
                ext.left <= ext.right && ext.top <= ext.bottom) {
                const SkRect bounds = SkRect::MakeLTRB(
                        static_cast<float>(ext.left), static_cast<float>(ext.top),
                        static_cast<float>(ext.right), static_cast<float>(ext.bottom));
                if (bounds.isFinite()) {
                    record->hasCullBounds = true;
                    record->cullBounds = bounds;
                    record->cullBoundsGen = sd[kBoundsGen];
                }
            }
        }
    } else {
        if (!directCapture->materialized && directCapture->drawables.empty()) {
            record->bounds = SkRect::MakeEmpty();
        } else {
            if (!directCapture->materialized) directCapture->materialize();
            record->picture = directCapture->finishAsPicture();
            record->bounds = record->picture->cullRect();
            record->squircleRadius = recordedSquircleRadius;
        }
    }
    retainedWalk = previous;
    if (static_cast<size_t>(slot) >= retainedPaints.size())
        retainedPaints.resize(static_cast<size_t>(slot) + 1);
    auto& records = retainedPaints[slot];
    auto found = std::find_if(records.begin(), records.end(),
                              [&](const auto& entry) { return entry->key[13] == key[13]; });
    bool dataGenChanged = false;
    if (found != records.end()) {
        dataGenChanged = backings.revision((*found)->picture) != backings.revision(record->picture);
        if ((*found)->overview)
            record->overview = std::move((*found)->overview);
        *found = record;
    } else {
        for (auto& existing : records) {
            if (existing->overview) {
                record->overview = std::move(existing->overview);
                break;
            }
        }
        dataGenChanged = true;
        records.push_back(record);
    }
    if (dataGenChanged) peach_backdrop::bumpSubtreeDataGen(slot);
    return record;
}

sk_sp<peach_recorded::WalkDrawable> makeRetainedDraw(std::shared_ptr<RetainedPaint> record,
                                                     bool account, double dx, double dy,
                                                     double dtx, double dty) {
    return sk_make_sp<RetainedDraw>(std::move(record), account, dx, dy, dtx, dty);
}
sk_sp<peach_recorded::WalkDrawable> makeLiveRetainedDraw(const Walk& walk, int slot, double x,
                                                         double y, double tx, double ty,
                                                         double pathGen) {
    return sk_make_sp<LiveRetainedDraw>(walk, slot, x, y, tx, ty, pathGen);
}

void clearRetainedPaints() {
    retainedPaints.clear();
    for (RetainedSite& site : retainedSites) {
        site.live = false;
        site.everStatic = false;
    }
}
void clearRetainedOverview(RetainedPaint& record, SkCanvas* canvas) {
    if (record.overview) record.overview->clearFor(canvas);
}

}  // namespace peach_walk
