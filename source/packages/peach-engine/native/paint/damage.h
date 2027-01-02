#ifndef PEACH_PAINT_DAMAGE_H_
#define PEACH_PAINT_DAMAGE_H_

// a surface's damage in css pixels: the region its next paint repaints, the
// whole surface, or none. keep the union in step with unionDamage in
// src/engine/damage-rect.ts

#include "include/core/SkImage.h"
#include "include/core/SkRect.h"
#include "include/core/SkSurface.h"
#include "../fatal.h"
#include "box_geometry.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace peach_damage {

struct Damage {
    double left, top, right, bottom;
    bool full, none;
    bool operator==(const Damage&) const = default;
};

constexpr Damage kNoDamage{0, 0, 0, 0, false, true};
constexpr Damage kFullDamage{0, 0, 0, 0, true, false};

inline Damage join(const Damage& a, const Damage& b) {
    if (a.none) return b;
    if (b.none) return a;
    if (a.full || b.full) return kFullDamage;
    return Damage{std::fmin(a.left, b.left), std::fmin(a.top, b.top),
                  std::fmax(a.right, b.right), std::fmax(a.bottom, b.bottom), false, false};
}

// the device pixels a paint clipped to `clip` (css pixels, already snapped
// outward to whole device pixels) can change
inline SkIRect deviceScissor(double left, double top, double right, double bottom,
                             double dpr) {
    return SkRect::MakeLTRB(static_cast<float>(left * dpr), static_cast<float>(top * dpr),
                            static_cast<float>(right * dpr), static_cast<float>(bottom * dpr))
            .roundOut();
}

struct Clip {
    double left, top, right, bottom;
};

// pictureOutsideDamageClip: whether a picture's local bounds, at the box
// origin under an affine canvas matrix `m`, lie wholly outside the damage
// clip. a perspective matrix, a NaN bound or no clip draws it. the mapped
// corners take Math.min and Math.max, where a NaN operand wins
inline bool pictureOutside(const Clip* clip, const double m[9], double dpr, double x, double y,
                           const double* bounds) {
    if (!clip || std::isnan(bounds[0])) return false;
    if (m[6] != 0 || m[7] != 0 || m[8] != 1) return false;
    if (!(dpr != 0)) dpr = 1;
    double left = INFINITY, top = INFINITY, right = -INFINITY, bottom = -INFINITY;
    bool nan = false;
    for (int corner = 0; corner < 4; corner++) {
        const double px = bounds[(corner & 1) ? 2 : 0];
        const double py = bounds[(corner & 2) ? 3 : 1];
        const double mappedX = (m[0] * (x + px) + m[1] * (y + py) + m[2]) / dpr;
        const double mappedY = (m[3] * (x + px) + m[4] * (y + py) + m[5]) / dpr;
        if (std::isnan(mappedX) || std::isnan(mappedY)) nan = true;
        left = std::fmin(left, mappedX);
        top = std::fmin(top, mappedY);
        right = std::fmax(right, mappedX);
        bottom = std::fmax(bottom, mappedY);
    }
    if (nan || !std::isfinite(left) || !std::isfinite(top) || !std::isfinite(right) ||
        !std::isfinite(bottom)) {
        return false;
    }
    return right <= clip->left || left >= clip->right || bottom <= clip->top ||
           top >= clip->bottom;
}

// a context's damage accumulator: what render() unions, decides and carries
// between frames, ported from canvaskit-renderer.ts render() and damage-rect.ts.
// a rect is absent (has false), the whole surface (left at -infinity), empty
// (right <= left or bottom <= top) or a box, in css pixels
struct Rect {
    double left = 0, top = 0, right = 0, bottom = 0;
    bool has = false;
};

Rect lastPaintClip(int id);
void recordFullPaint(int id);
bool presentationCovered(int id);
sk_sp<SkImage> presentedBase(int id, SkSurface* surface);

inline Rect box(double left, double top, double right, double bottom) {
    return Rect{left, top, right, bottom, true};
}
inline Rect fullRect() { return box(-INFINITY, -INFINITY, INFINITY, INFINITY); }
inline bool isFull(const Rect& r) { return r.has && r.left == -INFINITY && r.top == -INFINITY; }
inline bool isEmpty(const Rect& r) { return r.right <= r.left || r.bottom <= r.top; }
inline bool isFinite(const Rect& r) {
    return std::isfinite(r.left) && std::isfinite(r.top) && std::isfinite(r.right) &&
           std::isfinite(r.bottom);
}

// unionDamage: an absent or empty rect adds nothing, an empty accumulator
// takes the rect whole, and the whole surface absorbs everything
inline void unite(Rect& into, const Rect& rect) {
    if (!rect.has || isEmpty(rect)) return;
    if (!into.has || isEmpty(into)) {
        into = rect;
        return;
    }
    if (isFull(into)) return;
    if (isFull(rect)) {
        into = fullRect();
        return;
    }
    into.left = std::min(into.left, rect.left);
    into.top = std::min(into.top, rect.top);
    into.right = std::max(into.right, rect.right);
    into.bottom = std::max(into.bottom, rect.bottom);
}

inline Rect intersect(const Rect& rect, const Rect& clip) {
    if (!clip.has) return rect;
    return box(std::max(rect.left, clip.left), std::max(rect.top, clip.top),
               std::min(rect.right, clip.right), std::min(rect.bottom, clip.bottom));
}

