#ifndef PEACH_PAINT_LAYER_TREE_H_
#define PEACH_PAINT_LAYER_TREE_H_

// the native layer tree: every layer host's composite as the paint walk
// replays it. javascript records a host's children once into chunks (the
// renderer's paint boundary), and the host composite (host_composite.h)
// publishes the chunk sequence it drew here after a composite that changed
// nothing it cannot replay; the walk then composites
// the host from its layer on every visit whose draw inputs match, under the
// live transform, opacity and clip it reads from the scene lanes, without
// calling back.
//
// a chunk is a picture recorded in the host's local coordinates, that
// picture's raster, the host's texture, or a child: a nested host or a live
// node that composites from the scene table on its own visit, so a nested
// host's layer replays inside its parent's.
//
// a content change inside a host drops only its own layer (the renderer's
// needsContentRepaint releases its chunks); a parent's chunk names the child
// slot, not its content, so it keeps replaying. a change of the transform,
// opacity or clip it composites under, or of its painted size, is a move: the
// chunks replay as published, and the walk settles the damage.

#include "include/core/SkCanvas.h"
#include "include/core/SkImage.h"
#include "include/core/SkPicture.h"
#include "include/core/SkRefCnt.h"
#include "include/core/SkSamplingOptions.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

#include "../core/style/slot_records.h"
#include "backdrop_cache.h"
#include "backing_store.h"
#include "recorded_program.h"

namespace peach_layer {

// a chunk is its kind, its picture or image or its chunk's slot, its chunk's
// picture-local bounds (NaN when it has none), a blit's destination relative
// to the box origin, and a blit's source width and height
constexpr int kChunkPicture = 1;
constexpr int kChunkRaster = 2;
constexpr int kChunkTexture = 3;
constexpr int kChunkChild = 4;

// the inputs a host composites under. the first kDrawInputs change what the
// chunks draw, and the first kLinearInputs of those are the linear part of
// the matrix it composites under (the canvas matrix times its own transform)
// and of its own transform. the rest of the draw inputs are the composite's
// perspective entries (the ones the renderer's compositeLinearPartChanged
// compares besides the linear part), its own scroll, zoom, flags and paint
// bits, its own transform's perspective, the frame's density, viewport and
// epochs, and its slot. the rest only move it: the canvas translation, its
// parent's origin, offsets and clip, its painted origin (its position,
// snapped, plus a sticky header's pin), its own translation, its opacity and
// its painted size. the host draws its own box and clip from the scene lanes
// outside its chunks, so vector chunks draw the same at any size; pixel
// chunks compare every input from kPixelInputs on
constexpr int kLinearInputs = 8;
constexpr int kCompositePerspective = 8;
constexpr int kScrollInputs = 11;
constexpr int kOwnPerspective = 16;
constexpr int kFlagInputs = 19;
constexpr int kFrameInputs = 21;
constexpr int kPixelInputs = 27;
constexpr int kKeySlot = 27;
constexpr int kDrawInputs = 28;
constexpr int kKeyX = 39;
constexpr int kKeyY = 40;
constexpr int kKeySize = 46;

// why a layer did not composite, for the census: accepted, a walk that never
// replays, a deferred texture promotion due, no published layer, a linear
// part or perspective the layer cannot take, a changed scroll, zoom or
// projective translation, changed flags or paint bits, a changed density,
// viewport or epoch, and a pixel layer's move or backdrop
constexpr int kMissNone = 0;
constexpr int kMissNoReplay = 1;
constexpr int kMissSettle = 2;
constexpr int kMissNotLive = 3;
constexpr int kMissLinear = 4;
constexpr int kMissScroll = 5;
constexpr int kMissFlags = 6;
constexpr int kMissFrame = 7;
constexpr int kMissPixels = 8;
constexpr int kMissReasons = 9;

// what armed a layer's pending inputs since its last publish or drop: a miss
// javascript's composite publishes under, or a cull before any record, which
// an idle prewarm publishes under
constexpr int kArmedNone = 0;
constexpr int kArmedMiss = 1;
constexpr int kArmedCull = 2;

// published composite modes: a still composite, one whose linear part
// changed, and an idle prewarm of a host culled before it had a record
constexpr int kPublishStill = 0;
constexpr int kPublishLinearMoving = 1;
constexpr int kPublishPrewarm = 2;

struct Chunk {
    int kind;
    int slot;
    sk_sp<SkPicture> picture;
    sk_sp<SkDrawable> program;
    sk_sp<SkImage> image;
    SkIRect pixels;
    double bounds[4];
    double dst[4];
    double srcWidth;
    double srcHeight;
};

// a walk drew a motion image since javascript last took this
inline bool motionDrawn = false;

// a NaN input never matches, so it always composites in javascript
inline bool sameInputs(const double* a, const double* b, int from, int to) {
    for (int i = from; i < to; i++) {
        if (!(a[i] == b[i])) return false;
    }
    return true;
}

struct Layer {
    bool live = false;
    // every chunk is a picture or a child, recorded in local coordinates, so
    // the layer draws exactly under any affine linear part; a raster or
    // texture holds pixels sampled at the linear part it was composited under
    bool vector = false;
    // destination-dependent pictures must replay into the live canvas, never
    // into a transparent motion image (a destination-out mask would vanish).
    bool external = false;
    peach_backdrop::Key backdrop;
    // the linear part is the one the chunks were published under, and that
    // composite's was not changing. a composite whose linear part stops
    // changing can promote the texture tier, so a layer that is not settled
    // replays only while the linear part keeps changing
    bool settled = false;
    // a moving host whose texture promotion waited replays until this frame
    // time, then composites in javascript again so it promotes where it stopped
    double settleAtMs = INFINITY;
    int armed = kArmedNone;
    // the host whose composite last ran for this slot, 0 for none
    int host = 0;
    // a scroll visit can outlive the layer that occupied this slot
    inline static uint64_t nextGeneration = 0;
    uint64_t generation = 0;
    // the inputs it was published with, its linear part and move inputs
    // following each composite
    double key[kKeySize];
    // the inputs of the javascript visit armed to publish
    double pending[kKeySize];
    std::vector<Chunk> chunks;
    // the canvas matrix of its last composite: a layer that a scroll or an
    // ancestor's motion translates composites its chunks from their backings
    SkMatrix lastComposite;
    bool hasComposite = false;

