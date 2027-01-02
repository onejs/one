#include "walk_internal.h"
#include "../image/image_paint_host.h"
#include "../composite/compositor_recording.h"

extern "C" {
// absent where the frame profile is not linked
__attribute__((weak)) int peach_rec_profile_get_flags();
__attribute__((weak)) void peach_rec_profile_note_live_view(const char*, uint64_t);
}

using namespace peach_walk;
using namespace peach_scene;

namespace peach_walk {

// react native's image clips its content to its corners only when its view clips: with overflow
// visible, RCTImageComponentView's image view clips to its square bounds (RAN iOS 27). a css
// replaced element clips to its border radius whatever its overflow.
const double* imageClipRadii(int slot, const ImageRecord& record, const double* radii) {
    static constexpr double square[4] = {0, 0, 0, 0};
    const int flags = static_cast<int>(record.lanes[peach_image_paint::kFlags]);
    return (flags & peach_image_paint::kRN) && !(ints(slot)[kFlags] & kOverflowClip) ? square : radii;
}

static SkImage* resolveLiveDrawImage(const Walk& walk, SkCanvas* target, const ImageRecord& rec,
                                     double drawW, double drawH, int& flags) {
    SkImage* img = rec.image.get();
    if (!img || !(flags & peach_image_paint::kLive) ||
        (walk.flags & (kWalkPrewarm | kWalkRecording)) ||
        (img->width() <= 1 && img->height() <= 1) ||
        static_cast<int>(rec.lanes[peach_image_paint::kSampling]) != 0 ||
        static_cast<int>(rec.lanes[peach_image_paint::kMode]) == peach_image::kRepeat)
        return img;
    const SkMatrix& m = target->getTotalMatrix();
    const double pending = recordingScale(walk);
    const double deviceW = drawW * std::hypot(double(m[0]), double(m[3])) * pending;
    const double deviceH = drawH * std::hypot(double(m[1]), double(m[4])) * pending;
    const bool downscaled = deviceW * 1.5 < img->width() || deviceH * 1.5 < img->height();
#ifdef SK_GRAPHITE
    if ((flags & peach_image_paint::kGpu) && img->isTextureBacked()) {
        if (img->hasMipmaps()) return img;
        if (downscaled) {
            if (!rec.mipmapped) {
                SkSurface* surface = target->getSurface();
                if (!surface) surface = walk.surface;
                if (surface && surface->recorder() && surface->baseRecorder()) {
                    rec.mipmapped = img->makeSubset(
                        surface->baseRecorder(), img->bounds(), {true});
                }
            }
            if (rec.mipmapped && rec.mipmapped->hasMipmaps()) {
                flags |= peach_image_paint::kMipmaps;
                return rec.mipmapped.get();
            }
        } else if (rec.mipmapped) {
            rec.mipmapped.reset();
        }
        return img;
    }
#endif
    if (downscaled) flags |= peach_image_paint::kMipmaps;
    return img;
}

static bool shrunkSurface(const Walk& walk) { return walk.dpr * 2 < walk.deviceScale; }

// linear reads two source pixels, so a surface below half its device's scale skips
// rows of a layer's bitmap and loses thin strokes. there the bitmap shrinks by mipmaps.
static int surfaceSampling(const Walk& walk, const ImageRecord& rec) {
    const int sampling = static_cast<int>(rec.lanes[peach_image_paint::kSampling]);
    if (!shrunkSurface(walk)) return sampling;
    if (sampling == peach_image_paint::kSampleLinear) return peach_image_paint::kTrilinear;
    if (sampling == peach_image_paint::kNearestMagnification) return peach_image_paint::kTrilinearNearest;
    return sampling;
}

// the record's draw at its box, clipped to its content box with the scene's radii
void drawImage(const Walk& walk, SkCanvas* canvas, const ImageRecord& record, double x,
               double y, double w, double h, const double* radii) {
    if (!record.image) return;
    double lanes[peach_image_paint::kLanes];
    std::copy_n(record.lanes, peach_image_paint::kLanes, lanes);
    lanes[peach_image_paint::kPending] = recordingScale(walk);
    lanes[peach_image_paint::kSampling] = surfaceSampling(walk, record);
    int flags = static_cast<int>(lanes[peach_image_paint::kFlags]) & ~peach_image_paint::kGpu;
    if (walk.flags & kWalkGpuBacked) flags |= peach_image_paint::kGpu;
    if (walk.dpr < walk.deviceScale) flags |= peach_image_paint::kShrunkSurface;
    if (flags & peach_image_paint::kContentsCenter) settleOnCanvasPixels(walk, x, y, w, h);
    if (drawsWireframe()) {
        flags |= peach_image_paint::kWireframe;
        const auto& wireframe = peach_wireframe::state();
        const SkColor4f ink = wireframe.ink, ground = wireframe.ground;
        const float colors[8] = {ink.fR, ink.fG, ink.fB, ink.fA,
                                 ground.fR, ground.fG, ground.fB, ground.fA};
        std::copy_n(colors, 8, lanes + peach_image_paint::kWireInk);
    } else {
        flags &= ~peach_image_paint::kWireframe;
    }
    SkImage* drawImg = resolveLiveDrawImage(walk, canvas, record, w, h, flags);
    lanes[peach_image_paint::kFlags] = flags;
    SkImage* patches[9];
    for (int i = 0; i < 9; ++i) patches[i] = record.patches[i].get();
    peach_image_paint::draw(canvas, kClientPaintWalk ? peach_wireframe::state().surface : nullptr,
                            lanes, drawImg,
                            patches, x, y, w, h, radii, nullptr);
}

// a record holds for the paint that published it while nothing it was
// resolved from changed; a text's paragraph also holds only at the density

bool imageCurrent(const Walk& walk, int slot) {
    if (walk.flags & kWalkJsImage) return false;
    const auto* record = imageRecord(slot);
    if (!record || !record->live) return false;
#ifndef PEACH_CORE_ABI
    if (kClientPaintWalk && peach_core_scene::sceneReplayed(slot) &&
        record->leafRevision != peach_image_record::read(slot).revision) return false;
#endif
    return leafSizeCurrent(slot, *record);
}

// a picture holding text asks javascript in a pass without text
bool pictureCurrent(const Walk& walk, int slot) {
    if (slot >= static_cast<int>(pictures.size())) return false;
    if (drawsWireframe() && peach_paint::policyKind(slot, "svg-root")) return false;
    const PictureRecord& record = pictures[slot];
    return record.live && leafSizeCurrent(slot, record) &&
           (record.dpr == 0 || record.dpr == walk.dpr) &&
           (record.fontGeneration < 0 || (!(walk.flags & kWalkJsText) &&
                                          record.fontGeneration == walk.fontGeneration));
}

// the ink as a color filter: every fragment of a leaf takes the ink's color at
// its own alpha. the ink shader samples its backdrop at one point, the leaf's
// centre, so it does not depend on where it is evaluated. this is SrcIn of the
// ink over the leaf drawn alone: sequential source-over draws of one color
// compose to that color at their union's alpha. graphite knows it by the
// position javascript gives it in the known-effect list

#ifndef PEACH_STANDALONE_CORE
struct DecodedLeafPicture {
    uint64_t revision = 0;
    sk_sp<SkPicture> picture;
    double rasterDpr = 0;
    sk_sp<SkPicture> raster;
    peach_node node = PEACH_NODE_NONE;
    int kitVersion = -1;
};

static void noteLiveView(const Walk& walk, const std::string& view, uint64_t revision) {
    if (peach_rec_profile_note_live_view &&
        (walk.flags & (kWalkPrewarm | kWalkPrewarmContext)) == 0)
        peach_rec_profile_note_live_view(view.c_str(), revision);
}

peach_style_store::SlotPool<LiveImageCache> liveImages;
extern "C" int peach_layout_rtl(int32_t slot);
extern "C" int peach_layout_style_live(int slot);
extern "C" int peach_image_kit_version();
extern "C" void peach_paint_build_ink(int slot);

// a preview covers a cold scene until its decoder supplies the first live pixels.
static void awaitLiveImage() {
    if (!prewarmSlice.surface || !prewarmSlice.resumable || prewarmStopped) return;
    // keep the path to this leaf open, but finish preparing its siblings.
    leavePrewarmUnfinished(false);
    prewarmSlice.counts[5] = peach_render::kPrewarmWaitingForLiveImage;
}

static void demandImportedImage(int slot) {
    const auto rec = peach_image_record::read(slot);
    if (!rec.length) return;
    if (rec.key().starts_with("live:")) return awaitLiveImage();
    uint64_t hash = 14695981039346656037ULL;
    for (const unsigned char c : rec.key()) {
        hash ^= c;
        hash *= 1099511628211ULL;
    }
    if (peach_leaf_record::setImageDemand(slot, hash ? hash : 1ULL))
        paintedImages.push_back(slot);
}

bool paintNativeLiveImage(Walk& walk, int slot, double x, double y, double w, double h) {
    if (w <= 0 || h <= 0) return false;
    const int tag = ints(slot)[kTag];
    if (tag < 0) return false;
    const double selfGen = doubles(slot)[kSelfGen];
    const int rtl = peach_layout_rtl(slot);
    const bool rootRtl = peach_paint::policyContext.rootRtl;
    const bool dark = peach_paint::policyContext.dark;
    const int kitVersion = peach_image_kit_version();
    auto& cache = peach_image::image_cache();
    SkSurface* surface = walk.canvas->getSurface();
    if (!surface) surface = walk.surface;
    auto* current = liveImages.find(slot);
    const auto previousOutput = current && current->tag == tag
            ? current->output : LiveImageCache::Output::Other;
    bool ready = previousOutput == LiveImageCache::Output::Image && current->selfGen == selfGen &&
        current->boxWidth == w && current->boxHeight == h && current->dpr == walk.dpr &&
        current->paintEpoch == walk.paintEpoch && current->rtl == rtl &&
        current->rootRtl == rootRtl && current->dark == dark &&
        !peach_layout_style_live(slot) &&
        peach_core_scene::styleFamiliesToSample(slot, 3u) == 0 &&
        current->frameSlot && current->frameSlot->held &&
        current->frameSlot->held->version == kitVersion &&
        (cache.load_flags(current->node) & peach_image::kLoadStarted) != 0 &&
        cache.node_key(current->node) == current->uri;
    const bool changed = !ready || current->frameSlot->revision != current->frameRevision;
    if (ready && changed) {
        auto& entry = *current;
        cache.set_held_image(entry.node, entry.frameSlot->held);
        if (!peach_image_paint::updateLiveImage(
                entry.record, static_cast<SkImage*>(entry.frameSlot->held->image),
                entry.needsResolve, surface, entry.node)) {
            ready = false;
        } else {
            entry.frameRevision = entry.frameSlot->revision;
        }
    }
    if (!ready) {
        const int node = peach_image::cache_node_id(slot, tag);
        std::string uri;
        std::shared_ptr<const peach_image::DeviceFrameSlot> frameSlot;
        if (!peach_image::resolve_ready_device_frame(node, slot, uri, frameSlot)) {
            liveImages.erase(slot);
            return false;
        }
        if (!frameSlot) {
            if (peach_core_scene::sceneImported(slot)) awaitLiveImage();
            auto& entry = liveImages.write(slot);
            entry.output = LiveImageCache::Output::Empty;
            entry.tag = tag;
            entry.frameSlot.reset();
            entry.record = {};
            if (previousOutput != LiveImageCache::Output::Empty) peach_backdrop::invalidate(slot);
            walk.unrecorded++;
            cache.node_draw(node, cache.recording_picture(), false);
            return true;
        }
        ImageRecord record;
        bool needsResolve = false;
        if (peach_image_paint::prepareLiveRecord(
                slot, node, surface, x, y, w, h, walk.dpr,
                (walk.flags & kWalkGpuBacked) != 0,
                (walk.flags & kWalkRecording) != 0, record, needsResolve) <= 0) {
            liveImages.erase(slot);
            return false;
        }
        current = &liveImages.write(slot);
        auto& entry = *current;
        entry.output = LiveImageCache::Output::Image;
        entry.needsResolve = needsResolve;
        entry.hasTint = peach_paint::policyTrue(peach_paint::nodeProps(slot).get("__hasTint"));
        entry.rootRtl = rootRtl;
        entry.dark = dark;
        entry.tag = tag;
        entry.node = node;
        entry.rtl = rtl;
        entry.selfGen = selfGen;
        entry.boxWidth = w;
        entry.boxHeight = h;
        entry.dpr = walk.dpr;
        entry.paintEpoch = walk.paintEpoch;
        entry.frameRevision = frameSlot->revision;
        entry.uri = std::move(uri);
        entry.frameSlot = std::move(frameSlot);
        entry.record = std::move(record);
    }
    auto& entry = *current;
    entry.frameSlot->drawn = true;
    noteLiveView(walk, entry.uri, entry.frameRevision);
    walk.unrecorded++;
    cache.node_draw(entry.node, cache.recording_picture(), false);
    if (entry.hasTint) peach_paint_build_ink(slot);
    if (changed || (slot < static_cast<int>(inks.size()) && inks[slot].glass >= 0))
        peach_backdrop::invalidate(slot);
    sk_sp<SkShader> ink = inkShader(walk, slot, w, h);
    if (ink) {
        Inked inked(walk.canvas, std::move(ink), nullptr);
        drawImage(walk, inked.canvas(), entry.record, x, y, w, h,
                  imageClipRadii(slot, entry.record, entry.record.lanes + peach_image_paint::kRadii));
    } else {
        drawImage(walk, walk.canvas, entry.record, x, y, w, h,
                  imageClipRadii(slot, entry.record, entry.record.lanes + peach_image_paint::kRadii));
    }
    return true;
}

static const ImageRecord* liveImageRecord(int slot) {
    if (const auto* entry = liveImages.find(slot);
        entry && entry->tag == ints(slot)[kTag] && entry->output == LiveImageCache::Output::Image &&
        entry->record.live && entry->record.image)
        return &entry->record;
    return nullptr;
}

static void invalidateLiveImage(int slot) {
    if (auto* entry = liveImages.find(slot)) entry->output = LiveImageCache::Output::Other;
}
#endif

const ImageRecord* opaqueImageRecord(int slot) {
#ifndef PEACH_STANDALONE_CORE
    if (const auto* record = liveImageRecord(slot)) return record;
#endif
    return imageRecord(slot);
}

bool cssPreservesDepth(int slot);

bool listRowMoving(int slot) {
#ifndef PEACH_CORE_ABI
    const auto rowMotion = peach::scene_list::presentation(slot);
    return rowMotion.offset != 0 || rowMotion.opacity != 1 || rowMotion.clipping;
#else
    return false;
#endif
}

void recordStaticImagePainted(int slot) {
    if (peach_paint::nodeFacts(slot).clientInputs || peach_core_scene::sceneReplayed(slot)) {
        paintedImages.push_back(slot);
    }
#ifndef PEACH_STANDALONE_CORE
    else if (const int tag = ints(slot)[kTag]; tag >= 0) {
        if (const auto* entry = liveImages.find(slot); entry && entry->tag == tag && entry->frameSlot)
            entry->frameSlot->drawn = true;
        auto& cache = peach_image::image_cache();
        cache.node_draw(peach_image::cache_node_id(slot, tag), cache.recording_picture(), false);
    }
#endif
}

bool isPlainClipChainNode(int slot, bool isLeaf) {
    const int32_t* i = ints(slot);
    const double* d = doubles(slot);
    if (d[kOpacity] != 1 || d[kStickyHidden] != 0 || d[kZoomScale] != 0 || d[kScrollX] != 0)
        return false;
    const int allowedBits = kPaintAntialias | kPaintFold | kPaintLayer |
                            kPaintCaRounded | kPaintSizeFree |
                            (isLeaf ? (kPaintClip | kPaintClipBorderBox) : 0);
    if (i[kPaintBits] & ~allowedBits) return false;
    const int flags = i[kFlags];
    const int disallowedFlags =
            kDisplayContents | kPresentedBox | kStickyHeader |
            kPortalView | kSourceLayerProjection | kVerticalScroll |
            (isLeaf ? (kTransformUnbounded | kPresentationLayerTransform)
                    : (kTransform | kTransformStyle));
    if (flags & disallowedFlags) return false;
    if (i[kTextRole] == kTextFragment || peach_layout::inlineElided(slot) ||
        cssPreservesDepth(slot))
        return false;
    const auto& facts = peach_paint::nodeFacts(slot);
    if (facts.displaced || facts.gradientMask || facts.cssClip ||
        facts.cssBlendIsolation || facts.pixelSnapped || facts.flatten ||
        facts.coreAnimationLayer || facts.canvasOutline || facts.backface ||
        facts.noteScale == peach_paint::CanvasNoteScale::anchor ||
        (facts.flags & (peach_paint::kNodeTextInput | peach_paint::kNodeTextContent |
                        peach_paint::kNodeExternalPaint)))
        return false;
    if (filterRecord(slot) || glassEdge(slot) || androidRipple(slot) ||
        androidSwitch(slot) || peach_glass_tint::at(slot) ||
        (!importedGlassContent.empty() && importedGlassContent.count(slot)) ||
        (!peach_glass_container::frames.empty() && peach_glass_container::container(slot)) ||
        drawsIndicatorInWalk(slot) ||
        (slot < static_cast<int>(fadingEdges.size()) && fadingEdges[slot].edges) ||
        (slot < static_cast<int>(inlineFragments.size()) && !inlineFragments[slot].empty()) ||
        (slot < static_cast<int>(inks.size()) && inks[slot].glass >= 0))
        return false;
    if (peach_paint::cssPaintProjection(slot).host >= 0 || mirrorChildren(slot) ||
        peach_paint::surfaceFrameDraws(slot) || peach_paint::refreshShows(slot))
        return false;
    if (peach_zoom::Backdrop backdrop;
        peach_zoom::backdropFor(slot, d[kWidth], d[kHeight], backdrop))
        return false;
    if (listRowMoving(slot)) return false;
    return true;
}

#ifndef PEACH_STANDALONE_CORE
void refreshReplayedLiveImage(const Walk& walk, int slot, ImageRecord& rec) {
    if (!peach_core_scene::sceneReplayed(slot) && !peach_core_scene::sceneImported(slot)) return;
    if (!(static_cast<int>(rec.lanes[peach_image_paint::kFlags]) & peach_image_paint::kLive)) return;
    const auto saved = peach_image_record::read(slot);
    const auto key = saved.key();
    if (!key.starts_with("live:")) return;
    const int tag = ints(slot)[kTag];
    const int cacheId =
        (tag >= 0 || peach_core_scene::sceneImported(slot)) ? peach_image::cache_node_id(slot, tag) : 0;
    if (auto* live = static_cast<SkImage*>(peach_image::bind_imported_live_frame(cacheId, key))) {
        const std::string view =
            cacheId ? peach_image::image_cache().node_key(cacheId) : std::string(key);
        const uint64_t rev = peach_image::live_frame_revision(view);
        if (rec.image.get() != live || rec.liveFrameRevision != rev) {
            rec.image = sk_ref_sp(live);
            rec.mipmapped.reset();
            rec.liveFrameRevision = rev;
            rec.lanes[peach_image_paint::kImage] = peach::pointerLane(live);
            peach_backdrop::invalidate(slot);
        }
        if (peach_rec_profile_get_flags && peach_rec_profile_get_flags() & 1) {
            noteLiveView(walk, view, rev);
        }
    }
}
#endif

extern "C" bool peach_scene_image_is_live(int slot) {
    if (slot < 0) return false;
#ifndef PEACH_STANDALONE_CORE
    if (liveImageRecord(slot)) return true;
#endif
    const auto* rec = imageRecord(slot);
    return rec && rec->live && rec->image &&
           (static_cast<int>(rec->lanes[peach_image_paint::kFlags]) & peach_image_paint::kLive) != 0;
}

bool drawDirectSoleClipImage(Walk& walk, SkCanvas* target, double x, double y,
                             double w, double h, const double radii[4], double shape,
                             bool hasFill, const float fill[4], double fillShape,
                             int fillAA, int fillCaRounded, const CoverChain& cover) {
    if (!cover.soleLeaf || cover.len <= 0) return false;
    if (walk.retaining || walkTrace || tableRaster || scrollRaster || drawsWireframe() ||
        walk.swiftUIOpacity < 1 || walk.pathAlpha < 1 || walk.preserveDepth ||
        !embeddedPictures.empty() || target->isClipEmpty() ||
        (walk.flags & (kWalkPrewarm | kWalkRecording | kWalkCullCounts)))
        return false;
#if defined(__APPLE__)
    if (peach_paint::cssBackdropCapture &&
        (peach_paint::cssBackdropCapture->image || peach_paint::cssBackdropCapture->failed))
        return false;
#endif
    constexpr double kEps = 1e-3;
    if (cover.parentSlot < 0 || ints(cover.parentSlot)[kTag] != cover.parentTag ||
        ints(cover.parentSlot)[kFirstChild] != cover.slots[0])
        return false;
    double ox = 0, oy = 0;
    for (int idx = 0; idx < cover.len; idx++) {
        const int s = cover.slots[idx];
        const int tag = cover.tags[idx];
        if (s < 0 || ints(s)[kTag] != tag) return false;
        const int32_t* si = ints(s);
        if (si[kNextSibling] >= 0) return false;
        if (idx + 1 < cover.len) {
            if (si[kFirstChild] != cover.slots[idx + 1]) return false;
        } else if (si[kFirstChild] >= 0) {
            return false;
        }
        if (walk.excludedSlots && s != walk.root &&
            std::binary_search(walk.excludedSlots->begin(), walk.excludedSlots->end(), s))
            return false;
        if (walk.excluded &&
            std::binary_search(walk.excluded->begin(), walk.excluded->end(), tag))
            return false;
        if (!isPlainClipChainNode(s, idx == cover.len - 1)) return false;
        const double* sd = doubles(s);
        ox += sd[kX];
        oy += sd[kY];
    }
    const int leafSlot = cover.slots[cover.len - 1];
    const int32_t* li = ints(leafSlot);
    const double recW = doubles(leafSlot)[kWidth], recH = doubles(leafSlot)[kHeight];
    if (!(recW > 0 && recH > 0)) return false;
    double leafLeft = ox, leafTop = oy, leafScaleX = 1, leafScaleY = 1;
    if ((li[kFlags] & kTransformStyle) && !(li[kFlags] & kTransform)) return false;
    if (li[kFlags] & kTransform) {
        double m[9];
        peach_scene::paintMatrix(leafSlot, ox, oy, m);
        if (!(m[1] == 0 && m[3] == 0 && m[6] == 0 && m[7] == 0 &&
              m[8] == 1 && m[0] > 0 && m[4] > 0))
            return false;
        leafLeft = m[0] * ox + m[2];
        leafTop = m[4] * oy + m[5];
        leafScaleX = m[0];
        leafScaleY = m[4];
    }
    const ImageRecord* rec = nullptr;
#ifndef PEACH_STANDALONE_CORE
    LiveImageCache* liveEntry = nullptr;
    if (auto* held = liveImages.find(leafSlot);
        held && held->tag == li[kTag] && held->output != LiveImageCache::Output::Other) {
        LiveImageCache& entry = *held;
        if (entry.output != LiveImageCache::Output::Image) return false;
        const double selfGen = doubles(leafSlot)[kSelfGen];
        const int rtl = peach_layout_rtl(leafSlot);
        const bool rootRtl = peach_paint::policyContext.rootRtl;
        const bool dark = peach_paint::policyContext.dark;
        const int kitVersion = peach_image_kit_version();
        auto& cache = peach_image::image_cache();
        const bool ready =
            entry.selfGen == selfGen && entry.boxWidth == recW && entry.boxHeight == recH &&
            entry.dpr == walk.dpr && entry.paintEpoch == walk.paintEpoch && entry.rtl == rtl &&
            entry.rootRtl == rootRtl && entry.dark == dark && !entry.hasTint &&
            !peach_layout_style_live(leafSlot) &&
            peach_core_scene::styleFamiliesToSample(leafSlot, 3u) == 0 &&
            entry.frameSlot && entry.frameSlot->held &&
            entry.frameSlot->held->version == kitVersion &&
            (cache.load_flags(entry.node) & peach_image::kLoadStarted) != 0 &&
            cache.node_key(entry.node) == entry.uri;
        if (!ready) return false;
        if (entry.frameSlot->revision != entry.frameRevision) {
            SkSurface* surface = target->getSurface();
            if (!surface) surface = walk.surface;
            cache.set_held_image(entry.node, entry.frameSlot->held);
            if (!peach_image_paint::updateLiveImage(
                    entry.record, static_cast<SkImage*>(entry.frameSlot->held->image),
                    entry.needsResolve, surface, entry.node))
                return false;
            entry.frameRevision = entry.frameSlot->revision;
            peach_backdrop::invalidate(leafSlot);
        }
        liveEntry = &entry;
        rec = &entry.record;
    } else if (li[kPaintKind] == kKindImage) {
        if (!imageCurrent(walk, leafSlot)) return false;
        ImageRecord* mutableRec =
            leafSlot >= 0 && leafSlot < static_cast<int>(images.size()) ? images[leafSlot].get() : nullptr;
        const bool imported =
            peach_core_scene::sceneReplayed(leafSlot) || peach_core_scene::sceneImported(leafSlot);
        if (!mutableRec || !mutableRec->live || !mutableRec->image ||
            (!imported &&
             (static_cast<int>(mutableRec->lanes[peach_image_paint::kFlags]) & peach_image_paint::kLive)))
            return false;
        if (imported) refreshReplayedLiveImage(walk, leafSlot, *mutableRec);
        rec = mutableRec;
    } else {
        return false;
    }
#else
    if (li[kPaintKind] != kKindImage || !imageCurrent(walk, leafSlot)) return false;
    rec = imageRecord(leafSlot);
    if (!rec || !rec->live || !rec->image) return false;
#endif
    if (!rec || !rec->live || !rec->image) return false;
    const int imgFlags = static_cast<int>(rec->lanes[peach_image_paint::kFlags]);
    if (imgFlags & (peach_image_paint::kBlurred | peach_image_paint::kCapPatches |
                    peach_image_paint::kWireframe | peach_image_paint::kContentsCenter |
                    peach_image_paint::kSwiftSnap |
                    peach_image_paint::kMirrored | peach_image_paint::kMultiply))
        return false;
    if (rec->lanes[peach_image_paint::kAlpha] != 1 ||
        rec->lanes[peach_image_paint::kBlurRadius] != 0 ||
        rec->lanes[peach_image_paint::kTint + 3] >= 0)
        return false;
    for (int i = 0; i < 4; i++) {
        if (!std::isfinite(rec->lanes[peach_image_paint::kPad + i]) ||
            rec->lanes[peach_image_paint::kRadii + i] > 0 ||
            rec->lanes[peach_image_paint::kSlices + i] > 0)
            return false;
    }
    const double padL = rec->lanes[peach_image_paint::kPad];
    const double padT = rec->lanes[peach_image_paint::kPad + 1];
    const double padR = rec->lanes[peach_image_paint::kPad + 2];
    const double padB = rec->lanes[peach_image_paint::kPad + 3];
    const double contentW = recW - padL - padR;
    const double contentH = recH - padT - padB;
    if (!(contentW > 0 && contentH > 0)) return false;
    const int mode = static_cast<int>(rec->lanes[peach_image_paint::kMode]);
    if (mode == peach_image::kRepeat) return false;
    const double iw = rec->image->width(), ih = rec->image->height();
    if (!(iw > 0 && ih > 0)) return false;
    if (rec->boxWidth > 0 && rec->boxHeight > 0 &&
        (std::abs(rec->boxWidth - recW) > kEps || std::abs(rec->boxHeight - recH) > kEps))
        return false;
    if (inkShader(walk, leafSlot, recW, recH)) return false;

    double placeOut[10];
    if (imgFlags & peach_image_paint::kPlaced) {
        std::copy_n(rec->lanes + peach_image_paint::kPlacement, 10, placeOut);
    } else {
        double placeIn[26];
        std::copy_n(rec->lanes + peach_image_paint::kPlacement, 26, placeIn);
        placeIn[0] = mode;
        placeIn[2] = iw;
        placeIn[3] = ih;
        placeIn[4] = contentW;
        placeIn[5] = contentH;
        peach_image::place(placeIn, placeOut);
    }

    const double contentLeft = leafLeft + padL * leafScaleX;
    const double contentTop = leafTop + padT * leafScaleY;
    const double contentRight = contentLeft + contentW * leafScaleX;
    const double contentBottom = contentTop + contentH * leafScaleY;
    const bool contentCovers =
            contentLeft <= kEps && contentTop <= kEps &&
            contentRight >= w - kEps && contentBottom >= h - kEps;
    const double dstLeft = contentLeft + (placeOut[4] + placeOut[5]) * leafScaleX;
    const double dstTop = contentTop + (placeOut[6] + placeOut[7]) * leafScaleY;
    const double dstRight = dstLeft + placeOut[8] * leafScaleX;
    const double dstBottom = dstTop + placeOut[9] * leafScaleY;
    const double visLeft = std::max(dstLeft, contentLeft);
    const double visTop = std::max(dstTop, contentTop);
    const double visRight = std::min(dstRight, contentRight);
    const double visBottom = std::min(dstBottom, contentBottom);
    const bool occluded = rec->image->isOpaque() &&
        visLeft <= kEps && visTop <= kEps &&
        visRight >= w - kEps && visBottom >= h - kEps;

    walk.unrecorded++;
#ifndef PEACH_STANDALONE_CORE
    if (liveEntry) {
        liveEntry->frameSlot->drawn = true;
        noteLiveView(walk, liveEntry->uri, liveEntry->frameRevision);
        auto& cache = peach_image::image_cache();
        cache.node_draw(liveEntry->node, cache.recording_picture(), false);
    } else {
        recordStaticImagePainted(leafSlot);
    }
#else
    recordStaticImagePainted(leafSlot);
#endif
    if (walk.collect) {
        const SkMatrix total = target->getTotalMatrix();
        if (!total.hasPerspective()) {
            walk.ink.join(total.mapRect(SkRect::MakeXYWH(
                    static_cast<float>(x), static_cast<float>(y),
                    static_cast<float>(w), static_cast<float>(h))));
        }
    }
    if (hasFill && !occluded) {
        peach_box_fill(target, fill[0], fill[1], fill[2], fill[3], x, y, w, h,
                       radii[0], radii[1], radii[2], radii[3], fillShape, fillAA, -1,
                       nullptr, nullptr, fillCaRounded, recordingScale(walk));
    }
    SkAutoCanvasRestore restore(target, true);
    peach_box_clip_padding(target, x, y, w, h, radii[0], radii[1], radii[2], radii[3],
                           shape, 0, 0, 0, 0);
    if (!contentCovers && (dstLeft < contentLeft - kEps || dstTop < contentTop - kEps ||
                           dstRight > contentRight + kEps || dstBottom > contentBottom + kEps)) {
        target->clipRect(SkRect::MakeLTRB(
                static_cast<float>(x + contentLeft), static_cast<float>(y + contentTop),
                static_cast<float>(x + contentRight), static_cast<float>(y + contentBottom)));
    }
    int drawFlags = imgFlags & ~peach_image_paint::kGpu;
    if (walk.flags & kWalkGpuBacked) drawFlags |= peach_image_paint::kGpu;
    const auto drawDirect = [&](double oxDraw, double oyDraw) {
        SkImage* drawImg =
            resolveLiveDrawImage(walk, target, *rec, placeOut[8], placeOut[9], drawFlags);
        const int sampling = surfaceSampling(walk, *rec);
        if (drawFlags != imgFlags || sampling != rec->lanes[peach_image_paint::kSampling]) {
            double lanes[peach_image_paint::kLanes];
            std::copy_n(rec->lanes, peach_image_paint::kLanes, lanes);
            lanes[peach_image_paint::kFlags] = drawFlags;
            lanes[peach_image_paint::kSampling] = sampling;
            peach_image_paint::drawPreplacedUnclipped(target, lanes, drawImg, oxDraw, oyDraw,
                                                      placeOut);
        } else {
            peach_image_paint::drawPreplacedUnclipped(target, rec->lanes, drawImg, oxDraw, oyDraw,
                                                      placeOut);
        }
    };
    if (leafScaleX != 1 || leafScaleY != 1) {
        target->translate(static_cast<float>(x + leafLeft), static_cast<float>(y + leafTop));
        target->scale(static_cast<float>(leafScaleX), static_cast<float>(leafScaleY));
        drawDirect(0, 0);
    } else {
        drawDirect(x + leafLeft, y + leafTop);
    }
    walk.drawn++;
    return true;
}

// anchored vectors stay at screen size while the board moves. reuse a full-density
// backing only while their own origin moves, then draw the exact path at rest.
static bool drawMovingAnchor(Walk& walk, int slot, PictureRecord& record) {
    if (!(walk.flags & kWalkGpuBacked) || (walk.flags & (kWalkRecording | kWalkPrewarm)) ||
        walk.retaining || scrollRaster || tableRaster || record.fontGeneration >= 0 ||
        canvasAncestorScale(slot) != peach_paint::CanvasNoteScale::anchor)
        return false;
    const auto matrix = walk.canvas->getTotalMatrix();
    const SkPoint origin = {matrix.getTranslateX(), matrix.getTranslateY()};
    const auto last = std::exchange(record.anchorOrigin, origin);
    if ((walk.flags & kWalkAppMotion) && last.isFinite() && last != origin &&
        !matrix.hasPerspective() && matrix.getMaxScale() <= walk.dpr &&
        backingDraw(walk, slot, record.picture, record.picture->cullRect(), 0, 0))
        return true;
    if (backings.setMotion(walk.canvas, record.picture, walk.dpr, false))
        peach_backdrop::bumpSubtreeDataGen(slot);
    return false;
}

// a leaf draws from its record, published first when it is missing or stale,
// and says whether it did; javascript draws a leaf it does not publish. kept
// out of paintBox: inlined, its kilobytes of locals sit in every level of the
// walk's recursion, and a deep tree's frames overflow the stack into statics
[[clang::noinline]] bool paintLeaf(Walk& walk, int slot, int kind, double x, double y, double w, double h) {
    const auto deferRecording = [&]() -> bool {
        if (walk.flags & kWalkRecording) recordingLeafDeferred = true;
        return false;
    };
    const bool imageKind = kind == kKindImage || kind == kKindJs;
    const bool textCullable = kind == kKindText && !walk.collect && w > 0 && h > 0 &&
        !(ints(slot)[kFlags] & kPaintEscapes);
    // a prewarm search builds the records of leaves its clips hide
    if (!(walk.flags & kWalkPrewarm) &&
        (walk.canvas->isClipEmpty() ||
         (imageKind && walk.canvas->quickReject(SkRect::MakeXYWH(
                 static_cast<float>(x), static_cast<float>(y),
                 static_cast<float>(w), static_cast<float>(h)))) ||
         (textCullable && walk.canvas->quickReject(SkRect::MakeLTRB(
                 static_cast<float>(x - 64), static_cast<float>(y - 64),
                 static_cast<float>(x + w + 64), static_cast<float>(y + h + 64)))))) {
        walk.unrecorded++;
        return false;
    }
    if (kind == kKindImage && !embeddedPictures.empty() && paintEmbedded(walk, slot, x, y, w, h))
        return true;
    bool current = kind == kKindText    ? textCurrent(walk, slot)
                   : kind == kKindImage ? imageCurrent(walk, slot)
                                        : kind == kKindPicture && pictureCurrent(walk, slot);
#if defined(__APPLE__) || defined(__ANDROID__)
    if (!current && kind == kKindPicture && peach_paint::cssRasterPictures) {
        const auto& source = *peach_paint::cssRasterPictures;
        current = source.prepare(source.context, slot);
    }
#endif
#ifndef PEACH_STANDALONE_CORE
    if (kind == kKindPicture) peach_image::image_cache().leaf_draw(slot);
#endif
    if (!current) {
        if (!kClientPaintWalk) return false;
        const bool prewarm = (walk.flags & kWalkPrewarm) ||
            (flattenCanvas && (walk.flags & kWalkPrewarmContext));
        walk.unrecorded++;
        // a speculative scroll band must not upload images outside the live clip.
        if (imageKind && scrollAbort(kStripAbortImage)) return false;
        if (kind == kKindText && peach_text_input::holdsCaret(slot) &&
            scrollAbort(kStripAbortVolatile)) return false;
#ifndef PEACH_STANDALONE_CORE
        const bool nativeVector = kind == kKindPicture &&
            (peach_core_scene::sceneController(slot) ||
             peach_uikit::ownsNode(peach_core_scene::sceneSlots().handle(slot)));
        const bool replayedImage = kind == kKindImage && peach_core_scene::sceneReplayed(slot);
        const bool deviceImage = imageKind && !replayedImage && !(walk.flags & kWalkJsImage) &&
            !drawsWireframe() && peach_paint::policyKind(slot, "image");
        if (!deviceImage && imageKind) invalidateLiveImage(slot);
        if (!deviceImage)
#endif
            peach_backdrop::invalidate(slot);
#ifndef PEACH_STANDALONE_CORE
        if (kind == kKindText) {
            if (walk.flags & kWalkJsText) return false;
            if (prewarm && prewarmOutOfBudget(false)) return false;
            const bool ready = peach_core_scene::sceneReplaysText(slot)
                ? importedTextLeaf(walk.dpr, walk.fontGeneration, slot)
                : prepareWalkTextLeaf(walk, slot, x, y, w);
            if (!ready) return deferRecording();
            if (prewarm) prewarmSlice.counts[1]++;
        } else if (replayedImage) {
            if (prewarm && prewarmOutOfBudget(false)) return false;
#if defined(__EMSCRIPTEN__) && !defined(PEACH_GUEST)
            if (prewarm && peach_image_paint::distantFile(slot)) return deferRecording();
#endif
            if (!importedImageLeaf(walk, slot)) {
                demandImportedImage(slot);
                deferRecording();
#if defined(__EMSCRIPTEN__) && !defined(PEACH_GUEST)
                const auto* before = imageRecord(slot);
                if (!before || !before->live || !leafSizeCurrent(slot, *before) ||
                    !peach_image_paint::holdsFile(slot))
#endif
                    return false;
            }
            if (prewarm) prewarmSlice.counts[1]++;
        } else if (kind == kKindPicture &&
                   (peach_paint::nodeFacts(slot).pictureContents ||
                    ((peach_core_scene::sceneImported(slot) || nativeVector) &&
                     peach_paint::policyKind(slot, "svg-root")))) {
            if (prewarm && prewarmOutOfBudget(false)) return false;
            const auto saved = peach_leaf_record::read(slot);
            const bool wireframe = drawsWireframe();
            const bool contents = peach_paint::nodeFacts(slot).pictureContents;
            // a replayed leaf without shape children only has the recorded vector.
            const bool replay = peach_core_scene::sceneReplayed(slot) &&
                (!wireframe || !peach_paint::policyChild(slot));
#if PEACH_LOCAL_PICTURE_CONTENTS
            const bool hasLocalContent = contents && slot >= 0 &&
                slot < static_cast<int>(localPictureContents.size()) &&
                localPictureContents[slot].picture != nullptr;
#else
            const bool hasLocalContent = false;
#endif
            if (hasLocalContent || ((contents || nativeVector || replay) &&
                saved.type == PEACH_SCENE_SVG_PICTURE && saved.length)) {
                std::shared_ptr<DecodedLeafPicture> decoded;
                peach_scene_svg_picture_record header{};
                sk_sp<SkPicture> picture;
                uint64_t drawnRevision = saved.revision;
#if PEACH_LOCAL_PICTURE_CONTENTS
                if (hasLocalContent) {
                    const auto& local = localPictureContents[slot];
                    picture = local.picture;
                    header.flags = local.iosInlineText ? uint32_t(PEACH_SCENE_PICTURE_TEXT) : 0u;
                    header.contentsOnly = true;
                } else
#endif
                {
                    std::memcpy(&header, saved.bytes, sizeof header);
#if defined(__EMSCRIPTEN__) && !defined(PEACH_GUEST)
                    // the source outlives the paint cache cleared when this leaf changes
                    if (header.flags & PEACH_SCENE_PICTURE_SHARED_IMAGES) {
                        if (auto* source = peach_image_paint::PictureSource::at(slot))
                            picture = sk_ref_sp(source->picture());
                    }
#endif
#ifdef __EMSCRIPTEN__
                    if ((header.flags & PEACH_SCENE_PICTURE_ENCODED_IMAGES) &&
#ifndef PEACH_GUEST
                        !peach_image::canDecodeEncodedOffThread() &&
#endif
                        !peach_gif_require_picture_decoder()) return deferRecording();
#endif
                    auto& cached = peach_leaf_record::decodedPicture(slot);
                    const int kitVersion = peach_image_kit_version();
                    if (cached && cached->kitVersion != kitVersion) cached.reset();
                    if (cached && cached->revision == saved.revision) picture = cached->picture;
                    if (!picture) {
                        if (header.flags & PEACH_SCENE_PICTURE_ENCODED_IMAGES)
                            peach_image::image_cache().leaf_begin(slot);
                        picture = peach_text_transport::picture(saved.bytes + sizeof header, header.bytes,
                                                                peach_text_transport::pictureScope(slot), slot);
                        const peach_node node = peach_core_scene::sceneSlots().handle(slot);
                        if (picture) {
                            if (!cached) cached = std::make_shared<DecodedLeafPicture>();
                            *cached = {saved.revision, picture, 0, nullptr, node, kitVersion};
                        } else {
                            // a canvas keeps its last picture while the next one's images decode
                            deferRecording();
                            if (!cached || cached->node != node) return false;
                            picture = cached->picture;
                            drawnRevision = cached->revision;
                        }
                    }
                    if (cached && cached->revision == saved.revision) decoded = cached;
                }
                if (contents) {
                    const bool iosInlineText = (header.flags & PEACH_SCENE_PICTURE_TEXT) != 0;
                    if (iosInlineText && (walk.flags & kWalkJsText)) return false;
                    sk_sp<SkPicture> drawn = picture;
                    if (iosInlineText && walk.dpr > 0) {
                        // rasterize ios inline text at the viewer's draw dpr so zoomed tiles stay crisp.
                        if (decoded && decoded->raster && decoded->rasterDpr == walk.dpr) {
                            drawn = decoded->raster;
                        } else {
                            SkRect bounds = picture->cullRect();
                            bounds.fLeft = std::floor(bounds.left() * walk.dpr) / walk.dpr;
                            bounds.fTop = std::floor(bounds.top() * walk.dpr) / walk.dpr;
                            const double rw = std::ceil(bounds.width() * walk.dpr);
                            const double rh = std::ceil(bounds.height() * walk.dpr);
                            const double vw = walk.viewRight > 0 ? walk.viewRight : 4096.0;
                            const double vh = walk.viewBottom > 0 ? walk.viewBottom : 4096.0;
                            if (rw > 0 && rw <= std::ceil(vw * walk.dpr) &&
                                rh > 0 && rh <= std::ceil(vh * walk.dpr)) {
                                const SkSurfaceProps props(SkSurfaceProps::kIosTextMask_Flag,
                                        kUnknown_SkPixelGeometry, 0, 1);
                                const auto info = SkImageInfo::Make(static_cast<int>(rw), static_cast<int>(rh),
                                        kRGBA_8888_SkColorType, kPremul_SkAlphaType, SkColorSpace::MakeSRGB());
                                if (auto backing = SkSurfaces::Raster(info, &props)) {
                                    auto* local = backing->getCanvas();
                                    local->scale(static_cast<float>(walk.dpr), static_cast<float>(walk.dpr));
                                    local->translate(-bounds.left(), -bounds.top());
                                    local->drawPicture(picture);
                                    const auto rasterBounds = SkRect::MakeXYWH(bounds.left(), bounds.top(),
                                            static_cast<float>(rw / walk.dpr), static_cast<float>(rh / walk.dpr));
                                    SkPictureRecorder recorder;
                                    recorder.beginRecording(rasterBounds)->drawImageRect(
                                            backing->makeImageSnapshot(), rasterBounds,
                                            SkSamplingOptions(SkFilterMode::kLinear));
                                    drawn = recorder.finishRecordingAsPicture();
                                    if (decoded) {
                                        decoded->rasterDpr = walk.dpr;
                                        decoded->raster = drawn;
                                    }
                                }
                            }
                        }
                    }
                    peach_scene_set_picture(slot, peach::pointerLane(drawn.get()),
                                            iosInlineText ? walk.fontGeneration : -1, 0,
                                            iosInlineText ? walk.dpr : 0);
                    if (slot >= 0) {
                        pictures[slot].contentsOnly = true;
                        pictures[slot].inlineTextRaster = drawn.get() != picture.get();
                        pictures[slot].leafRevision = hasLocalContent ? 0 : drawnRevision;
                        pictures[slot].localContent = hasLocalContent;
                    }
                } else {
                    // replayed/imported pictures are already recorded; store dpr=0 so viewing
                    // a 3x recording on a 2x display does not miss pictureCurrent every frame.
                    peach_scene_set_picture(slot, peach::pointerLane(picture.get()),
                        (header.flags & PEACH_SCENE_PICTURE_TEXT) ? walk.fontGeneration : -1,
                        header.drawnNodes, 0);
                    if (slot >= 0) {
                        pictures[slot].leafRevision = hasLocalContent ? 0 : drawnRevision;
                        pictures[slot].localContent = hasLocalContent;
                    }
                }
                walk.drawn += header.drawnNodes;
            } else if (contents) {
                peach_scene_set_picture_contents(slot, 0);
            } else if (!nativeVector) {
                const int flags = peach_svg::frameFlags(walk.android, int64_t(walk.paintEpoch) & 1,
                    walk.flags & kWalkRecording, walk.flags & kWalkJsText, wireframe);
                SkSurface* surface = walk.canvas->getSurface();
                const int result = peach_paint_build_svg(slot, peach::pointerLane(walk.canvas),
                    peach::pointerLane(surface ? surface : walk.surface), x, y, w, h, flags, walk.dpr,
                    walk.deviceScale > 0 ? walk.deviceScale : walk.dpr, walk.fontGeneration,
                    walk.paintEpoch, peach_paint::classificationContext.ckVersion,
                    peach::pointerLane(walkFonts ? walkFonts : callerFonts));
                walk.drawn += result < 0 ? -result - 1 : result - 1;
                if (result < 0) return false;
            }
            if (prewarm) prewarmSlice.counts[1]++;
        } else if (peach_paint::policyKind(slot, "lottie")) {
            if (prewarm && prewarmOutOfBudget(false)) return false;
            if (!::peach_lottie_prepare_leaf(slot, x, y, w, h,
                    walk.deviceScale > 0 ? walk.deviceScale : walk.dpr,
                    (peach_paint::nodeFacts(slot).flags & peach_paint::kNodeRtl) != 0,
                    (static_cast<int64_t>(walk.paintEpoch) & 1) != 0)) return false;
            if (prewarm) prewarmSlice.counts[1]++;
        } else
#endif
        {
            if (prewarm && prewarmOutOfBudget(false)) return false;
#ifndef PEACH_STANDALONE_CORE
            if (deviceImage) {
                if (paintNativeLiveImage(walk, slot, x, y, w, h)) {
                    if (prewarm) prewarmSlice.counts[1]++;
                    return true;
                }
                invalidateLiveImage(slot);
                peach_backdrop::invalidate(slot);
            }
#endif
#ifdef PEACH_GUEST
            return false;
#else
            const int hostKind = peach_paint::policyKind(slot,"image") ? 0 : 1;
            const int flat = flattenCanvas ? flattenRoot : -1;
            int ready = 0;
#ifndef PEACH_STANDALONE_CORE
            if (hostKind == 1) {
                const int svgFlags = ((walk.flags & kWalkRecording) ? 1 : 0) |
                    ((walk.flags & kWalkJsText) ? 2 : 0) | (flat >= 0 ? 4 : 0);
                SkSurface* targetSurface = walk.canvas->getSurface();
                ready = traced(&WalkTrace::leaves, [&] {
                    return peach_surface_render_svg(slot, peach::pointerLane(walk.canvas),
                        peach::pointerLane(targetSurface ? targetSurface : walk.surface),
                        x, y, w, h, svgFlags, walk.dpr, walk.paintEpoch,
                        peach::pointerLane(walkFonts ? walkFonts : callerFonts));
                });
            } else
#endif
            {
#if !defined(PEACH_STANDALONE_CORE) && !defined(PEACH_CORE_ABI)
                const auto previous = std::exchange(clientLeafCanvas, walk.canvas);
                SkSurface* targetSurface = walk.canvas->getSurface();
                peach_image::LeafPaintArgs leafArgs{};
                leafArgs.slot = slot;
                leafArgs.x = x;
                leafArgs.y = y;
                leafArgs.w = w;
                leafArgs.h = h;
                leafArgs.kind = hostKind;
                leafArgs.dpr = walk.dpr;
                leafArgs.recording = (walk.flags & kWalkRecording) != 0;
                leafArgs.flattenRoot = flat;
                leafArgs.recordingTarget = (scrollRaster || tableRaster || flat >= 0)
                                               ? (targetSurface ? targetSurface : walk.surface)
                                               : nullptr;
                ready = traced(&WalkTrace::leaves, [&] {
                    return peach_image::paintImageLeaf(
                        walk.canvas, targetSurface ? targetSurface : walk.surface, leafArgs);
                });
                clientLeafCanvas = previous;
#else
                (void)hostKind;
                (void)flat;
#endif
            }
            if (!ready) return false;
            if (prewarm) prewarmSlice.counts[1]++;
#endif
        }
    } else if (kind == kKindPicture) {
        walk.drawn += pictures[slot].drawnNodes;
    }
#ifndef PEACH_STANDALONE_CORE
    if (current && imageKind) invalidateLiveImage(slot);
#endif
    // an image's draw stamps its cache entry, and a leaf under glass takes
    // this frame's backdrop: an ancestor drawn from its ink record skips both
    if (imageKind || (slot < static_cast<int>(inks.size()) && inks[slot].glass >= 0)) {
        walk.unrecorded++;
    }
    // read after the callback: javascript can move the table and the records.
    // drawAdaptiveForegroundLeaf: a leaf under adaptive glass takes its ink, a
    // text in a layer over its box grown by 2, a picture holding text in one
    // over its bounds grown by 1
    const bool wireframe = drawsWireframe();
    sk_sp<SkShader> ink = !wireframe ? inkShader(walk, slot, w, h)
                          : kind == kKindText ? SkShaders::Color(peach_wireframe::ink(), nullptr)
                                              : nullptr;
    SkRect layer;
    const SkRect* textLayer = nullptr;
    if (ink && kind == kKindText) {
        layer = SkRect::MakeLTRB(static_cast<float>(x - 2), static_cast<float>(y - 2),
                                 static_cast<float>(x + w + 2), static_cast<float>(y + h + 2));
        textLayer = &layer;
    } else if (ink && kind == kKindPicture && pictures[slot].picture &&
               pictures[slot].fontGeneration >= 0) {
        layer = picturePaintBounds(slot, pictures[slot].picture->cullRect(), w, h)
                        .makeOffset(static_cast<float>(x), static_cast<float>(y))
                        .makeOutset(1, 1);
        textLayer = &layer;
    }
    Inked inked(walk.canvas, std::move(ink), textLayer);
    SkCanvas* canvas = inked.canvas();
    if (kind == kKindText) {
        auto& text = *texts[slot];
#if !defined(PEACH_STANDALONE_CORE) && !defined(PEACH_GUEST)
        if ((walk.flags & kWalkPrewarmContext) && prewarmSlice.surface && text.prepared &&
                (text.paragraph || text.attributed)) {
            peach_realization_paint::enqueue_glyph(prewarmSlice.surface, prewarmSlice.generation,
                                                  slot, text.prepared->inputs.key);
        }
#endif
        drawText(canvas, text, x, y, recordingScale(walk), slot, walk.dpr, ((walk.flags & kWalkPrewarm) ? 2 : 0) | ((walk.flags & kWalkRecording) ? 4 : 0));
        if (walk.collect) {
            addInk(walk, textInk(text).makeOffset(static_cast<float>(x),
                                                  static_cast<float>(y)));
        }
    } else if (kind == kKindPicture) {
        PictureRecord& record = pictures[slot];
        const sk_sp<SkPicture>& picture = record.picture;
        if (record.painter && wireframe) {
            addInk(walk, SkRect::MakeXYWH(x, y, w, h));
            peach_wireframe::drawPlaceholder({canvas, recordingScale(walk), walk.dpr,
                                              (static_cast<int64_t>(walk.paintEpoch) & 1) != 0},
                                             slot, x, y, w, h);
        } else if (record.painter) {
            addInk(walk, record.bounds.makeOffset(static_cast<float>(x), static_cast<float>(y)));
            record.painter(record.owner, canvas, x, y);
        } else if (picture) {
            const auto cull = picture->cullRect();
            const auto local = picturePaintBounds(slot, cull, w, h);
            addInk(walk, local.makeOffset(static_cast<float>(x), static_cast<float>(y)));
            canvas->save();
            canvas->translate(static_cast<float>(x), static_cast<float>(y));
            if (local != cull) canvas->concat(SkMatrix::RectToRect(cull, local));
            peach_replay::observe(canvas, slot, "direct-picture", picture);
            if (wireframe) {
                peach_image_paint::drawPictureContours(canvas, peach_wireframe::state().surface,
                                                      *picture, recordingScale(walk), walk.dpr);
            } else if (walk.pathAlpha != 1) {
                PathAlphaCanvas alpha(canvas, walk.pathAlpha, false);
                picture->playback(&alpha);
            } else if (canvas != walk.canvas || !drawMovingAnchor(walk, slot, record)) {
                canvas->drawPicture(picture);
            }
            canvas->restore();
        }
    } else {
        ImageRecord* record =
            slot >= 0 && slot < static_cast<int>(images.size()) ? images[slot].get() : nullptr;
#ifndef PEACH_STANDALONE_CORE
        if (record && record->live && record->image)
            refreshReplayedLiveImage(walk, slot, *record);
#endif
        if (record && record->image) {
            drawImage(walk, canvas, *record, x, y, w, h,
                      imageClipRadii(slot, *record, doubles(slot) + kRadii));
            recordStaticImagePainted(slot);
        }
    }
    return true;
}

}  // namespace peach_walk

