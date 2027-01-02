#ifndef PEACH_COMPOSITE_GLASS_ROWS_H_
#define PEACH_COMPOSITE_GLASS_ROWS_H_

#include <webgpu/webgpu.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <vector>

#include "layer_types.h"
#include "glass_pack.h"
#include "glass_program.h"

// a commit table's material rows (frame_program.h kMaterialLayer): a uikit glass published once,
// posed every tick by the row's own fields and drawn by GlassProgram over the composite under its
// level, whose pyramid it rebuilds only when that composite changes
namespace peach_composite {

// the op's values for this tick and the glass box in points: the row's fields over the published
// block, a sampled field glass (glass-paint.ts _liquidGlassSdf) folding its second shape around
// its first as foldedGlassMerge does with no spacing
inline void poseMaterial(const GlassMaterial& material, const double* fields, double* v, double* box) {
    std::copy(material.values.begin(), material.values.end(), v);
    const double s = 1 / material.dpr;
    for (int i = 0; i < 4; i++) box[i] = fields[kMaterialFirst + i] * s;
    v[4] = v[43] = fields[kMaterialFirstRadius] * s;
    for (int i = 0; i < 4; i++) v[15 + i] = fields[kMaterialCorners + i] * s;
    v[2] = fields[kMaterialInteraction];
    v[3] = fields[kMaterialMaterialization];
    v[48] = fields[kMaterialBodyOpacity];
    if (material.values[117] == 0) return;
    double second[5];
    for (int i = 0; i < 5; i++) second[i] = fields[kMaterialSecond + i] * s;
    const double left = std::min(box[0], second[0]), top = std::min(box[1], second[1]);
    const double right = std::max(box[0] + box[2], second[0] + second[2]);
    const double bottom = std::max(box[1] + box[3], second[1] + second[3]);
    v[53] = 1;
    v[54] = 0;
    v[56] = left - box[0];
    v[57] = top - box[1];
    v[58] = right - left;
    v[59] = bottom - top;
    const double member[7] = {second[0] - box[0], second[1] - box[1], second[2], second[3], second[4], 0, 1};
    std::copy(member, member + 7, v + 60);
    v[116] = fields[kMaterialGaussian] * s;
    v[120] = fields[kMaterialProgress];
}

// a texture a glass draws: its texel (0, 0) holds the surface's pixel (x, y)
struct GlassTarget {
    WGPUTexture texture = nullptr;
    WGPUTextureView view = nullptr;
    uint32_t width = 0, height = 0;
    int x = 0, y = 0;
};

template <class Procs>
class GlassRows {
 public:
    bool warm(bool all = true, int atOnce = std::numeric_limits<int>::max()) { return glass_.warm(all, atOnce); }

    GlassRows(const Procs& procs, WGPUDevice device, WGPUTextureFormat format)
        : procs_(procs), device_(device), format_(format), glass_(procs, device, format) {
        procs_.deviceAddRef(device_);
        queue_ = procs_.deviceGetQueue(device_);
    }
    ~GlassRows() {
        for (SharedBackdrop& bd : backdrops_) glass_.release(bd.under);
        for (Slot& slot : slots_) releaseSlot(slot);
        procs_.queueRelease(queue_);
        procs_.deviceRelease(device_);
    }
    GlassRows(const GlassRows&) = delete;
    GlassRows& operator=(const GlassRows&) = delete;

    // writes what this frame's glasses encoded, before the frame submits
    void flush() {
        glass_.flush();
        for (SharedBackdrop& bd : backdrops_) {
            if (bd.used) {
                bd.used = false;
                bd.idle = 0;
            } else if (!bd.under.pyramids.empty() && ++bd.idle >= kSlotIdleEncodes) {
                glass_.release(bd.under, true);
                bd.idle = 0;
            }
        }
        for (Slot& slot : slots_) {
            if (slot.used) {
                slot.used = false;
                slot.idle = 0;
            } else if ((slot.capture || slot.mask || !slot.under.pyramids.empty()) &&
                       ++slot.idle >= kSlotIdleEncodes) {
                releaseSlot(slot, true);
            }
        }
    }

