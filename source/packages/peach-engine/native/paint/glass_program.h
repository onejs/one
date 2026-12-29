#ifndef PEACH_PAINT_GLASS_PROGRAM_H_
#define PEACH_PAINT_GLASS_PROGRAM_H_

#include <array>
#include <cstdio>

#include "../composite/glass_pack.h"
#include "animated_glass.h"
#include "backdrop_cache.h"
#include "glass.h"
#include "glass_material.h"
#include "glass_resolve.h"
#include "capture_clip.h"
#include "popover_shadow.h"
#include "soft_glass.h"

namespace peach_glass {

using peach_glass_input::materialExtent;

// react publishes commands and material constants. captures and geometry are
// frame state: dropping a backdrop never drops the program that draws it.
class GlassPrograms {
   public:
    // refract parameters: effect; capture padding, blur and tall narrow sigma;
    // raw radius and four corners; inset rule; ring, merge and folded reach;
    // static backdrop and cache identity; probe identity/rect/absolute flag;
    // tenant source choice/scale; ink effect, six colour values and appearance;
    // uniform count, material-layer dependency, layered flag; merge flag/rect; magnification;
    // motion slot, numeric ink identity flag and persistent backdrop flag.
    // constants start at 64. geometry is patched from the effect's own offsets.
    static constexpr int kValues = 64;
    static constexpr int kCapacity = kValues + kUniformCapacity;
    enum Command { Clip = 1, Restore, Shadow, Refract, Rim, Save, Layer, Exclude, UIKit,
                   Under, MaterialBegin, MaterialEnd };

    GlassPrograms(GlassTable& glasses, GlassBackdropCache& cache, GlassBlurSurfaces& blur,
                  peach_uikit_glass::GlassMaterial& uikit)
        : glasses_(glasses), cache_(cache), blur_(blur), uikit_(uikit) {}

    class LocalCapture;

    double* input() { return input_; }
    // captures stay in the parent surface's coordinates while output draws
    // into a translated sibling. nested scopes compose the same mapping.
    void pushCaptureSpace(SkCanvas* source, SkCanvas* target, bool preservesOutput) {
        double targetMatrix[9], inverse[9], parent[9];
        totalMatrix(target, targetMatrix);
        if (!invertMatrix(targetMatrix, inverse))
            peach_fatal("offscreen capture target matrix is singular");
        totalMatrix(source, parent);
        if (!captureSpaces_.empty())
            multiplyMatrices(captureSpaces_.back().mapping.data(), parent, parent);
        std::array<double, 9> mapping;
        multiplyMatrices(parent, inverse, mapping.data());
        captureSpaces_.push_back({mapping, target, preservesOutput &&
                (captureSpaces_.empty() || captureSpaces_.back().preservesOutput)});
    }
    void popCaptureSpace() {
        if (captureSpaces_.empty()) peach_fatal("offscreen capture scope is unbalanced");
        captureSpaces_.pop_back();
    }
    bool captureOutputClip(int slot, SkRect& rect) const {
        const double* clip = peach_capture::outputClip(slot);
        if (!clip || (!captureSpaces_.empty() && !captureSpaces_.back().preservesOutput))
            return false;
        rect = SkRect::MakeLTRB(clip[0], clip[1], clip[2], clip[3]);
        if (captureSpaces_.empty() || rect.isEmpty()) return true;
        SkMatrix toRoot, fromRoot;
        for (int i = 0; i < 9; i++)
            toRoot.set(i, static_cast<float>(captureSpaces_.back().mapping[i]));
        if (!toRoot.invert(&fromRoot) || fromRoot.hasPerspective()) return false;
        fromRoot.mapRect(&rect);
        rect.outset(1, 1);
        return true;
    }
    void captureMatrix(SkCanvas* canvas, double out[9], double x = 0, double y = 0) const {
        double mapped[9];
        totalMatrix(canvas, mapped);
        if (!captureSpaces_.empty())
            multiplyMatrices(captureSpaces_.back().mapping.data(), mapped, mapped);
        SkMatrix matrix;
        float values[9];
        for (int i = 0; i < 9; i++) values[i] = static_cast<float>(mapped[i]);
        matrix.set9(values);
        // resolve the capture transform before the local origin, so sibling
        // translation never changes the rounding of the source origin.
        matrix.preTranslate(static_cast<float>(x), static_cast<float>(y));
        for (int i = 0; i < 9; i++) out[i] = matrix.get(i);
    }
    // a container's glass reads what lies behind the container, not the glass drawn before it
    struct HeldBackdrop {
        SkIRect crop = SkIRect::MakeEmpty();
        sk_sp<SkImage> image;
    };
    HeldBackdrop holdBackdrop(SkIRect crop) {
        HeldBackdrop outer = std::exchange(held_, {});
        if (surface_ && crop.intersect(SkIRect::MakeWH(surface_->width(), surface_->height()))) {
            held_ = {crop, captureGlass(crop)};
            // a repaint of any of it repaints it all, or the rest still holds the last frame's glass
            glasses_.sample(peach_damage::box(crop.left() / dpr_, crop.top() / dpr_,
                                              crop.right() / dpr_, crop.bottom() / dpr_));
        }
        return outer;
    }
    void restoreBackdrop(HeldBackdrop outer) { held_ = std::move(outer); }
    // a layer glass paints in. a seeded one starts from what is beneath it, another starts empty
    struct GlassLayer {
        sk_sp<SkDevice> device;
        bool seeded;
    };
    using GlassLayers = std::vector<GlassLayer>;
    // `from` is the device a seeded layer opened in. one that glass does not read, such as a portal's
    // scrim, seeds only itself, so the glass keeps reading what is beneath that.
    GlassLayers enterLayer(SkCanvas* canvas, bool seeded = true, SkDevice* from = nullptr) {
        auto outer = layers_;
        if (!surface_ || canvas->getSurface() != surface_) {
            layers_.clear();
            return outer;
        }
        if (from && !(layers_.empty() ? peach_backdrop::persistentDevice(canvas, from)
                                      : layers_.back().device.get() == from))
            return outer;
        auto device = sk_ref_sp(SkCanvasPriv::TopDevice(canvas));
        // a seeded layer copies the one it opened in, so it stands in for it
        if (seeded && !layers_.empty()) layers_.back().device = std::move(device);
        else layers_.push_back({std::move(device), seeded});
        return outer;
    }
    void leaveLayer(GlassLayers outer) { layers_ = std::move(outer); }
    bool inLayer() const { return !layers_.empty(); }
    void frame(SkSurface* surface, double id, double dpr, double now) {
        surface_ = surface;
        surfaceId_ = id;
        dpr_ = dpr;
        now_ = now;
        uikit_.frame();
        sharp_.clear();
        merges_.clear();
        groupBackdrops_.clear();
        probes_.clear();
        appearances_.clear();
        covers_.clear();
        ephemeral_.reset();
        ephemeralKey_.clear();
        matrixBackdrop_.image.reset();
        matrixBackdrop_.bounds = SkIRect::MakeEmpty();
        matrixBackdrop_.drawn.clear();
        frameGlassRects_.clear();
        frameCompositeIds_.clear();
        moving_ = false;
    }
    void adjustInkReader(double id, int delta) {
        auto it = inkReaders_.find(id);
        if (it == inkReaders_.end()) {
            if (delta > 0) inkReaders_.emplace(id, delta);
            return;
        }
        it->second += delta;
        if (it->second <= 0) inkReaders_.erase(it);
    }
    bool hasInkReader(double id) const { return inkReaders_.find(id) != inkReaders_.end(); }
    bool hasCompositeOutput() const {
        return std::any_of(frameCompositeIds_.begin(), frameCompositeIds_.end(),
                           [](const auto& entry) { return entry.second != 0; });
    }
    uint32_t compositeOutput(int slot) const {
        const auto found = std::find_if(frameCompositeIds_.begin(), frameCompositeIds_.end(),
                                       [slot](const auto& entry) { return entry.first == slot; });
        return found == frameCompositeIds_.end() ? 0 : found->second;
    }
    // shared snapshot of an enclosing opaque glass pill for kPaintBlendMatrix
    // icons, avoiding per-icon saveLayer + DstCopy blits.
    sk_sp<SkShader> captureMatrixBackdrop(SkCanvas* canvas, const SkRect& local,
                                          SkIRect& outNeed) {
        if (!surface_ || !captureSpaces_.empty() || canvas->getSurface() != surface_ ||
            !peach_backdrop::persistentDevice(canvas, SkCanvasPriv::TopDevice(canvas)) ||
            frameGlassRects_.empty())
            return nullptr;
        const SkIRect surfaceBounds = SkIRect::MakeWH(surface_->width(), surface_->height());
        SkRect mapped = canvas->getTotalMatrix().mapRect(local);
        SkIRect tight = mapped.roundOut();
        if (!tight.intersect(surfaceBounds)) return nullptr;
        const FrameGlass* pill = nullptr;
        for (auto it = frameGlassRects_.rbegin(); it != frameGlassRects_.rend(); ++it) {
            if (it->box.contains(tight)) { pill = &*it; break; }
        }
        if (!pill) return nullptr;
        mapped.outset(2, 2);
        outNeed = mapped.roundOut();
        if (!outNeed.intersect(surfaceBounds)) return nullptr;
        const uint32_t gen = surface_->generationID();
        bool hit = matrixBackdrop_.image && matrixBackdrop_.bounds.contains(outNeed) &&
                   matrixBackdrop_.generation == gen;
        if (hit) {
            for (const SkIRect& d : matrixBackdrop_.drawn) {
                if (SkIRect::Intersects(d, outNeed)) { hit = false; break; }
            }
        }
        if (!hit && pill->image && pill->imageBounds.contains(outNeed) &&
            pill->generation == gen) {
            matrixBackdrop_.image = pill->image;
            matrixBackdrop_.bounds = pill->imageBounds;
            matrixBackdrop_.generation = gen;
            matrixBackdrop_.drawn.clear();
            hit = true;
        }
        if (!hit) {
            SkIRect captureBounds = pill->box;
            captureBounds.join(outNeed);
            captureBounds.intersect(surfaceBounds);
            auto img = captureGlass(captureBounds);
            if (!img) return nullptr;
            matrixBackdrop_.image = std::move(img);
            matrixBackdrop_.bounds = captureBounds;
            matrixBackdrop_.generation = gen;
            matrixBackdrop_.drawn.clear();
        }
        const SkMatrix translate = SkMatrix::Translate(
                static_cast<float>(matrixBackdrop_.bounds.x()),
                static_cast<float>(matrixBackdrop_.bounds.y()));
        return matrixBackdrop_.image->makeShader(
                SkTileMode::kClamp, SkTileMode::kClamp,
                SkSamplingOptions(SkFilterMode::kNearest), &translate);
    }
    void noteMatrixBackdropDraw(const SkIRect& need) {
        if (!surface_ || !matrixBackdrop_.image) return;
        matrixBackdrop_.generation = surface_->generationID();
        matrixBackdrop_.drawn.push_back(need);
    }
    sk_sp<SkShader> captureBackdrop(SkCanvas* canvas, const SkRect& bounds) const {
        if (!surface_) return nullptr;
        double values[9];
        captureMatrix(canvas, values);
        float narrowed[9];
        for (int i = 0; i < 9; i++) narrowed[i] = static_cast<float>(values[i]);
        SkMatrix root;
        root.set9(narrowed);
        const auto sample = [&](SkCanvas* target, const SkMatrix& toGlobal) -> sk_sp<SkShader> {
            SkDevice* device = SkCanvasPriv::TopDevice(target);
            SkMatrix toDevice;
            if (!device->deviceToGlobal().asM33().invert(&toDevice)) return nullptr;
            toDevice.preConcat(toGlobal);
            SkMatrix toLocal;
            if (!toDevice.invert(&toLocal)) return nullptr;
            SkIRect pixels = toDevice.mapRect(bounds).makeOutset(1, 1).roundOut();
            if (!pixels.intersect(SkIRect::MakeWH(device->width(), device->height())))
                return SkShaders::Empty();
            auto image = peach_backdrop::snapshot(target, pixels);
            if (!image) peach_fatal("backdrop fill snapshot failed");
            toLocal.preTranslate(pixels.x(), pixels.y());
            return image->makeShader(SkTileMode::kDecal, SkTileMode::kDecal,
                                     SkSamplingOptions(SkFilterMode::kLinear), &toLocal);
        };
        auto backdrop = sample(surface_->getCanvas(), root);
        if (!backdrop) return nullptr;
        for (const auto& space : captureSpaces_) {
            SkMatrix mapping;
            for (int i = 0; i < 9; i++) narrowed[i] = static_cast<float>(space.mapping[i]);
            mapping.set9(narrowed);
            SkMatrix fromRoot;
            if (!mapping.invert(&fromRoot)) return nullptr;
            fromRoot.preConcat(root);
            auto ink = sample(space.canvas, fromRoot);
            if (!ink) return nullptr;
            backdrop = SkShaders::Blend(SkBlendMode::kSrcOver, std::move(backdrop), std::move(ink));
        }
        return backdrop;
    }
    bool capturing() const { return !captureSpaces_.empty(); }
    SkSurface* surface() const { return surface_; }
    double surfaceId() const { return surfaceId_; }
    bool localReader(int slot, double w, double h, double& padding) const {
        const auto* program = slot >= 0 && slot < static_cast<int>(programs_.size())
                                  ? programs_[slot].get() : nullptr;
        if (!program) return false;
        if (const auto* animated = peach_animated_glass::at(slot, program->tag);
            animated && animated->mask) return false;
        padding = std::max(padding, program->capturePadding);
        for (const auto& op : program->ops) {
            const double* v = op.values.data();
            if (op.kind != Refract && op.kind != UIKit) continue;
            if (v[21] != 0) return false;
            const double ow = op.fixed ? op.w : w + op.w;
            const double oh = op.fixed ? op.h : h + op.h;
            if (op.x < 0 || op.y < 0 || op.x + ow > w || op.y + oh > h) return false;
            if (op.kind == UIKit && v[53] != 0) return false;
            if (op.kind == UIKit) {
                padding = std::max(padding, materialExtent(static_cast<int>(v[0]), v[2], ow, oh));
            } else {
                const auto& fx = op.resolvedEffect();
                const auto* arrow = fx ? fx->findUniform("iArrowProfile") : nullptr;
                const double reach = arrow ? v[kValues + arrow->offset / sizeof(float)] : 0;
                padding = std::max(padding, v[1] + reach);
                if (v[34] != 0)
                    padding = std::max({padding, v[1] - v[35], v[1] - v[36],
                                       v[1] + v[35] + v[37] - ow,
                                       v[1] + v[36] + v[38] - oh});
            }
        }
        return true;
    }
    bool empty() const { return activeProgramCount_ == 0; }
    bool hasProgram(int slot, double tag) const {
        return slot >= 0 && slot < static_cast<int>(programs_.size()) &&
            programs_[slot] && programs_[slot]->tag == tag;
    }
    bool hasProgram(int slot, double tag, double width, double height) const {
        return hasProgram(slot, tag) && programs_[slot]->w == width && programs_[slot]->h == height;
    }
    bool hasRegularGlass(int slot, double tag) const {
        return hasProgram(slot, tag) && std::ranges::any_of(programs_[slot]->ops,
            &Operation::regularGlass);
    }
    void applyCover(int slot, double progress) {
        for (auto& op : programs_[slot]->ops) {
            if (!op.regularGlass()) continue;
            auto& value = op.values[peach_glass_input::kUIKitCoveredFlattening];
            if (op.baseFlattening < 0) op.baseFlattening = value;
            value = progress > 0 ? progress : op.baseFlattening;
        }
    }
    bool hasAdaptiveInk(int slot, double tag) const {
        return hasProgram(slot, tag) && programs_[slot]->adaptiveInk;
    }
    bool lacksInkReader(int slot, double tag) const {
        return hasAdaptiveInk(slot, tag) && !hasInkReader(programs_[slot]->id);
    }
    // the uikit block the slot's program last published for the glass `tag` names, or null
    const double* uikit(int slot, double tag) const {
        if (!hasProgram(slot, tag)) return nullptr;
        const double* result = nullptr;
        for (const Operation& op : programs_[slot]->ops)
            if (op.kind == UIKit) result = op.values.data();
        return result;
    }
    const double* retainedUIKit(int slot, double tag, double* rect) const {
        if (!hasProgram(slot, tag)) return nullptr;
        const auto& program = *programs_[slot];
        if (program.ops.size() != 3 || program.ops[0].kind != MaterialBegin ||
            program.ops[0].values[0] != 1 || program.ops[1].kind != UIKit ||
            program.ops[2].kind != MaterialEnd) return nullptr;
        const auto& op = program.ops[1];
        const double* v = op.values.data();
        if (v[5] != 0 || v[21] != 0 || v[53] != 0) return nullptr;
        rect[0] = op.x;
        rect[1] = op.y;
        rect[2] = op.fixed ? op.w : program.w + op.w;
        rect[3] = op.fixed ? op.h : program.h + op.h;
        double padding = 0;
        if (!(rect[2] > 0 && rect[3] > 0) || !localReader(slot, program.w, program.h, padding)) return nullptr;
        return v;
    }
    bool moving() const { return moving_; }
    bool lastMoved() const { return lastMoved_; }
    const SkRect& lastMovedDev() const { return lastMovedDev_; }
    double dpr() const { return dpr_; }
    void tenant(double surface, SkImage* image, double scale) {
        tenants_[surface] = {sk_ref_sp(image), scale};
    }
    double appearance(double id) const {
        const auto found = appearances_.find(id);
        return found == appearances_.end() ? -1 : found->second;
    }
    void begin(int slot, double id, double tag, double w, double h, double x, double y,
               bool fixed, bool rect) {
        pending_ = std::make_unique<Program>();
        pendingMaterial_ = false;
        pendingLayers_ = 0;
        pendingSaves_.clear();
        pending_->id = id;
        pending_->tag = tag;
        pending_->w = w;
        pending_->h = h;
        pending_->x = x;
        pending_->y = y;
        pending_->fixed = fixed;
        pending_->hasRect = rect;
        if (rect) {
            std::copy_n(input_, 4, pending_->rect);
            pending_->spacing = input_[4];
            pending_->capturePadding = input_[6];
            const int count = static_cast<int>(input_[5]);
            if (count < 0 || count > 8) peach_fatal("invalid glass rectangle members");
            pending_->members.assign(input_ + 7, input_ + 7 + count * 4);
        }
        pendingSlot_ = slot;
    }
    void op(int kind, double x, double y, double w, double h) {
        if (!pending_) peach_fatal("glass parameters published without a program");
        Operation operation;
        operation.kind = kind;
        operation.x = x - pending_->x;
        operation.y = y - pending_->y;
        operation.fixed = pending_->fixed || kind == Exclude;
        operation.w = operation.fixed ? w : w - pending_->w;
        operation.h = operation.fixed ? h : h - pending_->h;
        const int count = parameterCount(kind, kind == Refract ? static_cast<int>(input_[31]) : 0);
        if (count < 0 || count > kCapacity) peach_fatal("invalid glass parameter block");
        operation.values.assign(input_, input_ + count);
        if (kind == MaterialBegin) {
            if (pendingMaterial_) peach_fatal("nested glass material layer");
            pendingMaterial_ = true;
        } else if (kind == MaterialEnd) {
            if (!pendingMaterial_ || !pendingSaves_.empty())
                peach_fatal("unbalanced glass material layer");
            pendingMaterial_ = false;
        } else if (pendingMaterial_) {
            if (kind == Layer || kind == Clip || kind == Save) {
                pendingSaves_.push_back(kind == Layer);
                if (kind == Layer) pendingLayers_++;
            } else if (kind == Restore) {
                if (pendingSaves_.empty()) peach_fatal("unbalanced glass material save");
                if (pendingSaves_.back()) pendingLayers_--;
                pendingSaves_.pop_back();
            } else if (kind == Refract) {
                // inner morph layers retain their authored layered flag.
                operation.values[32] = pendingLayers_ == 0 ? 1 : 0;
            }
        }
        if (kind == Refract) {
            if (input_[0] >= 1 && input_[0] <= 3 && input_[0] == std::trunc(input_[0])) {
                operation.effectId = static_cast<int>(input_[0]);
                if (static_cast<int>(input_[31]) != packetEffectUniformCount(operation.effectId))
                    peach_fatal("glass uniform block does not match its effect");
            } else {
                operation.effect =
                    sk_ref_sp(peach::lanePointer<SkRuntimeEffect>(input_[0]));
                if (!operation.effect ||
                    operation.effect->uniformSize() != static_cast<size_t>(input_[31]) * sizeof(float))
                    peach_fatal("glass uniform block does not match its effect");
            }
            if (input_[23] == 1) {
                operation.adaptiveInk = true;
            } else if (input_[23] != 0) {
                operation.ink =
                    sk_ref_sp(peach::lanePointer<SkRuntimeEffect>(input_[23]));
            }
        }
        pending_->ops.push_back(std::move(operation));
    }
    void end() {
        if (!pending_) return;
        if (pendingSlot_ < 0) {
            transient_ = std::move(pending_);
        } else {
            install(pendingSlot_, std::move(pending_));
        }
        pendingSlot_ = -1;
    }
    std::vector<double> packet(int slot) const;
    bool receive(const uint8_t* bytes, size_t length, int slot, double localTag = -1);
    void drop(int slot) {
        if (!has(slot)) return;
        auto& program = programs_[slot];
        if (program->hasRect) {
            const int last = rectangleSlots_.back();
            rectangleSlots_[program->rectangleIndex] = last;
            programs_[last]->rectangleIndex = program->rectangleIndex;
            rectangleSlots_.pop_back();
        }
        --activeProgramCount_;
        program.reset();
    }
    void clear() {
        programs_.clear();
        activeProgramCount_ = 0;
        rectangleSlots_.clear();
        transient_.reset();
        sharp_.clear();
        groupBackdrops_.clear();
        probes_.clear();
        covers_.clear();
        appearances_.clear();
        frameCompositeIds_.clear();
        tenants_.clear();
    }
    void dispose(double id) { tenants_.erase(id); }
    void disposeSurface(SkSurface* surface) {
        if (surface_ != surface) return;
        surface_ = nullptr;
        sharp_.clear();
        groupBackdrops_.clear();
        probes_.clear();
        covers_.clear();
        frameCompositeIds_.clear();
    }