// the record image_paint.cpp built for a slot from javascript's lanes
void peach_scene_store_image(int slot, ImageRecord&& record) {
    if (slot < 0) return;
    peach_paint::retainedChanged(slot);
    if (!record.live) {
        if (slot < static_cast<int>(images.size())) images[slot].reset();
        return;
    }
    if (slot >= static_cast<int>(images.size())) images.resize(slot + 1);
    leafSize(slot, record.boxWidth, record.boxHeight);
    auto& stored = images[slot];
    if (stored) *stored = std::move(record);
    else stored = std::make_unique<ImageRecord>(std::move(record));
}
#ifndef PEACH_STANDALONE_CORE
namespace peach_walk {
// an image a scene packet carried, drawn from the decoded image the cache
// holds under its record's key; false until that image is cached
bool importedImageLeaf(const Walk& walk, int slot) {
    SkSurface* surface = walk.canvas->getSurface();
    if (!surface) surface = walk.surface;
    if (!peach_image_paint::storeImported(slot, walk.dpr, surface)) return false;
    peach_leaf_record::setImageDemand(slot, 0);
    return true;
}
}  // namespace peach_walk
#endif

// an svg root's draw at its paint: `picture` is the SkPicture handle drawSvgRoot
// recorded at the box origin, which the record keeps its own reference to,
// and 0 draws nothing; `fontGeneration` is the one its text shaped under, or
// -1 when it holds none; `drawnNodes` the svg nodes the recording drew; `dpr`
// the device scale its pattern tiles rasterized at, or 0 when it holds none
extern "C" void peach_scene_set_picture(int slot, double picture,
                                                            double fontGeneration,
                                                            int drawnNodes, double dpr) {
    if (slot < 0) return;
    peach_paint::retainedChanged(slot);
    if (slot >= static_cast<int>(pictures.size())) pictures.resize(slot + 1);
    PictureRecord& record = pictures[slot];
    record.live = true;
    record.contentsOnly = false;
    record.inlineTextRaster = false;
    record.leafRevision = 0;
    record.localContent = false;
    leafSize(slot, record.boxWidth, record.boxHeight);
    record.picture = sk_ref_sp(peach::lanePointer<SkPicture>(picture));
    record.fontGeneration = fontGeneration;
    record.drawnNodes = drawnNodes;
    record.dpr = dpr;
    record.singlePath = false;
    if (record.picture && fontGeneration < 0) {
        static std::unordered_map<uint32_t, bool> singlePathCache;
        const uint32_t id = record.picture->uniqueID();
        if (const auto found = singlePathCache.find(id); found != singlePathCache.end()) {
            record.singlePath = found->second;
        } else {
            SkPictureRecorder recorder;
            SkCanvas* canvas = recorder.beginRecording(record.picture->cullRect());
            PathAlphaCanvas inspect(canvas, 1, true);
            record.picture->playback(&inspect);
            record.singlePath = inspect.singlePath();
            if (singlePathCache.size() >= 1024) singlePathCache.clear();
            singlePathCache.emplace(id, record.singlePath);
        }
    }
}