    // the captures a frame's variable blurs sample are its own
    void frame() { captured_.clear(); }

    // every material's backdrop and pyramids, made again when next drawn
    void trim(bool destroy = false) {
        for (SharedBackdrop& bd : backdrops_) glass_.release(bd.under, destroy);
        backdrops_.clear();
        for (Slot& slot : slots_) releaseSlot(slot, destroy);
        slots_.clear();
        glass_.trim(destroy);
    }

    void retireTexture(WGPUTexture texture, bool destroyNow = false) {
        glass_.retireTexture(texture, destroyNow);
    }

    void afterSubmit() { glass_.afterSubmit(); }

    // the pixels (left, top, right, bottom) of its `width` by `height` source a variable blur posed
    // by `fields` copies; false when it copies none
    bool crop(const GlassMaterial& material, const double* fields, const double* affine, uint32_t width,
              uint32_t height, int* out) {
        return poseVariable(material, fields, affine, width, height, out);
    }

    // the target pixels the material posed by `fields` can draw (left, top, right, bottom); false
    // when it draws none. for uikit glass, also writes its sample halo and required pyramid depth.
    bool area(const GlassMaterial& material, const double* fields, const double* affine, const double* clip,
              uint32_t width, uint32_t height, int* out, double& halo, int& depth) {
        if (!material.variable.empty()) {
            int crop[4];
            if (!poseVariable(material, fields, affine, width, height, crop)) return false;
            // the drawn rect is the whole layer, the capture only its inset part
            const double* m = variableMatrix_;
            const double w = fields[kMaterialWidth] / material.dpr, h = fields[kMaterialHeight] / material.dpr;
            double l = 1e30, t = 1e30, r = -1e30, b = -1e30;
            for (int i = 0; i < 4; i++) {
                const double x = i & 1 ? w : 0, y = i & 2 ? h : 0;
                const double dx = m[0] * x + m[1] * y + m[2], dy = m[3] * x + m[4] * y + m[5];
                l = std::min(l, dx);
                t = std::min(t, dy);
                r = std::max(r, dx);
                b = std::max(b, dy);
            }
            out[0] = static_cast<int>(std::max({std::floor(l), clip[0], 0.0}));
            out[1] = static_cast<int>(std::max({std::floor(t), clip[1], 0.0}));
            out[2] = static_cast<int>(std::min({std::ceil(r), clip[2], static_cast<double>(width)}));
            out[3] = static_cast<int>(std::min({std::ceil(b), clip[3], static_cast<double>(height)}));
            return out[2] > out[0] && out[3] > out[1];
        }
        GlassDraw draw;
        return pose(material, fields, affine, clip, width, height, draw) &&
               GlassProgram<Procs>::drawnArea(draw, width, height, out) && glass_.backdropSpec(draw, halo, depth);
    }