inline Rect outset(const Rect& rect, double margin) {
    if (!rect.has || isFull(rect) || !(margin > 0)) return rect;
    return box(rect.left - margin, rect.top - margin, rect.right + margin, rect.bottom + margin);
}

inline bool contains(const Rect& outer, const Rect& inner) {
    if (!inner.has) return true;
    if (!outer.has) return false;
    if (isFull(outer)) return true;
    if (isFull(inner)) return false;
    return inner.left >= outer.left && inner.top >= outer.top && inner.right <= outer.right &&
           inner.bottom <= outer.bottom;
}

// clipSlicesRect: the clip overlaps the rect without containing it
inline bool slices(const Rect& clip, const Rect& rect) {
    if (!clip.has || !rect.has) return false;
    const Rect overlap = intersect(clip, rect);
    return overlap.right > overlap.left && overlap.bottom > overlap.top && !contains(clip, rect);
}

inline bool overlaps(const Rect& a, const Rect& b) {
    return a.has && b.has && std::min(a.right, b.right) > std::max(a.left, b.left) &&
           std::min(a.bottom, b.bottom) > std::max(a.top, b.top);
}

// the finite boxes of `rect` that no box of `region` covers, at most four
// per region box
inline void uncovered(const Rect& rect, const std::vector<Rect>& region, std::vector<Rect>& out,
                      std::vector<Rect>& scratch) {
    out.assign(1, rect);
    for (const Rect& cut : region) {
        if (!overlaps(rect, cut)) continue;
        if (contains(cut, rect)) {
            out.clear();
            return;
        }
        scratch.clear();
        for (const Rect& piece : out) {
            if (!overlaps(piece, cut)) {
                scratch.push_back(piece);
                continue;
            }
            const double top = std::max(piece.top, cut.top);
            const double bottom = std::min(piece.bottom, cut.bottom);
            if (cut.top > piece.top) scratch.push_back(box(piece.left, piece.top, piece.right, cut.top));
            if (cut.bottom < piece.bottom)
                scratch.push_back(box(piece.left, cut.bottom, piece.right, piece.bottom));
            if (cut.left > piece.left) scratch.push_back(box(piece.left, top, cut.left, bottom));
            if (cut.right < piece.right) scratch.push_back(box(cut.right, top, piece.right, bottom));
        }
        out.swap(scratch);
        if (out.empty()) return;
    }
}

// damage boxes within this distance (css pixels) of each other join, and a
// frame keeps at most this many apart
constexpr double kDamageBoxReach = 8;
constexpr size_t kMaxDamageBoxes = 16;

inline double boxArea(const Rect& r) { return (r.right - r.left) * (r.bottom - r.top); }

// adds a finite damage box to `boxes`: it joins every box within reach and,
// while the boxes are full, the one its join grows least
inline void addBox(std::vector<Rect>& boxes, Rect rect) {
    if (!rect.has || isEmpty(rect) || !isFinite(rect)) return;
    if (!boxes.empty() && contains(boxes.back(), rect)) return;
    for (;;) {
        const Rect reach = box(rect.left - kDamageBoxReach, rect.top - kDamageBoxReach,
                               rect.right + kDamageBoxReach, rect.bottom + kDamageBoxReach);
        size_t join = boxes.size();
        double least = INFINITY;
        for (size_t i = 0; i < boxes.size(); ++i) {
            if (overlaps(boxes[i], reach)) {
                join = i;
                break;
            }
            if (boxes.size() < kMaxDamageBoxes) continue;
            Rect joined = boxes[i];
            unite(joined, rect);
            const double growth = boxArea(joined) - boxArea(boxes[i]) - boxArea(rect);
            if (growth < least) {
                least = growth;
                join = i;
            }
        }
        if (join == boxes.size()) {
            boxes.push_back(rect);
            return;
        }
        unite(rect, boxes[join]);
        boxes[join] = boxes.back();
        boxes.pop_back();
    }
}

inline Rect clamp(const Rect& rect, double width, double height) {
    return box(std::max(0.0, rect.left), std::max(0.0, rect.top), std::min(width, rect.right),
               std::min(height, rect.bottom));
}

// resolveDamageClip's reasons, in the order damage-rect.ts names them
enum ClipReason { kClipApplied, kNoDamageReason, kFullReason, kEmptyDamage, kEmptySurface, kThreshold, kClipReasonCount };
inline constexpr const char* kClipReasonNames[kClipReasonCount] = {
    "clipApplied", "noDamage", "fullDamage", "emptyDamage", "emptySurface", "threshold"};

// the levels a surface paints in: the root's, then one per presentation over
// the app that keeps a retained base under it (e.g. tab bar, sheet, keyboard, dialog, menu)
constexpr int kMaxLevels = 6;

// damage a glass surface's content paints after its own backdrop capture,
// keyed by glass id, and the level that glass paints in
struct GlassContent {
    double id;
    int level;
    Rect rect;
};

// a level's finite damage boxes, the source's apart from the rest because
// only the source starts over at the end of a frame
struct LevelBoxes {
    std::vector<Rect> source, other;
};

// ambient glow samples the foreground surface while presentation asks for it. paint
// damage accumulates in pending until it covers enough of the screen to change the
// wash, so static screens and tiny perpetual visuals never sample; a sample in flight
// holds what it took and returns it to pending if the bitmap fails. the compositor
// passes the area threshold and the cadence.
struct AmbientGlow {
    Rect pending, sampled;
    bool inFlight = false;
    double lastSampleMs = 0, startedMs = 0;