void peach_scene_archive_svg_picture(int slot, bool sampledImage) {
#if PEACH_LOCAL_PICTURE_CONTENTS
    if (slot >= 0 && slot < static_cast<int>(localPictureContents.size()))
        localPictureContents[slot] = LocalPictureContent{};
#endif
    if (!sampledImage) {
        peach_leaf_record::clear(slot, PEACH_SCENE_SVG_PICTURE);
        return;
    }
    const auto& record = pictures[slot];
    // a tenant canvas's photos travel encoded, for the compositor to decode off its frame
    bool encodedImages = false;
    const auto serialized = peach_text_transport::picture(record.picture, true,
                                                          record.contentsOnly ? &encodedImages : nullptr);
    if (serialized.empty()) return;
    const uint32_t flags = (record.fontGeneration >= 0 ? PEACH_SCENE_PICTURE_TEXT : 0) |
        (encodedImages ? PEACH_SCENE_PICTURE_ENCODED_IMAGES : 0);
    const peach_scene_svg_picture_record header{record.dpr, static_cast<uint32_t>(serialized.size()),
        static_cast<uint32_t>(record.drawnNodes), flags, record.contentsOnly};
    std::vector<uint8_t> bytes(sizeof header + serialized.size());
    std::memcpy(bytes.data(), &header, sizeof header);
    std::copy(serialized.begin(), serialized.end(), bytes.begin() + sizeof header);
    peach_leaf_record::store(slot, PEACH_SCENE_SVG_PICTURE, std::move(bytes));
}