    // authored node-local geometry and the current native sample share a tag.
    bool rectangle(int slot, double tag, double out[4]) const {
        const Program* program = slot >= 0 && slot < static_cast<int>(programs_.size())
                                     ? programs_[slot].get() : nullptr;
        if (!program || program->tag != tag || !program->hasRect) return false;
        std::copy_n(program->rect, 4, out);
        if (const auto* animated = peach_animated_glass::at(slot, tag)) {
            for (int i = 0; i < 4; i++) {
                const int parameter = peach_animated_glass::kRectX + i;
                if (animated->mask & (1 << parameter)) out[i] = animated->values[parameter];
            }
        }
        return true;
    }
    bool rectangleExtent(int slot, double tag, double out[4]) const {
        double rect[4];
        if (!rectangle(slot, tag, rect)) return false;
        out[0] = rect[0]; out[1] = rect[1];
        out[2] = rect[0] + rect[2]; out[3] = rect[1] + rect[3];
        const Program& program = *programs_[slot];
        const double pad = program.spacing / 4;
        for (size_t at = 0; at < program.members.size(); at += 4) {
            const double* member = program.members.data() + at;
            out[0] = std::min(out[0], member[0] - pad);
            out[1] = std::min(out[1], member[1] - pad);
            out[2] = std::max(out[2], member[0] + member[2] + pad);
            out[3] = std::max(out[3], member[1] + member[3] + pad);
        }
        return true;
    }
    bool has(int slot) const {
        return slot >= 0 && slot < static_cast<int>(programs_.size()) && programs_[slot] != nullptr;
    }
    bool hasRectangle(int slot) const {
        return !rectangleSlots_.empty() && has(slot) && programs_[slot]->hasRect;
    }
    double visualPadding(int slot, double tag, double w, double h) const {
        if (!has(slot)) return 0;
        const Program& program = *programs_[slot];
        const auto* animated = peach_animated_glass::at(slot, tag);
        double padding = program.capturePadding;
        for (const auto& op : program.ops) {
            const double* v = op.values.data();
            if (op.kind == UIKit) {
                const double intensity = animated && (animated->mask & (1 << peach_animated_glass::kInteractionIntensity))
                                             ? animated->values[peach_animated_glass::kInteractionIntensity] : v[2];
                padding = std::max(padding, materialExtent(static_cast<int>(v[0]), intensity,
                        v[121] > 0 ? v[121] : w, v[121] > 0 ? v[121] : h));
            } else if (op.kind == Refract) {
                padding = std::max({padding, v[1], v[11] + v[12]});
            } else if (op.kind == Shadow) {
                padding = std::max({padding, 3 * v[5] + v[7] + v[15],
                                    3 * v[5] + v[8] + std::abs(v[6]) + v[15]});
            }
        }
        return padding;
    }
    bool rectangleVisualExtent(int slot, double tag, double out[4]) const {
        if (!rectangleExtent(slot, tag, out)) return false;
        double rect[4];
        rectangle(slot, tag, rect);
        const double padding = visualPadding(slot, tag, rect[2], rect[3]);
        out[0] -= padding; out[1] -= padding;
        out[2] += padding; out[3] += padding;
        return true;
    }
    template <typename Visit> void rectangles(Visit&& visit) const {
        for (int slot : rectangleSlots_) visit(slot, programs_[slot]->tag);
    }