    void begin(double now) {
        inFlight = true;
        startedMs = now;
        sampled = pending;
        pending = Rect{};
    }
    void complete(bool failed) {
        lastSampleMs = startedMs;
        if (failed) unite(pending, sampled);
    }
    void finish() {
        inFlight = false;
        sampled = Rect{};
    }
};

struct RetainedBase {
    sk_sp<SkImage> image;
#ifdef SK_GRAPHITE
    sk_sp<SkSurface> target;
#endif
};

enum Schedule { kSourceFull = 1, kDeferred = 2, kPending = 4 };

struct Accumulator {
    peach_box::ClipHistory clips;
    // filled between frames and, for source, by the draw pass
    Rect source, portal, glassAnimation, backdropSample;
    // the finite boxes those unite, by the lowest level they repaint. a level
    // past the root's holds damage proven to paint over the base under it:
    // what the walk discovers while it paints that level's portals, and a
    // producer's portal, glass content and glass animation damage there.
    // damage with no such proof is the root's, which repaints every level
    LevelBoxes boxes[kMaxLevels];
    std::vector<Rect> backdropSamples, lastBackdropSamples;
    // per sampler, the level it drew in, and its local backdrop sampling reach
    // (finite only for level-backed glass sampling a retained base pyramid)
    std::vector<uint8_t> backdropPhases, lastBackdropPhases;
    std::vector<double> backdropReaches, lastBackdropReaches;
    bool backdropSamplesFinite = true, lastBackdropSamplesFinite = true;
    // nodes that showed for the first time since the last frame, with no ink in the base yet
    std::vector<uint64_t> revealing;
    // glass content in first-damage order, and whether any producer reached
    // it this frame, even with nothing to add
    std::vector<GlassContent> glassContents;
    bool glassContentTouched = false;
    bool sourceUnknown = false;
    bool forceFull = false;
    // the bounds of the approximate motion draws since the surface last
    // settled, which the settle repaints exactly
    Rect motion;
    // this frame's ingress the glass backdrop cache invalidates by, from
    // begin: the source (absent when unknown, empty when only portal, glass
    // animation or glass content damage the frame), the portal damage and
    // the glass content
    Rect cacheSource, cachePortal;
    std::vector<Rect> portalBoxes;
    std::vector<Rect> cacheSourceBoxes, cachePortalBoxes;
    bool cacheSourceHasBoxes = false, cachePortalHasBoxes = false;
    std::vector<GlassContent> cacheGlassContents;
    // carried from the previous frame
    Rect lastDamage, lastClip, lastBackdropSample;
    // this frame, between begin and end: the clip the frame repaints
    Rect initial, clip;
    std::vector<Rect> region, pieces, scratch;
    std::vector<int32_t> regionOwner;
    int reason = kNoDamageReason;
    // `changed` is the part of `area` the damage's own boxes cover
    double area = 0, ratio = 0, changed = 0;
    bool grown = false;
    // the retained bases: while `baseSurface` asks for them, `bases` holds
    // that surface's scene under each of its `top` presentation levels, as
    // the levels below left it before that level painted. a frame with them
    // splits: level 0 (the root's walk and the app portals under the first
    // presentation) repaints `levelClips[0]`, its damage grown to its
    // samplers; each level above takes its base back over its own clip (the
    // clip below and its damage, grown to its samplers) and repaints that.
    // a level nothing at or below it damaged repaints nothing. the base step
    // (walk.cpp peach_damage_base) keeps each base current on every frame
    uintptr_t baseSurface = 0;
    int top = 1;
    std::vector<RetainedBase> bases;
    // whether every base held when the frame began
    bool based = false;
    // the surface the bases were taken from, and walk.cpp's count of portal
    // plans that had changed what a base holds by then
    uintptr_t baseFrom = 0;
    int overAppSeen = 0;
    // the root whose app portals the levels paint, and per base the portal
    // rows painted under it: the same rows in the same order paint the same
    // scene, so a base follows its rows when the levels are cut differently.
    // a level whose rows no base held has none, and the level under it
    // repaints whole that frame to take it
    int root = -1;
    std::vector<std::vector<int32_t>> baseKeys;
    // a frame without a base may take one from a partial repaint: javascript
    // added where everything over the root painted last frame to its damage
    // (`adoptBase`), so past the root's clip the surface holds the root alone.
    // ink over the root that nothing bounds (`overlayUnknown`) rules that out
    bool adoptBase = false, adopting = false;
    bool overlayUnknown = false, lastOverlayUnknown = true;
    bool split = false;
    // a split frame's clip per level, and how much of `region` each level's
    // decision had reached. when level 0 holds disconnected small regions whose
    // bounding box is much larger than their area (e.g. corner glass buttons
    // flattening under a dimming sheet), `level0Clips` holds pairwise-disjoint
    // snapped boxes so level 0 repaints only those regions.
    Rect levelClips[kMaxLevels];
    std::vector<Rect> level0Clips;
    size_t regionEnds[kMaxLevels] = {};
    // since begin: the level painting (the base steps run so far), the
    // replayed glasses each step found, and the source damage each level's
    // draw discovered
    int phase = 0;
    size_t replayedAt[kMaxLevels] = {};
    size_t movedAt[kMaxLevels] = {};
    Rect discovered[kMaxLevels];
    double frameDpr = 1;

    void dropBases() {
        bases.clear();
        based = false;
    }

    // a level a producer named, inside the levels this surface paints
    int levelAt(int level) const { return std::clamp(level, 0, top); }