void peach_scene_archive_picture_contents(int slot, const sk_sp<SkPicture>& picture,
                                          bool iosInlineText = false) {
    if (slot < 0) return;
    peach_paint::retainedChanged(slot);
    if (slot < static_cast<int>(pictures.size())) pictures[slot] = PictureRecord{};
#if PEACH_LOCAL_PICTURE_CONTENTS
    // in-process native hosts keep the SkPicture directly and only serialize on remote publish
    if (slot >= static_cast<int>(localPictureContents.size()))
        localPictureContents.resize(slot + 1);
    localPictureContents[slot] = {picture, iosInlineText};
    peach_leaf_record::clear(slot, PEACH_SCENE_SVG_PICTURE);
    return;
#else
    if (!picture) {
        peach_leaf_record::clear(slot, PEACH_SCENE_SVG_PICTURE);
        return;
    }
    bool encodedImages = false;
    const auto serialized = peach_text_transport::picture(picture, true, &encodedImages);
    if (serialized.empty()) {
        peach_leaf_record::clear(slot, PEACH_SCENE_SVG_PICTURE);
        return;
    }
    const uint32_t flags = (iosInlineText ? uint32_t(PEACH_SCENE_PICTURE_TEXT) : 0u) |
        (encodedImages ? uint32_t(PEACH_SCENE_PICTURE_ENCODED_IMAGES) : 0u);
    const peach_scene_svg_picture_record header{0.0, static_cast<uint32_t>(serialized.size()),
        0, flags, true};
    std::vector<uint8_t> bytes(sizeof header + serialized.size());
    std::memcpy(bytes.data(), &header, sizeof header);
    std::copy(serialized.begin(), serialized.end(), bytes.begin() + sizeof header);
    peach_leaf_record::store(slot, PEACH_SCENE_SVG_PICTURE, std::move(bytes));
#endif
}