    // encodes material `ordinal` into `target`, or into `scratch` seeded from `target` in `area`
    // (area()), the only pixels it draws, which go back into `target` unless `layered` leaves them
    // for the caller to draw; a capture's `area` is where its variable blurs sample it (crop()).
    // `under` holds the composite under the level,
    // which `backdropSlot`'s shared pyramid captures again when `generation` moved; the encoder
    // reads it before anything later draws into it, so it needs no copy of its own; `affine` maps
    // layer pixels to target pixels (a, b, tx, c, d, ty) and `clip` bounds the draw
    void encode(WGPUCommandEncoder encoder, size_t ordinal, size_t backdropSlot, const GlassExtent& extent,
                uint64_t generation, const GlassMaterial& material,
                const double* fields, const double* affine, const double* clip, WGPUTextureView under,
                WGPUTexture underTexture, int underX, int underY, const GlassTarget& target,
                uint32_t width, uint32_t height, const GlassTarget& scratch, bool layered,
                const int* area) {
        if (material.capture) {
            Slot& slot = at(ordinal);
            slot.used = true;
            capture(encoder, slot, generation, underTexture, width, height, area);
            captured_[static_cast<uint32_t>(fields[kMaterialId])] = ordinal;
            return;
        }
        if (!material.variable.empty()) {
            Slot& slot = at(ordinal);
            slot.used = true;
            const GlassTarget into = enter(encoder, scratch, target, area);
            uint32_t sourceWidth = width, sourceHeight = height;
            if (const double group = material.variable[kVariableGroup]; group != 0) {
                const auto found = captured_.find(static_cast<uint32_t>(group));
                // a group captured nowhere this frame samples nothing
                if (found == captured_.end()) return;
                const Slot& captured = slots_[found->second];
                underTexture = captured.capture;
                underX = underY = 0;
                generation = captured.under.generation;
                sourceWidth = captured.captureWidth;
                sourceHeight = captured.captureHeight;
            }
            variable(encoder, slot, generation, material, fields, affine, clip, underTexture, underX, underY,
                     into, sourceWidth, sourceHeight);
            if (scratch.texture && !layered) leave(encoder, scratch, target, area);
            return;
        }
        SharedBackdrop& bd = backdropAt(backdropSlot);
        bd.used = true;
        if (bd.under.width != width || bd.under.height != height) {
            for (GlassBackdrop::Pyramid& pyramid : bd.under.pyramids) pyramid.generation = generation - 1;
            bd.under.width = width;
            bd.under.height = height;
        }
        bd.under.generation = generation;
        const GlassTarget into = enter(encoder, scratch, target, area);
        GlassDraw draw;
        if (!pose(material, fields, affine, clip, width, height, draw)) return;
        shift(draw.matrix, draw.clip, into);
        // the view is the caller's and lives for this encode only
        bd.under.view = under;
        glass_.encode(encoder, into.texture, into.view, into.width, into.height, draw, bd.under, extent);
        bd.under.view = nullptr;
        if (scratch.texture && !layered) leave(encoder, scratch, target, area);
    }

    // a displacement group: `content`, its rows as drawn at `affine` (layer pixels to target
    // pixels), warped over `targetView` within `clip`; `fields` is the group's row
    void displace(WGPUCommandEncoder encoder, WGPUTextureView targetView, WGPUTexture content,
                  uint32_t width, uint32_t height, const double* fields, const double* affine, const double* clip) {
        const double values[13] = {
                fields[kDisplacementFirst], fields[kDisplacementFirst + 1], fields[kDisplacementFirst + 2],
                fields[kDisplacementFirst + 3], fields[kDisplacementFirstRadius], fields[kDisplacementSecond],
                fields[kDisplacementSecond + 1], fields[kDisplacementSecond + 2], fields[kDisplacementSecond + 3],
                fields[kDisplacementSecondRadius], fields[kDisplacementHeight], fields[kDisplacementAmount],
                fields[kDisplacementGaussian]};
        glass_.displace(encoder, targetView, width, height, content, values, 1,
                        static_cast<int>(std::ceil(fields[28])), static_cast<int>(std::ceil(fields[29])), affine,
                        clip);
    }

 private:
    // perf: evict unused glass backdrop pyramids after ~1.5s of active frames instead of 3s
    // so closed screens and drawers release GPU textures promptly across walks.
    static constexpr int kSlotIdleEncodes = 90;

    // where a glass draws: `scratch`, holding the target's pixels in `area` from its own corner on,
    // or the target itself where there is none
    GlassTarget enter(WGPUCommandEncoder encoder, GlassTarget scratch, const GlassTarget& target,
                      const int* area) {
        if (!scratch.texture) return target;
        copy(encoder, target.texture, area[0] - target.x, area[1] - target.y, scratch.texture, 0, 0, area);
        scratch.x = area[0];
        scratch.y = area[1];
        return scratch;
    }

    // the scratch's pixels back into the target
    void leave(WGPUCommandEncoder encoder, const GlassTarget& scratch, const GlassTarget& target,
               const int* area) {
        copy(encoder, scratch.texture, 0, 0, target.texture, area[0] - target.x, area[1] - target.y, area);
    }