    void addBackdropSample(const Rect& rect, double reach = INFINITY) {
        unite(backdropSample, rect);
        if (!rect.has || isEmpty(rect)) return;
        backdropSamples.push_back(rect);
        backdropPhases.push_back(static_cast<uint8_t>(phase));
        backdropReaches.push_back(reach);
        backdropSamplesFinite &= isFinite(rect);
    }

    // a producer's source or glass animation damage
    void add(Rect& bucket, const Rect& rect) {
        unite(bucket, rect);
        if (&bucket == &source) {
            unite(discovered[0], rect);
            addBox(boxes[0].source, rect);
        } else {
            addBox(boxes[phase].other, rect);
            if (&bucket == &portal || &bucket == &glassAnimation) addBox(portalBoxes, rect);
        }
    }

    // a producer's damage proven to paint at `level`, over the base under it
    void addOver(int level, const Rect& rect) {
        unite(portal, rect);
        addBox(boxes[std::max(1, levelAt(level))].other, rect);
        addBox(portalBoxes, rect);
    }

    // source damage the walk discovers at the host it is painting, which sits
    // over the bases whose steps have run
    void addDiscovered(const Rect& rect) {
        unite(source, rect);
        unite(discovered[phase], rect);
        addBox(boxes[phase].source, rect);
    }

    // layout presentation adds both bounds before its pair's full-damage guard.
    // preserve source order for non-finite corners and a present empty before.
    void addSourcePair(const Rect& before, const Rect& after) {
        unite(source, before);
        unite(source, after);
        unite(discovered[0], before);
        unite(discovered[0], after);
        addBox(boxes[0].source, before);
        addBox(boxes[0].source, after);
        Rect paired = before;
        unite(paired, after);
        // the bounded pair is already in source. a paired full sentinel can
        // still replace prior nan corners, so preserve that final decision.
        if (!paired.has || isFull(paired)) {
            unite(source, paired.has ? paired : fullRect());
        }
    }

    bool hasDamage() const {
        return source.has || portal.has || glassAnimation.has || glassContentTouched;
    }

    // render()'s frame start: the source, portal, glass animation and glass
    // content damage become the frame's initial damage (none when the source is
    // unknown), grown to contain any backdrop sampler it would slice, then the
    // clip at `threshold` of the surface, snapped outward to device pixels.
    // `forced` is the frame's own full-redraw facts. returns whether known,
    // finite damage cannot change a visible pixel and no full repaint is owed.
    template <bool RetainBases = true>
    bool begin(double width, double height, double dpr, double threshold, bool forced) {
        cacheSource = sourceUnknown ? Rect{}
                      : source.has  ? source
                      : hasDamage() ? box(0, 0, 0, 0) : Rect{};
        cachePortal = portal;
        unite(cachePortal, glassAnimation);
        cacheSourceBoxes.clear();
        cacheSourceHasBoxes = false;
        if (cacheSource.has && !isFull(cacheSource) && isFinite(cacheSource)) {
            if (isEmpty(cacheSource)) {
                cacheSourceHasBoxes = true;
            } else {
                Rect boxed;
                for (const LevelBoxes& level : boxes) {
                    for (const Rect& part : level.source) {
                        unite(boxed, part);
                        cacheSourceBoxes.push_back(part);
                    }
                }
                if (contains(boxed, cacheSource)) cacheSourceHasBoxes = true;
                else cacheSourceBoxes.clear();
            }
        }
        cachePortalBoxes.clear();
        cachePortalHasBoxes = false;
        if (cachePortal.has && !isFull(cachePortal) && isFinite(cachePortal)) {
            if (isEmpty(cachePortal)) {
                cachePortalHasBoxes = true;
            } else {
                Rect boxed;
                for (const Rect& part : portalBoxes) unite(boxed, part);
                if (contains(boxed, cachePortal)) {
                    cachePortalBoxes.swap(portalBoxes);
                    cachePortalHasBoxes = true;
                }
            }
        }
        portalBoxes.clear();
        cacheGlassContents = std::move(glassContents);
        glassContents.clear();
        glassContentTouched = false;
        Rect content;
        for (const GlassContent& glass : cacheGlassContents) unite(content, glass.rect);
        // a known source that damages nothing is kept as it stands, so the
        // frame's damage is present and empty, never absent
        initial = sourceUnknown ? Rect{} : source;
        if (!sourceUnknown) {
            unite(initial, portal);
            unite(initial, glassAnimation);
            unite(initial, content);
        }
        source = portal = glassAnimation = Rect{};
        sourceUnknown = false;
        const Rect lastBackdrop = lastBackdropSample;
        backdropSample = Rect{};
        backdropSamples.clear();
        backdropPhases.clear();
        backdropReaches.clear();
        backdropSamplesFinite = true;
        frameDpr = dpr;
        phase = 0;
        split = false;
        level0Clips.clear();
        for (int level = 0; level < kMaxLevels; ++level) {
            discovered[level] = levelClips[level] = Rect{};
            replayedAt[level] = SIZE_MAX;
            movedAt[level] = SIZE_MAX;
            regionEnds[level] = 0;
            // damage named for a level this surface no longer paints
            if (level > top) {
                for (const Rect& rect : boxes[level].source) addBox(boxes[top].source, rect);
                for (const Rect& rect : boxes[level].other) addBox(boxes[top].other, rect);
                boxes[level].source.clear();
                boxes[level].other.clear();
            }
        }
        bool full = forceFull || forced;
        bool lost = false;
        if constexpr (RetainBases) {
            based = baseSurface && baseFrom == baseSurface &&
                    bases.size() == static_cast<size_t>(top) && bases[0].image;
            for (const RetainedBase& retained : bases) {
                const auto& base = retained.image;
                lost |= !base;
                based = based && (!base || (base->width() == std::lround(width * dpr) &&
                                            base->height() == std::lround(height * dpr)));
            }
            if (!based) bases.clear();
            lost &= based;
            bases.resize(static_cast<size_t>(top));
            // bases are taken from a whole repaint unless this frame can adopt them
            adopting = baseSurface && !based && adoptBase && !lastOverlayUnknown;
            adoptBase = false;
            full |= baseSurface && !based && !adopting;
        }
        forceFull = false;
        Rect input = initial;
        // a union across unrelated samplers is not itself a dependency. with
        // finite bounds the damage grows as separate boxes: a sampler the
        // region overlaps without covering joins it whole, to a fixed point
        // because a newly included box can reach another read. retain the
        // ordered union for unknown or non-finite bounds.
        const bool bounded = lastBackdropSamplesFinite && isFinite(input);
        const Rect* samples = bounded ? lastBackdropSamples.data() : &lastBackdrop;
        const size_t count = bounded ? lastBackdropSamples.size() : 1;
        if (RetainBases && based && !full && bounded && input.has && !isEmpty(input) &&
            beginSplit(input, width, height, dpr, threshold)) {
            clearBoxes();
            return false;
        }
        // a frame that cannot split takes a missing base from a whole repaint
        full |= lost;
        region.clear();
        regionOwner.clear();
        // the producers' own boxes: samplers grow from them, and they measure
        // how much of the clip changed
        if (bounded && input.has && !isEmpty(input)) {
            for (const LevelBoxes& level : boxes) {
                region.insert(region.end(), level.source.begin(), level.source.end());
                region.insert(region.end(), level.other.begin(), level.other.end());
            }
            regionOwner.assign(region.size(), -1);
        }
        clearBoxes();
        grown = false;
        Rect decided;
        if (bounded) {
            grown = growRegion(input, -1);
            grown |= resolveRegion(input, decided, width, height, threshold, dpr, -1);
        } else {
            for (size_t i = 0; i < count; ++i) {
                if (!slices(input, samples[i])) continue;
                unite(input, samples[i]);
                grown = true;
            }
            decided = resolve(input, width, height, threshold);
        }
        clip = Rect{};
        if (!full && decided.has)
            clip = box(std::floor(decided.left * dpr) / dpr, std::floor(decided.top * dpr) / dpr,
                       std::ceil(decided.right * dpr) / dpr, std::ceil(decided.bottom * dpr) / dpr);
        return !full && reason == kEmptyDamage && std::isfinite(input.left) &&
               std::isfinite(input.top) && std::isfinite(input.right) &&
               std::isfinite(input.bottom);
    }