    bool draw(SkCanvas* canvas, int slot, const Key& targetKey, bool masked = false,
              std::unique_ptr<peach_uikit_glass::HighlightLayer>* highlight = nullptr) {
        lastMoved_ = false;
        lastMovedDev_ = SkRect::MakeEmpty();
        Key key = targetKey;
        if (!captureSpaces_.empty()) captureMatrix(canvas, key.matrix);
        if (masked) return false;
        Program* program = slot < 0                                    ? transient_.get()
                           : slot < static_cast<int>(programs_.size()) ? programs_[slot].get()
                                                                       : nullptr;
        if (!program || program->tag != key.tag)
            peach_fatal("glass visited before its authored parameters were published");
        const bool wasMoved =
            !key.portal && program->visited &&
            (program->opacity != key.opacity ||
             !std::equal(key.matrix, key.matrix + 9, program->matrix));
        const peach_damage::Rect previousBounds = program->lastBounds;
        const size_t sampleStart = glasses_.samples().size();
        program->visited = true;
        program->opacity = key.opacity;
        std::copy(key.matrix, key.matrix + 9, program->matrix);
        const int saves = canvas->getSaveCount();
        const bool projective = key.matrix[6] != 0 || key.matrix[7] != 0 || key.matrix[8] != 1;
        peach_damage::Rect drawnBounds;
        if (!projective) {
            double b[4];
            bounds(key.matrix, key.x, key.y, key.x + key.w, key.y + key.h, b);
            peach_damage::unite(drawnBounds,
                                peach_damage::box(b[0] / dpr_, b[1] / dpr_, b[2] / dpr_, b[3] / dpr_));
        }
        const peach_animated_glass::Slot* animated =
            slot >= 0 ? peach_animated_glass::at(slot, program->tag) : nullptr;
        double rect[4];
        const bool posed = animated &&
                           (animated->mask & ((1 << peach_animated_glass::kRectX) |
                                              (1 << peach_animated_glass::kRectY) |
                                              (1 << peach_animated_glass::kRectWidth) |
                                              (1 << peach_animated_glass::kRectHeight))) &&
                           rectangle(slot, program->tag, rect);
        Operation moved;
        bool materialLayer = false;
        bool openedMaterialLayer = false;
        int uikitCount = 0;
        bool cachedCompositeOnly = true;
        uint32_t compositeId = 0;
        SkIRect compositeRect = SkIRect::MakeEmpty();
        const bool movesParameters = animated &&
            (animated->mask & ~(1 << peach_animated_glass::kMaterialOpacity));
        for (size_t index = 0; index < program->ops.size(); index++) {
            const Operation& authored = program->ops[index];
            key.operation = index;
            const Operation& op = (movesParameters || posed) &&
                                      (authored.kind == Refract || authored.kind == UIKit || authored.kind == Shadow)
                                      ? (moved = animatedOperation(authored, animated, posed ? rect : nullptr, *program, key))
                                      : authored;
            const bool shape = posed && op.kind != Exclude && op.kind != Under;
            const double x = key.x + (shape ? rect[0] : op.x);
            const double y = key.y + (shape ? rect[1] : op.y);
            const double w = shape ? rect[2] : op.fixed ? op.w : key.w + op.w;
            const double h = shape ? rect[3] : op.fixed ? op.h : key.h + op.h;
            const double* v = op.values.data();
            switch (op.kind) {
                case Clip:
                    drawClip(canvas, x, y, w, h, v);
                    break;
                case Restore:
                    canvas->restore();
                    break;
                case Shadow: {
                    cachedCompositeOnly = false;
                    if (projective) break;
                    double values[10];
                    std::copy(v, v + 10, values);
                    for (int i = 0; i < 4; i++) values[i] = std::min(values[i], std::min(w, h) / 2);
                    if (v[10]) {
                        const double t = std::clamp((std::min(w, h) - 62) / 46, 0.0, 1.0);
                        values[4] *= t * t * (3 - 2 * t);
                    }
                    // a popover's shadow follows its arrow
                    if (values[4] > 0 && v[15] > 0)
                        peach_popover_shadow::draw(canvas, x, y, w, h, values, v + 11);
                    else if (values[4] > 0)
                        drawShadow(canvas, x, y, w, h, values, v[19], key.appMotion ? 1 : 0);
                    if (values[4] > 0) {
                        const double pad = std::max(
                            3 * v[5] + v[7] + v[15],
                            3 * v[5] + v[8] + std::abs(v[6]) + v[15]);
                        double b[4];
                        bounds(key.matrix, x - pad, y - pad, x + w + pad, y + h + pad, b);
                        peach_damage::unite(
                            drawnBounds,
                            peach_damage::box(b[0] / dpr_, b[1] / dpr_, b[2] / dpr_, b[3] / dpr_));
                    }
                    break;
                }
                case Refract:
                    cachedCompositeOnly = false;
                    refract(canvas, op, *program, key, x, y, w, h);
                    break;
                case Rim:
                    cachedCompositeOnly = false;
                    drawRim(canvas, x, y, w, h, v);
                    break;
                case Save:
                    canvas->save();
                    break;
                case MaterialEnd:
                    if (materialLayer) canvas->restore();
                    materialLayer = false;
                    break;
                case MaterialBegin:
                case Layer: {
                    if (op.kind == Layer) cachedCompositeOnly = false;
                    double opacity = v[0];
                    if (op.kind == MaterialBegin) {
                        if (animated && (animated->mask & (1 << peach_animated_glass::kMaterialOpacity)))
                            opacity = animated->values[peach_animated_glass::kMaterialOpacity];
                        materialLayer = opacity < 1;
                        if (!materialLayer) break;
                        openedMaterialLayer = true;
                    }
                    SkPaint paint;
                    paint.setAlphaf(static_cast<float>(opacity));
                    const SkRect rect =
                        SkRect::MakeLTRB(x - v[1], y - v[1], x + w + v[1], y + h + v[1]);
                    canvas->saveLayer(SkCanvas::SaveLayerRec(
                        v[2] ? &rect : nullptr, &paint, nullptr, SkTileMode::kClamp, nullptr,
                        v[3] ? SkCanvas::kInitWithPrevious_SaveLayerFlag |
                                   peach_uikit_glass::backdropF16Flag(canvas)
                             : 0));
                    break;
                }
                case Exclude:
                    canvas->clipRRect(SkRRect::MakeRectXY(SkRect::MakeXYWH(x, y, w, h),
                                                          std::min(v[0], std::min(w, h) / 2),
                                                          std::min(v[0], std::min(w, h) / 2)),
                                      SkClipOp::kDifference, true);
                    break;
                case UIKit: {
                    uikitCount++;
                    uint32_t nextId = 0;
                    SkIRect nextRect = SkIRect::MakeEmpty();
                    if (!drawUIKit(canvas, op, *program, key, x, y, w, h, openedMaterialLayer,
                                   nextId, nextRect, highlight))
                        cachedCompositeOnly = false;
                    compositeId = nextId;
                    compositeRect = nextRect;
                    break;
                }
                case Under:
                    inkUnder(op, *program, key, x, y);
                    break;
            }
        }
        canvas->restoreToCount(saves);
        const auto& frameSamples = glasses_.samples();
        for (size_t i = sampleStart; i < frameSamples.size(); ++i)
            peach_damage::unite(drawnBounds, frameSamples[i]);
        const peach_damage::Rect currentBounds =
            projective ? peach_damage::fullRect() : drawnBounds;
        if (wasMoved) {
            if (!previousBounds.has || !peach_damage::isFinite(previousBounds) ||
                !currentBounds.has || !peach_damage::isFinite(currentBounds)) {
                glasses_.moved(peach_damage::fullRect());
            } else {
                peach_damage::Rect combined = previousBounds;
                peach_damage::unite(combined, currentBounds);
                glasses_.moved(combined);
            }
        }
        program->lastBounds = currentBounds;
        // a later sampler must observe live glass, including native motion
        // quality that can settle without another scene lane write.
        const bool sameComposite = uikitCount == 1 && cachedCompositeOnly && !wasMoved &&
            compositeId != 0 && compositeId == program->lastCompositeId &&
            compositeRect == program->lastCompositeRect;
        if (slot >= 0) {
            const auto found = std::find_if(frameCompositeIds_.begin(), frameCompositeIds_.end(),
                                           [slot](const auto& entry) { return entry.first == slot; });
            if (found == frameCompositeIds_.end())
                frameCompositeIds_.emplace_back(slot, sameComposite && !program->readsCoverInk ? compositeId : 0);
            else
                found->second = 0;
        }
        program->lastCompositeId = uikitCount == 1 ? compositeId : 0;
        program->lastCompositeRect = uikitCount == 1 ? compositeRect : SkIRect::MakeEmpty();
        if (!sameComposite)
            peach_backdrop::invalidate(slot);
        return true;
    }