    void arm(const double* inputs, int by) {
        std::copy(inputs, inputs + kKeySize, pending);
        armed = by;
    }

    // the kMiss reason the layer does not composite under `inputs`, or
    // kMissNone when its draw inputs match and its linear part is the settled
    // one it was published under or a new affine one under vector chunks. a
    // composite takes the new linear part and move inputs, and `moved` says
    // whether either changed
    int accepts(const double* inputs, bool& moved, bool& linearMoved, SkCanvas* canvas) {
        if (!live) return kMissNotLive;
        if (!sameInputs(key, inputs, kLinearInputs, kScrollInputs)) return kMissLinear;
        if (!sameInputs(key, inputs, kScrollInputs, kOwnPerspective)) return kMissScroll;
        if (!sameInputs(key, inputs, kOwnPerspective, kFlagInputs)) return kMissLinear;
        if (!sameInputs(key, inputs, kFlagInputs, kFrameInputs)) return kMissFlags;
        if (!sameInputs(key, inputs, kFrameInputs, kPixelInputs)) return kMissFrame;
        if (!vector) {
            if (!sameInputs(key, inputs, kPixelInputs, kKeySize)) return kMissPixels;
            static peach_backdrop::Key probe;
            peach_backdrop::Key::readInto(probe, canvas, static_cast<int>(inputs[kKeySlot]),
                                          inputs[kKeyX], inputs[kKeyY], false);
            if (!backdrop.matches(probe)) return kMissPixels;
        }
        const bool linearSame = sameInputs(key, inputs, 0, kLinearInputs);
        const bool affine = inputs[kCompositePerspective] == 0 &&
                            inputs[kCompositePerspective + 1] == 0 &&
                            inputs[kCompositePerspective + 2] == 1 &&
                            inputs[kOwnPerspective] == 0 && inputs[kOwnPerspective + 1] == 0 &&
                            inputs[kOwnPerspective + 2] == 1;
        if (!((vector && affine) || (linearSame && settled))) return kMissLinear;
        linearMoved = !linearSame;
        if (!linearSame) {
            settled = false;
            std::copy(inputs, inputs + kLinearInputs, key);
        }
        moved = !linearSame || !sameInputs(key, inputs, kDrawInputs, kKeySize);
        if (moved) std::copy(inputs + kDrawInputs, inputs + kKeySize, key + kDrawInputs);
        return kMissNone;
    }