    // the region grown to every last sampler of `phase` (any phase when
    // negative) it overlaps without covering, to a fixed point. returns
    // whether it grew
    bool growRegion(Rect& bounds, int phase) {
        if (regionOwner.size() < region.size()) regionOwner.resize(region.size(), -1);
        bool any = false, expanded;
        do {
            expanded = false;
            for (size_t i = 0; i < lastBackdropSamples.size(); ++i) {
                if (phase >= 0 && lastBackdropPhases[i] != phase) continue;
                const Rect& sample = lastBackdropSamples[i];
                const double reach = (phase > 0 && i < lastBackdropReaches.size())
                                             ? lastBackdropReaches[i]
                                             : INFINITY;
                if (!std::isfinite(reach)) {
                    if (!overlapsAny(region, sample)) continue;
                    uncovered(sample, region, pieces, scratch);
                    if (pieces.empty()) continue;
                    region.push_back(sample);
                    regionOwner.push_back(-1);
                    unite(bounds, sample);
                    expanded = any = true;
                    continue;
                }
                // a level-backed glass reads its retained base pyramid rather than the
                // live canvas, so damage only affects pixels within its sampling reach.
                const int32_t ownerId = static_cast<int32_t>(i);
                const size_t currentCount = region.size();
                for (size_t j = 0; j < currentCount; ++j) {
                    if (regionOwner[j] == ownerId || !overlaps(region[j], sample)) continue;
                    const Rect affected = intersect(sample, outset(region[j], reach));
                    if (isEmpty(affected)) continue;
                    uncovered(affected, region, pieces, scratch);
                    if (pieces.empty()) continue;
                    region.push_back(affected);
                    regionOwner.push_back(ownerId);
                    unite(bounds, affected);
                    expanded = any = true;
                }
            }
        } while (expanded);
        return any;
    }

    // resolve the region's bounds into `decided`, growing the region by every
    // last sampler of `phase` the clip repaints in part. the clip repaints its
    // whole box, so it also reaches samplers in the space between boxes, and a
    // sampler cut there reads its own last output past the cut. returns
    // whether the region grew
    bool resolveRegion(Rect& bounds, Rect& decided, double width, double height,
                       double threshold, double dpr, int phase) {
        bool any = false;
        for (;;) {
            decided = resolve(bounds, width, height, threshold);
            if (reason != kClipApplied) return any;
            const Rect repaint = snapOut(decided, dpr);
            bool joined = false;
            for (size_t i = 0; i < lastBackdropSamples.size(); ++i) {
                if (phase >= 0 && lastBackdropPhases[i] != phase) continue;
                if (phase > 0 && i < lastBackdropReaches.size() &&
                    std::isfinite(lastBackdropReaches[i]))
                    continue;
                const Rect& sample = lastBackdropSamples[i];
                if (!slices(repaint, sample)) continue;
                uncovered(sample, region, pieces, scratch);
                if (pieces.empty()) continue;
                region.push_back(sample);
                regionOwner.push_back(-1);
                unite(bounds, sample);
                joined = any = true;
            }
            if (!joined) return any;
            growRegion(bounds, phase);
        }
    }