    // surface pixels to the pixels of the texture `into`
    static void shift(double* matrix, double* clip, const GlassTarget& into) {
        matrix[2] -= into.x;
        matrix[5] -= into.y;
        for (int i = 0; i < 4; i++) clip[i] -= i & 1 ? into.y : into.x;
    }

    struct SharedBackdrop {
        GlassBackdrop under;
        bool used = false;
        int idle = 0;
    };

    struct Slot {
        GlassBackdrop under;
        // a variable blur's capture of what is under it, and its radius mask
        WGPUTexture capture = nullptr, mask = nullptr;
        WGPUTextureView captureView = nullptr, maskView = nullptr;
        uint32_t captureWidth = 0, captureHeight = 0;
        // interior pixel extent currently populated inside a variable-blur capture
        uint32_t captureContentW = 0, captureContentH = 0;
        // the capture's pixels its generation holds (left, top, right, bottom)
        int captured[4] = {0, 0, 0, 0};
        std::array<double, 384> maskValues{};
        bool maskFill = false;
        bool used = false;
        int idle = 0;
    };

    // a variable blur as blur.ts drawUIMaterialRect packs it for this tick, in variableInput_ and
    // variableMatrix_ (points to target pixels), and the target pixels it captures (left, top,
    // right, bottom); false when it captures none
    bool poseVariable(const GlassMaterial& material, const double* fields, const double* affine,
                      uint32_t pixelWidth, uint32_t pixelHeight, int* crop) {
        const std::vector<double>& v = material.variable;
        const double d = material.dpr;
        const double m[6] = {affine[0] * d, affine[1] * d, affine[2], affine[3] * d, affine[4] * d, affine[5]};
        std::copy(m, m + 6, variableMatrix_);
        const double width = fields[kMaterialWidth] / d, height = fields[kMaterialHeight] / d;
        const double inset = v[kVariableInsetX];
        double l = 1e30, t = 1e30, r = -1e30, b = -1e30;
        for (int i = 0; i < 4; i++) {
            const double x = inset + (i & 1 ? width - 2 * inset : 0), y = i & 2 ? height : 0;
            const double dx = m[0] * x + m[1] * y + m[2], dy = m[3] * x + m[4] * y + m[5];
            l = std::min(l, dx);
            t = std::min(t, dy);
            r = std::max(r, dx);
            b = std::max(b, dy);
        }
        // the edge texels hold what lies just outside the blur, as paintVariableBlur captures them
        const double factor = v[kVariableFactor];
        crop[0] = static_cast<int>(std::max(0.0, std::floor(std::floor(l / factor) * factor)));
        crop[1] = static_cast<int>(std::max(0.0, std::floor(std::floor(t / factor) * factor)));
        crop[2] = static_cast<int>(std::min<double>(pixelWidth, std::ceil(std::ceil((r - 1e-3) / factor) * factor)));
        crop[3] = static_cast<int>(std::min<double>(pixelHeight, std::ceil(std::ceil((b - 1e-3) / factor) * factor)));
        if (crop[2] <= crop[0] || crop[3] <= crop[1]) return false;
        const double captureWidth = std::exp2(std::ceil(std::log2(std::max(1.0, (crop[2] - crop[0]) / factor))));
        const double captureHeight = std::exp2(
                std::ceil(std::log2(std::max((crop[3] - crop[1]) / factor, v[kVariableFillRadius] * 16))));
        const double scale = std::min(std::hypot(m[0], m[3]), std::hypot(m[1], m[4]));
        const double cw = captureWidth * factor, ch = captureHeight * factor;
        const double head[] = {
                0, 0, factor, factor == 1 ? 0 : 0.5, captureWidth, captureHeight, 0, 0, width, height,
                m[0] / cw, m[3] / ch, m[1] / cw, m[4] / ch, (m[2] - crop[0]) / cw, (m[5] - crop[1]) / ch,
                0, height, v[kVariableRadius] * scale * 1.2 / factor,
                v[kVariableFillRadius] * scale * 1.8 / factor};
        static_assert(std::size(head) + (kVariableMaskValues - kVariableFill) ==
                      std::tuple_size_v<decltype(variableInput_)>);
        std::copy_n(head, std::size(head), variableInput_.begin());
        std::copy(v.begin() + kVariableFill, v.begin() + kVariableMaskValues,
                  variableInput_.begin() + std::size(head));
        return true;
    }