   private:
    static int parameterCount(int kind, int uniforms) {
        switch (kind) {
            case Refract: return kValues + uniforms;
            case UIKit: return 122;
            case Shadow: return 21;
            case Layer:
            case MaterialBegin: return 4;
            case Clip: return 5;
            case Rim: return 8;
            case Under: return 9;
            default: return 1;
        }
    }
    static constexpr int packetEffectUniformCount(int id) {
        switch (id) {
            case 1: return 257;
            case 2:
            case 3: return 249;
            default: return 0;
        }
    }
    static sk_sp<SkRuntimeEffect> packetEffect(int id) {
        sk_sp<SkRuntimeEffect> effect;
        switch (id) {
            case 1: effect = peach_soft_glass::effect(); break;
            case 2: effect = refractionLensEffect(); break;
            case 3: effect = refractionEndsEffect(); break;
            default: return nullptr;
        }
        if (!effect || effect->uniformSize() !=
                           static_cast<size_t>(packetEffectUniformCount(id)) * sizeof(float))
            peach_fatal("glass packet effect uniform count drifted");
        return effect;
    }
    struct Operation {
        int kind = 0;
        bool fixed = false;
        double x = 0, y = 0, w = 0, h = 0;
        std::vector<double> values;
        int effectId = 0;
        bool adaptiveInk = false;
        mutable sk_sp<SkRuntimeEffect> effect, ink;
        double baseFlattening = -1;
        bool regularGlass() const { return kind == UIKit && values[0] == 0; }
        const sk_sp<SkRuntimeEffect>& resolvedEffect() const {
            if (!effect && effectId > 0) effect = packetEffect(effectId);
            return effect;
        }
        const sk_sp<SkRuntimeEffect>& resolvedInk() const {
            if (!ink && adaptiveInk) ink = adaptiveForegroundEffect();
            return ink;
        }
    };
    struct Program {
        bool hasRect = false;
        uint32_t rectangleIndex = 0;
        double rect[4] = {};
        double spacing = 0, capturePadding = 0;
        std::vector<double> members;
        double id = 0, tag = 0, w = 0, h = 0, x = 0, y = 0;
        bool fixed = false;
        bool visited = false;
        bool adaptiveInk = false;
        bool readsCoverInk = false;
        double opacity = 1;
        double matrix[9] = {};
        peach_damage::Rect lastBounds;
        uint32_t lastCompositeId = 0;
        SkIRect lastCompositeRect = SkIRect::MakeEmpty();
        std::vector<Operation> ops;
    };
    void install(int slot, std::unique_ptr<Program> program) {
        if (slot >= static_cast<int>(programs_.size())) programs_.resize(slot + 1);
        program->adaptiveInk = false;
        program->readsCoverInk = std::any_of(program->ops.begin(), program->ops.end(),
                [](const Operation& op) { return op.kind == Under && op.values[8] != 0; });
        for (const Operation& op : program->ops) {
            if ((op.kind == UIKit && op.values.size() > peach_glass_input::kUIKitHasInk &&
                 op.values[peach_glass_input::kUIKitHasInk] == 1) ||
                (op.kind == Refract && (op.ink || op.adaptiveInk))) {
                program->adaptiveInk = true;
                break;
            }
        }
        drop(slot);
        if (program->hasRect) {
            program->rectangleIndex = static_cast<uint32_t>(rectangleSlots_.size());
            rectangleSlots_.push_back(slot);
        }
        ++activeProgramCount_;
        programs_[slot] = std::move(program);
    }
    // the operation with the parameters a presented animation moved, at the
    // values a publish of them would have encoded
    static Operation animatedOperation(const Operation& authored,
                                       const peach_animated_glass::Slot* animated,
                                       const double* rect, const Program& program, const Key& key) {
        using namespace peach_animated_glass;
        Operation op = authored;
        double* v = op.values.data();
        const auto moves = [&](Parameter parameter) { return animated && (animated->mask & (1 << parameter)) != 0; };
        const auto uniform = [&](const char* name) -> double& {
            const auto& fx = op.resolvedEffect();
            const auto* found = fx ? fx->findUniform(name) : nullptr;
            if (!found) peach_fatal("glass uniform missing from its native effect");
            return v[kValues + found->offset / sizeof(float)];
        };
        const double ratio = rect && program.rect[3] > 0 ? rect[3] / program.rect[3] : 1;
        const double radius = moves(kCornerRadius)
                                  ? animated->values[kCornerRadius] * (rect && key.h > 0 ? rect[3] / key.h : 1)
                                  : 0;
        if (op.kind == Shadow) {
            for (int i = 0; i < 4; i++) v[i] = moves(kCornerRadius) ? radius : v[i] * ratio;
            // a contour shadow names its opacity's parameter, one past it
            const int contour = static_cast<int>(v[20]) - 1;
            if (contour >= 0 && moves(static_cast<Parameter>(kContour + contour)))
                v[4] = animated->values[kContour + contour];
        } else if (op.kind == UIKit) {
            v[4] = moves(kCornerRadius) ? radius : v[4] * ratio;
            v[43] = moves(kCornerRadius) ? radius : v[43] * ratio;
            for (int i = 15; i < 19; i++) v[i] *= ratio;
            if (moves(kInteractionIntensity)) v[2] = animated->values[kInteractionIntensity];
            if (moves(kBodyOpacity)) v[48] = animated->values[kBodyOpacity];
            if (moves(kMaterialization)) v[3] = animated->values[kMaterialization];
            if (moves(kInteractionGlow)) v[49] = animated->values[kInteractionGlow];
        } else {
            for (int i = 4; i < 9; i++) v[i] = moves(kCornerRadius) ? radius : v[i] * ratio;
            if (moves(kInteractionIntensity)) uniform("iInteractionIntensity") = animated->values[kInteractionIntensity];
            if (moves(kBlurSigma)) v[2] = animated->values[kBlurSigma];
            if (moves(kBodyOpacity)) uniform("iBodyOpacity") = animated->values[kBodyOpacity];
            if (moves(kVibrancy)) uniform("iVibrancy") = animated->values[kVibrancy];
            if (moves(kForegroundLight)) v[24] = animated->values[kForegroundLight];
            if (moves(kForegroundDark)) v[27] = animated->values[kForegroundDark];
            if (moves(kThickness)) uniform("iThickness") = animated->values[kThickness];
            if (moves(kLightIntensity)) uniform("iLightIntensity") = animated->values[kLightIntensity];
            if (moves(kAmbientStrength)) uniform("iAmbientStrength") = animated->values[kAmbientStrength];
            if (moves(kEdgeAmbient)) uniform("iEdgeAmbient") = animated->values[kEdgeAmbient];
            if (moves(kChromaticAberration))
                uniform("iChromaticAberration") = animated->values[kChromaticAberration];
            if (moves(kRimFoldBand)) (&uniform("iRimFold"))[1] = animated->values[kRimFoldBand];
            if (moves(kRimFoldPower)) (&uniform("iRimFold"))[2] = animated->values[kRimFoldPower];
            if (moves(kRimAmbient)) (&uniform("iRimLighting"))[0] = animated->values[kRimAmbient];
            if (moves(kRimKey)) (&uniform("iRimLighting"))[1] = animated->values[kRimKey];
            if (moves(kRimKick)) (&uniform("iRimLighting"))[2] = animated->values[kRimKick];
        }
        // a container member keeps the merge its publish placed around its box,
        // as the javascript draw does; only a drive's fold shapes follow the rect
        const bool folds = rect && !program.members.empty();
        if (folds && op.kind == UIKit && v[53]) {
            double left = rect[0], top = rect[1];
            double right = left + rect[2], bottom = top + rect[3];
            for (size_t at = 0; at < program.members.size(); at += 4) {
                const double* member = program.members.data() + at;
                left = std::min(left, member[0]); top = std::min(top, member[1]);
                right = std::max(right, member[0] + member[2]);
                bottom = std::max(bottom, member[1] + member[3]);
                double* peer = v + 60 + at / 4 * 7;
                peer[0] = member[0] - rect[0]; peer[1] = member[1] - rect[1];
            }
            const double pad = program.spacing / 4;
            v[56] = left - pad - rect[0]; v[57] = top - pad - rect[1];
            v[58] = right - left + 2 * pad; v[59] = bottom - top + 2 * pad;
        }
        if (folds && op.kind == Refract && v[34]) {
            double left = rect[0], top = rect[1];
            double right = rect[0] + rect[2], bottom = rect[1] + rect[3];
            const auto& fx = op.resolvedEffect();
            const auto* mergeRects = fx ? fx->findUniform("iMergeRect") : nullptr;
            if (!mergeRects) peach_fatal("glass merge rectangle uniform missing");
            double* shapes = v + kValues + mergeRects->offset / sizeof(float);
            double folded = 0;
            for (size_t at = 0; at < program.members.size(); at += 4) {
                const double* member = program.members.data() + at;
                left = std::min(left, member[0]); top = std::min(top, member[1]);
                right = std::max(right, member[0] + member[2]);
                bottom = std::max(bottom, member[1] + member[3]);
                shapes[at] = member[0] - rect[0] + member[2] / 2;
                shapes[at + 1] = member[1] - rect[1] + member[3] / 2;
                folded = std::max({folded, rect[0] - member[0], rect[1] - member[1],
                                    member[0] + member[2] - rect[0] - rect[2],
                                    member[1] + member[3] - rect[1] - rect[3]});
            }
            const double pad = program.spacing / 4;
            v[35] = left - pad - rect[0]; v[36] = top - pad - rect[1];
            v[37] = right - left + 2 * pad; v[38] = bottom - top + 2 * pad;
            v[12] = folded;
            if (v[15] && !v[20]) std::copy_n(v + 35, 4, v + 16);
            const auto* centre = fx ? fx->findUniform("iMagnifyCentre") : nullptr;
            if (!centre) peach_fatal("glass merge centre uniform missing");
            double* point = v + kValues + centre->offset / sizeof(float);
            point[0] = (left + right) / 2 - rect[0];
            point[1] = (top + bottom) / 2 - rect[1];
        }
        return op;
    }
    static uintptr_t handle(const SkRefCnt* value) { return reinterpret_cast<uintptr_t>(value); }
    static void bounds(const double* m, double l, double t, double r, double b, double* out) {
        out[0] = out[1] = INFINITY;
        out[2] = out[3] = -INFINITY;
        for (int i = 0; i < 4; i++) {
            const double x = (i & 1) ? r : l, y = (i & 2) ? b : t;
            const double px = m[2] + x * m[0] + y * m[1];
            const double py = m[5] + x * m[3] + y * m[4];
            out[0] = jsMin(out[0], px);
            out[1] = jsMin(out[1], py);
            out[2] = jsMax(out[2], px);
            out[3] = jsMax(out[3], py);
        }
    }
    void sampled(const double* m, double x, double y, double w, double h) {
        double b[4];
        bounds(m, x, y, x + w, y + h, b);
        glasses_.sample(peach_damage::box(b[0] / dpr_, b[1] / dpr_, b[2] / dpr_, b[3] / dpr_));
    }
    // this frame's captures and their narrowed images: a few per glass draw,
    // so a scan beats hashing, and clearing keeps the storage
    struct SharpKey {
        int x, y, w, h;
        uintptr_t source;
        double scale;
        uint32_t generation;
        // a narrowed image's rounded blur sigma and tenths of a pixel; -1 for a capture
        int sigma = -1, narrow = -1;
        double merge = 0;
        uintptr_t layer = 0;
        bool operator==(const SharpKey&) const = default;
    };
    HeldBackdrop held_;
    GlassLayers layers_;
    // the first `count` layers over the surface
    sk_sp<SkImage> captureLayers(const SkIRect& crop, size_t count) {
        if (!count) return peach_surface_snapshot::snapshot(surface_, crop);
        const auto& [device, seeded] = layers_[count - 1];
        const SkIRect wanted = crop.makeOffset(-device->getOrigin());
        SkIRect part = SkIRect::MakeSize(device->imageInfo().dimensions());
        if (!part.intersect(wanted)) return captureLayers(crop, count - 1);
        const auto pixels = device->snapSpecial(part, true);
        if (!pixels) return nullptr;
        if (seeded && part == wanted) return pixels->asImage();
        const auto joined = surface_->makeSurface(surface_->imageInfo().makeWH(crop.width(), crop.height()));
        if (!joined) return nullptr;
        SkPaint copy;
        copy.setBlendMode(SkBlendMode::kSrc);
        joined->getCanvas()->drawImage(captureLayers(crop, count - 1), 0, 0, {}, &copy);
        if (!seeded) copy.setBlendMode(SkBlendMode::kSrcOver);
        joined->getCanvas()->drawImage(pixels->asImage(), static_cast<float>(part.left() - wanted.left()),
                                       static_cast<float>(part.top() - wanted.top()), {}, &copy);
        return peach_surface_snapshot::snapshot(joined.get());
    }
    sk_sp<SkImage> captureGlass(const SkIRect& crop) {
        if (held_.image && held_.crop.contains(crop))
            return held_.image->makeSubset(surface_->baseRecorder(),
                                           crop.makeOffset(-held_.crop.topLeft()), {});
        if (inLayer()) return captureLayers(crop, layers_.size());
#if defined(__EMSCRIPTEN__) && defined(SK_GRAPHITE)
        // snapSpecial copies the top device into budgeted scratch storage. a
        // saveLayer can replace that device while the backdrop still reads the root.
        if (peach_graphite_reuses_glass_captures(surface_->recorder())) {
            auto canvas = surface_->getCanvas();
            if (peach_backdrop::persistentDevice(canvas, SkCanvasPriv::TopDevice(canvas)))
                return peach_backdrop::snapshot(canvas, crop);
        }
#endif
        return peach_surface_snapshot::snapshot(surface_, crop);
    }
    sk_sp<SkImage> sharp(int x, int y, int w, int h, const Operation& op) {
        if (!surface_ || w <= 0 || h <= 0) return nullptr;
        const bool readsTenant = (op.kind == Refract || op.kind == UIKit) && op.values[21] != 0;
        const auto tenant = tenants_.find(surfaceId_);
        SkImage* source =
            readsTenant && tenant != tenants_.end() ? tenant->second.image.get() : nullptr;
        if (readsTenant && !source) return nullptr;
        const double scale = readsTenant ? tenant->second.scale : 1;
        // a capture stands only while nothing has drawn to the surface since:
        // the held tab lens's optics pass shares its body pass's rect, and the
        // selected-content copy is drawn between the two
        // joined members read the backdrop before the first member painted;
        // later members and their content are part of this surface, not its backdrop.
        const double merge = op.kind == Refract && op.values[34] ? op.values[14]
                             : op.kind == UIKit && op.values[53] ? op.values[55] : 0;
        const SharpKey key = {x, y, w, h, handle(source), scale,
                              merge ? 0 : surface_->generationID(), -1, -1, merge,
                              inLayer() ? handle(layers_.back().device.get()) : 0};
        const auto crop = SkIRect::MakeXYWH(x, y, w, h);
        if (auto found = framed(key)) return found;
        auto image = source ? blur_.captureTenant(surface_, x, y, w, h, source, scale)
                            : captureGlass(crop);
        if (image) sharp_.push_back({key, image});
        return image;
    }
    // the level whose base is this glass's backdrop: nothing has drawn on the
    // surface since the level's base step. joined members take their first
    // member's backdrop, as their shared capture does
    peach_uikit_glass::LevelBackdrops::Level* levelBackdrop(const Operation& op, double merge,
                                                            bool allowScrim = false) {
        if (op.values[21] != 0 || inLayer()) return nullptr;
        auto& levels = uikit_.levels();
        if (merge) {
            for (const auto& [id, based] : merges_) {
                if (id != merge) continue;
                auto* painting = based ? levels.painting(surface_) : nullptr;
                return painting && (allowScrim || painting->scrim.fA == 0.0f) ? painting : nullptr;
            }
        }
        auto* level = levels.current(surface_);
        if (level && !allowScrim && level->scrim.fA > 0.0f) level = nullptr;
        if (merge) merges_.push_back({merge, level != nullptr});
        return level;
    }
    sk_sp<SkImage> levelBlur(peach_uikit_glass::LevelBackdrops::Level& level, double sigma,
                             double wide, double scale, double ambientScale, bool dark) {
        const std::array<double, 5> key = {sigma, wide, scale, ambientScale, dark ? 1. : 0.};
        for (const auto& [at, image] : level.blurs)
            if (at == key) return image;
        auto image = blur_.draw(surface_, level.base.get(), level.base->bounds(), sigma, wide, scale, ambientScale, dark);
        if (!image) return nullptr;
        if (level.blurs.size() >= 4) level.blurs.erase(level.blurs.begin());
        level.blurs.push_back({key, image});
        return image;
    }
    sk_sp<SkImage> framed(const SharpKey& key) const {
        for (const auto& [at, image] : sharp_)
            if (at == key) return image;
        return nullptr;
    }
    static void set(Material& material, const char* name, std::initializer_list<double> values) {
        const auto* uniform = material.effect->findUniform(name);
        if (!uniform) peach_fatal("glass uniform missing from its native effect");
        int at = uniform->offset / sizeof(float);
        for (double value : values) material.uniforms[at++] = static_cast<float>(value);
    }
    void flat(SkCanvas* canvas, const Operation& op, double x, double y, double w, double h) {
        const double* u = op.values.data() + kValues;
        const double radius = std::min(
            std::max({op.values[5], op.values[6], op.values[7], op.values[8]}), std::min(w, h) / 2);
        flat(canvas, x, y, w, h, radius, u + 7, u[15]);
    }
    void flat(SkCanvas* canvas, double x, double y, double w, double h, double radius,
              const double* tint, double opacity) {
        SkPaint paint;
        paint.setColor4f({static_cast<float>(tint[0]), static_cast<float>(tint[1]),
                          static_cast<float>(tint[2]), static_cast<float>(tint[3] * opacity)});
        if (opacity > 0.001)
            canvas->drawRRect(SkRRect::MakeRectXY(SkRect::MakeXYWH(x, y, w, h), radius, radius),
                              paint);
        SkPaint edge;
        edge.setColor4f({1, 1, 1, 0.35f});
        edge.setStyle(SkPaint::kStroke_Style);
        edge.setStrokeWidth(0.5f);
        edge.setAntiAlias(true);
        edge.setMaskFilter(SkMaskFilter::MakeBlur(kNormal_SkBlurStyle, 1, true));
        canvas->drawRRect(
            SkRRect::MakeRectXY(SkRect::MakeXYWH(x + 0.25, y + 0.25, w - 0.5, h - 0.5),
                                radius - 0.25, radius - 0.25),
            edge);
    }
    void refract(SkCanvas*, const Operation&, const Program&, const Key&, double, double, double,
                 double);
    bool drawUIKit(SkCanvas*, const Operation&, const Program&, const Key&, double, double, double,
                   double, bool openedMaterialLayer, uint32_t& outCompositeId,
                   SkIRect& outCompositeRect, std::unique_ptr<peach_uikit_glass::HighlightLayer>*);
    void inkUnder(const Operation& op, const Program& program, const Key& key, double x, double y) {
        const double* v = op.values.data();
        if (!v[8]) return;
        const double px = key.matrix[0] * (x + v[0]) + key.matrix[1] * (y + v[1]) + key.matrix[2];
        const double py = key.matrix[3] * (x + v[0]) + key.matrix[4] * (y + v[1]) + key.matrix[5];
        for (auto it = covers_.rbegin(); it != covers_.rend(); ++it) {
            const Ink& ink = *it;
            if (px >= ink.crop.left() && py >= ink.crop.top() &&
                px < ink.crop.right() && py < ink.crop.bottom()) {
                Ink inherited = ink;
                inherited.uniforms[0] =
                    key.matrix[0] * x + key.matrix[1] * y + key.matrix[2] - ink.crop.left();
                inherited.uniforms[1] =
                    key.matrix[3] * x + key.matrix[4] * y + key.matrix[5] - ink.crop.top();
                inherited.uniforms[4] = key.matrix[0];
                inherited.uniforms[5] = key.matrix[3];
                inherited.uniforms[6] = key.matrix[1];
                inherited.uniforms[7] = key.matrix[4];
                if (v[8])
                    for (int i = 0; i < 6; i++) inherited.uniforms[8 + i] = v[2 + i];
                glasses_.setInk(program.id, inherited);
                return;
            }
        }
    }

    void swapFrame(GlassPrograms& other) {
        using std::swap;
        swap(surface_, other.surface_);
        swap(surfaceId_, other.surfaceId_);
        swap(dpr_, other.dpr_);
        swap(now_, other.now_);
        swap(moving_, other.moving_);
        swap(lastMoved_, other.lastMoved_);
        swap(lastMovedDev_, other.lastMovedDev_);
        swap(sharp_, other.sharp_);
        swap(merges_, other.merges_);
        swap(groupBackdrops_, other.groupBackdrops_);
        swap(probes_, other.probes_);
        swap(appearances_, other.appearances_);
        swap(covers_, other.covers_);
        swap(captureSpaces_, other.captureSpaces_);
        swap(ephemeral_, other.ephemeral_);
        swap(ephemeralKey_, other.ephemeralKey_);
        swap(ephemeralGeneration_, other.ephemeralGeneration_);
        swap(ephemeralScale_, other.ephemeralScale_);
        swap(matrixBackdrop_, other.matrixBackdrop_);
        swap(frameGlassRects_, other.frameGlassRects_);
        swap(frameCompositeIds_, other.frameCompositeIds_);
    }