    static bool overlapsAny(const std::vector<Rect>& rects, const Rect& rect) {
        for (const Rect& each : rects)
            if (overlaps(each, rect)) return true;
        return false;
    }

    static Rect snapOut(const Rect& rect, double dpr) {
        return box(std::floor(rect.left * dpr) / dpr, std::floor(rect.top * dpr) / dpr,
                   std::ceil(rect.right * dpr) / dpr, std::ceil(rect.bottom * dpr) / dpr);
    }

    void clearBoxes() {
        for (LevelBoxes& level : boxes) {
            level.source.clear();
            level.other.clear();
        }
    }

    // coalesces level 0's `sourceRegion` boxes into up to 8 pairwise-disjoint snapped
    // rects, growing to cover any phase-0 backdrop sampler they slice. returns
    // true when >1 disjoint rects fit under `threshold` of the surface area.
    bool buildDisjointLevel0(std::vector<Rect>& sourceRegion, Rect& bounds, double width,
                             double height, double threshold, double dpr, std::vector<Rect>& out) {
        out.clear();
        const double surfaceArea = std::max(0.0, width) * std::max(0.0, height);
        if (surfaceArea <= 0 || sourceRegion.size() <= 1) return false;
        const auto addClamped = [&](const Rect& r) {
            const Rect c = clamp(snapOut(clamp(r, width, height), dpr), width, height);
            if (!isEmpty(c)) out.push_back(c);
        };
        for (const Rect& r : sourceRegion) addClamped(r);
        constexpr size_t kMaxDisjoint = 8;
        bool grewSampler = true;
        for (int iter = 0; grewSampler && iter < 16; ++iter) {
            // merge any overlapping or nearby boxes until pairwise disjoint
            bool merged = true;
            while (merged) {
                merged = false;
                for (size_t i = 0; i < out.size() && !merged; ++i) {
                    for (size_t j = i + 1; j < out.size(); ++j) {
                        const bool close =
                            out[i].left <= out[j].right + kDamageBoxReach &&
                            out[j].left <= out[i].right + kDamageBoxReach &&
                            out[i].top <= out[j].bottom + kDamageBoxReach &&
                            out[j].top <= out[i].bottom + kDamageBoxReach;
                        if (!close) continue;
                        unite(out[i], out[j]);
                        out[i] = clamp(snapOut(out[i], dpr), width, height);
                        out.erase(out.begin() + static_cast<ptrdiff_t>(j));
                        merged = true;
                        break;
                    }
                }
            }
            if (out.size() <= 1 || out.size() > kMaxDisjoint) {
                out.clear();
                return false;
            }
            grewSampler = false;
            for (size_t i = 0; i < lastBackdropSamples.size(); ++i) {
                if (lastBackdropPhases[i] != 0) continue;
                const Rect& sample = lastBackdropSamples[i];
                const Rect clamped = clamp(sample, width, height);
                if (isEmpty(clamped) || !overlapsAny(out, clamped)) continue;
                uncovered(clamped, out, pieces, scratch);
                if (pieces.empty()) continue;
                addClamped(clamped);
                sourceRegion.push_back(sample);
                grewSampler = true;
            }
        }
        if (grewSampler) {
            out.clear();
            return false;
        }
        double totalArea = 0;
        Rect combined;
        for (const Rect& r : out) {
            totalArea += boxArea(r);
            unite(combined, r);
        }
        if (out.size() <= 1 || out.size() > kMaxDisjoint || totalArea >= threshold * surfaceArea) {
            out.clear();
            return false;
        }
        bounds = combined;
        return true;
    }