    // a backdrop group's capture: `under` in `area` (left, top, right, bottom), as the rows before
    // it left it; pixels it holds at the same generation stay
    void capture(WGPUCommandEncoder encoder, Slot& slot, uint64_t generation, WGPUTexture under,
                 uint32_t width, uint32_t height, const int* area) {
        if (!under || area[2] <= area[0] || area[3] <= area[1]) return;
        if (!slot.capture || slot.captureWidth != width || slot.captureHeight != height) {
            if (slot.captureView) procs_.textureViewRelease(slot.captureView);
            glass_.retireTexture(slot.capture);
            WGPUTextureDescriptor descriptor = WGPU_TEXTURE_DESCRIPTOR_INIT;
            descriptor.size = {width, height, 1};
            descriptor.format = format_;
            descriptor.usage = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst | WGPUTextureUsage_CopySrc;
            slot.capture = procs_.deviceCreateTexture(device_, &descriptor);
            slot.captureView = procs_.textureCreateView(slot.capture, nullptr);
            slot.captureWidth = width;
            slot.captureHeight = height;
            slot.under.generation = generation - 1;
        }
        const int* held = slot.captured;
        if (slot.under.generation == generation && area[0] >= held[0] && area[1] >= held[1] &&
            area[2] <= held[2] && area[3] <= held[3])
            return;
        slot.under.generation = generation;
        std::copy(area, area + 4, slot.captured);
        const uint32_t x = area[0], y = area[1];
        WGPUTexelCopyTextureInfo source = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
        source.texture = under;
        source.origin = {x, y, 0};
        WGPUTexelCopyTextureInfo destination = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
        destination.texture = slot.capture;
        destination.origin = {x, y, 0};
        const WGPUExtent3D extent = {area[2] - x, area[3] - y, 1};
        procs_.commandEncoderCopyTextureToTexture(encoder, &source, &destination, &extent);
    }