void peach_scene_materialize_picture_contents(int slot) {
#if PEACH_LOCAL_PICTURE_CONTENTS
    if (slot < 0 || slot >= static_cast<int>(localPictureContents.size())) return;
    const auto& local = localPictureContents[slot];
    if (!local.picture) return;
    const auto existing = peach_leaf_record::read(slot);
    if (existing.type == PEACH_SCENE_SVG_PICTURE && existing.length > 0) return;
    const auto serialized = peach_text_transport::picture(local.picture, true);
    if (serialized.empty()) return;
    const peach_scene_svg_picture_record header{0.0, static_cast<uint32_t>(serialized.size()),
        0, local.iosInlineText ? uint32_t(PEACH_SCENE_PICTURE_TEXT) : 0u, true};
    std::vector<uint8_t> bytes(sizeof header + serialized.size());
    std::memcpy(bytes.data(), &header, sizeof header);
    std::copy(serialized.begin(), serialized.end(), bytes.begin() + sizeof header);
    peach_leaf_record::store(slot, PEACH_SCENE_SVG_PICTURE, std::move(bytes));
#else
    (void)slot;
#endif
}

void peach_scene_release_picture_contents(int slot) {
#if PEACH_LOCAL_PICTURE_CONTENTS
    if (slot >= 0 && slot < static_cast<int>(localPictureContents.size()))
        localPictureContents[slot] = LocalPictureContent{};
#else
    (void)slot;
#endif
}