    GlassTable& glasses_;
    GlassBackdropCache& cache_;
    GlassBlurSurfaces& blur_;
    peach_uikit_glass::GlassMaterial& uikit_;
    std::vector<std::unique_ptr<Program>> programs_;
    uint32_t activeProgramCount_ = 0;
    std::vector<int> rectangleSlots_;
    std::unique_ptr<Program> pending_, transient_;
    int pendingSlot_ = -1;
    SkSurface* surface_ = nullptr;
    double surfaceId_ = 0, dpr_ = 1, now_ = 0;
    bool moving_ = false;
    bool lastMoved_ = false;
    SkRect lastMovedDev_ = SkRect::MakeEmpty();
    std::vector<std::pair<SharpKey, sk_sp<SkImage>>> sharp_;
    std::vector<std::pair<double, bool>> merges_;
    struct GroupBackdrop {
        double merge = 0;
        SkIRect crop = SkIRect::MakeEmpty();
        sk_sp<SkImage> backdrop;
        std::shared_ptr<const GlassBackdropCache::UIKitPyramid> pyramid;
    };
    std::vector<GroupBackdrop> groupBackdrops_;
    std::unordered_map<double, int> inkReaders_;
    struct MaterialProbe {
        sk_sp<SkImage> image;
        SkISize size = SkISize::Make(1, 1);
    };
    std::unordered_map<double, MaterialProbe> probes_;
    std::unordered_map<double, double> appearances_;
    std::vector<Ink> covers_;
    std::vector<double> inputStorage_;
    std::string scratchCacheKey_, scratchSnapshot_, scratchStreakKey_, scratchCompositeKey_;
    struct Streak {
        int misses = 0, skip = 0;
        std::string lastSnapshot;
    };
    std::unordered_map<std::string, Streak> streaks_;
    struct CaptureSpace {
        std::array<double, 9> mapping;
        SkCanvas* canvas;
        bool preservesOutput;
    };
    std::vector<CaptureSpace> captureSpaces_;
    struct Tenant {
        sk_sp<SkImage> image;
        double scale;
    };
    std::unordered_map<double, Tenant> tenants_;
    sk_sp<SkImage> ephemeral_;
    std::string ephemeralKey_;
    uint32_t ephemeralGeneration_ = 0;
    double ephemeralScale_ = 1;
    struct MatrixBackdrop {
        SkIRect bounds = SkIRect::MakeEmpty();
        sk_sp<SkImage> image;
        uint32_t generation = 0;
        std::vector<SkIRect> drawn;
    };
    struct FrameGlass {
        SkIRect box = SkIRect::MakeEmpty();
        sk_sp<SkImage> image;
        SkIRect imageBounds = SkIRect::MakeEmpty();
        uint32_t generation = 0;
    };
    MatrixBackdrop matrixBackdrop_;
    std::vector<FrameGlass> frameGlassRects_;
    std::vector<std::pair<int, uint32_t>> frameCompositeIds_;
    bool pendingMaterial_ = false;
    int pendingLayers_ = 0;
    std::vector<bool> pendingSaves_;
    double input_[kCapacity] = {};
};

class GlassPrograms::LocalCapture {
public:
    LocalCapture(GlassPrograms& owner, SkSurface* surface, double dpr, double now)
        : owner_(owner), saved_(owner.glasses_, owner.cache_, owner.blur_, owner.uikit_),
          glasses_(std::move(owner.glasses_)) {
        owner_.swapFrame(saved_);
        owner_.surface_ = surface;
        owner_.surfaceId_ = -peach::pointerLane(surface);
        owner_.dpr_ = dpr;
        owner_.now_ = now;
        owner_.glasses_ = GlassTable{};
        owner_.glasses_.frame(owner_.surfaceId_, surface->width(), surface->height(), glasses_.epoch());
    }
    ~LocalCapture() {
        owner_.cache_.dispose(owner_.surfaceId_);
        owner_.uikit_.dispose(reinterpret_cast<uintptr_t>(owner_.surface_));
        owner_.swapFrame(saved_);
        owner_.glasses_ = std::move(glasses_);
    }
    LocalCapture(const LocalCapture&) = delete;
    LocalCapture& operator=(const LocalCapture&) = delete;
private:
    GlassPrograms& owner_;
    GlassPrograms saved_;
    GlassTable glasses_;
};

inline void GlassPrograms::refract(SkCanvas* canvas, const Operation& op, const Program& program,
                                   const Key& key, double x, double y, double w, double h) {
    const auto& fx = op.resolvedEffect();
    if (!(w > 0 && h > 0) || !surface_ || !fx) return;
    if (fx->uniformSize() != static_cast<size_t>(op.values[31]) * sizeof(float))
        peach_fatal("glass uniform block does not match its effect");
    const double* v = op.values.data();
    const auto* animated = peach_animated_glass::at(key.slot, program.tag);
    const bool materialLayered = v[32] && animated &&
        (animated->mask & (1 << peach_animated_glass::kMaterialOpacity))
        ? animated->values[peach_animated_glass::kMaterialOpacity] < 1 : v[33] != 0;
    double m[9];
    captureMatrix(canvas, m, x, y);
    if (m[6] != 0 || m[7] != 0 || m[8] != 1) {
        flat(canvas, op, x, y, w, h);
        return;
    }
    const double sx = std::hypot(m[0], m[3]) ? std::hypot(m[0], m[3]) : key.dpr;
    const double sy = std::hypot(m[1], m[4]) ? std::hypot(m[1], m[4]) : key.dpr;
    const double px = std::max(0.001, std::min(sx, sy));
    const int sw = surface_->width(), sh = surface_->height();
    const bool merged = v[34] != 0;
    // an anchored popover's arrow reaches past the box by its depth
    const auto* arrowProfile = fx->findUniform("iArrowProfile");
    const double arrow = arrowProfile ? v[kValues + arrowProfile->offset / sizeof(float)] : 0;
    const double ring = (v[10] ? 3 / px : 0) + v[11] + v[12] + arrow;
    // shared ink and appearance probes can still feed a visible sibling.
    if (!op.ink && !op.adaptiveInk && !v[15] && !v[13] && effectOutsideClip(canvas, x, y, w, h, std::max(4.0, ring)))
        return;
    double visible[4], sample[4], output[4];
    bounds(m, merged ? v[35] : -arrow, merged ? v[36] : -arrow, merged ? v[35] + v[37] : w + arrow,
           merged ? v[36] + v[38] : h + arrow, visible);
    if (merged)
        for (double& edge : visible) edge = std::floor(edge * 1000 + 0.5) / 1000;
    if (visible[2] < 0 || visible[0] > sw || visible[3] < 0 || visible[1] > sh) {
        flat(canvas, op, x, y, w, h);
        return;
    }
    Material material;
    material.effect = fx;
    const int count = std::clamp(static_cast<int>(v[31]), 0, kUniformCapacity);
    material.uniforms.resize(count);
    for (int i = 0; i < count; i++) material.uniforms[i] = static_cast<float>(v[kValues + i]);
    const double magnification = v[39];
    const double reach = 0.5 * std::max(0.0, 1 / std::max(magnification, 0.01) - 1);
    bounds(m, -w * reach, -h * reach, w * (1 + reach), h * (1 + reach), sample);
    material.ring = ring;
    bounds(m, -material.ring, -material.ring, w + material.ring, h + material.ring, output);
    const int padding = std::max(0.0, std::floor(v[1] * std::max(sx, sy) + 0.5));
    const int cx = std::max(0.0, std::floor(visible[0] - padding));
    const int cy = std::max(0.0, std::floor(visible[1] - padding));
    const int cw = std::min(static_cast<double>(sw), std::ceil(visible[2] + padding)) - cx;
    const int ch = std::min(static_cast<double>(sh), std::ceil(visible[3] + padding)) - cy;
    if (cw <= 0 || ch <= 0) {
        flat(canvas, op, x, y, w, h);
        return;
    }
    const double pad = v[1];
    sampled(key.matrix, x + (merged ? v[35] : 0) - pad, y + (merged ? v[36] : 0) - pad,
            (merged ? v[37] : w) + 2 * pad, (merged ? v[38] : h) + 2 * pad);

    // nothing has drawn over the level's base: it is the crop's content.
    // an ink keeps the crop it inherits to the glass under it
    auto* level = (op.ink || op.adaptiveInk) ? nullptr : levelBackdrop(op, merged ? v[14] : 0);
    if (key.census) {
        key.census[kRefractDraws]++;
        key.census[kRefractLevels] += level != nullptr;
        key.census[kRefractCropPixels] += static_cast<double>(cw) * ch;
    }

    MaterialProbe probe;
    if (v[15]) {
        appearances_[v[15]] = v[30];
        auto found = probes_.find(v[15]);
        if (found != probes_.end())
            probe = found->second;
        else {
            double pb[4];
            if (v[20]) {
                pb[0] = v[16] * sx;
                pb[1] = v[17] * sy;
                pb[2] = (v[16] + v[18]) * sx;
                pb[3] = (v[17] + v[19]) * sy;
                const double root[9] = {key.dpr, 0, 0, 0, key.dpr, 0, 0, 0, 1};
                sampled(root, v[16], v[17], v[18], v[19]);
            } else {
                bounds(m, v[16], v[17], v[16] + v[18], v[17] + v[19], pb);
                sampled(key.matrix, x + v[16], y + v[17], v[18], v[19]);
            }
            const int l = std::max(0.0, std::floor(pb[0])), t = std::max(0.0, std::floor(pb[1]));
            const int r = std::min(static_cast<double>(sw), std::ceil(pb[2]));
            const int b = std::min(static_cast<double>(sh), std::ceil(pb[3]));
            if (r > l && b > t) {
                if (auto image = captureGlass(SkIRect::MakeLTRB(l, t, r, b))) {
                    probe = {image, SkISize::Make(r - l, b - t)};
                    probes_[v[15]] = probe;
                    const double merge = op.values[34] ? op.values[14] : 0;
                    sharp_.push_back({{l, t, r - l, b - t, 0, 1,
                                       merge ? 0 : surface_->generationID(), -1, -1, merge},
                                      std::move(image)});
                }
            }
        }
    }

    const double sigma = v[2] * px, wide = v[50] * px;
    const bool darkPanel = wide > 0 && !v[30];
    // surrounding color spreads in proportion to the shorter side of an alert.
    const double ambientScale = wide ? std::min(1.0, v[50] / (0.36 * std::min(w, h))) : 0;
    const int sigmaRound = static_cast<int>(std::floor(sigma + 0.5));
    std::string snapshot;
    snapshot.reserve(32);
    appendInt(snapshot, cx); snapshot.push_back(',');
    appendInt(snapshot, cy); snapshot.push_back(',');
    appendInt(snapshot, cw); snapshot.push_back(',');
    appendInt(snapshot, ch); snapshot.push_back(',');
    appendInt(snapshot, sigmaRound);
    if (wide) {
        snapshot.push_back(',');
        appendInt(snapshot, static_cast<int>(wide / ambientScale + 0.5));
        snapshot.push_back(',');
        appendInt(snapshot, static_cast<int>(wide + 0.5));
    }
    std::string motionKey;
    motionKey.reserve(24);
    motionKey.append("number:");
    appendInt(motionKey, static_cast<int64_t>(v[14]));
    if (darkPanel) motionKey += ":dark";
    std::string cacheKey = motionKey;
    if (!peach_capture::clips.empty()) {
        cacheKey += ":capture:";
        cacheKey.append(reinterpret_cast<const char*>(peach_capture::clips.data()),
                        peach_capture::clips.size() * sizeof(double));
    }
    // a nested visit borrows an empty vector while this one owns the allocation.
    struct InputStorage {
        std::vector<double>& spare;
        std::vector<double> values;
        explicit InputStorage(std::vector<double>& storage) : spare(storage) {
            values.swap(spare);
            values.clear();
        }
        ~InputStorage() { values.swap(spare); }
    } storage(inputStorage_);
    auto& inputs = storage.values;
    // the whole crop must hold this frame's replay, never the glass's own
    // earlier output: a rectangular clip around it, or the walk's damage
    const SkIRect captureClip = canvas->getDeviceClipBounds();
    const bool replayed = (canvas->isClipRect() &&
                           captureClip.contains(SkIRect::MakeXYWH(cx, cy, cw, ch))) ||
                          (key.damaged && canvas->getSurface() == surface_);
    const bool provable = v[42] && !key.layered && !materialLayered && !v[21] && replayed &&
                          captureSpaces_.empty();

    sk_sp<SkImage> blurred;
    bool frozen = false;
    if (v[42] && sigma >= 1) {
        blurred = cache_.motion(surfaceId_, motionKey, snapshot, sigmaRound, v[13] && !merged);
        moving_ |= cache_.motionStatus()[0] == 1;
        frozen = cache_.motionStatus()[1] == 1;
    }
    // a level's glasses share one blur of its base, sampled like a frozen one
    if (!blurred && level && sigma >= 1)
        blurred = levelBlur(*level, sigma, wide, std::min(0.25, 2 / sigma), ambientScale, darkPanel);
    const bool frozenImage = blurred != nullptr;
    const bool layered = key.layered || materialLayered;
    bool changed = true, persistent = false;
    // the crop is blurred where its sigma is at most 2 texels, which one
    // gaussian pass covers
    double scale = sigma < 1 ? 1 : std::min(0.25, 2 / sigma);
    // a proof that keeps failing means a moving backdrop, so it is skipped for
    // a doubling run of visits that render fresh, the result a failed proof gives
    // a 64-bit pointer lane is a tiny double that to_string rounds to zero
    std::string streakKey;
    auto streak = streaks_.end();
    if (provable && !blurred) {
        uint64_t surfaceBits;
        std::memcpy(&surfaceBits, &surfaceId_, sizeof surfaceBits);
        streakKey.reserve(22 + cacheKey.size());
        appendU64(streakKey, surfaceBits);
        streakKey.push_back(':');
        streakKey.append(cacheKey);
        streak = streaks_.find(streakKey);
    }
    const bool skipped = streak != streaks_.end() && streak->second.skip > 0;
    if (skipped) streak->second.skip--;
    const bool clean = provable && !blurred && !skipped && v[42] &&
                       cache_.clean(surfaceId_, cacheKey, snapshot, layered);
    const bool exact = provable && !blurred && !skipped &&
                       peach_backdrop::captureDependencies(
                               key.slot, {cx / dpr_, cy / dpr_, (cx + cw) / dpr_,
                                          (cy + ch) / dpr_, false, false}, inputs, !clean);
    const bool proven = exact && !clean;
    if (proven) {
        inputs.insert(inputs.end(), {key.tag, key.dpr, key.opacity, x, y, w, h, sigma});
        inputs.insert(inputs.end(), m, m + 9);
        // earlier operations, including press shadows, can ink this capture.
        if (const auto* animated = peach_animated_glass::at(key.slot, key.tag)) {
            inputs.push_back(animated->mask);
            inputs.insert(inputs.end(), animated->values,
                          animated->values + peach_animated_glass::kCount);
        } else inputs.push_back(0);
        for (size_t index = 0; index < key.operation; index++) {
            const auto& prior = program.ops[index];
            inputs.push_back(prior.kind);
            inputs.insert(inputs.end(), {prior.x, prior.y, prior.w, prior.h});
            inputs.push_back(prior.values.size());
            inputs.insert(inputs.end(), prior.values.begin(), prior.values.end());
        }
    }

    if (!blurred && v[42]) {
        blurred = cache_.get(surfaceId_, cacheKey, snapshot, layered, proven ? &inputs : nullptr);
        if (blurred) {
            scale = cache_.lastScale();
            changed = false;
            persistent = true;
            if (streak != streaks_.end()) streaks_.erase(streak);
        } else if (exact && cache_.refused()) {
            if (streaks_.size() > 256) streaks_.clear();
            Streak& run = streaks_[streakKey];
            run.misses = std::min(run.misses + 1, 4);
            run.skip = 1 << (run.misses - 1);
        }
    }
    if (!v[42] && ephemeral_ && ephemeralKey_ == snapshot &&
        ephemeralGeneration_ == surface_->generationID()) {
        blurred = ephemeral_;
        scale = ephemeralScale_;
        changed = false;
    }
    if (!blurred) {
        const int bx = frozen ? 0 : cx, by = frozen ? 0 : cy;
        const int bw = frozen ? sw : cw, bh = frozen ? sh : ch;
        auto source = sharp(bx, by, bw, bh, op);
        if (!source) {
            flat(canvas, op, x, y, w, h);
            return;
        }
        blurred = sigma < 1 ? source : blur_.draw(surface_, source.get(),
                                                  SkIRect::MakeXYWH(bx, by, bw, bh), sigma, wide, scale, ambientScale, darkPanel);
        if (!blurred) {
            flat(canvas, op, x, y, w, h);
            return;
        }
        if (frozen)
            cache_.storeMotion(surfaceId_, motionKey, blurred);
        else if (v[42])
            persistent = cache_.store(surfaceId_, cacheKey, snapshot, peach::pointerLane(blurred.get()), scale,
                                      cx, cy, cw, ch, key.portal, layered, proven ? &inputs : nullptr,
                                      static_cast<int64_t>(key.tag));
        else {
            ephemeral_ = blurred;
            ephemeralKey_ = snapshot;
            ephemeralGeneration_ = surface_->generationID();
            ephemeralScale_ = scale;
        }
    }
    // a retained source keeps its own crop
    const bool based = level && !(persistent && exact);
    auto source = persistent && exact ? cache_.source(surfaceId_, cacheKey) : nullptr;
    if (!source) source = based ? level->base : sharp(cx, cy, cw, ch, op);
    if (!source) {
        flat(canvas, op, x, y, w, h);
        return;
    }
    const auto crop = SkISize::Make(cw, ch);
    const auto sourceSize = based ? source->dimensions() : crop;
    auto narrow = source;
    const double narrowSigma =
        0.5 + (v[3] - 0.5) * std::pow(std::max(0.0, (std::min(w, h) - 62) / 46), 1.2);
    const double narrowPx = std::sqrt(std::max(0.0, narrowSigma * narrowSigma - 0.25)) * px;
    if (narrowPx >= 0.3) {
        auto retained = persistent && exact ? cache_.narrow(surfaceId_, cacheKey, narrowPx) : nullptr;
        const SharpKey nk = {cx, cy, cw, ch, handle(source.get()), 0, 0, sigmaRound,
                             static_cast<int>(std::floor(narrowPx * 10 + 0.5))};
        if (retained)
            narrow = retained;
        else if (auto found = framed(nk))
            narrow = found;
        else if (auto image = blur_.narrow(surface_, source.get(), sourceSize,
                     SkIRect::MakeXYWH(based ? cx : 0, based ? cy : 0, cw, ch), narrowPx)) {
            narrow = image;
            sharp_.push_back({nk, image});
        }
    }
    if (persistent && exact) cache_.sources(surfaceId_, cacheKey, source, narrow, narrowPx);
    const double corners[4] = {
        std::min(v[5], std::min(w, h) / 2), std::min(v[6], std::min(w, h) / 2),
        std::min(v[7], std::min(w, h) / 2), std::min(v[8], std::min(w, h) / 2)};
    set(material, "iSize", {w, h});
    set(material, "iRadius", {std::max({corners[0], corners[1], corners[2], corners[3]})});
    set(material, "iCornerRadii", {corners[0], corners[1], corners[2], corners[3]});
    if (v[9])
        set(material, "iRefractionInset",
            {v[9] == 1   ? std::min(32.0, std::min(w, h) * 0.6)
             : v[9] == 2 ? std::max(w, h)
                         : std::min(w, h) * 0.22});
    if (!merged) set(material, "iMagnifyCentre", {w / 2, h / 2});
    set(material, "iScreenPixelPos", {m[2] - cx, m[5] - cy});
    if (op.effectId == 3 || (!op.effectId && fx == refractionEndsEffect())) {
        // the held lens foreground uses a 100pt halo, clipped to the screen,
        // with each source dimension rounded to 64px (held lens optics spec).
        const double margin = 100 * px;
        const double foregroundWidth = std::min(static_cast<double>(sw), visible[2] + margin) -
            std::max(0.0, visible[0] - margin);
        const double foregroundHeight = std::min(static_cast<double>(sh), visible[3] + margin) -
            std::max(0.0, visible[1] - margin);
        const double sourceWidth = std::ceil(foregroundWidth / 64) * 64;
        const double sourceHeight = std::ceil(foregroundHeight / 64) * 64;
        // swapping the foreground lanes reverses both signs after a quarter-turn.
        const double direction = w < h && sw > sh ? -1 : 1;
        set(material, "iForegroundSize",
            {direction * sourceWidth / sourceHeight, direction * sourceHeight / sourceWidth});
    } else {
        set(material, "iImgSize", {static_cast<double>(cw), static_cast<double>(ch)});
    }
    set(material, "iLocalToPixelX", {m[0], m[3]});
    set(material, "iLocalToPixelY", {m[1], m[4]});
    set(material, "iPixelsPerPoint", {px});
    set(material, "iVisibleMin",
        {jsMin(visible[0], sample[0]) - cx, jsMin(visible[1], sample[1]) - cy});
    set(material, "iVisibleMax",
        {jsMax(visible[2], sample[2]) - cx, jsMax(visible[3], sample[3]) - cy});
    set(material, "iCapturePadding", {static_cast<double>(padding)});
    set(material, "iHasSharedMaterialProbe", {probe.image ? 1.0 : 0.0});
    set(material, "iSharedMaterialProbeSize",
        {static_cast<double>(probe.size.width()), static_cast<double>(probe.size.height())});
    material.children[0] = blurred;
    material.children[1] = source;
    material.children[2] = probe.image ? probe.image : source;
    if (based) {
        for (int i : {1, 2}) {
            if (material.children[i] != source) continue;
            material.origins[i][0] = cx;
            material.origins[i][1] = cy;
        }
    }
    material.children[3] = narrow;
    material.sizes[0] = scale == 1 ? crop : blurred->dimensions();
    material.sizes[1] = sourceSize;
    material.sizes[2] = probe.image ? probe.size : sourceSize;
    material.sizes[3] = narrow == source ? sourceSize : narrow->dimensions();
    if (scale < 1) {
        material.sampled = true;
        const double ox = frozen || frozenImage ? 0 : cx, oy = frozen || frozenImage ? 0 : cy;
        const float matrix[9] = {static_cast<float>(1 / scale),
                                 0,
                                 static_cast<float>(ox - cx),
                                 0,
                                 static_cast<float>(1 / scale),
                                 static_cast<float>(oy - cy),
                                 0,
                                 0,
                                 1};
        std::copy(matrix, matrix + 9, material.sampleMatrix);
    }
    if (const auto& inkFx = op.resolvedInk()) {
        Ink ink;
        ink.backdrop = source;
        ink.effect = inkFx;
        ink.crop = SkIRect::MakeSize(sourceSize).makeOffset(cx, cy);
        const double values[15] = {m[2] - cx, m[5] - cy, 0,     0,     m[0],  m[3],  m[1], m[4],
                                   v[24],     v[25],     v[26], v[27], v[28], v[29], v[30]};
        for (int i = 0; i < 15; i++) ink.uniforms[i] = static_cast<float>(values[i]);
        if (v[41]) glasses_.setInk(v[14], ink);
        covers_.push_back(ink);
    }
    const int ox = std::max(0.0, std::floor(output[0])), oy = std::max(0.0, std::floor(output[1]));
    const int right = std::min(static_cast<double>(sw), std::ceil(output[2]));
    const int bottom = std::min(static_cast<double>(sh), std::ceil(output[3]));
    const int ow = right - ox, oh = bottom - oy;
    // root-surface composites cannot replace pixels drawn into a sibling.
    // the source proof covers blur inputs, not the destination outside the
    // crop or a shared appearance probe. shade those live on every visit.
    // inside an open layer the surface does not hold this glass yet.
    const bool compositeable = persistent && !exact && !skipped && !merged && !layered &&
                               captureSpaces_.empty() && peach_capture::clips.empty() &&
                               canvas->getSurface() == surface_ &&
                               peach_backdrop::persistentDevice(canvas, SkCanvasPriv::TopDevice(canvas));
    const std::string compositeKey =
        std::to_string(handle(fx.get())) + ":" +
        std::string(reinterpret_cast<const char*>(material.uniforms.data()), count * sizeof(float));
    if (compositeable)
        material.composite = cache_.composite(surfaceId_, cacheKey, compositeKey, ow, oh);
    material.output[0] = ox;
    material.output[1] = oy;
    material.output[2] = ow;
    material.output[3] = oh;
    SkRect outputClip;
    peach_capture::MaterialClip materialOutputClip(
            canvas, captureOutputClip(key.slot, outputClip) ? &outputClip : nullptr);
#if !defined(SK_GRAPHITE)
    peach_uikit_glass::RasterResults::Pending pending;
    auto match = peach_uikit_glass::RasterResults::Match::fresh;
    if (!moving_ && !frozen && !frozenImage && !merged &&
        !material.composite) {
        const auto& shader = material.effect->source();
        const double state[] = {
            peach::pointerLane(material.effect.get()),
            x,
            y,
            w,
            h,
            material.ring,
            material.sampled ? 1.0 : 0.0};
        match = uikit_.rasterResults().begin(
            canvas, surface_,
            SkRect::MakeXYWH(x - material.ring, y - material.ring, w + 2 * material.ring,
                             h + 2 * material.ring),
            {{state, sizeof(state)},
             {material.sampleMatrix, sizeof(material.sampleMatrix)},
             {material.uniforms.data(), material.uniforms.size() * sizeof(float)},
             {shader.data(), shader.size()}},
            {material.children[0].get(), material.children[1].get(), material.children[2].get(),
             material.children[3].get()},
            program.id, pending);
    }
    const bool reused = match == peach_uikit_glass::RasterResults::Match::hit;
#else
    constexpr bool reused = false;
#endif
    if (!reused && !material.draw(canvas, material.uniforms.data(), x, y, w, h)) {
        flat(canvas, op, x, y, w, h);
        return;
    }
#if !defined(SK_GRAPHITE)
    if (match == peach_uikit_glass::RasterResults::Match::miss)
        uikit_.rasterResults().store(canvas, std::move(pending));
#endif
    sk_sp<SkImage> recordedComp = material.composite;
    SkIRect recordedCompBounds = recordedComp ? SkIRect::MakeXYWH(ox, oy, ow, oh) : SkIRect::MakeEmpty();
    const SkIRect clip = canvas->getDeviceClipBounds();
    if (compositeable && !material.composite && !changed && ow > 0 && oh > 0 && clip.left() <= ox &&
        clip.top() <= oy && clip.right() >= right && clip.bottom() >= bottom) {
        auto image = peach_surface_snapshot::snapshot(surface_, SkIRect::MakeXYWH(ox, oy, ow, oh));
        if (image) {
            cache_.setComposite(surfaceId_, cacheKey, compositeKey, peach::pointerLane(image.get()));
            recordedComp = std::move(image);
            recordedCompBounds = SkIRect::MakeXYWH(ox, oy, ow, oh);
        }
    }
    if (captureSpaces_.empty() && canvas->getSurface() == surface_ &&
        peach_backdrop::persistentDevice(canvas, SkCanvasPriv::TopDevice(canvas))) {
        SkRect box = canvas->getTotalMatrix().mapRect(SkRect::MakeXYWH(
                static_cast<float>(x), static_cast<float>(y),
                static_cast<float>(w), static_cast<float>(h)));
        SkIRect dev = box.roundOut();
        if (dev.intersect(SkIRect::MakeWH(surface_->width(), surface_->height())))
            frameGlassRects_.push_back(
                {dev, std::move(recordedComp), recordedCompBounds, surface_->generationID()});
    }
}

inline bool GlassPrograms::drawUIKit(SkCanvas* canvas, const Operation& op, const Program& program,
                                     const Key& key, double x, double y, double w, double h,
                                     bool openedMaterialLayer, uint32_t& outCompositeId,
                                     SkIRect& outCompositeRect,
                                     std::unique_ptr<peach_uikit_glass::HighlightLayer>* highlight) {
    if (!surface_) return false;
    const double* v = op.values.data();
    double matrix[9];
    captureMatrix(canvas, matrix);
    using peach_glass_input::UIKitBackdrop;
    const bool adaptive = v[peach_glass_input::kUIKitHasInk] == 1;
    const bool grouped = v[53] != 0;
    const double merge = grouped ? v[55] : 0;
    sk_sp<SkImage> backdrop;
    peach_uikit_glass::LevelBackdrops::Level* level = nullptr;
    struct ScratchString {
        std::string& spare;
        std::string value;
        explicit ScratchString(std::string& storage) : spare(storage) {
            value.swap(spare);
            value.clear();
        }
        ~ScratchString() { value.swap(spare); }
    };
    ScratchString cacheKeyStorage(scratchCacheKey_);
    auto& cacheKey = cacheKeyStorage.value;
    std::shared_ptr<const GlassBackdropCache::UIKitPyramid> retainedPyramid;
    bool reusedBackdrop = false;
    bool groupHit = false;
    bool aliasedCapture = false;
    bool compositeProven = false;
    SkIRect groupCrop = SkIRect::MakeEmpty();
    SkIRect compositeRect = SkIRect::MakeEmpty();
    SkRect paintedDevBounds = SkRect::MakeEmpty();
    double* input = uikit_.input();
    const size_t sampleIndex = glasses_.samples().size();
    const auto packed = peach_glass_input::packUIKit(
            v, x, y, w, h, matrix, dpr_, surface_->width(), surface_->height(),
            [&](peach_glass_input::UIKitFrame& frame, bool levels) {
                // a glass the damage clip excludes captures nothing
                SkRect outputClip;
                const bool hasOutputClip = captureOutputClip(key.slot, outputClip);
                const bool outputVisible = !hasOutputClip || !outputClip.isEmpty();
                const SkRect painted = SkRect::MakeLTRB(frame.painted[0], frame.painted[1],
                                                        frame.painted[2], frame.painted[3]);
                if (outputVisible && !canvas->quickReject(painted)) {
                    paintedDevBounds = canvas->getTotalMatrix().mapRect(painted);
                    level = levels ? levelBackdrop(op, merge, true) : nullptr;
                    if (key.census) {
                        key.census[kUIKitDraws]++;
                        key.census[kUIKitLevels] += level != nullptr;
                        key.census[kUIKitCropPixels] +=
                                static_cast<double>(frame.right - frame.left) * (frame.bottom - frame.top);
                    }
                    if (level) {
                        backdrop = level->base;
                    } else {
                        int width = frame.right - frame.left;
                        int height = frame.bottom - frame.top;
                        SkIRect crop = SkIRect::MakeXYWH(frame.left, frame.top, width, height);
                        groupCrop = crop;
                        const bool readsTenant = v[21] != 0;
                        if (grouped && merge != 0 && !readsTenant) {
                            for (const GroupBackdrop& entry : groupBackdrops_) {
                                if (entry.merge == merge && entry.crop == crop) {
                                    backdrop = entry.backdrop;
                                    retainedPyramid = entry.pyramid;
                                    reusedBackdrop = true;
                                    groupHit = true;
                                    break;
                                }
                            }
                        }
                        if (!backdrop) {
                            const SkIRect surfaceBounds = SkIRect::MakeWH(surface_->width(), surface_->height());
                            SkIRect paintedDev = paintedDevBounds.roundOut();
                            if (!paintedDev.intersect(surfaceBounds)) paintedDev = SkIRect::MakeEmpty();
                            SkIRect proofDev = crop;
                            bool coversPainted = false;
                            if (!grouped && !hasOutputClip && !paintedDev.isEmpty() && peach_capture::clips.empty()) {
                                SkIRect joined = crop;
                                joined.join(paintedDev);
                                if (key.damaged ||
                                    (canvas->isClipRect() && canvas->getDeviceClipBounds().contains(joined))) {
                                    proofDev = joined;
                                    coversPainted = true;
                                }
                            }
                            struct UIKitInputStorage {
                                std::vector<double>& spare;
                                std::vector<double> values;
                                explicit UIKitInputStorage(std::vector<double>& storage) : spare(storage) {
                                    values.swap(spare);
                                    values.clear();
                                }
                                ~UIKitInputStorage() { values.swap(spare); }
                            } uikitStorage(inputStorage_);
                            auto& inputs = uikitStorage.values;
                            std::vector<double> alternateInputs;
                            sk_sp<SkImage> aliased;
                            std::shared_ptr<const GlassBackdropCache::UIKitPyramid> aliasPyramid;
                            const bool replayed = canvas->getSurface() == surface_ &&
                                (key.damaged || (canvas->isClipRect() &&
                                                canvas->getDeviceClipBounds().contains(crop)));
                            const bool eligible = replayed && !key.layered &&
                                !openedMaterialLayer && !readsTenant && captureSpaces_.empty() &&
                                peach_backdrop::persistentDevice(canvas, SkCanvasPriv::TopDevice(canvas)) &&
                                std::all_of(program.ops.begin(), program.ops.begin() + key.operation,
                                            [](const Operation& prior) {
                                                return prior.kind == Save || prior.kind == Restore ||
                                                       prior.kind == Clip || prior.kind == Exclude ||
                                                       prior.kind == MaterialBegin ||
                                                       prior.kind == MaterialEnd ||
                                                       prior.kind == Under;
                                            });
                            ScratchString snapshotStorage(scratchSnapshot_);
                            auto& snapshot = snapshotStorage.value;
                            bool proven = false;
                            bool skipStore = false;
                            bool paddedMotion = false;
                            bool paddedReused = false;
                            bool paddedFresh = false;
                            const peach_glass_input::UIKitFrame origFrame = frame;
                            if (eligible) {
                                cacheKey.clear();
                                cacheKey.reserve(24);
                                cacheKey.append("uikit:");
                                appendInt(cacheKey, key.slot);
                                cacheKey.push_back(':');
                                appendU64(cacheKey, key.operation);
                                if (key.appMotion && !grouped && levels && frame.f > 0) {
                                    const auto applyPadded = [&](double px0, double py0, double px1,
                                                                 double py1, bool requireDamage) {
                                        const int pl = static_cast<int>(std::max(0.0, px0));
                                        const int pt = static_cast<int>(std::max(0.0, py0));
                                        const int pr = static_cast<int>(
                                                std::min(static_cast<double>(surface_->width()), px1));
                                        const int pb = static_cast<int>(
                                                std::min(static_cast<double>(surface_->height()), py1));
                                        if (pr <= pl || pb <= pt) return false;
                                        const SkIRect paddedCrop =
                                                SkIRect::MakeLTRB(pl, pt, pr, pb);
                                        if (requireDamage) {
                                            const peach_damage::Damage padDmg{
                                                    pl / dpr_, pt / dpr_, pr / dpr_, pb / dpr_,
                                                    false, false};
                                            if (!peach_backdrop::withinDamage(padDmg)) return false;
                                        }
                                        const bool paddedReplayed = !requireDamage || key.damaged ||
                                                (canvas->isClipRect() &&
                                                 canvas->getDeviceClipBounds().contains(paddedCrop));
                                        if (!paddedReplayed) return false;
                                        frame.X0 = px0;
                                        frame.Y0 = py0;
                                        frame.X1 = px1;
                                        frame.Y1 = py1;
                                        frame.left = pl;
                                        frame.top = pt;
                                        frame.right = pr;
                                        frame.bottom = pb;
                                        width = pr - pl;
                                        height = pb - pt;
                                        crop = paddedCrop;
                                        groupCrop = paddedCrop;
                                        proofDev = paddedCrop;
                                        coversPainted = false;
                                        paddedMotion = true;
                                        return true;
                                    };
                                    double px0 = 0, py0 = 0, px1 = 0, py1 = 0;
                                    if (cache_.paddedRect(surfaceId_, cacheKey,
                                                          static_cast<int64_t>(key.tag), frame.f,
                                                          frame.X0, frame.Y0, frame.X1, frame.Y1,
                                                          px0, py0, px1, py1)) {
                                        if (applyPadded(px0, py0, px1, py1, false))
                                            paddedReused = true;
                                    } else {
                                        const double pad = std::ceil(24.0 * dpr_ / frame.f) * frame.f;
                                        const double sw = static_cast<double>(surface_->width());
                                        const double sh = static_cast<double>(surface_->height());
                                        px0 = frame.X0 >= 0 ? std::max(0.0, frame.X0 - pad) : frame.X0;
                                        py0 = frame.Y0 >= 0 ? std::max(0.0, frame.Y0 - pad) : frame.Y0;
                                        px1 = frame.X1 <= sw
                                                ? std::min(std::ceil(sw / frame.f) * frame.f, frame.X1 + pad)
                                                : frame.X1;
                                        py1 = frame.Y1 <= sh
                                                ? std::min(std::ceil(sh / frame.f) * frame.f, frame.Y1 + pad)
                                                : frame.Y1;
                                        const int pw = static_cast<int>(std::min(sw, px1)) -
                                                static_cast<int>(std::max(0.0, px0));
                                        const int ph = static_cast<int>(std::min(sh, py1)) -
                                                static_cast<int>(std::max(0.0, py0));
                                        if (pw > 0 && ph > 0 &&
                                            static_cast<int64_t>(pw) * ph <=
                                                    static_cast<int64_t>(width) * height * 3 &&
                                            applyPadded(px0, py0, px1, py1, true)) {
                                            paddedFresh = true;
                                        }
                                    }
                                }
                                snapshot.reserve(coversPainted ? 72 : 40);
                                appendInt(snapshot, static_cast<int64_t>(key.tag));
                                snapshot.push_back(':');
                                appendInt(snapshot, frame.left); snapshot.push_back(',');
                                appendInt(snapshot, frame.top); snapshot.push_back(',');
                                appendInt(snapshot, width); snapshot.push_back(',');
                                appendInt(snapshot, height);
                                const size_t baseSnapLen = snapshot.size();
                                if (coversPainted) {
                                    snapshot.push_back(':');
                                    appendInt(snapshot, proofDev.left()); snapshot.push_back(',');
                                    appendInt(snapshot, proofDev.top()); snapshot.push_back(',');
                                    appendInt(snapshot, proofDev.width()); snapshot.push_back(',');
                                    appendInt(snapshot, proofDev.height());
                                }
                                uint64_t surfaceBits;
                                std::memcpy(&surfaceBits, &surfaceId_, sizeof surfaceBits);
                                ScratchString streakKeyStorage(scratchStreakKey_);
                                auto& streakKey = streakKeyStorage.value;
                                streakKey.reserve(22 + cacheKey.size());
                                appendU64(streakKey, surfaceBits);
                                streakKey.push_back(':');
                                streakKey.append(cacheKey);
                                auto streak = streaks_.find(streakKey);
                                bool skipped = false;
                                bool snapshotMiss = false;
                                if (!key.appMotion) {
                                    if (streak != streaks_.end()) {
                                        streaks_.erase(streak);
                                        streak = streaks_.end();
                                    }
                                } else if (paddedFresh) {
                                    if (streak != streaks_.end()) {
                                        streaks_.erase(streak);
                                        streak = streaks_.end();
                                    }
                                } else if (streak != streaks_.end() && streak->second.skip > 0) {
                                    if (streak->second.lastSnapshot == snapshot) {
                                        streaks_.erase(streak);
                                        streak = streaks_.end();
                                    } else {
                                        streak->second.lastSnapshot = snapshot;
                                        streak->second.skip--;
                                        skipped = true;
                                    }
                                } else if (streak != streaks_.end() &&
                                           !streak->second.lastSnapshot.empty()) {
                                    if (streak->second.lastSnapshot == snapshot) {
                                        streaks_.erase(streak);
                                        streak = streaks_.end();
                                    } else {
                                        snapshotMiss = true;
                                        Streak& run = streak->second;
                                        run.misses = std::min(run.misses + 1, 4);
                                        run.lastSnapshot = snapshot;
                                        if (run.misses >= 2) {
                                            run.skip = 1 << (run.misses - 2);
                                            skipped = true;
                                        }
                                    }
                                } else if (cache_.snapshotMismatch(surfaceId_, cacheKey, snapshot)) {
                                    snapshotMiss = true;
                                    if (streaks_.size() > 256) streaks_.clear();
                                    Streak& run = streaks_[streakKey];
                                    run.misses = std::min(run.misses + 1, 4);
                                    run.lastSnapshot = snapshot;
                                    if (run.misses >= 2) {
                                        run.skip = 1 << (run.misses - 2);
                                        skipped = true;
                                    }
                                }
                                if (skipped) {
                                    cacheKey.clear();
                                    skipStore = true;
                                } else {
                                    const peach_damage::Damage sourceCrop{proofDev.left() / dpr_,
                                        proofDev.top() / dpr_, proofDev.right() / dpr_,
                                        proofDev.bottom() / dpr_, false, false};
                                    bool clean = cache_.clean(surfaceId_, cacheKey, snapshot, false);
                                    proven = peach_backdrop::captureDependencies(
                                            key.slot, sourceCrop, inputs, !clean, false, false,
                                            false, paddedReused);
                                    if (!proven && coversPainted) {
                                        coversPainted = false;
                                        proofDev = crop;
                                        snapshot.resize(baseSnapLen);
                                        const peach_damage::Damage cropOnly{frame.left / dpr_, frame.top / dpr_,
                                            frame.right / dpr_, frame.bottom / dpr_, false, false};
                                        clean = cache_.clean(surfaceId_, cacheKey, snapshot, false);
                                        proven = peach_backdrop::captureDependencies(
                                                key.slot, cropOnly, inputs, !clean, false, false,
                                                false, paddedReused);
                                    }
                                    if (proven && clean &&
                                        !cache_.clean(surfaceId_, cacheKey, snapshot, false, &inputs)) {
                                        clean = false;
                                        const peach_damage::Damage activeCrop{proofDev.left() / dpr_,
                                            proofDev.top() / dpr_, proofDev.right() / dpr_,
                                            proofDev.bottom() / dpr_, false, false};
                                        proven = peach_backdrop::captureDependencies(
                                                key.slot, activeCrop, inputs, true, false, false,
                                                false, paddedReused);
                                    }
                                    if (proven && !clean && key.appMotion && hasCompositeOutput()) {
                                        const peach_damage::Damage aliasCrop{proofDev.left() / dpr_,
                                            proofDev.top() / dpr_, proofDev.right() / dpr_,
                                            proofDev.bottom() / dpr_, false, false};
                                        if (peach_backdrop::captureDependencies(key.slot, aliasCrop, alternateInputs,
                                                                               true, false, false, true,
                                                                               paddedReused)) {
                                            aliased = cache_.uikitAlias(surfaceId_, cacheKey, snapshot,
                                                                        alternateInputs, aliasPyramid);
                                        } else {
                                            alternateInputs.clear();
                                        }
                                    }
                                    if (proven)
                                        backdrop = cache_.get(surfaceId_, cacheKey, snapshot, false,
                                                              clean ? nullptr : &inputs, !clean);
                                    if (backdrop) {
                                        reusedBackdrop = true;
                                        retainedPyramid = cache_.pyramid(surfaceId_, cacheKey);
                                        if (streak != streaks_.end()) streaks_.erase(streak);
                                        if (grouped && merge != 0)
                                            sharp_.push_back({{frame.left, frame.top, width, height, 0, 1,
                                                               0, -1, -1, merge}, backdrop});
                                    } else if (!aliased && key.appMotion && cache_.refused() && !snapshotMiss) {
                                        if (streaks_.size() > 256) streaks_.clear();
                                        Streak& run = streaks_[streakKey];
                                        run.misses = std::min(run.misses + 1, 4);
                                        if (run.misses >= 2) {
                                            run.skip = 1 << (run.misses - 2);
                                            cacheKey.clear();
                                            skipStore = true;
                                        }
                                    }
                                    if (proven && coversPainted && !skipStore) {
                                        compositeProven = true;
                                        compositeRect = paintedDev;
                                    }
                                }
                            }
                            if (!backdrop) {
                                if (aliased) {
                                    aliasedCapture = true;
                                    backdrop = std::move(aliased);
                                    retainedPyramid = std::move(aliasPyramid);
                                } else {
                                    if (paddedReused) {
                                        const peach_damage::Damage padDmg{
                                                frame.left / dpr_, frame.top / dpr_,
                                                frame.right / dpr_, frame.bottom / dpr_,
                                                false, false};
                                        if (skipStore || !peach_backdrop::withinDamage(padDmg)) {
                                            frame = origFrame;
                                            width = frame.right - frame.left;
                                            height = frame.bottom - frame.top;
                                            crop = SkIRect::MakeXYWH(frame.left, frame.top, width, height);
                                            groupCrop = crop;
                                            proofDev = crop;
                                            paddedMotion = false;
                                            paddedReused = false;
                                            cacheKey.clear();
                                            skipStore = true;
                                            proven = false;
                                        }
                                    }
                                    backdrop = sharp(frame.left, frame.top, width, height, op);
                                }
                                if (skipStore || !proven || !backdrop ||
                                    !cache_.store(surfaceId_, cacheKey, snapshot, peach::pointerLane(backdrop.get()),
                                                  1, proofDev.left(), proofDev.top(), proofDev.width(),
                                                  proofDev.height(), key.portal != 0, false, &inputs,
                                                  static_cast<int64_t>(key.tag))) {
                                    cacheKey.clear();
                                } else {
                                    if (paddedMotion)
                                        cache_.setPaddedRect(surfaceId_, cacheKey, frame.f,
                                                             frame.X0, frame.Y0, frame.X1,
                                                             frame.Y1);
                                    if (!alternateInputs.empty())
                                        cache_.noteUIKitAlias(surfaceId_, cacheKey,
                                                              std::move(alternateInputs));
                                }
                            }
                        }
                    }
                    if (!backdrop) return UIKitBackdrop::kNone;
                }
                // damage must cover the painted shadow as well as the captured backdrop.
                // projected sources paint outside their ancestors, so a body-only bound
                // lets a partial surface clip discard their lower shadow.
                sampled(matrix, frame.gx - frame.extent, frame.gy - frame.extent,
                        frame.gw + 2 * frame.extent, frame.gh + 2 * frame.extent);
                return level      ? UIKitBackdrop::kLevel
                       : backdrop ? UIKitBackdrop::kCapture
                                  : UIKitBackdrop::kHidden;
            },
            input);
    if (packed == peach_glass_input::UIKitPack::kFlat) {
        flat(canvas, x, y, w, h, std::min(v[43], std::min(w, h) / 2), v + 44, v[48]);
        return false;
    }
    if (packed != peach_glass_input::UIKitPack::kPacked) return false;
    if (highlight && backdrop && v[5]) *highlight = uikit_.takePopoverHighlight();
    input[peach_uikit_glass::kInMotionId] = program.id;
    input[peach_uikit_glass::kInMotionTime] = now_;
    input[peach_uikit_glass::kInRenderDpr] = key.dpr;
    SkRect outputClip;
    const bool hasOutputClip = captureOutputClip(key.slot, outputClip);
    peach_capture::MaterialClip materialOutputClip(
            canvas, hasOutputClip ? &outputClip : nullptr);
    // a borrowed image replaces a fresh capture, so it cannot select full-resolution motion.
    if (aliasedCapture && retainedPyramid &&
        retainedPyramid->key.capture[2] == input[peach_glass_input::kInCapture + 2])
        retainedPyramid.reset();
    const auto previousPyramid = retainedPyramid;
    const bool backdropIsDst = v[21] == 0 && captureSpaces_.empty() &&
            canvas->getSurface() == surface_ &&
            peach_backdrop::persistentDevice(canvas, SkCanvasPriv::TopDevice(canvas)) &&
            (v[5] == 0 || level != nullptr);
    const bool canComposite = compositeProven && !cacheKey.empty() && backdropIsDst &&
            !hasOutputClip && peach_capture::clips.empty() && !compositeRect.isEmpty() &&
            backdrop != nullptr;
    ScratchString compositeKeyStorage(scratchCompositeKey_);
    auto& compositeKey = compositeKeyStorage.value;
    if (canComposite) {
        using namespace peach_glass_input;
        const int countsSum = static_cast<int>(input[kInCounts] + input[kInCounts + 1] +
                input[kInCounts + 2] + input[kInCounts + 3] + input[kInCounts + 4]);
        const int outerCount = static_cast<int>(input[kInOuterCount]);
        const int glowCount = static_cast<int>(input[kInGlowCount]);
        const int glowSize = glowCount == 0 ? 0 : glowCount + 18;
        const size_t used = kInValues + countsSum + outerCount + glowSize;
        if (used <= kInShapeCorners) {
            compositeKey.reserve(used * sizeof(double) + 128);
            compositeKey.append(reinterpret_cast<const char*>(input), used * sizeof(double));
            compositeKey.append(reinterpret_cast<const char*>(input + kInShapeCorners), 5 * sizeof(double));
            compositeKey.append(reinterpret_cast<const char*>(&input[kInRenderDpr]), sizeof(double));
            compositeKey.append(reinterpret_cast<const char*>(matrix), 9 * sizeof(double));
            const int rectData[4] = {compositeRect.left(), compositeRect.top(),
                                     compositeRect.width(), compositeRect.height()};
            compositeKey.append(reinterpret_cast<const char*>(rectData), sizeof(rectData));
        }
    }
    const auto recordGlassRect = [&](sk_sp<SkImage> img, const SkIRect& imgBounds) {
        if (!backdropIsDst || !backdrop) return;
        SkRect box = canvas->getTotalMatrix().mapRect(SkRect::MakeXYWH(
                static_cast<float>(x), static_cast<float>(y),
                static_cast<float>(w), static_cast<float>(h)));
        SkIRect dev = box.roundOut();
        if (dev.intersect(SkIRect::MakeWH(surface_->width(), surface_->height())))
            frameGlassRects_.push_back({dev, std::move(img), imgBounds, surface_->generationID()});
    };
    const auto publishMaterialInk = [&](sk_sp<SkImage>& image, SkIRect& bounds) {
        if (!adaptive) return;
        SkDevice* device = SkCanvasPriv::TopDevice(canvas);
        SkMatrix localToDevice;
        if (!device->deviceToGlobal().asM33().invert(&localToDevice)) return;
        localToDevice.preConcat(canvas->getTotalMatrix());
        localToDevice.preTranslate(static_cast<float>(x), static_cast<float>(y));
        SkIRect crop = bounds;
        if (!image && (key.contentUnclassified || hasInkReader(program.id))) {
            SkRect mapped = localToDevice.mapRect(SkRect::MakeWH(w, h));
            if (backdropIsDst) mapped.outset(2, 2);
            crop = mapped.roundOut();
            if (!crop.intersect(SkIRect::MakeWH(device->width(), device->height()))) return;
            image = peach_backdrop::snapshot(canvas, crop);
            if (!image) return;
            if (backdropIsDst) bounds = crop;
        }
        Ink ink;
        ink.backdrop = image;
        ink.effect = adaptiveForegroundEffect();
        ink.crop = crop;
        ink.uniforms[0] = localToDevice.getTranslateX() - crop.x();
        ink.uniforms[1] = localToDevice.getTranslateY() - crop.y();
        ink.uniforms[2] = ink.uniforms[3] = 0;
        ink.uniforms[4] = localToDevice.getScaleX();
        ink.uniforms[5] = localToDevice.getSkewY();
        ink.uniforms[6] = localToDevice.getSkewX();
        ink.uniforms[7] = localToDevice.getScaleY();
        for (size_t i = 0; i < peach_glass_input::kUIKitInkFields.size(); ++i)
            ink.uniforms[8 + i] = v[peach_glass_input::kUIKitInkFields[i]];
        ink.uniforms[14] = v[1] == 0;
        glasses_.setInk(program.id, ink);
    };
    if (reusedBackdrop && !compositeKey.empty()) {
        if (auto comp = cache_.composite(surfaceId_, cacheKey, compositeKey,
                                         compositeRect.width(), compositeRect.height())) {
            canvas->save();
            canvas->resetMatrix();
            SkPaint copy;
            copy.setBlendMode(SkBlendMode::kSrc);
            canvas->drawImage(comp, static_cast<float>(compositeRect.left()),
                              static_cast<float>(compositeRect.top()),
                              SkSamplingOptions(), &copy);
            canvas->restore();
            SkIRect compBounds = compositeRect;
            outCompositeId = comp->uniqueID();
            outCompositeRect = compBounds;
            publishMaterialInk(comp, compBounds);
            recordGlassRect(std::move(comp), compBounds);
            return true;
        }
    }
    if (uikit_.draw(canvas, surface_, backdrop.get(), groupCrop.size(), level,
                    (!cacheKey.empty() || groupHit || retainedPyramid) ? &retainedPyramid : nullptr,
                    backdropIsDst)) {
        const bool projective = matrix[6] != 0 || matrix[7] != 0 || matrix[8] != 1;
        if (level && v[21] == 0 && !projective && sampleIndex < glasses_.samples().size()) {
            const double reach = uikit_.lastLocalReachPt();
            if (std::isfinite(reach)) {
                const double sx = std::hypot(matrix[0], matrix[3]) / std::max(1.0, dpr_);
                const double sy = std::hypot(matrix[1], matrix[4]) / std::max(1.0, dpr_);
                glasses_.setSampleReach(sampleIndex, reach * std::max({1.0, sx, sy}));
            }
        }
        if (!cacheKey.empty() && (aliasedCapture || retainedPyramid != previousPyramid))
            cache_.setPyramid(surfaceId_, cacheKey, retainedPyramid);
        if (grouped && merge != 0 && !groupHit && !level && backdrop && v[21] == 0)
            groupBackdrops_.push_back({merge, groupCrop, backdrop, retainedPyramid});
        sk_sp<SkImage> storedComp;
        SkIRect compBounds = compositeRect;
        if (reusedBackdrop && !compositeKey.empty() && !uikit_.moving() &&
            canvas->isClipRect() && canvas->getDeviceClipBounds().contains(compositeRect)) {
            storedComp = peach_surface_snapshot::snapshot(surface_, compositeRect);
            if (storedComp &&
                cache_.setComposite(surfaceId_, cacheKey, compositeKey,
                                    peach::pointerLane(storedComp.get()))) {
                outCompositeId = storedComp->uniqueID();
                outCompositeRect = compositeRect;
            }
        }
        publishMaterialInk(storedComp, compBounds);
        recordGlassRect(std::move(storedComp), compBounds);
        if (uikit_.moving()) {
            moving_ = true;
            lastMoved_ = true;
            lastMovedDev_.join(paintedDevBounds);
        }
    }
    return false;
}

inline std::vector<double> GlassPrograms::packet(int slot) const {
    if (slot >= static_cast<int>(programs_.size()) || !programs_[slot]) return {};
    const auto& program = *programs_[slot];
    std::vector<double> out{program.id, program.tag, program.w, program.h, program.x, program.y,
                            double(program.fixed), double(program.hasRect), program.rect[0],
                            program.rect[1], program.rect[2], program.rect[3], program.spacing,
                            program.capturePadding, double(program.members.size())};
    out.insert(out.end(), program.members.begin(), program.members.end());
    for (const auto& op : program.ops) {
        out.insert(out.end(), {double(op.kind), double(op.fixed), op.x, op.y, op.w, op.h,
                              double(op.values.size())});
        const size_t start = out.size();
        out.insert(out.end(), op.values.begin(), op.values.end());
        // a sheet's cover belongs to the presentation clock of each renderer.
        if (op.baseFlattening >= 0)
            out[start + peach_glass_input::kUIKitCoveredFlattening] = op.baseFlattening;
        if (op.kind == Refract) {
            int effect = op.effectId;
            if (effect <= 0) {
                effect = 1;
                while (effect <= 3 && packetEffect(effect) != op.effect) ++effect;
                if (effect > 3) peach_fatal("glass uses an unknown portable effect");
            }
            if (op.ink && op.ink != adaptiveForegroundEffect())
                peach_fatal("glass uses an unknown portable effect");
            out[start] = effect;
            out[start + 23] = op.adaptiveInk || bool(op.ink);
        }
        if (op.kind == Refract || op.kind == UIKit) out[start + 21] = op.values[21] != 0;
    }
    return out;
}

inline bool GlassPrograms::receive(const uint8_t* bytes, size_t length, int slot, double localTag) {
    if (!length) {
        if (slot >= 0) drop(slot);
        return true;
    }
    constexpr size_t header = 15, opHeader = 7;
    if (length % sizeof(double) || length < header * sizeof(double)) return false;
    std::vector<double> data(length / sizeof(double));
    std::memcpy(data.data(), bytes, length);
    const auto integer = [](double value, int min, int max) {
        return value >= min && value <= max && value == std::trunc(value);
    };
    if (!integer(data[6], 0, 1) || !integer(data[7], 0, 1) ||
        !integer(data[14], 0, 32)) return false;
    const size_t members = data[14];
    if (members % 4 || members > data.size() - header || (!data[7] && members))
        return false;
    auto program = slot >= 0 ? std::make_unique<Program>() : nullptr;
    if (program) {
        program->id = data[0]; program->tag = localTag >= 0 ? localTag : data[1];
        program->w = data[2]; program->h = data[3]; program->x = data[4]; program->y = data[5];
        program->fixed = data[6]; program->hasRect = data[7];
        std::copy_n(data.data() + 8, 4, program->rect);
        program->spacing = data[12]; program->capturePadding = data[13];
        program->members.assign(data.begin() + header, data.begin() + header + members);
    }
    for (size_t at = header + members; at < data.size();) {
        if (data.size() - at < opHeader || !integer(data[at], Clip, MaterialEnd) ||
            !integer(data[at + 1], 0, 1) || !integer(data[at + 6], 1, kCapacity)) return false;
        const int kind = data[at], count = data[at + 6];
        const size_t start = at + opHeader;
        if (static_cast<size_t>(count) > data.size() - start) return false;
        const double* values = data.data() + start;
        int effectId = 0;
        int uniforms = 0;
        if (kind == Refract) {
            if (count < kValues || !integer(values[0], 1, 3) || !integer(values[23], 0, 1) ||
                !integer(values[31], 0, kUniformCapacity)) return false;
            effectId = static_cast<int>(values[0]);
            uniforms = static_cast<int>(values[31]);
            if (uniforms != packetEffectUniformCount(effectId)) return false;
        }
        if (count != parameterCount(kind, uniforms)) return false;
        if (program) {
            Operation op{kind, data[at + 1] != 0, data[at + 2], data[at + 3], data[at + 4],
                         data[at + 5], {values, values + count},
                         effectId, kind == Refract && values[23] != 0, {}, {}};
            if (kind == UIKit && op.values[40] >= 0) op.values[40] = slot;
            program->ops.push_back(std::move(op));
        }
        at = start + count;
    }
    if (program) install(slot, std::move(program));
    return true;
}

}  // namespace peach_glass
#endif