    // a variable blur: its capture of `under` brought current, then drawn over `into`
    void variable(WGPUCommandEncoder encoder, Slot& slot, uint64_t generation, const GlassMaterial& material,
                  const double* fields, const double* affine, const double* clip, WGPUTexture under,
                  int underX, int underY, const GlassTarget& into, uint32_t sourceWidth,
                  uint32_t sourceHeight) {
        int crop[4];
        if (!under || !poseVariable(material, fields, affine, sourceWidth, sourceHeight, crop)) return;
        // the capture keeps a transparent margin, so its linear reads past the region fade as the
        // walk's decal snapshot does
        constexpr uint32_t margin = 2;
        const uint32_t cropW = crop[2] - crop[0], cropH = crop[3] - crop[1];
        const uint32_t w = cropW + 2 * margin, h = cropH + 2 * margin;
        for (int i = 0; i < 4; i++) generation = (generation ^ static_cast<uint64_t>(crop[i])) * 1099511628211ull;
        // perf: quantize variable-blur capture backings to 128px and grow in place so
        // animating drawers/sheets reuse one texture instead of reallocating every 1px resize.
        const uint32_t maxW = sourceWidth + 2 * margin;
        const uint32_t maxH = sourceHeight + 2 * margin;
        const uint32_t wantW = std::min(maxW, (w + 127u) & ~127u);
        const uint32_t wantH = std::min(maxH, (h + 127u) & ~127u);
        const bool needAlloc = !slot.capture || slot.captureWidth || slot.under.width < w ||
                               slot.under.height < h || slot.under.width > maxW || slot.under.height > maxH;
        const auto clearCapture = [&] {
            WGPURenderPassColorAttachment attachment = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
            attachment.view = slot.captureView;
            attachment.loadOp = WGPULoadOp_Clear;
            attachment.storeOp = WGPUStoreOp_Store;
            attachment.clearValue = {0, 0, 0, 0};
            WGPURenderPassDescriptor pass = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
            pass.colorAttachmentCount = 1;
            pass.colorAttachments = &attachment;
            WGPURenderPassEncoder cleared = procs_.commandEncoderBeginRenderPass(encoder, &pass);
            procs_.renderPassEncoderEnd(cleared);
            procs_.renderPassEncoderRelease(cleared);
        };
        if (needAlloc) {
            const uint32_t allocW = std::min(maxW, std::max(wantW, slot.capture && !slot.captureWidth ? slot.under.width : 0u));
            const uint32_t allocH = std::min(maxH, std::max(wantH, slot.capture && !slot.captureWidth ? slot.under.height : 0u));
            // perf: keep slot.under.pyramids across capture resizes — pyramid targets are
            // keyed by quantized dimensions and rebuild in place when generation moves.
            for (GlassBackdrop::Pyramid& pyramid : slot.under.pyramids) pyramid.generation = generation - 1;
            if (slot.captureView) procs_.textureViewRelease(slot.captureView);
            glass_.retireTexture(slot.capture);
            WGPUTextureDescriptor descriptor = WGPU_TEXTURE_DESCRIPTOR_INIT;
            descriptor.size = {allocW, allocH, 1};
            descriptor.format = format_;
            descriptor.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding |
                               WGPUTextureUsage_CopyDst;
            slot.capture = procs_.deviceCreateTexture(device_, &descriptor);
            slot.captureView = procs_.textureCreateView(slot.capture, nullptr);
            slot.captureWidth = slot.captureHeight = 0;
            slot.captureContentW = slot.captureContentH = 0;
            slot.under.width = allocW;
            slot.under.height = allocH;
            slot.under.generation = generation - 1;
            // perf: every copy replaces the interior and leaves the margin alone.
            // clearing it only on allocation or interior shrink saves a pass per scroll frame.
            clearCapture();
        }
        if (slot.under.generation != generation) {
            if (!needAlloc && (cropW < slot.captureContentW || cropH < slot.captureContentH)) {
                clearCapture();
            }
            WGPUTexelCopyTextureInfo source = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
            source.texture = under;
            source.origin = {static_cast<uint32_t>(crop[0] - underX), static_cast<uint32_t>(crop[1] - underY), 0};
            WGPUTexelCopyTextureInfo destination = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
            destination.texture = slot.capture;
            destination.origin = {margin, margin, 0};
            const WGPUExtent3D extent = {cropW, cropH, 1};
            procs_.commandEncoderCopyTextureToTexture(encoder, &source, &destination, &extent);
            slot.captureContentW = cropW;
            slot.captureContentH = cropH;
        }
        slot.under.view = slot.captureView;
        slot.under.generation = generation;
        const double* maskValues = material.variable.data() + kVariableMaskValues;
        const bool maskFill = material.variable[kVariableMaskFill] != 0;
        if (!slot.mask || slot.maskFill != maskFill ||
            !std::equal(maskValues, maskValues + 384, slot.maskValues.begin())) {
            if (!slot.mask) {
                WGPUTextureDescriptor descriptor = WGPU_TEXTURE_DESCRIPTOR_INIT;
                descriptor.size = {1, 384, 1};
                descriptor.format = WGPUTextureFormat_RGBA8Unorm;
                descriptor.usage = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst;
                slot.mask = procs_.deviceCreateTexture(device_, &descriptor);
                slot.maskView = procs_.textureCreateView(slot.mask, nullptr);
            }
            std::copy(maskValues, maskValues + 384, slot.maskValues.begin());
            slot.maskFill = maskFill;
            std::array<uint8_t, 384 * 4> rgba{};
            for (int i = 0; i < 384; i++) {
                rgba[i * 4] = static_cast<uint8_t>(std::round(maskValues[i] * 255));
                rgba[i * 4 + 1] = maskFill ? rgba[i * 4] : 255;
                rgba[i * 4 + 3] = 255;
            }
            WGPUTexelCopyTextureInfo destination = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
            destination.texture = slot.mask;
            WGPUTexelCopyBufferLayout layout = WGPU_TEXEL_COPY_BUFFER_LAYOUT_INIT;
            layout.bytesPerRow = 4;
            layout.rowsPerImage = 384;
            const WGPUExtent3D extent = {1, 384, 1};
            procs_.queueWriteTexture(queue_, &destination, rgba.data(), rgba.size(), &layout, &extent);
        }
        double bounds[4];
        std::copy(clip, clip + 4, bounds);
        shift(variableMatrix_, bounds, into);
        glass_.variableBlur(encoder, into.view, into.width, into.height, variableInput_.data(), variableMatrix_,
                            bounds, slot.under, margin, slot.maskView);
        slot.under.view = nullptr;
    }