void peach_scene_reset_leaves() {
    texts.clear();
    images.clear();
    pictures.clear();
    paintedImages.clear();
#ifndef PEACH_STANDALONE_CORE
    liveImages = {};
#endif
#if PEACH_LOCAL_PICTURE_CONTENTS
    localPictureContents.clear();
#endif
}

// a leaf its native owner paints at the walk's box position, `bounds` its
// paint from the box origin; again whenever that paint changes
extern "C" void peach_scene_set_painter(int slot, void (*painter)(void*, SkCanvas*, double, double),
                                        void* owner, double l, double t, double r, double b) {
    if (slot < 0) return;
    peach_paint::retainedChanged(slot);
    if (slot >= static_cast<int>(pictures.size())) pictures.resize(slot + 1);
    PictureRecord& record = pictures[slot];
    record = PictureRecord{};
    record.live = true;
    leafSize(slot, record.boxWidth, record.boxHeight);
    record.drawnNodes = 1;
    record.painter = painter;
    record.owner = owner;
    record.bounds = SkRect::MakeLTRB(static_cast<float>(l), static_cast<float>(t),
                                     static_cast<float>(r), static_cast<float>(b));
}

extern "C" void peach_scene_set_picture_contents(int slot, double picture) {
    peach_scene_set_picture(slot, picture, -1, 0, 0);
    if (slot >= 0) pictures[slot].contentsOnly = true;
}