    // take `published` under the armed inputs. a composite no miss armed or a
    // prewarm no cull armed, and raster or texture chunks under a changing
    // linear part or from a prewarm, publish nothing, so the host keeps
    // compositing in javascript. a prewarm's move inputs are NaN, so its first
    // composite reports a move that does a first composite's bookkeeping
    bool publish(std::vector<Chunk>&& published, SkCanvas* canvas, int mode,
                 bool samplesDestination, double settleAt = INFINITY) {
        bool pure = true;
        for (const Chunk& chunk : published) {
            if (chunk.kind != kChunkPicture && chunk.kind != kChunkChild) pure = false;
        }
        if (mode != kPublishStill && !pure) return false;
        if (armed != (mode == kPublishPrewarm ? kArmedCull : kArmedMiss)) return false;
        for (const Chunk& previous : chunks) {
            if (previous.kind != kChunkPicture) continue;
            const bool kept = std::any_of(published.begin(), published.end(),
                    [&](const Chunk& chunk) {
                        return chunk.kind == kChunkPicture && chunk.picture == previous.picture;
                    });
            if (!kept || samplesDestination != external) backings.release(previous.picture);
        }
        chunks = std::move(published);
        std::copy(pending, pending + kKeySize, key);
        if (mode == kPublishPrewarm) std::fill(key + kDrawInputs, key + kKeySize, NAN);
        vector = pure;
        external = samplesDestination;
        backdrop = pure ? peach_backdrop::Key{}
                        : peach_backdrop::Key::read(canvas, static_cast<int>(pending[kKeySlot]),
                                                    pending[kKeyX], pending[kKeyY]);
        settled = mode != kPublishLinearMoving;
        settleAtMs = settleAt;
        armed = kArmedNone;
        live = true;
        generation = ++nextGeneration;
        return true;
    }

    void drop() {
        live = false;
        settleAtMs = INFINITY;
        for (const Chunk& chunk : chunks)
            if (chunk.kind == kChunkPicture) backings.release(chunk.picture);
        chunks.clear();
        backdrop = {};
        generation = ++nextGeneration;
    }

    // the renderer's chunk composite on a canvas already under the host's
    // transform, opacity and clip: pictures at the box origin or their raster
    // blits, each skipped where `skip` says it lies outside the damage clip, a
    // texture blit, and children through `child`; `motionDraw` draws a picture
    // chunk from its motion image when it can. a child can call back into
    // javascript, which can publish or drop this layer, so the composite stops
    // at the first chunk of a generation it did not start
    template <typename Skip, typename Child, typename MotionDraw>
    void composite(SkCanvas* canvas, double x, double y, Skip skip, Child child,
                   MotionDraw motionDraw) {
        const auto started = generation;
        for (size_t index = 0; generation == started && index < chunks.size(); index++) {
            const Chunk& chunk = chunks[index];
            switch (chunk.kind) {
                case kChunkChild:
                    child(chunk.slot);
                    break;
                case kChunkTexture:
                    peach_backdrop::blit(canvas, chunk.image.get(), chunk.pixels);
                    break;
                case kChunkRaster:
                    if (!skip(chunk.bounds)) peach_backdrop::blit(canvas, chunk.image.get(), chunk.pixels);
                    break;
                case kChunkPicture:
                    if (!skip(chunk.bounds) && !motionDraw(index, chunk)) {
                        canvas->save();
                        canvas->translate(static_cast<float>(x), static_cast<float>(y));
                        if (chunk.program) peach_recorded::draw(canvas, chunk.program.get());
                        else {
                            peach_replay::observe(canvas, -1, "layer-picture", chunk.picture);
                            canvas->drawPicture(chunk.picture);
                        }
                        canvas->restore();
                    }
                    break;
            }
        }
    }
};

class LayerTree {
public:
    Layer& at(int slot) {
        if (static_cast<size_t>(slot) >= layers_.size())
            layers_.resize(static_cast<size_t>(slot) + 1);
        auto& layer = layers_.write(slot);
        if (!layer) layer = std::make_shared<Layer>();
        return *layer;
    }

    Layer* find(int slot) { return layers_.read(slot).get(); }

    // a child visit can retire and replace its parent before the replay returns
    std::shared_ptr<Layer> hold(int slot) { return layers_.read(slot); }

    int retire(int slot) {
        auto layer = hold(slot);
        if (!layer) return 0;
        layers_.reset(slot);
        layer->drop();
        return layer->host;
    }

    void drop(int slot) {
        if (Layer* layer = find(slot)) layer->drop();
    }

    bool empty() const { return layers_.empty(); }

private:
    peach_style_store::SlotRecords<std::shared_ptr<Layer>> layers_;
};

}  // namespace peach_layer

#endif  // PEACH_PAINT_LAYER_TREE_H_