    // the glass's packed input for this tick, in input_, and how it draws; false when it packs nothing
    bool pose(const GlassMaterial& material, const double* fields, const double* affine, const double* clip,
              uint32_t width, uint32_t height, GlassDraw& draw) {
        using namespace peach_glass_input;
        double v[kUIKitValues], box[4];
        poseMaterial(material, fields, v, box);
        const double d = material.dpr;
        const double matrix[9] = {affine[0] * d, affine[1] * d, affine[2], affine[3] * d, affine[4] * d,
                                  affine[5], 0, 0, 1};
        input_.fill(0);
        const UIKitPack packed = packUIKit(
                v, box[0], box[1], box[2], box[3], matrix, d, static_cast<int>(width), static_cast<int>(height),
                [](const UIKitFrame&, bool) { return UIKitBackdrop::kLevel; }, input_.data());
        if (packed != UIKitPack::kPacked) return false;
        input_[kInRenderDpr] = d;
        draw.in = input_.data();
        std::copy(matrix, matrix + 6, draw.matrix);
        std::copy(clip, clip + 4, draw.clip);
        return true;
    }

    SharedBackdrop& backdropAt(size_t index) {
        if (backdrops_.size() <= index) backdrops_.resize(index + 1);
        return backdrops_[index];
    }

    Slot& at(size_t ordinal) {
        if (slots_.size() <= ordinal) slots_.resize(ordinal + 1);
        return slots_[ordinal];
    }

    // `area`'s size (left, top, right, bottom) of pixels from one corner in `from` to another in `to`
    void copy(WGPUCommandEncoder encoder, WGPUTexture from, uint32_t fromX, uint32_t fromY, WGPUTexture to,
              uint32_t toX, uint32_t toY, const int* area) {
        WGPUTexelCopyTextureInfo source = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
        source.texture = from;
        source.origin = {fromX, fromY, 0};
        WGPUTexelCopyTextureInfo destination = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
        destination.texture = to;
        destination.origin = {toX, toY, 0};
        const WGPUExtent3D extent = {static_cast<uint32_t>(area[2] - area[0]), static_cast<uint32_t>(area[3] - area[1]), 1};
        procs_.commandEncoderCopyTextureToTexture(encoder, &source, &destination, &extent);
    }

    void releaseSlot(Slot& slot, bool destroy = false) {
        glass_.release(slot.under, destroy);
        if (slot.captureView) procs_.textureViewRelease(slot.captureView);
        glass_.retireTexture(slot.capture, destroy);
        if (slot.maskView) procs_.textureViewRelease(slot.maskView);
        glass_.retireTexture(slot.mask, destroy);
        slot = Slot{};
    }

    const Procs& procs_;
    WGPUDevice device_;
    WGPUQueue queue_ = nullptr;
    WGPUTextureFormat format_;
    GlassProgram<Procs> glass_;
    std::vector<SharedBackdrop> backdrops_;
    std::vector<Slot> slots_;
    // each capture layer drawn so far this frame, by its id, at its slot
    std::map<uint32_t, size_t> captured_;
    std::array<double, peach_glass_input::kInCapacity> input_{};
    std::array<double, kVariableBlurInput> variableInput_{};
    double variableMatrix_[6] = {};
};

}  // namespace peach_composite

#endif  // PEACH_COMPOSITE_GLASS_ROWS_H_