    // a split frame's clip per level, from boxes begin has not yet consumed.
    // false where the frame repaints as one: the root's damage passes the
    // threshold, or damage sits in no box
    bool beginSplit(const Rect& input, double width, double height, double dpr, double threshold) {
        level0Clips.clear();
        Rect boxed;
        for (const LevelBoxes& level : boxes) {
            for (const Rect& part : level.source) unite(boxed, part);
            for (const Rect& part : level.other) unite(boxed, part);
        }
        if (!contains(boxed, input)) return false;
        region.clear();
        regionOwner.clear();
        Rect bounds, clips[kMaxLevels];
        bool any = false;
        // the lowest level under a missing base repaints whole, and so does
        // every level over it
        int whole = top + 1;
        for (int level = 1; level < top; ++level)
            if (!bases[level].image) {
                whole = level;
                break;
            }
        for (int level = 0; level <= top; ++level) {
            const size_t from = region.size();
            region.insert(region.end(), boxes[level].source.begin(), boxes[level].source.end());
            region.insert(region.end(), boxes[level].other.begin(), boxes[level].other.end());
            regionOwner.resize(region.size(), -1);
            for (size_t i = from; i < region.size(); ++i) unite(bounds, region[i]);
            any |= growRegion(bounds, level);
            regionEnds[level] = region.size();
            clips[level] = box(0, 0, 0, 0);
            if (level >= whole) {
                unite(bounds, box(0, 0, width, height));
                clips[level] = snapOut(clamp(bounds, width, height), dpr);
                continue;
            }
            if (region.empty()) continue;
            if (level == 0) {
                std::vector<Rect> disjointRegion;
                if (region.size() > 1) disjointRegion = region;
                Rect decided;
                any |= resolveRegion(bounds, decided, width, height, threshold, dpr, 0);
                if ((reason == kThreshold || (reason == kClipApplied && area > 2.5 * changed)) &&
                    disjointRegion.size() > 1 &&
                    buildDisjointLevel0(disjointRegion, bounds, width, height, threshold, dpr,
                                        level0Clips)) {
                    region.swap(disjointRegion);
                    regionOwner.assign(region.size(), -1);
                    regionEnds[0] = region.size();
                    clips[0] = snapOut(clamp(bounds, width, height), dpr);
                    any = true;
                } else {
                    level0Clips.clear();
                    regionEnds[0] = region.size();
                    if (reason == kClipApplied) clips[0] = snapOut(decided, dpr);
                    else if (reason != kEmptyDamage) return false;
                }
                continue;
            }
            const Rect clipped = clamp(bounds, width, height);
            if (!isEmpty(clipped)) clips[level] = snapOut(clipped, dpr);
        }
        const Rect clipped = clamp(bounds, width, height);
        if (isEmpty(clipped)) {
            level0Clips.clear();
            return false;
        }
        std::copy(clips, clips + kMaxLevels, levelClips);
        clip = levelClips[top];
        area = boxArea(clipped);
        double boxesArea = 0;
        for (const Rect& part : region) {
            const Rect inside = intersect(part, clipped);
            if (!isEmpty(inside)) boxesArea += boxArea(inside);
        }
        changed = region.empty() ? area : std::min(area, boxesArea);
        ratio = area / (width * height);
        reason = kClipApplied;
        grown = any;
        split = true;
        return true;
    }

    // render()'s frame end: damage the draw pass discovered outside the
    // applied clip carries to the next frame, and this frame's backdrop
    // samplers become the next clip decision's
    template <bool RetainBases = true>
    void end(const std::vector<Rect>& replayedGlass, const std::vector<double>& replayedReaches,
             const std::vector<Rect>& movedGlassBounds) {
        const Rect found = source;
        lastDamage = initial;
        unite(lastDamage, found);
        bool kept;
        const bool splitFrame = RetainBases && split;
        if (splitFrame) {
            kept = false;
            for (int level = 0; level <= top; ++level) {
                if (!discovered[level].has) continue;
                if (level == 0 && !level0Clips.empty()) {
                    uncovered(discovered[0], level0Clips, pieces, scratch);
                    kept |= !pieces.empty();
                } else {
                    kept |= !contains(levelClips[level], discovered[level]);
                }
            }
        } else {
            kept = clip.has && found.has && !contains(clip, found);
        }
        source = kept ? found : Rect{};
        if (!kept)
            for (LevelBoxes& level : boxes) level.source.clear();
        if (clip.has) {
            for (size_t i = 0; i < movedGlassBounds.size(); ++i) {
                const Rect& moved = movedGlassBounds[i];
                if (!moved.has) continue;
                if (!isFinite(moved)) {
                    forceFull = true;
                    continue;
                }
                int drew = 0;
                if constexpr (RetainBases)
                    for (int level = 1; level <= top; ++level) drew += movedAt[level] <= i;
                const Rect& applied = splitFrame ? levelClips[drew] : clip;
                bool covered = false;
                if (splitFrame && drew == 0 && !level0Clips.empty()) {
                    uncovered(moved, level0Clips, pieces, scratch);
                    covered = pieces.empty();
                } else {
                    covered = contains(applied, moved);
                }
                if (!covered) {
                    unite(source, moved);
                    addBox(boxes[drew].source, moved);
                }
            }
        }
        lastClip = clip;
        lastBackdropSample = backdropSample;
        // each replayed glass is its own dependency, like a walked sampler
        for (size_t i = 0; i < replayedGlass.size(); ++i) {
            const Rect& glass = replayedGlass[i];
            unite(lastBackdropSample, glass);
            if (isEmpty(glass)) continue;
            backdropSamples.push_back(glass);
            uint8_t drew = 0;
            if constexpr (RetainBases)
                for (int level = 1; level <= top; ++level) drew += replayedAt[level] <= i;
            backdropPhases.push_back(drew);
            backdropReaches.push_back(i < replayedReaches.size() ? replayedReaches[i] : INFINITY);
            backdropSamplesFinite &= isFinite(glass);
        }
        // the walk culls a sampler whose ink misses the clip, so a sampler no
        // damage reached this frame stays a dependency of the next decision
        if (clip.has) {
            for (size_t i = 0; i < lastBackdropSamples.size(); ++i) {
                const Rect& sample = lastBackdropSamples[i];
                const uint8_t drew = lastBackdropPhases[i];
                const double reach = i < lastBackdropReaches.size() ? lastBackdropReaches[i] : INFINITY;
                const size_t parts = splitFrame ? regionEnds[std::min<int>(drew, top)] : region.size();
                bool reached = !splitFrame && region.empty() && overlaps(clip, sample);
                for (size_t part = 0; part < parts; ++part) reached |= overlaps(region[part], sample);
                if (reached) continue;
                bool walked = false;
                for (const Rect& kept : backdropSamples)
                    walked |= kept.left == sample.left && kept.top == sample.top &&
                              kept.right == sample.right && kept.bottom == sample.bottom;
                if (walked) continue;
                unite(lastBackdropSample, sample);
                backdropSamples.push_back(sample);
                backdropPhases.push_back(drew);
                backdropReaches.push_back(reach);
                backdropSamplesFinite &= isFinite(sample);
            }
        }
        lastBackdropSamples.swap(backdropSamples);
        lastBackdropPhases.swap(backdropPhases);
        lastBackdropReaches.swap(backdropReaches);
        lastBackdropSamplesFinite = backdropSamplesFinite;
        backdropSamples.clear();
        backdropPhases.clear();
        backdropReaches.clear();
        // a frame painted without every base step left the bases behind
        if constexpr (RetainBases) {
            const bool stepped = phase == top;
            if (!stepped) dropBases();
            lastOverlayUnknown = !stepped || overlayUnknown;
        }
        overlayUnknown = false;
        clip = Rect{};
        level0Clips.clear();
        split = false;
        phase = 0;
    }