const SkPicture* peach_scene_picture(int slot) {
    if (slot < 0 || slot >= static_cast<int>(pictures.size())) return nullptr;
    return pictures[slot].picture.get();
}

// the adaptive glass a leaf takes its foreground ink from, by the glass's
// slot and node id, or none for a glass slot of -1; else its label ink, or 0
extern "C" void peach_scene_set_ink(int slot, int glass, double id, double label) {
    if (slot < 0) return;
    if (slot >= static_cast<int>(inks.size())) {
        if (glass < 0 && label == 0) return;
        inks.resize(slot + 1);
    }
    const LeafInk prev = inks[slot];
    const LeafInk next{glass, id, static_cast<uint32_t>(label)};
    if (prev.glass != glass || prev.id != id || prev.label != next.label) {
        if (prev.glass >= 0) glassPrograms.adjustInkReader(prev.id, -1);
        if (glass >= 0) glassPrograms.adjustInkReader(id, 1);
        peach_paint::retainedChanged(slot);
    }
    inks[slot] = next;
}

extern "C" int peach_image_load_paint(int tag, int slot, int flags);
extern "C" int peach_image_paint_lifecycle(int op, int owner, bool full);
extern "C" int peach_image_node_policy(int kind, int slot);

extern "C" EMSCRIPTEN_KEEPALIVE int peach_walk_painted_image_base() {
    return static_cast<int>(paintedImages.size());
}