    // addGlassContentDamage: the glass's rect grows by `rect`, and takes
    // `level` whenever it has one
    void addGlassContent(double id, int level, const Rect& rect) {
        level = levelAt(level);
        glassContentTouched = true;
        addBox(boxes[level].other, rect);
        for (GlassContent& glass : glassContents) {
            if (glass.id != id) continue;
            unite(glass.rect, rect);
            glass.level = level;
            return;
        }
        if (rect.has && !isEmpty(rect)) glassContents.push_back({id, level, rect});
    }

    // collect each producer's phase joins before merging into the context:
    // an empty first glass row must not change an earlier producer's flag
    void addIngress(const double* rows, size_t count) {
        Rect batchSource, batchPortal;
        std::vector<GlassContent> batchGlass;
        for (size_t i = 0; i < count; ++i) {
            const double* row = rows + i * 7;
            const Rect rect = box(row[3], row[4], row[5], row[6]);
            const int level = static_cast<int>(row[2]);
            if (row[0] == 0) {
                unite(batchSource, rect);
                addBox(boxes[0].source, rect);
            } else if (row[0] == 1) {
                unite(batchPortal, rect);
                addBox(boxes[std::max(1, levelAt(level))].other, rect);
                addBox(portalBoxes, rect);
            } else if (row[0] == 3) {
                const auto existing = std::find_if(batchGlass.begin(), batchGlass.end(),
                    [row](const GlassContent& glass) { return glass.id == row[1]; });
                if (existing != batchGlass.end()) {
                    unite(existing->rect, rect);
                    existing->level = level;
                } else if (!isEmpty(rect)) {
                    batchGlass.push_back({row[1], level, rect});
                }
            } else peach_fatal("an unknown damage ingress phase");
        }
        unite(source, batchSource);
        unite(portal, batchPortal);
        for (const auto& glass : batchGlass) addGlassContent(glass.id, glass.level, glass.rect);
    }

    // the clip decision over the damage's bounds
    Rect resolve(const Rect& damage, double width, double height, double threshold) {
        area = 0;
        ratio = 0;
        changed = 0;
        if (!damage.has) return reason = kNoDamageReason, Rect{};
        if (isFull(damage)) {
            area = ratio = changed = INFINITY;
            return reason = kFullReason, Rect{};
        }
        const double surfaceArea = std::max(0.0, width) * std::max(0.0, height);
        if (surfaceArea <= 0) return reason = kEmptySurface, Rect{};
        const Rect clipped = clamp(damage, width, height);
        area = std::max(0.0, clipped.right - clipped.left) * std::max(0.0, clipped.bottom - clipped.top);
        if (area <= 0) {
            area = 0;
            return reason = kEmptyDamage, Rect{};
        }
        // two changes far apart repaint the box around both, but only their own pixels change
        changed = area;
        if (!region.empty()) {
            double boxes = 0;
            for (const Rect& part : region) {
                const Rect inside = intersect(part, clipped);
                if (!isEmpty(inside)) boxes += boxArea(inside);
            }
            changed = std::min(area, boxes);
        }
        ratio = area / surfaceArea;
        if (ratio >= threshold) return reason = kThreshold, Rect{};
        reason = kClipApplied;
        return clipped;
    }
};

class DamageTable {
public:
    int create() {
        accumulators_[++lastId_];
        glows_[lastId_];
        return lastId_;
    }
    void dispose(int id) {
        accumulators_.erase(id);
        glows_.erase(id);
    }
    void dropAllBases() {
        for (auto& [_, accumulator] : accumulators_) accumulator.dropBases();
    }
    AmbientGlow& glowAt(int id) {
        const auto found = glows_.find(id);
        if (found == glows_.end()) peach_fatal("ambient glow used after its context was disposed");
        return found->second;
    }
    Accumulator& at(int id) {
        const auto found = accumulators_.find(id);
        if (found == accumulators_.end()) peach_fatal("a damage accumulator used after its context was disposed");
        return found->second;
    }
private:
    std::unordered_map<int, Accumulator> accumulators_;
    int lastId_ = 0;
    // async glow state shares the context lifetime, outside per-frame damage.
    std::unordered_map<int, AmbientGlow> glows_;
};

}  // namespace peach_damage

#endif  // PEACH_PAINT_DAMAGE_H_