// stamps the images the walk drew after `base` as drawn. an image that still
// needs its first load joins the image queue, which the next prepare pass kicks
static void drainPaintedImages(int base, int flags) {
    if (static_cast<int>(paintedImages.size()) <= base) return;
    const std::vector<int32_t> slots(paintedImages.begin() + base, paintedImages.end());
    paintedImages.resize(base);
    bool queued = false;
    for (const int slot : slots) {
        if (slot < 0) {
            if (const auto* host = slotHost(~slot))
                peach_image::image_cache().picture_replay(host->id);
        } else if (peach_image_load_paint(ints(slot)[peach_scene::kTag], slot, flags)) {
            queued |= peach_image_node_policy(2, slot) != 0;
        }
    }
    if (queued) peach_scene_client::yieldFrame();
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_walk_drain_painted_images(int base) {
    drainPaintedImages(base, 24);
}

// ends a frame surface's image paint: drains what it drew, then releases the
// images it no longer draws and runs any eviction that is owed
extern "C" void peach_walk_finish_image_paint(bool full, bool rtl) {
#if defined(__EMSCRIPTEN__) && !defined(PEACH_GUEST) && !defined(PEACH_STANDALONE_CORE)
    peach_image_paint::decodeNearbyFiles();
#endif
    if (paintedImages.empty() && !full && !peach_image::image_cache().needs_evict() &&
        !peach_image_paint_lifecycle(4, 0, false)) return;
    peach_image_paint_lifecycle(1, 0, full);
    drainPaintedImages(0, 24 | (rtl ? 4 : 0));
    peach_image_paint_lifecycle(3, 0, false);
}

extern "C" int peach_svg_holds_text(int slot);
class NativeLeafRecording {
public:
    NativeLeafRecording(uintptr_t target, int slot, int kind,
                        double x, double y, double width, double height)
        : target_(reinterpret_cast<SkCanvas*>(target)), canvas_(target_), kind_(kind),
          text_(kind == 0 || (kind == 1 && peach_svg_holds_text(slot))),
          bounds_(SkRect::MakeLTRB(x - 2,y - 2,x + width + 2,y + height + 2)) {
        if (drawsWireframe()) {
            if (kind != 0) return;
            layer_ = 1;
            target_->saveLayer(&bounds_,nullptr);
            return;
        }
        peach_paint::buildPaintInk(slot);
        if (slot < static_cast<int>(inks.size()) && inks[slot].label)
            ink_ = SkShaders::Color(inks[slot].label);
        else if (slot < static_cast<int>(inks.size()) && inks[slot].glass >= 0) {
            double nodeX,nodeY,glassX,glassY;
            peach_scene::absolutePosition(slot,true,nodeX,nodeY);
            peach_scene::absolutePosition(inks[slot].glass,true,glassX,glassY);
            ink_ = glassInkShader(inks[slot].id,nodeX - glassX + width / 2,nodeY - glassY + height / 2);
        }
        if (!ink_) return;
        canvas_ = recorder_.beginRecording(SkRect::MakeLTRB(-1e6,-1e6,1e6,1e6),&bbh_);
        if (text_) layer_ = 2;
    }
    ~NativeLeafRecording() { if (layer_ == 1) target_->restore(); }
    SkCanvas* canvas() { return canvas_ == target_ ? nullptr : canvas_; }
    int layer() { return layer_; }
    void finish() {
        if (layer_ == 1) {
            SkPaint paint;
            paint.setColor4f(peach_wireframe::ink(),SkColorSpace::MakeSRGB().get());
            paint.setBlendMode(SkBlendMode::kSrcIn);
            target_->drawRect(bounds_,paint);
            target_->restore();
            layer_ = 0;
        } else if (ink_) {
            const auto picture = recorder_.finishRecordingAsPicture();
            const float outset = kind_ == 1 ? 1 : 0;
            const auto bounds = (kind_ == 0 ? bounds_ : picture->cullRect()).makeOutset(outset,outset);
            Inked inked(target_,ink_,text_ ? &bounds : nullptr);
            inked.canvas()->drawPicture(picture);
            ink_.reset();
        }
    }
private:
    SkCanvas* target_;
    SkCanvas* canvas_;
    int kind_, layer_ = 0;
    bool text_;
    SkRect bounds_;
    sk_sp<SkShader> ink_;
    SkPictureRecorder recorder_;
    SkRTreeFactory bbh_;
};
int peach_paint_image_foreground(SkCanvas* target, int slot, double x, double y, double w, double h,
        const std::function<int(SkCanvas*)>& draw) {
    NativeLeafRecording scope(reinterpret_cast<uintptr_t>(target), slot, 2, x, y, w, h);
    auto* canvas = scope.canvas();
    const int sampled = draw(canvas ? canvas : target);
    if (sampled >= 0) scope.finish();
    return sampled;
}

extern "C" void peach_paint_svg_stamp(
        int slot, double stamp, double ckVersion, double scale, double width, double height) {
    peach_paint::paintNodeFacts[slot].leafPaintStamp = stamp;
    auto& picture = pictures.at(slot);
    picture.wireRevision = peach_paint::nodeFacts(slot).wireSubtreeRevision;
    picture.ckVersion = ckVersion;
    picture.deviceScale = scale;
    picture.paintWidth = width;
    picture.paintHeight = height;
}
extern "C" void peach_paint_leaf_prepare(
        int slot, int kind, double stamp, double fontGeneration, double ckVersion, double scale) {
    using namespace peach_scene;
    bool current = peach_paint::nodeFacts(slot).leafPaintStamp == stamp;
    if (kind == kKindPicture) {
        if (slot >= static_cast<int>(pictures.size())) current = false;
        else {
            const auto& picture = pictures[slot];
#ifndef PEACH_STANDALONE_CORE
            if (picture.live && picture.wireRevision < 0 && ints(slot)[kPaintKind] == kKindPicture) {
                const bool contents = peach_paint::nodeFacts(slot).pictureContents;
                if (picture.localContent) {
                    current = contents && picture.contentsOnly;
                } else if (picture.leafRevision != 0) {
                    const auto saved = peach_leaf_record::read(slot);
                    current = saved.type == PEACH_SCENE_SVG_PICTURE &&
                        saved.revision == picture.leafRevision &&
                        picture.contentsOnly == contents;
                } else {
                    current = false;
                }
            } else
#endif
            {
                current = current && picture.wireRevision == peach_paint::nodeFacts(slot).wireSubtreeRevision &&
                    picture.paintWidth == doubles(slot)[kWidth] && picture.paintHeight == doubles(slot)[kHeight] &&
                    picture.fontGeneration == (peach_svg_holds_text(slot) ? fontGeneration : -1) &&
                    picture.ckVersion == ckVersion && picture.deviceScale == scale;
            }
        }
    } else {
        const auto* d = doubles(slot);
#ifndef PEACH_STANDALONE_CORE
        if (kind == kKindText && ints(slot)[kPaintKind] == kind &&
            peach_core_scene::sceneReplaysText(slot)) {
            const TextRecord* rec = textRecord(slot);
            current = rec && rec->live;
        } else
#endif
        {
            current = current && kind == kKindText && ints(slot)[kPaintKind] == kind &&
                d[kKindStamp] >= d[kSubGen] && d[kKindStamp] >= peach_paint_floor();
        }
    }
    if (!current) {
        const bool hasLeaf =
            (slot < static_cast<int>(texts.size()) && texts[slot]) ||
            (slot < static_cast<int>(images.size()) && images[slot]) ||
#ifndef PEACH_STANDALONE_CORE
            liveImages.find(slot) ||
#endif
            (slot < static_cast<int>(pictures.size()) &&
             (pictures[slot].live || pictures[slot].picture || pictures[slot].painter ||
              pictures[slot].wireRevision >= 0));
        if (hasLeaf || ints(slot)[kPaintKind] != 0) {
            // the next paint compares the picture with what it would draw. the plan holds the
            // paragraph the picture was drawn from, so no other can take its address meanwhile
            auto text = kind == kKindText && textRecord(slot) ? std::move(texts[slot]) : nullptr;
            peach_scene_drop_leaf(slot);
            if (text && text->prepared && text->backing) {
                auto& record = ensureTextRecord(slot);
                record.prepared = std::move(text->prepared);
                record.backing = std::move(text->backing);
                record.paragraph = text->paragraph;
                record.dpr = text->dpr;
                record.fontGeneration = text->fontGeneration;
                record.clipOffset = text->clipOffset;
                record.offsetX = text->offsetX;
                record.offsetY = text->offsetY;
                record.maxWidth = text->maxWidth;
                record.contentHeight = text->contentHeight;
            }
        }
    }
}


extern "C" EMSCRIPTEN_KEEPALIVE double peach_paint_epoch(
        int globalDark, int contrast, int pinned, int dark) {
    static bool lastDark = false, lastContrast = false;
    static double global = 0;
    if (lastDark != bool(globalDark) || lastContrast != bool(contrast)) ++global;
    if (lastContrast != bool(contrast)) ++pinnedPaintEpoch;
    lastDark = globalDark;
    lastContrast = contrast;
    return paintEpochStamp(pinned ? pinnedPaintEpoch : global, dark);
}

#ifndef PEACH_STANDALONE_CORE
extern "C" int peach_svg_record(int slot, double w, double h, double surface, int flags, double dpr, double deviceScale, double fontGeneration, double fonts);
extern "C" int peach_svg_draw(double canvas, double surface, int slot, double x, double y, double w, double h, int flags, double dpr, double deviceScale, double fonts);
extern "C" EMSCRIPTEN_KEEPALIVE int peach_paint_build_svg(int slot, double canvas, double surface,
        double x, double y, double w, double h, int flags, double dpr, double scale, double fontGeneration,
        double stamp, double ckVersion, double fonts) {
    // wireframe strokes snap to the device grid of the matrix they draw under,
    // so a wireframe svg draws in place rather than replaying a record
    if (drawsWireframe()) flags |= peach_svg::kFrameWireframe;
    if ((flags & peach_svg::kFrameWireframe) ||
        ((flags & peach_svg::kFrameSuppressText) && peach_svg_holds_text(slot))) {
        NativeLeafRecording scope(static_cast<uintptr_t>(canvas),slot,1,x,y,w,h);
        SkCanvas* recording = scope.canvas();
        const int count = peach_svg_draw(recording ? peach::pointerLane(recording) : canvas,surface,slot,x,y,w,h,flags,dpr,scale,fonts);
        scope.finish();
        return -count - 1;
    }
    const int count = peach_svg_record(slot,w,h,surface,flags,dpr,scale,fontGeneration,fonts);
    peach_paint_svg_stamp(slot,stamp,ckVersion,scale,w,h);
    return count + 1;
}
#endif
