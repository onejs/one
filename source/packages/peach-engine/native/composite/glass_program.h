#ifndef PEACH_COMPOSITE_GLASS_PROGRAM_H_
#define PEACH_COMPOSITE_GLASS_PROGRAM_H_

#include <webgpu/webgpu.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "glass_input.h"

// the uikit glass material as the render thread draws it (plans/peach/perf/gpu-render-server-mac-
// thread.md, stage R4): native/paint/glass_material.h's skia runtime effects ported to wgsl with
// the same operations, so a glass draws the walk's pixels from the same packed input. a level's
// backdrop (the composite under it) is captured and reduced into its blur pyramid once per change
// of that backdrop; each glass draws from the pyramid every display tick in its current shape.
// portable against webgpu.h like frame_program.h, so the browser compositor worker compiles the
// same programs.
namespace peach_composite {

struct UniformLayout {
    struct Uniform {
        std::string name;
        int offset;
        int floats;
    };
    std::vector<Uniform> uniforms;
    // wgsl: one private variable per uniform, and the statements loading them from the block
    std::string declarations, loader;
    int floats = 0;
    int offsetOf(const char* name) const;
};
// a skia runtime effect's uniform declarations in its tight layout
UniformLayout parseUniforms(const std::string& declarations);

enum class GlassEffect { kMaterial, kTint, kHighlight, kGlow, kCapture, kDownsample, kUnion, kKernel, kWarp, kVariableBlur };
enum class GlassShape { kSingle, kGroup };
constexpr int kGlassShapes = 2;
constexpr int kGlassEffects = 10;

struct GlassSource {
    std::string wgsl;
    UniformLayout layout;
};
GlassSource glassSource(GlassEffect effect, GlassShape shape);

struct FieldKernel {
    std::array<float, 16> offsets{};
    std::array<float, 8> weights{};
    bool downsample = false;
};
FieldKernel fieldDownsampleKernel(int factor, int axis);
FieldKernel fieldNarrowKernel(float variance, int axis);

// the eight vec4s ahead of each pass's uniforms (glass_program.cpp kPrelude)
struct GlassGeometry {
    float rect[4] = {};
    float matrix[6] = {1, 0, 0, 0, 1, 0};
    // the viewport scale: 2 / width, -2 / height
    float target[2] = {};
    float invA[2] = {}, invB[2] = {}, invC[2] = {};
    float unused0[2] = {};
    float dstOrigin[2] = {};
    float sizeC[2] = {};
    float field[3] = {};
    float unused1[5] = {};
};
static_assert(sizeof(GlassGeometry) == 32 * sizeof(float), "the prelude's eight vec4s");
constexpr int kGlassBlockFloats = 384;
constexpr uint64_t kGlassBlockBytes = kGlassBlockFloats * sizeof(float);
constexpr int kGlassUniformFloats = kGlassBlockFloats - 32;

struct GlassExtent {
    double right = 0, bottom = 0;
    int depth = 0;
};

// the composite under a presentation level, which its glass reads. the caller owns the texture
// and bumps `generation` whenever its pixels change; the pyramids are the program's
struct GlassBackdrop {
    WGPUTextureView view = nullptr;
    uint32_t width = 0, height = 0;
    uint64_t generation = 0;

    struct Pyramid {
        double factor = 0, tap = 0, x = 0, y = 0;
        int width = 0, height = 0, depth = 0, atlasWidth = 0, atlasHeight = 0;
        uint64_t generation = 0;
        uint64_t lastSubmit = 0;
        double rects[peach_glass_input::kMaxLevels * 4] = {};
        // `twice` holds level 0 at double its size while a texel spans more than four pixels
        WGPUTexture level0 = nullptr, atlas = nullptr, twice = nullptr;
        WGPUTextureView level0View = nullptr, atlasView = nullptr, twiceView = nullptr;
        std::vector<WGPUTexture> levels;
        std::vector<WGPUTextureView> levelViews;
    };
    std::vector<Pyramid> pyramids;
};

// a variable blur's input, as native/paint/glass_material.h VariableBlur reads it: the capture
// (x, y, factor, tap) and its size, the drawn rect in local units, then the shader's uniforms from
// uvA through the color matrix. the radius mask binds as a texture
constexpr int kVariableBlurCapture = 0;
constexpr int kVariableBlurCaptureSize = 4;
constexpr int kVariableBlurRect = 6;
constexpr int kVariableBlurUniforms = 10;
constexpr int kVariableBlurInput = 47;

// one glass: the packed input (peach_glass_input), the canvas matrix it was packed under, from
// points to target pixels (a, b, tx, c, d, ty), and the device clip it draws within
struct GlassDraw {
    const double* in = nullptr;
    double matrix[6] = {1, 0, 0, 0, 1, 0};
    double clip[4] = {};
};

template <class Procs>
class GlassProgram {
 public:
    GlassProgram(const Procs& procs, WGPUDevice device, WGPUTextureFormat target)
        : procs_(procs), device_(device), target_(target), cache_(sharedFor(procs, device)) {
        procs_.deviceAddRef(device_);
        queue_ = procs_.deviceGetQueue(device_);
    }

    ~GlassProgram() {
        clearBindGroups();
        for (WGPUBindGroup group : groups_) procs_.bindGroupRelease(group);
        fields_.clear();
        for (PooledField& entry : fieldPool_) {
            procs_.textureViewRelease(entry.view);
            procs_.textureRelease(entry.texture);
        }
        fieldPool_.clear();
        for (PooledPyramidTex& entry : pyramidPool_) {
            procs_.textureViewRelease(entry.view);
            procs_.textureRelease(entry.texture);
        }
        pyramidPool_.clear();
        pyramidPoolBytes_ = 0;
        if (scratchView_) procs_.textureViewRelease(scratchView_);
        if (scratch_) procs_.textureRelease(scratch_);
        if (boxView_) procs_.textureViewRelease(boxView_);
        if (box_) procs_.textureRelease(box_);
        for (WGPUTexture texture : retired_) procs_.textureRelease(texture);
        retired_.clear();
        if (dummyView_) procs_.textureViewRelease(dummyView_);
        if (dummy_) procs_.textureRelease(dummy_);
        if (sampler_) procs_.samplerRelease(sampler_);
        for (WGPUBuffer chunk : chunks_) procs_.bufferRelease(chunk);
        cache_.reset();
        procs_.queueRelease(queue_);
        procs_.deviceRelease(device_);
    }
    GlassProgram(const GlassProgram&) = delete;
    GlassProgram& operator=(const GlassProgram&) = delete;

    // perf: on WebKit, wgpuTextureRelease alone leaves GPU textures pinned until
    // JSC GC. defer textureDestroy until afterSubmit() runs strictly after queue
    // submission, so multi-encode batches on one encoder never destroy a texture in use.
    void retireTexture(WGPUTexture texture, bool destroyNow = false) {
        if (!texture) return;
        if (destroyNow) {
            procs_.textureDestroy(texture);
            procs_.textureRelease(texture);
        } else {
            retired_.push_back(texture);
        }
    }

    // destroys every texture retired during the submitted command batch
    void afterSubmit() {
        ++submitSeq_;
        for (WGPUTexture texture : retired_) {
            procs_.textureDestroy(texture);
            procs_.textureRelease(texture);
        }
        retired_.clear();
    }

    // writes the uniforms every glass encoded since the last flush; the caller flushes once
    // per frame, before it submits what they encoded
    void flush() {
        for (int at = 0; at * kChunkBlocks < blocks_; at++) {
            const int count = std::min(kChunkBlocks, blocks_ - at * kChunkBlocks);
            procs_.queueWriteBuffer(queue_, chunks_[at], 0, staging_.data() + at * kChunkBlocks * kGlassBlockFloats,
                                    count * kGlassBlockBytes);
        }
        blocks_ = 0;
        for (auto it = bindGroups_.begin(); it != bindGroups_.end();) {
            if (!it->second.used) {
                procs_.bindGroupRelease(it->second.group);
                it = bindGroups_.erase(it);
            } else {
                it->second.used = false;
                ++it;
            }
        }
        for (auto it = fieldPool_.begin(); it != fieldPool_.end();) {
            if (it->busy || it->used) {
                it->used = false;
                it->idle = 0;
                ++it;
            } else if (++it->idle >= kFieldPoolIdle) {
                forgetBindGroups(it->view);
                procs_.textureViewRelease(it->view);
                procs_.textureDestroy(it->texture);
                procs_.textureRelease(it->texture);
                it = fieldPool_.erase(it);
            } else {
                ++it;
            }
        }
        for (auto it = pyramidPool_.begin(); it != pyramidPool_.end();) {
            if (it->retiredAt != submitSeq_ && ++it->idle >= kPyramidPoolIdle) {
                forgetBindGroups(it->view);
                procs_.textureViewRelease(it->view);
                procs_.textureDestroy(it->texture);
                procs_.textureRelease(it->texture);
                pyramidPoolBytes_ -= static_cast<size_t>(it->width) * it->height * 4;
                it = pyramidPool_.erase(it);
            } else {
                ++it;
            }
        }
    }

    // what a backdrop's pyramids hold goes with it
    void release(GlassBackdrop& backdrop, bool destroy = false) {
        for (GlassBackdrop::Pyramid& pyramid : backdrop.pyramids) releasePyramid(pyramid, destroy);
        backdrop.pyramids.clear();
    }

    // releases cached SDF fields, field pool textures, and scratch copies on memory pressure or resize
    void trim(bool destroy = false) {
        fields_.clear();
        for (PooledField& entry : fieldPool_) {
            forgetBindGroups(entry.view);
            procs_.textureViewRelease(entry.view);
            retireTexture(entry.texture, destroy);
        }
        fieldPool_.clear();
        for (PooledPyramidTex& entry : pyramidPool_) {
            forgetBindGroups(entry.view);
            procs_.textureViewRelease(entry.view);
            retireTexture(entry.texture, destroy);
        }
        pyramidPool_.clear();
        pyramidPoolBytes_ = 0;
        if (scratchView_) {
            forgetBindGroups(scratchView_);
            procs_.textureViewRelease(scratchView_);
            scratchView_ = nullptr;
        }
        if (scratch_) {
            retireTexture(scratch_, destroy);
            scratch_ = nullptr;
        }
        scratchW_ = scratchH_ = 0;
        if (boxView_) {
            forgetBindGroups(boxView_);
            procs_.textureViewRelease(boxView_);
            boxView_ = nullptr;
        }
        if (box_) {
            retireTexture(box_, destroy);
            box_ = nullptr;
        }
        boxW_ = boxH_ = 0;
        if (destroy) afterSubmit();
    }

    // the uniform layout of `effect` for `shape`, where the packer reads its offsets
    const UniformLayout& layout(GlassEffect effect, GlassShape shape) {
        return source(effect, shape).layout;
    }

    // the furthest sample beyond the drawn area in device pixels, and how many levels it reads
    bool backdropSpec(const GlassDraw& glass, double& halo, int& depth) {
        using namespace peach_glass_input;
        const double* in = glass.in;
        if (in[kInShapeArrow] != 0) return false;
        const int w0 = static_cast<int>(in[kInLevel0Size]);
        const int h0 = static_cast<int>(in[kInLevel0Size + 1]);
        if (w0 <= 0 || h0 <= 0) return false;
        const GlassShape shape = in[kInGrouped] != 0 ? GlassShape::kGroup : GlassShape::kSingle;
        const int expand = shape == GlassShape::kSingle && !in[kInShapeCorners] ? 4 : 0;
        int counts[5];
        int total = 0;
        for (int i = 0; i < 5; i++) total += counts[i] = static_cast<int>(in[kInCounts + i]);
        const int outerCount = static_cast<int>(in[kInOuterCount]);
        const int glowCount = static_cast<int>(in[kInGlowCount]);
        if (total + outerCount + (glowCount ? glowCount + 18 : 0) > kInGlowCount - kInValues) return false;
        const UniformLayout& material = layout(GlassEffect::kMaterial, shape);
        constexpr int kHead = kMaxLevels * 4 + 1;
        if (counts[0] + kHead + expand != material.floats) return false;
        const double* values = in + kInValues;
        const int cornersOffset = expand ? material.offsetOf("cornerRadii") - kHead : -1;
        const int radiusOffset = expand ? material.offsetOf("radius") - kHead : -1;
        const auto parameter = [&](const char* name, int component = 0) {
            const int idx = material.offsetOf(name) + component - kHead;
            if (!expand) return static_cast<double>(static_cast<float>(values[idx]));
            if (idx < cornersOffset) return static_cast<double>(static_cast<float>(values[idx]));
            if (idx < cornersOffset + 4) return static_cast<double>(static_cast<float>(values[radiusOffset]));
            return static_cast<double>(static_cast<float>(values[idx - 4]));
        };
        const double factor = in[kInCapture + 2];
        depth = sampledDepthFor(materialRadiusBound(parameter));
        const double shift = std::max({std::abs(parameter("refr")), std::abs(parameter("refr", 2)),
                                       std::abs(parameter("bleed"))});
        const double* m = glass.matrix;
        const double scale = std::max(std::abs(m[0]) + std::abs(m[1]), std::abs(m[3]) + std::abs(m[4]));
        // refraction, capture, 4.43-texel reduction taps and bilinear sampling at the deepest level
        halo = shift * scale + 4.0 + (depth <= 1 ? factor : 5.5 * factor * (1 << (depth - 1)));
        return factor > 0;
    }

    // encodes `glass` over what `target` (width by height, the program's target format, usable as
    // a copy source) already holds, reading `backdrop`, which it brings current first. false for
    // an input this program does not draw: a popover arrow
    bool encode(WGPUCommandEncoder encoder, WGPUTexture target, WGPUTextureView targetView,
                uint32_t width, uint32_t height, const GlassDraw& glass, GlassBackdrop& backdrop,
                const GlassExtent& extent) {
        using namespace peach_glass_input;
        const double* in = glass.in;
        if (in[kInShapeArrow] != 0 || !backdrop.view) return false;
        const int w0 = static_cast<int>(in[kInLevel0Size]);
        const int h0 = static_cast<int>(in[kInLevel0Size + 1]);
        if (w0 <= 0 || h0 <= 0) return false;
        const GlassShape shape = in[kInGrouped] != 0 ? GlassShape::kGroup : GlassShape::kSingle;
        const int expand = shape == GlassShape::kSingle && !in[kInShapeCorners] ? 4 : 0;
        int counts[5];
        int total = 0;
        for (int i = 0; i < 5; i++) total += counts[i] = static_cast<int>(in[kInCounts + i]);
        const int outerCount = static_cast<int>(in[kInOuterCount]);
        const int glowCount = static_cast<int>(in[kInGlowCount]);
        if (total + outerCount + (glowCount ? glowCount + 18 : 0) > kInGlowCount - kInValues) return false;
        const double* values = in + kInValues;
        const UniformLayout& material = layout(GlassEffect::kMaterial, shape);
        constexpr int kHead = kMaxLevels * 4 + 1;
        if (counts[0] + kHead + expand != material.floats) return false;
        // skia omits cornerRadii when all four are equal. the gpu uses one layout.
        const auto pack = [&](const UniformLayout& layout, const double* src, int head) {
            std::vector<double> dst;
            dst.reserve(layout.floats);
            dst.resize(head);
            if (expand) {
                const int corners = layout.offsetOf("cornerRadii") - head;
                dst.insert(dst.end(), src, src + corners);
                dst.insert(dst.end(), 4, src[layout.offsetOf("radius") - head]);
                src += corners;
            }
            dst.insert(dst.end(), src, src + (layout.floats - dst.size()));
            return dst;
        };
        auto uniforms = pack(material, values, kHead);
        const auto parameter = [&](const char* name, int component = 0) {
            return static_cast<double>(static_cast<float>(uniforms[material.offsetOf(name) + component]));
        };

        open(encoder);
        bool drawn = false;
        do {
            const Field* field = nullptr;
            if (in[kInGrouped] == 2) {
                if (parameter("groupCount") != 2 || parameter("groupSpacing") != 0) break;
                field = sampledField(in, parameter);
                if (!field) break;
            }
            const double* capture = in + kInCapture;
            const int depth = extent.depth;
            // perf: trim the shared scroll backdrop to its readers. exact halves keep the texel
            // grid and normalized coordinates unchanged through every reduction and atlas lookup.
            const auto span = [&](uint32_t size, double needed) {
                const int unit = 1 << (std::max(depth, 7) - 1);
                int n = (static_cast<int>(std::ceil(size / capture[2])) + unit - 1) & ~(unit - 1);
                while (n % (1 << depth) == 0 && 0.5 * n * capture[2] >= needed) n /= 2;
                return n;
            };
            const GlassBackdrop::Pyramid* pyramid = current(backdrop, capture[2], capture[3], depth,
                    span(backdrop.width, extent.right), span(backdrop.height, extent.bottom));

            // the lod clamp of the glass's own capture, whose chain halves to a texel, and its
            // uv over the shared pyramid's padded level0
            std::copy_n(pyramid->rects, kMaxLevels * 4, uniforms.begin());
            int chain = 1;
            for (int w = w0, h = h0; chain < kMaxLevels && (w > 1 || h > 1); chain++) {
                w = std::max(1, w / 2);
                h = std::max(1, h / 2);
            }
            uniforms[kHead - 1] = chain;
            double* uvA = uniforms.data() + material.offsetOf("uvA");
            double* uvB = uniforms.data() + material.offsetOf("uvB");
            const double sx = static_cast<double>(w0) / pyramid->width;
            const double sy = static_cast<double>(h0) / pyramid->height;
            uvA[0] *= sx;
            uvA[1] *= sy;
            uvA[2] *= sx;
            uvA[3] *= sy;
            uvB[0] = uvB[0] * sx + capture[0] / (pyramid->width * capture[2]);
            uvB[1] = uvB[1] * sy + capture[1] / (pyramid->height * capture[2]);

            int clip[4];
            if (!deviceClip(glass, in + kInMaterialRect, width, height, clip)) {
                drawn = true;
                break;
            }
            GlassGeometry g = geometry(glass, in + kInMaterialRect, width, height);
            g.invA[0] = 1.0f / pyramid->width;
            g.invA[1] = 1.0f / pyramid->height;
            g.invB[0] = 1.0f / static_cast<float>(pyramid->atlasWidth);
            g.invB[1] = 1.0f / static_cast<float>(pyramid->atlasHeight);
            fieldGeometry(field, g);
            draw(targetView, GlassEffect::kMaterial, shape, target_, Blend::kSourceOver, g, uniforms.data(),
                 static_cast<int>(uniforms.size()), pyramid->level0View, pyramid->atlasView,
                 field ? field->view : nullptr, clip, false);

            values += counts[0];
            const auto layer = [&](GlassEffect effect, const double* shader, int shaderCount, int blenderCount) {
                const UniformLayout& l = layout(effect, shape);
                if (l.offsetOf("m") != shaderCount + expand || shaderCount + expand + blenderCount != l.floats)
                    return false;
                int area[4];
                if (!deviceClip(glass, in + kInLayerRect, width, height, area)) return true;
                auto all = pack(l, shader, 0);
                GlassGeometry lg = geometry(glass, in + kInLayerRect, width, height);
                fieldGeometry(field, lg);
                lg.dstOrigin[0] = static_cast<float>(area[0]);
                lg.dstOrigin[1] = static_cast<float>(area[1]);
                WGPUTextureView dst = copyDestination(target, area);
                draw(targetView, effect, shape, target_, Blend::kReplace, lg, all.data(),
                     static_cast<int>(all.size()), dst, nullptr, field ? field->view : nullptr, area, false);
                return true;
            };
            if (in[kInTint] != 0 &&
                !layer(GlassEffect::kTint, values, counts[1], counts[2]))
                break;
            values += counts[1] + counts[2];
            if (counts[3] != 0 &&
                !layer(GlassEffect::kHighlight, values, counts[3], counts[4]))
                break;
            if (glowCount != 0) {
                const double* glow = in + kInValues + total + outerCount;
                if (!layer(GlassEffect::kGlow, glow, glowCount, 18)) break;
            }
            drawn = true;
        } while (false);
        close();
        return drawn;
    }

    // the target pixels `glass` can draw (left, top, right, bottom): its material and its layers
    static bool drawnArea(const GlassDraw& glass, uint32_t width, uint32_t height, int* out) {
        using namespace peach_glass_input;
        int material[4], layers[4];
        const bool a = deviceClip(glass, glass.in + kInMaterialRect, width, height, material);
        const bool b = deviceClip(glass, glass.in + kInLayerRect, width, height, layers);
        if (!a && !b) return false;
        for (int i = 0; i < 4; i++)
            out[i] = !b ? material[i] : !a ? layers[i] : i < 2 ? std::min(material[i], layers[i]) : std::max(material[i], layers[i]);
        return true;
    }

    // a variable blur (VariableBlur::draw) of `backdrop`, whose view holds the captured region
    // with a transparent margin of `margin` pixels, drawn over `targetView` at `matrix` (local
    // units to target pixels: a, b, tx, c, d, ty) within `clip`; `mask` is its 1 by 384 radius mask
    void variableBlur(WGPUCommandEncoder encoder, WGPUTextureView targetView, uint32_t width, uint32_t height,
                      const double* in, const double* matrix, const double* clip, GlassBackdrop& backdrop,
                      uint32_t margin, WGPUTextureView mask) {
        const int w0 = static_cast<int>(in[kVariableBlurCaptureSize]);
        const int h0 = static_cast<int>(in[kVariableBlurCaptureSize + 1]);
        const double inFactor = in[kVariableBlurCapture + 2];
        if (w0 <= 0 || h0 <= 0 || !(inFactor > 0) || !backdrop.view) return;
        const double* u = in + kVariableBlurUniforms;
        // u[8], u[9]: radius and fill radius; u[10..12]: fillDarken, fillLighten, fillNormal. a pure
        // normal-fill replay layer uses ios's 0.25 backdrop scale (factor 4)
        const bool fillOn = std::fabs(u[10]) + std::fabs(u[11]) + std::fabs(u[12]) > 0;
        const bool baseOn = u[12] < 1.0;
        const double divisor = (!baseOn && fillOn && inFactor == 2) ? 2.0 : 1.0;
        const double factor = inFactor * divisor;
        const double radius = u[8] / divisor;
        const double fillRadius = u[9] / divisor;
        const double radiusBound = (baseOn && fillOn) ? std::max(std::fabs(radius), std::fabs(fillRadius))
                                   : fillOn           ? std::fabs(fillRadius)
                                                      : std::fabs(radius);
        const int sampledDepth = peach_glass_input::sampledDepthFor(radiusBound);
        const int step = 1 << std::max(0, sampledDepth - 1);
        const int pad = 4 * (step - 1);
        const int maxW = std::max(1, static_cast<int>(std::ceil(w0 / divisor)));
        const int maxH = std::max(1, static_cast<int>(std::ceil(h0 / divisor)));
        const int needW = static_cast<int>(std::ceil((backdrop.width - 2 * margin) / factor)) + pad;
        const int needH = static_cast<int>(std::ceil((backdrop.height - 2 * margin) / factor)) + pad;
        // perf: quantize variable-blur pyramid dimensions to 128px (or step if larger) so
        // animating drawers/sheets do not reallocate 6 pyramid textures every 32px of motion.
        const int unit = std::max(step, 128);
        const int w = std::min(maxW, std::max(step, (needW + unit - 1) & ~(unit - 1)));
        const int h = std::min(maxH, std::max(step, (needH + unit - 1) & ~(unit - 1)));
        const double tap = divisor > 1 ? std::sqrt(std::max(0.0, std::min(2 - 4 / factor, 1.0)))
                                       : in[kVariableBlurCapture + 3];
        open(encoder);
        const GlassBackdrop::Pyramid* pyramid =
                current(backdrop, factor, tap, sampledDepth, w, h, margin + in[kVariableBlurCapture],
                        margin + in[kVariableBlurCapture + 1]);
        std::vector<double> uniforms(pyramid->rects, pyramid->rects + peach_glass_input::kMaxLevels * 4);
        uniforms.push_back(pyramid->depth);
        const size_t base = uniforms.size();
        uniforms.insert(uniforms.end(), u, u + (kVariableBlurInput - kVariableBlurUniforms));
        const double sx = static_cast<double>(w0) / (w * divisor);
        const double sy = static_cast<double>(h0) / (h * divisor);
        for (int i = 0; i < 6; i++) uniforms[base + i] *= i % 2 ? sy : sx;
        uniforms[base + 8] = radius;
        uniforms[base + 9] = fillRadius;
        GlassDraw posed;
        std::copy(matrix, matrix + 6, posed.matrix);
        std::copy(clip, clip + 4, posed.clip);
        int scissor[4];
        if (deviceClip(posed, in + kVariableBlurRect, width, height, scissor)) {
            GlassGeometry g = geometry(posed, in + kVariableBlurRect, width, height);
            g.invA[0] = 1.0f / pyramid->width;
            g.invA[1] = 1.0f / pyramid->height;
            g.invB[0] = 1.0f / static_cast<float>(pyramid->atlasWidth);
            g.invB[1] = 1.0f / static_cast<float>(pyramid->atlasHeight);
            draw(targetView, GlassEffect::kVariableBlur, GlassShape::kSingle, target_, Blend::kSourceOver, g,
                 uniforms.data(), static_cast<int>(uniforms.size()), pyramid->level0View, pyramid->atlasView,
                 mask, scissor, false);
        }
        close();
    }

    // a displacement group (SdfDisplacementDraw): `content`, which the group's rows drew into a
    // target-sized texture (a copy source) at `affine` (content pixels to target pixels: a, b, tx, c, d, ty), warped
    // through the union field of two shapes and drawn over `targetView` within `clip` (left, top,
    // right, bottom). `values` are _sdfDisplacement's: first x, y, w, h, radius, second x, y, w, h,
    // radius, height, amount and gaussian radius, in points from the content's origin, and the
    // content is contentWidth by contentHeight pixels at `dpr`
    void displace(WGPUCommandEncoder encoder, WGPUTextureView targetView, uint32_t width, uint32_t height,
                  WGPUTexture content, const double* values, double dpr, int contentWidth,
                  int contentHeight, const double* affine, const double* clip) {
        const float d = static_cast<float>(dpr);
        float in[13];
        for (int i = 0; i < 13; i++) in[i] = static_cast<float>(values[i]);
        const double margin = 3 * std::max(0.0, values[12]) * dpr + 2;
        const double left = std::floor(std::min(values[0], values[5]) * dpr - margin);
        const double top = std::floor(std::min(values[1], values[6]) * dpr - margin);
        const double right = std::ceil(std::max(values[0] + values[2], values[5] + values[7]) * dpr + margin);
        const double bottom = std::ceil(std::max(values[1] + values[3], values[6] + values[8]) * dpr + margin);
        float shapes[2][8];
        for (int i = 0; i < 2; i++) {
            const float* shape = in + i * 5;
            const float hx = shape[2] / 2, hy = shape[3] / 2;
            const float made[8] = {shape[0] + hx, shape[1] + hy, hx, hy, shape[4], 0, 0, 1 / d};
            std::copy(made, made + 8, shapes[i]);
        }
        double generated[18];
        for (int i = 0; i < 8; i++) {
            generated[i] = shapes[0][i];
            generated[8 + i] = shapes[1][i];
        }
        generated[16] = d;
        generated[17] = in[12] > 0 ? 2.799999952316284f * in[12] + 1 / d : -1;
        open(encoder);
        const Field* map = field(generated, left, top, static_cast<int>(std::max(1.0, right - left)),
                                         static_cast<int>(std::max(1.0, bottom - top)),
                                         std::max(0.0f, in[12]) * d, 1);
        GlassDraw placed;
        std::copy(affine, affine + 6, placed.matrix);
        std::copy(clip, clip + 4, placed.clip);
        const double rect[4] = {0, 0, static_cast<double>(contentWidth), static_cast<double>(contentHeight)};
        int scissor[4];
        if (map && deviceClip(placed, rect, width, height, scissor)) {
            // skia samples the content as its own image, so the warp reads a copy of the box's
            // pixels, whose size normalizes its coordinates the same way
            double l = 1e30, t = 1e30, r = -1e30, b = -1e30;
            for (int i = 0; i < 4; i++) {
                const double x = i & 1 ? contentWidth : 0, y = i & 2 ? contentHeight : 0;
                const double dx = affine[0] * x + affine[1] * y + affine[2];
                const double dy = affine[3] * x + affine[4] * y + affine[5];
                l = std::min(l, dx);
                t = std::min(t, dy);
                r = std::max(r, dx);
                b = std::max(b, dy);
            }
            const int ox = static_cast<int>(std::floor(l)), oy = static_cast<int>(std::floor(t));
            const uint32_t boxW = static_cast<uint32_t>(std::max(1.0, std::ceil(r) - ox));
            const uint32_t boxH = static_cast<uint32_t>(std::max(1.0, std::ceil(b) - oy));
            WGPUTextureView box = contentBox(content, ox, oy, boxW, boxH, width, height);
            const double uniforms[31] = {shapes[0][0], shapes[0][1], shapes[0][2], shapes[0][3], shapes[0][4],
                                         shapes[0][7], 1 / d, 0, 0, 1 / d, 0, 0, d, 0, 0, d, 0, 0,
                                         std::max(1e-6f, in[10]), 1, 0, 0, 1, 0, 0, in[11],
                                         affine[0], affine[3], affine[1], affine[4], affine[2] - ox};
            std::vector<double> all(uniforms, uniforms + 31);
            all.push_back(affine[5] - oy);
            all.push_back(contentWidth);
            all.push_back(contentHeight);
            GlassGeometry g = geometry(placed, rect, width, height);
            g.invA[0] = 1.0f / static_cast<float>(boxW);
            g.invA[1] = 1.0f / static_cast<float>(boxH);
            fieldGeometry(map, g);
            draw(targetView, GlassEffect::kWarp, GlassShape::kSingle, target_, Blend::kSourceOver, g, all.data(),
                 static_cast<int>(all.size()), box, nullptr, map->view, scissor, false);
        }
        close();
    }

 private:
    // uniform blocks per buffer; a frame takes as many buffers as its glasses need
    static constexpr int kChunkBlocks = 48;

    template <class Parameter>
    static double materialRadiusBound(const Parameter& parameter) {
        const double blurRadius = parameter("blurRadius");
        const double d0 = parameter("blurDist", 0), d1 = parameter("blurDist", 1);
        const double d2 = parameter("blurDist", 2), d3 = parameter("blurDist", 3);
        double radiusBound = 0;
        if (d0 <= d1 && d1 <= d2 && d2 <= d3) {
            double cur = parameter("blurAlpha", 0);
            radiusBound = std::max(0.0, cur * blurRadius);
            const double dists[4] = {d0, d1, d2, d3};
            for (int i = 0; i < 3; i++) {
                if (dists[i + 1] != dists[i]) {
                    cur -= parameter("blurAlpha", i + 1);
                    radiusBound = std::max(radiusBound, cur * blurRadius);
                }
            }
        } else {
            double alphaMagnitude = 0;
            for (int i = 0; i < 4; i++) alphaMagnitude += std::fabs(parameter("blurAlpha", i));
            radiusBound = alphaMagnitude * std::fabs(blurRadius);
        }
        if (parameter("fillOn") > 0) radiusBound = std::max(radiusBound, parameter("fill"));
        if (parameter("bleedMix", 2) != 0) radiusBound = std::max(radiusBound, parameter("bleed", 2));
        return radiusBound;
    }

    enum class Blend { kReplace, kSourceOver };

    struct Field {
        std::array<float, 24> key{};
        WGPUTexture texture = nullptr;
        WGPUTextureView view = nullptr;
        int width = 0, height = 0;
        // points to field texels: the image's inverted local matrix
        float scale = 1, tx = 0, ty = 0;
    };

    WGPUTexture texture(uint32_t w, uint32_t h, WGPUTextureFormat format, WGPUTextureUsage usage) {
        WGPUTextureDescriptor desc = WGPU_TEXTURE_DESCRIPTOR_INIT;
        desc.size = {w, h, 1};
        desc.format = format;
        desc.usage = usage;
        return procs_.deviceCreateTexture(device_, &desc);
    }
    WGPUTexture target(uint32_t w, uint32_t h, WGPUTextureFormat format) {
        return texture(w, h, format,
                       WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding |
                               WGPUTextureUsage_CopySrc | WGPUTextureUsage_CopyDst);
    }

    static uint64_t pipelineKey(GlassEffect effect, GlassShape shape, WGPUTextureFormat format, Blend blend) {
        return (static_cast<uint64_t>(format) << 16) | (static_cast<int>(effect) << 8) |
               (static_cast<int>(shape) << 4) | static_cast<int>(blend);
    }

    GlassSource& source(GlassEffect effect, GlassShape shape) {
        auto& value = cache_->sources[static_cast<int>(effect)][static_cast<int>(shape)];
        if (value.wgsl.empty()) value = glassSource(effect, shape);
        return value;
    }

    void prepareLayout() {
        WGPUBindGroupLayoutEntry entries[5];
        for (int i = 0; i < 5; i++) {
            entries[i] = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
            entries[i].binding = i;
            entries[i].visibility = WGPUShaderStage_Fragment;
        }
        entries[0].visibility = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment;
        entries[0].buffer.type = WGPUBufferBindingType_Uniform;
        entries[0].buffer.hasDynamicOffset = true;
        entries[0].buffer.minBindingSize = kGlassBlockBytes;
        for (int i = 1; i <= 3; i++) {
            entries[i].texture.sampleType = WGPUTextureSampleType_Float;
            entries[i].texture.viewDimension = WGPUTextureViewDimension_2D;
        }
        entries[4].sampler.type = WGPUSamplerBindingType_Filtering;
        WGPUBindGroupLayoutDescriptor layoutDesc = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
        layoutDesc.entryCount = 5;
        layoutDesc.entries = entries;
        cache_->layout = procs_.deviceCreateBindGroupLayout(device_, &layoutDesc);
        WGPUPipelineLayoutDescriptor pipelineLayoutDesc = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
        pipelineLayoutDesc.bindGroupLayoutCount = 1;
        pipelineLayoutDesc.bindGroupLayouts = &cache_->layout;
        cache_->pipelineLayout = procs_.deviceCreatePipelineLayout(device_, &pipelineLayoutDesc);
    }

    void prepareSampler() {
        WGPUSamplerDescriptor samplerDesc = WGPU_SAMPLER_DESCRIPTOR_INIT;
        samplerDesc.magFilter = WGPUFilterMode_Linear;
        samplerDesc.minFilter = WGPUFilterMode_Linear;
        sampler_ = procs_.deviceCreateSampler(device_, &samplerDesc);
    }

    void prepareDummyView() {
        dummy_ = texture(1, 1, WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_TextureBinding);
        dummyView_ = procs_.textureCreateView(dummy_, nullptr);
    }

    // builds the pipeline's descriptor and hands it to `make`, which creates it now or on dawn's workers
    template <class Make>
    void describe(GlassEffect effect, GlassShape shape, WGPUTextureFormat format, Blend blend, Make make) {
        if (!cache_->pipelineLayout) prepareLayout();
        WGPUShaderModule& module = cache_->modules[static_cast<int>(effect) * kGlassShapes + static_cast<int>(shape)];
        if (!module) {
            WGPUShaderSourceWGSL wgsl = WGPU_SHADER_SOURCE_WGSL_INIT;
            wgsl.code = {source(effect, shape).wgsl.c_str(), WGPU_STRLEN};
            WGPUShaderModuleDescriptor moduleDesc = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
            moduleDesc.nextInChain = &wgsl.chain;
            module = procs_.deviceCreateShaderModule(device_, &moduleDesc);
        }
        WGPUBlendState over = WGPU_BLEND_STATE_INIT;
        over.color = {WGPUBlendOperation_Add, WGPUBlendFactor_One, WGPUBlendFactor_OneMinusSrcAlpha};
        over.alpha = {WGPUBlendOperation_Add, WGPUBlendFactor_One, WGPUBlendFactor_OneMinusSrcAlpha};
        WGPUColorTargetState color = WGPU_COLOR_TARGET_STATE_INIT;
        color.format = format;
        color.blend = blend == Blend::kSourceOver ? &over : nullptr;
        WGPUFragmentState fragment = WGPU_FRAGMENT_STATE_INIT;
        fragment.module = module;
        fragment.entryPoint = {"fragmentMain", WGPU_STRLEN};
        fragment.targetCount = 1;
        fragment.targets = &color;
        WGPURenderPipelineDescriptor desc = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
        desc.label = {"peach-glass", WGPU_STRLEN};
        desc.layout = cache_->pipelineLayout;
        desc.vertex.module = module;
        desc.vertex.entryPoint = {"vertexMain", WGPU_STRLEN};
        desc.primitive.topology = WGPUPrimitiveTopology_TriangleStrip;
        desc.fragment = &fragment;
        make(desc);
    }

    WGPURenderPipeline pipeline(GlassEffect effect, GlassShape shape, WGPUTextureFormat format, Blend blend) {
        const uint64_t key = pipelineKey(effect, shape, format, blend);
        {
            std::lock_guard<std::mutex> lock(cache_->mu);
            auto found = cache_->pipelines.find(key);
            if (found != cache_->pipelines.end()) return found->second;
        }
        WGPURenderPipeline made = nullptr;
        describe(effect, shape, format, blend, [&](const WGPURenderPipelineDescriptor& desc) {
            made = procs_.deviceCreateRenderPipeline(device_, &desc);
        });
        std::lock_guard<std::mutex> lock(cache_->mu);
        auto [it, inserted] = cache_->pipelines.emplace(key, made);
        if (!inserted && made) procs_.renderPipelineRelease(made);
        return it->second;
    }

 public:
    // requests what is not built yet, holding at most `atOnce` in flight. true when every one is
    // requested.
    bool warm(bool all = true, int atOnce = std::numeric_limits<int>::max()) {
        bool complete = true;
        const auto request = [&](GlassEffect effect, GlassShape shape, WGPUTextureFormat format, Blend blend) {
            complete &= this->request(effect, shape, format, blend, atOnce);
        };
        for (GlassEffect effect : {GlassEffect::kCapture, GlassEffect::kDownsample})
            request(effect, GlassShape::kSingle, WGPUTextureFormat_RGBA8Unorm, Blend::kReplace);
        request(GlassEffect::kVariableBlur, GlassShape::kSingle, target_, Blend::kSourceOver);
        if (!all) {
            request(GlassEffect::kMaterial, GlassShape::kSingle, target_, Blend::kSourceOver);
            request(GlassEffect::kHighlight, GlassShape::kSingle, target_, Blend::kReplace);
            return complete;
        }
        for (GlassShape shape : {GlassShape::kSingle, GlassShape::kGroup}) {
            request(GlassEffect::kMaterial, shape, target_, Blend::kSourceOver);
            request(GlassEffect::kHighlight, shape, target_, Blend::kReplace);
            request(GlassEffect::kTint, shape, target_, Blend::kReplace);
        }
        request(GlassEffect::kGlow, GlassShape::kSingle, target_, Blend::kReplace);
        request(GlassEffect::kWarp, GlassShape::kSingle, target_, Blend::kSourceOver);
        for (GlassEffect effect : {GlassEffect::kUnion, GlassEffect::kKernel})
            request(effect, GlassShape::kSingle, WGPUTextureFormat_RGBA16Float, Blend::kReplace);
        return complete;
    }

 private:
    struct SharedCache {
        Procs procs;
        WGPUDevice device;
        std::mutex mu;
        WGPUBindGroupLayout layout = nullptr;
        WGPUPipelineLayout pipelineLayout = nullptr;
        GlassSource sources[kGlassEffects][kGlassShapes];
        std::map<int, WGPUShaderModule> modules;
        std::map<uint64_t, WGPURenderPipeline> pipelines;
        std::unordered_set<uint64_t> requested;
        int inFlight = 0;

        SharedCache(const Procs& procs, WGPUDevice device) : procs(procs), device(device) {
            procs.deviceAddRef(device);
        }
        ~SharedCache() {
            for (auto& [key, pipeline] : pipelines) procs.renderPipelineRelease(pipeline);
            for (auto& [key, module] : modules) procs.shaderModuleRelease(module);
            if (pipelineLayout) procs.pipelineLayoutRelease(pipelineLayout);
            if (layout) procs.bindGroupLayoutRelease(layout);
            procs.deviceRelease(device);
        }
    };

    static std::shared_ptr<SharedCache> sharedFor(const Procs& procs, WGPUDevice device) {
        static std::mutex mu;
        static std::unordered_map<WGPUDevice, std::weak_ptr<SharedCache>> byDevice;
        std::lock_guard<std::mutex> lock(mu);
        if (auto it = byDevice.find(device); it != byDevice.end()) {
            if (auto existing = it->second.lock()) return existing;
        }
        auto created = std::make_shared<SharedCache>(procs, device);
        byDevice[device] = created;
        return created;
    }

    struct Pending {
        uint64_t key;
        std::weak_ptr<SharedCache> cache;
        Procs procs;
    };

    bool request(GlassEffect effect, GlassShape shape, WGPUTextureFormat format, Blend blend, int atOnce) {
        const uint64_t key = pipelineKey(effect, shape, format, blend);
        {
            std::lock_guard<std::mutex> lock(cache_->mu);
            if (cache_->pipelines.count(key) || cache_->requested.count(key)) return true;
            if (cache_->inFlight >= atOnce) return false;
            cache_->requested.insert(key);
            ++cache_->inFlight;
        }
        describe(effect, shape, format, blend, [&](const WGPURenderPipelineDescriptor& desc) {
            WGPUCreateRenderPipelineAsyncCallbackInfo callback = WGPU_CREATE_RENDER_PIPELINE_ASYNC_CALLBACK_INFO_INIT;
            callback.mode = WGPUCallbackMode_AllowSpontaneous;
            callback.callback = [](WGPUCreatePipelineAsyncStatus status, WGPURenderPipeline made, WGPUStringView,
                                   void* data, void*) {
                std::unique_ptr<Pending> pending(static_cast<Pending*>(data));
                if (auto cache = pending->cache.lock()) {
                    std::lock_guard<std::mutex> lock(cache->mu);
                    --cache->inFlight;
                    if (status != WGPUCreatePipelineAsyncStatus_Success) return;
                    if (!cache->pipelines.count(pending->key)) {
                        cache->pipelines[pending->key] = made;
                        return;
                    }
                }
                if (made) pending->procs.renderPipelineRelease(made);
            };
            callback.userdata1 = new Pending{key, cache_, procs_};
            procs_.deviceCreateRenderPipelineAsync(device_, &desc, callback);
        });
        return true;
    }

 private:
    // one pass drawing one quad into `view`; scissor bounds it in target pixels when given
    void draw(WGPUTextureView view, GlassEffect effect, GlassShape shape, WGPUTextureFormat format,
              Blend blend, const GlassGeometry& geometry, const double* uniforms, int count,
              WGPUTextureView a, WGPUTextureView b, WGPUTextureView c, const int* scissor, bool clear,
              bool cacheGroup = true) {
        if (count > kGlassUniformFloats) return;
        const auto renderPipeline = pipeline(effect, shape, format, blend);
        if (!sampler_) prepareSampler();
        if (!dummyView_ && (!a || !b || !c)) prepareDummyView();
        const size_t chunk = blocks_ / kChunkBlocks;
        if (chunks_.size() <= chunk) {
            WGPUBufferDescriptor bufferDesc = WGPU_BUFFER_DESCRIPTOR_INIT;
            bufferDesc.size = kGlassBlockBytes * kChunkBlocks;
            bufferDesc.usage = WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst;
            chunks_.push_back(procs_.deviceCreateBuffer(device_, &bufferDesc));
        }
        if (staging_.size() < static_cast<size_t>(blocks_ + 1) * kGlassBlockFloats)
            staging_.resize(static_cast<size_t>(blocks_ + 1) * kGlassBlockFloats);
        float* block = staging_.data() + static_cast<size_t>(blocks_) * kGlassBlockFloats;
        std::fill(block, block + kGlassBlockFloats, 0.0f);
        std::memcpy(block, &geometry, sizeof(geometry));
        for (int i = 0; i < count; i++) block[32 + i] = static_cast<float>(uniforms[i]);
        const uint32_t offset = static_cast<uint32_t>((blocks_ % kChunkBlocks) * kGlassBlockBytes);
        blocks_++;

        WGPUTextureView viewA = a ? a : dummyView_;
        WGPUTextureView viewB = b ? b : dummyView_;
        WGPUTextureView viewC = c ? c : dummyView_;
        auto makeGroup = [&] {
            WGPUBindGroupEntry entries[5];
            for (int i = 0; i < 5; i++) {
                entries[i] = WGPU_BIND_GROUP_ENTRY_INIT;
                entries[i].binding = i;
            }
            entries[0].buffer = chunks_[chunk];
            entries[0].size = kGlassBlockBytes;
            entries[1].textureView = viewA;
            entries[2].textureView = viewB;
            entries[3].textureView = viewC;
            entries[4].sampler = sampler_;
            WGPUBindGroupDescriptor groupDesc = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
            groupDesc.layout = cache_->layout;
            groupDesc.entryCount = 5;
            groupDesc.entries = entries;
            return procs_.deviceCreateBindGroup(device_, &groupDesc);
        };
        WGPUBindGroup group = nullptr;
        if (cacheGroup) {
            CachedBindGroup& cached = bindGroups_[{chunks_[chunk], viewA, viewB, viewC}];
            if (!cached.group) cached.group = makeGroup();
            cached.used = true;
            group = cached.group;
        } else {
            group = makeGroup();
            groups_.push_back(group);
        }

        WGPURenderPassColorAttachment attachment = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
        attachment.view = view;
        attachment.loadOp = clear ? WGPULoadOp_Clear : WGPULoadOp_Load;
        attachment.storeOp = WGPUStoreOp_Store;
        attachment.clearValue = {0, 0, 0, 0};
        WGPURenderPassDescriptor passDesc = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
        passDesc.colorAttachmentCount = 1;
        passDesc.colorAttachments = &attachment;
        WGPURenderPassEncoder pass = procs_.commandEncoderBeginRenderPass(encoder_, &passDesc);
        procs_.renderPassEncoderSetPipeline(pass, renderPipeline);
        procs_.renderPassEncoderSetBindGroup(pass, 0, group, 1, &offset);
        if (scissor) {
            procs_.renderPassEncoderSetScissorRect(pass, scissor[0], scissor[1], scissor[2] - scissor[0],
                                                   scissor[3] - scissor[1]);
        }
        procs_.renderPassEncoderDraw(pass, 4, 1, 0, 0);
        procs_.renderPassEncoderEnd(pass);
        procs_.renderPassEncoderRelease(pass);
    }

    // a w by h pass over a whole texture: local coordinates are its pixels
    static GlassGeometry whole(int w, int h, int targetW, int targetH, double tx = 0) {
        GlassGeometry g;
        g.rect[2] = static_cast<float>(w);
        g.rect[3] = static_cast<float>(h);
        g.matrix[2] = static_cast<float>(tx);
        g.target[0] = 2.0f / static_cast<float>(targetW);
        g.target[1] = -2.0f / static_cast<float>(targetH);
        return g;
    }

    static GlassGeometry geometry(const GlassDraw& glass, const double* rect, uint32_t width, uint32_t height) {
        GlassGeometry g;
        g.rect[0] = static_cast<float>(rect[0]);
        g.rect[1] = static_cast<float>(rect[1]);
        g.rect[2] = static_cast<float>(rect[0] + rect[2]);
        g.rect[3] = static_cast<float>(rect[1] + rect[3]);
        for (int i = 0; i < 6; i++) g.matrix[i] = static_cast<float>(glass.matrix[i]);
        g.target[0] = 2.0f / static_cast<float>(width);
        g.target[1] = -2.0f / static_cast<float>(height);
        return g;
    }

    static void fieldGeometry(const Field* field, GlassGeometry& g) {
        if (!field) return;
        g.invC[0] = 1.0f / field->width;
        g.invC[1] = 1.0f / field->height;
        g.sizeC[0] = static_cast<float>(field->width);
        g.sizeC[1] = static_cast<float>(field->height);
        g.field[0] = field->scale;
        g.field[1] = field->tx;
        g.field[2] = field->ty;
    }

    // the pixels `rect` (points) covers under the glass's matrix, within its clip and the target
    static bool deviceClip(const GlassDraw& glass, const double* rect, uint32_t width, uint32_t height, int* out) {
        const double* m = glass.matrix;
        double l = 1e30, t = 1e30, r = -1e30, b = -1e30;
        for (int i = 0; i < 4; i++) {
            const double x = rect[0] + (i & 1 ? rect[2] : 0), y = rect[1] + (i & 2 ? rect[3] : 0);
            const double dx = m[0] * x + m[1] * y + m[2], dy = m[3] * x + m[4] * y + m[5];
            l = std::min(l, dx);
            t = std::min(t, dy);
            r = std::max(r, dx);
            b = std::max(b, dy);
        }
        out[0] = static_cast<int>(std::max({std::floor(l), glass.clip[0], 0.0}));
        out[1] = static_cast<int>(std::max({std::floor(t), glass.clip[1], 0.0}));
        out[2] = static_cast<int>(std::min({std::ceil(r), glass.clip[2], static_cast<double>(width)}));
        out[3] = static_cast<int>(std::min({std::ceil(b), glass.clip[3], static_cast<double>(height)}));
        return out[2] > out[0] && out[3] > out[1];
    }

    // `from`'s pixels in the w by h box at (x, y), transparent where the box leaves it
    WGPUTextureView contentBox(WGPUTexture from, int x, int y, uint32_t w, uint32_t h, uint32_t fromW,
                               uint32_t fromH) {
        if (!box_ || boxW_ != w || boxH_ != h) {
            forgetBindGroups(boxView_);
            if (boxView_) procs_.textureViewRelease(boxView_);
            retireTexture(box_);
            box_ = texture(w, h, target_, WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst |
                                                  WGPUTextureUsage_RenderAttachment);
            boxView_ = procs_.textureCreateView(box_, nullptr);
            boxW_ = w;
            boxH_ = h;
        }
        WGPUTextureView view = boxView_;
        const int left = std::max(x, 0), top = std::max(y, 0);
        const int right = std::min(x + static_cast<int>(w), static_cast<int>(fromW));
        const int bottom = std::min(y + static_cast<int>(h), static_cast<int>(fromH));
        if (left > x || top > y || right < x + static_cast<int>(w) || bottom < y + static_cast<int>(h)) {
            WGPURenderPassColorAttachment attachment = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
            attachment.view = view;
            attachment.loadOp = WGPULoadOp_Clear;
            attachment.storeOp = WGPUStoreOp_Store;
            attachment.clearValue = {0, 0, 0, 0};
            WGPURenderPassDescriptor passDesc = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
            passDesc.colorAttachmentCount = 1;
            passDesc.colorAttachments = &attachment;
            WGPURenderPassEncoder pass = procs_.commandEncoderBeginRenderPass(encoder_, &passDesc);
            procs_.renderPassEncoderEnd(pass);
            procs_.renderPassEncoderRelease(pass);
        }
        if (right > left && bottom > top) {
            WGPUTexelCopyTextureInfo source = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
            source.texture = from;
            source.origin = {static_cast<uint32_t>(left), static_cast<uint32_t>(top), 0};
            WGPUTexelCopyTextureInfo destination = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
            destination.texture = box_;
            destination.origin = {static_cast<uint32_t>(left - x), static_cast<uint32_t>(top - y), 0};
            const WGPUExtent3D extent = {static_cast<uint32_t>(right - left), static_cast<uint32_t>(bottom - top), 1};
            procs_.commandEncoderCopyTextureToTexture(encoder_, &source, &destination, &extent);
        }
        return view;
    }

    // the target's pixels in `area`, copied where a layer's blend reads them
    WGPUTextureView copyDestination(WGPUTexture target, const int* area) {
        const uint32_t w = area[2] - area[0], h = area[3] - area[1];
        if (!scratch_ || scratchW_ < w || scratchH_ < h) {
            forgetBindGroups(scratchView_);
            if (scratchView_) procs_.textureViewRelease(scratchView_);
            retireTexture(scratch_);
            scratchW_ = std::max(scratchW_, w);
            scratchH_ = std::max(scratchH_, h);
            scratch_ = texture(scratchW_, scratchH_, target_, WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst);
            scratchView_ = procs_.textureCreateView(scratch_, nullptr);
        }
        WGPUTexelCopyTextureInfo from = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
        from.texture = target;
        from.origin = {static_cast<uint32_t>(area[0]), static_cast<uint32_t>(area[1]), 0};
        WGPUTexelCopyTextureInfo to = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
        to.texture = scratch_;
        WGPUExtent3D size = {w, h, 1};
        procs_.commandEncoderCopyTextureToTexture(encoder_, &from, &to, &size);
        return scratchView_;
    }

    // LevelBackdrops::pyramid: the backdrop's pyramid at `factor` device pixels per texel and
    // capture tap `tap`, current with its generation through `depth` levels from (x, y)
    const GlassBackdrop::Pyramid* current(GlassBackdrop& backdrop, double factor, double tap, int depth,
                                          int width, int height, double x = 0, double y = 0) {
        using namespace peach_glass_input;
        auto& pyramids = backdrop.pyramids;
        auto found = std::find_if(pyramids.begin(), pyramids.end(), [&](const GlassBackdrop::Pyramid& entry) {
            return entry.factor == factor && entry.tap == tap && entry.x == x && entry.y == y &&
                   entry.width == width && entry.height == height && entry.depth == depth;
        });
        if (found == pyramids.end()) {
            // perf: reuse a prior-batch pyramid with matching texture geometry in place when
            // only capture offset/factor/tap moved, avoiding 6 GPU texture reallocations per frame.
            const bool needTwice = factor > 4;
            found = std::find_if(pyramids.begin(), pyramids.end(), [&](const GlassBackdrop::Pyramid& entry) {
                return entry.generation != backdrop.generation && entry.lastSubmit != submitSeq_ &&
                       entry.level0 != nullptr && entry.width == width && entry.height == height &&
                       entry.depth == depth && static_cast<bool>(entry.twice != nullptr) == needTwice;
            });
            if (found != pyramids.end()) {
                found->factor = factor;
                found->tap = tap;
                found->x = x;
                found->y = y;
            } else {
                GlassBackdrop::Pyramid made;
                made.factor = factor;
                made.tap = tap;
                made.depth = depth;
                made.x = x;
                made.y = y;
                made.width = width;
                made.height = height;
                made.generation = backdrop.generation - 1;
                if (pyramids.size() >= 2) {
                    releasePyramid(pyramids.front());
                    pyramids.erase(pyramids.begin());
                }
                pyramids.push_back(made);
                found = std::prev(pyramids.end());
            }
        }
        GlassBackdrop::Pyramid& p = *found;
        p.lastSubmit = submitSeq_;
        if (p.generation == backdrop.generation) return &p;
        p.generation = backdrop.generation;

        int atlasW = 0;
        p.rects[2] = p.width;
        p.rects[3] = p.height;
        for (int i = 1; i < kMaxLevels; i++) {
            const bool generated = i < p.depth;
            const int lw = std::max(1, p.width >> i);
            const int lh = std::max(1, p.height >> i);
            p.rects[i * 4] = generated ? atlasW : 0;
            p.rects[i * 4 + 1] = 0;
            p.rects[i * 4 + 2] = generated ? lw : 1;
            p.rects[i * 4 + 3] = generated ? lh : 1;
            if (generated) atlasW += lw;
        }
        atlasW = std::max(1, atlasW);
        const int atlasH = std::max(1, p.height >> 1);
        p.atlasWidth = atlasW;
        p.atlasHeight = atlasH;
        const bool atlasNew = !p.level0;
        if (atlasNew) {
            std::tie(p.level0, p.level0View) = takePyramidTex(p.width, p.height);
            std::tie(p.atlas, p.atlasView) = takePyramidTex(atlasW, atlasH);
            if (factor > 4) {
                std::tie(p.twice, p.twiceView) = takePyramidTex(2 * p.width, 2 * p.height);
            }
            for (int i = 1; i + 1 < p.depth; i++) {
                auto [level, view] = takePyramidTex(std::max(1, p.width >> i), std::max(1, p.height >> i));
                p.levels.push_back(level);
                p.levelViews.push_back(view);
            }
        }

        // four taps average a block of at most four pixels a side, so a wider texel takes two passes
        const int split = p.twice ? 2 : 1;
        const double capture[4] = {x, y, factor / split, p.twice ? 1 : tap};
        GlassGeometry g = whole(split * p.width, split * p.height, split * p.width, split * p.height);
        g.invA[0] = 1.0f / backdrop.width;
        g.invA[1] = 1.0f / backdrop.height;
        // perf: capture and reductions cover their targets. skip loading last
        // frame's pixels on scroll, except where the atlas holds earlier levels.
        // backdrop.view belongs to the caller for this encode only, so keep its bind group ephemeral
        draw(p.twice ? p.twiceView : p.level0View, GlassEffect::kCapture, GlassShape::kSingle,
             WGPUTextureFormat_RGBA8Unorm, Blend::kReplace, g, capture, 4, backdrop.view, nullptr, nullptr, nullptr,
             true, false);
        if (p.twice) {
            const double halved[4] = {0, 0, 2, 0};
            GlassGeometry hg = whole(p.width, p.height, p.width, p.height);
            hg.invA[0] = 0.5f / p.width;
            hg.invA[1] = 0.5f / p.height;
            draw(p.level0View, GlassEffect::kCapture, GlassShape::kSingle, WGPUTextureFormat_RGBA8Unorm,
                 Blend::kReplace, hg, halved, 4, p.twiceView, nullptr, nullptr, nullptr, true);
        }
        // p.rects are fixed for this pyramid's lifetime, so the unused bottom half of p.atlas only
        // needs zeroing once on allocation; depth == 2 covers the entire atlas in one pass.
        if (atlasNew && p.depth > 2) {
            WGPURenderPassColorAttachment attachment = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
            attachment.view = p.atlasView;
            attachment.loadOp = WGPULoadOp_Clear;
            attachment.storeOp = WGPUStoreOp_Store;
            attachment.clearValue = {0, 0, 0, 0};
            WGPURenderPassDescriptor clearDesc = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
            clearDesc.colorAttachmentCount = 1;
            clearDesc.colorAttachments = &attachment;
            WGPURenderPassEncoder cleared = procs_.commandEncoderBeginRenderPass(encoder_, &clearDesc);
            procs_.renderPassEncoderEnd(cleared);
            procs_.renderPassEncoderRelease(cleared);
        }

        WGPUTextureView prevView = p.level0View;
        for (int i = 1; i < p.depth; i++) {
            const int x = static_cast<int>(p.rects[i * 4]);
            const int w = std::max(1, p.width >> i), h = std::max(1, p.height >> i);
            const int pw = std::max(1, p.width >> (i - 1)), ph = std::max(1, p.height >> (i - 1));
            const double sizes[4] = {static_cast<double>(pw), static_cast<double>(ph),
                                     static_cast<double>(w), static_cast<double>(h)};
            GlassGeometry dg = whole(w, h, w, h);
            dg.invA[0] = 1.0f / pw;
            dg.invA[1] = 1.0f / ph;
            if (i + 1 == p.depth) {
                // the deepest level only lands in the atlas
                GlassGeometry ag = whole(w, h, atlasW, atlasH, x);
                ag.invA[0] = dg.invA[0];
                ag.invA[1] = dg.invA[1];
                draw(p.atlasView, GlassEffect::kDownsample, GlassShape::kSingle, WGPUTextureFormat_RGBA8Unorm,
                     Blend::kReplace, ag, sizes, 4, prevView, nullptr, nullptr, nullptr, p.depth == 2);
                break;
            }
            WGPUTexture level = p.levels[i - 1];
            WGPUTextureView view = p.levelViews[i - 1];
            draw(view, GlassEffect::kDownsample, GlassShape::kSingle, WGPUTextureFormat_RGBA8Unorm, Blend::kReplace,
                 dg, sizes, 4, prevView, nullptr, nullptr, nullptr, true);
            WGPUTexelCopyTextureInfo from = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
            from.texture = level;
            WGPUTexelCopyTextureInfo to = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
            to.texture = p.atlas;
            to.origin = {static_cast<uint32_t>(x), 0, 0};
            WGPUExtent3D size = {static_cast<uint32_t>(w), static_cast<uint32_t>(h), 1};
            procs_.commandEncoderCopyTextureToTexture(encoder_, &from, &to, &size);
            prevView = view;
        }
        return &p;
    }

    std::pair<WGPUTexture, WGPUTextureView> takePyramidTex(int w, int h) {
        for (auto it = pyramidPool_.begin(); it != pyramidPool_.end(); ++it) {
            if (it->width == w && it->height == h && it->retiredAt != submitSeq_) {
                auto out = std::make_pair(it->texture, it->view);
                pyramidPoolBytes_ -= static_cast<size_t>(w) * h * 4;
                pyramidPool_.erase(it);
                return out;
            }
        }
        WGPUTexture tex = target(static_cast<uint32_t>(w), static_cast<uint32_t>(h), WGPUTextureFormat_RGBA8Unorm);
        WGPUTextureView view = procs_.textureCreateView(tex, nullptr);
        return {tex, view};
    }

    void returnPyramidTex(WGPUTexture& tex, WGPUTextureView& view, int w, int h, bool destroy) {
        if (!tex) return;
        forgetBindGroups(view);
        const size_t bytes = static_cast<size_t>(w) * h * 4;
        if (!destroy && view && bytes > 0 && pyramidPoolBytes_ + bytes <= kMaxPyramidPoolBytes) {
            pyramidPool_.push_back({tex, view, w, h, submitSeq_, 0});
            pyramidPoolBytes_ += bytes;
        } else {
            if (view) procs_.textureViewRelease(view);
            retireTexture(tex, destroy);
        }
        tex = nullptr;
        view = nullptr;
    }

    void releasePyramid(GlassBackdrop::Pyramid& p, bool destroy = false) {
        returnPyramidTex(p.level0, p.level0View, p.width, p.height, destroy);
        returnPyramidTex(p.atlas, p.atlasView, p.atlasWidth, p.atlasHeight, destroy);
        returnPyramidTex(p.twice, p.twiceView, 2 * p.width, 2 * p.height, destroy);
        for (size_t i = 0; i < p.levels.size(); i++) {
            const int lw = std::max(1, p.width >> static_cast<int>(i + 1));
            const int lh = std::max(1, p.height >> static_cast<int>(i + 1));
            returnPyramidTex(p.levels[i], p.levelViews[i], lw, lh, destroy);
        }
        p.levelViews.clear();
        p.levels.clear();
    }

    void open(WGPUCommandEncoder encoder) { encoder_ = encoder; }

    void close() {
        for (WGPUBindGroup group : groups_) procs_.bindGroupRelease(group);
        groups_.clear();
    }

    // GlassMaterial::draw's sampled union field: the two members' distance and normal in device
    // pixels, filtered by the field gaussian
    template <class Parameter>
    const Field* sampledField(const double* in, const Parameter& parameter) {
        using namespace peach_glass_input;
        const double dpr = in[kInRenderDpr];
        const double radius = in[kInFieldGaussian];
        // every shadow and ring lookup needs the distance field, including beyond the union bounds
        const double margin = 3 * radius * dpr + 2;
        const double* materialRect = in + kInMaterialRect;
        const double* layerRect = in + kInLayerRect;
        const double offsetX = std::fabs(parameter("shadow", 0));
        const double offsetY = std::max(std::fabs(parameter("shadow", 1)), std::fabs(parameter("ring", 0)));
        const double left = std::floor((std::min(materialRect[0], layerRect[0]) - offsetX) * dpr - margin);
        const double top = std::floor((std::min(materialRect[1], layerRect[1]) - offsetY) * dpr - margin);
        const double right = std::ceil((std::max(materialRect[0] + materialRect[2], layerRect[0] + layerRect[2]) +
                                        offsetX) * dpr + margin);
        const double bottom = std::ceil((std::max(materialRect[1] + materialRect[3], layerRect[1] + layerRect[3]) +
                                         offsetY) * dpr + margin);
        const int fieldW = static_cast<int>(right - left);
        const int fieldH = static_cast<int>(bottom - top);
        if (fieldW <= 0 || fieldH <= 0) return nullptr;
        double generated[18] = {};
        for (int i = 0; i < 2; i++) {
            for (int j = 0; j < 4; j++) generated[i * 8 + j] = parameter("groupRect", i * 4 + j);
            generated[i * 8 + 4] = parameter("groupInfo", i * 2);
            generated[i * 8 + 7] = 1 / dpr;
        }
        generated[16] = dpr;
        generated[17] = -1;
        return field(generated, left, top, fieldW, fieldH, static_cast<float>(radius * dpr), dpr);
    }

    // SdfField::generate and filter: the union of `generated`'s two shapes over fieldW by fieldH
    // texels from (left, top), filtered at `sigma`, its image mapped from units of `unit` texels
    const Field* field(const double* generated, double left, double top, int fieldW, int fieldH, float sigma,
                       double unit) {
        std::array<float, 24> key = {static_cast<float>(left), static_cast<float>(top),
                                     static_cast<float>(fieldW), static_cast<float>(fieldH), sigma};
        for (int i = 0; i < 18; i++) key[5 + i] = static_cast<float>(generated[i]);
        key[23] = static_cast<float>(unit);
        for (const Field& field : fields_)
            if (field.key == key) return &field;

        Field made;
        made.key = key;
        int width = fieldW, height = fieldH;
        float scale = 1;
        double variance = sigma > 0 ? static_cast<double>(sigma) * sigma : 0;
        const bool large = variance > 100;
        if (sigma > 0 && variance >= 400 && variance / 16 - 1.1025 >= (large ? 7.5 : 3.5)) {
            scale = 4;
            width = (fieldW + 3) / 4;
            height = (fieldH + 3) / 4;
            variance /= 16;
        } else if (sigma > 0 && variance >= 100 && variance > (large ? 56.25 : 12.25)) {
            scale = 2;
            width = (fieldW + 1) / 2;
            height = (fieldH + 1) / 2;
            variance /= 4;
        }
        auto [input, inputView] = takeFieldTexture(width, height);
        GlassGeometry ug = whole(width, height, width, height);
        ug.rect[0] = static_cast<float>(left);
        ug.rect[1] = static_cast<float>(top);
        ug.rect[2] = static_cast<float>(left + width * scale);
        ug.rect[3] = static_cast<float>(top + height * scale);
        ug.matrix[0] = 1.0f / scale;
        ug.matrix[4] = 1.0f / scale;
        ug.matrix[2] = static_cast<float>(-left / scale);
        ug.matrix[5] = static_cast<float>(-top / scale);
        double unionValues[18];
        for (int i = 0; i < 18; i++) unionValues[i] = static_cast<float>(generated[i]);
        draw(inputView, GlassEffect::kUnion, GlassShape::kSingle, WGPUTextureFormat_RGBA16Float, Blend::kReplace,
             ug, unionValues, 18, nullptr, nullptr, nullptr, nullptr, false);

        // SdfField::filter
        std::vector<WGPUTexture> stages;
        if (sigma > 0) {
            const auto stage = [&](const FieldKernel& kernel, int axis, int factor) {
                const int inW = width, inH = height;
                if (axis == 0) width = (width + factor - 1) / factor;
                else height = (height + factor - 1) / factor;
                auto [out, outView] = takeFieldTexture(width, height);
                double uniforms[28] = {axis == 0 ? static_cast<double>(factor) : 1,
                                       axis == 1 ? static_cast<double>(factor) : 1,
                                       kernel.downsample ? 1.0 : 0.0, 0};
                std::copy(kernel.offsets.begin(), kernel.offsets.end(), uniforms + 4);
                std::copy(kernel.weights.begin(), kernel.weights.end(), uniforms + 20);
                GlassGeometry kg = whole(width, height, width, height);
                kg.invA[0] = 1.0f / inW;
                kg.invA[1] = 1.0f / inH;
                draw(outView, GlassEffect::kKernel, GlassShape::kSingle, WGPUTextureFormat_RGBA16Float,
                     Blend::kReplace, kg, uniforms, 28, inputView, nullptr, nullptr, nullptr, false, false);
                stages.push_back(input);
                input = out;
                inputView = outView;
            };
            while (variance / 16 - 1.1025 >= (large ? 7.5 : 3.5)) {
                for (int axis = 0; axis < 2; axis++) stage(fieldDownsampleKernel(4, axis), axis, 4);
                variance = variance / 16 - 1.1025;
                scale *= 4;
            }
            while (variance > (large ? 56.25 : 12.25)) {
                for (int axis = 0; axis < 2; axis++) stage(fieldDownsampleKernel(2, axis), axis, 2);
                variance = variance / 4 - 2.56;
                scale *= 2;
            }
            for (int axis = 0; axis < 2; axis++) stage(fieldNarrowKernel(static_cast<float>(variance), axis), axis, 1);
        }
        for (WGPUTexture stage : stages) releaseFieldTexture(stage);
        made.texture = input;
        made.view = inputView;
        made.width = width;
        made.height = height;
        // SkMatrix::invert of the field's local matrix (scale / unit, left / unit), in float
        const float sx = static_cast<float>(scale / unit);
        made.scale = 1.0f / sx;
        made.tx = -static_cast<float>(left / unit) * made.scale;
        made.ty = -static_cast<float>(top / unit) * made.scale;
        if (fields_.size() >= 4) {
            releaseField(fields_.front());
            fields_.erase(fields_.begin());
        }
        fields_.push_back(made);
        return &fields_.back();
    }

    std::pair<WGPUTexture, WGPUTextureView> takeFieldTexture(int w, int h) {
        for (PooledField& entry : fieldPool_) {
            if (!entry.busy && entry.width == w && entry.height == h) {
                entry.busy = true;
                entry.used = true;
                entry.idle = 0;
                return {entry.texture, entry.view};
            }
        }
        WGPUTexture tex = target(static_cast<uint32_t>(w), static_cast<uint32_t>(h), WGPUTextureFormat_RGBA16Float);
        WGPUTextureView view = procs_.textureCreateView(tex, nullptr);
        fieldPool_.push_back({tex, view, w, h, true, true, 0});
        return {tex, view};
    }

    void releaseFieldTexture(WGPUTexture tex) {
        if (!tex) return;
        for (PooledField& entry : fieldPool_) {
            if (entry.texture == tex) {
                entry.busy = false;
                return;
            }
        }
    }

    void releaseField(Field& field) {
        releaseFieldTexture(field.texture);
        field.view = nullptr;
        field.texture = nullptr;
    }

    void forgetBindGroups(WGPUTextureView view) {
        if (!view) return;
        for (auto it = bindGroups_.begin(); it != bindGroups_.end();) {
            if (it->first.a == view || it->first.b == view || it->first.c == view) {
                procs_.bindGroupRelease(it->second.group);
                it = bindGroups_.erase(it);
            } else {
                ++it;
            }
        }
    }

    void clearBindGroups() {
        for (auto& [_, cached] : bindGroups_) procs_.bindGroupRelease(cached.group);
        bindGroups_.clear();
    }

    struct BindGroupKey {
        WGPUBuffer buffer;
        WGPUTextureView a, b, c;
        bool operator==(const BindGroupKey& o) const = default;
    };
    struct BindGroupKeyHash {
        size_t operator()(const BindGroupKey& k) const noexcept {
            auto mix = [](size_t h, uintptr_t v) {
                h ^= static_cast<size_t>(v) + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
                return h;
            };
            size_t h = 0;
            h = mix(h, reinterpret_cast<uintptr_t>(k.buffer));
            h = mix(h, reinterpret_cast<uintptr_t>(k.a));
            h = mix(h, reinterpret_cast<uintptr_t>(k.b));
            h = mix(h, reinterpret_cast<uintptr_t>(k.c));
            return h;
        }
    };
    struct CachedBindGroup {
        WGPUBindGroup group = nullptr;
        bool used = false;
    };

    struct PooledField {
        WGPUTexture texture = nullptr;
        WGPUTextureView view = nullptr;
        int width = 0, height = 0;
        bool busy = false, used = false;
        int idle = 0;
    };
    struct PooledPyramidTex {
        WGPUTexture texture = nullptr;
        WGPUTextureView view = nullptr;
        int width = 0, height = 0;
        uint64_t retiredAt = 0;
        int idle = 0;
    };
    // perf: evict unused SDF field and pyramid pool targets after ~1.5s of active frames
    // so closed screens release GPU memory promptly while active animations keep reusing them.
    static constexpr int kFieldPoolIdle = 90;
    static constexpr int kPyramidPoolIdle = 90;
    static constexpr size_t kMaxPyramidPoolBytes = 16 * 1024 * 1024;

    const Procs& procs_;
    WGPUDevice device_;
    WGPUTextureFormat target_;
    std::shared_ptr<SharedCache> cache_;
    WGPUSampler sampler_ = nullptr;
    WGPUTexture dummy_ = nullptr;
    WGPUTextureView dummyView_ = nullptr;
    std::vector<Field> fields_;
    std::vector<PooledField> fieldPool_;
    std::vector<PooledPyramidTex> pyramidPool_;
    size_t pyramidPoolBytes_ = 0;
    uint64_t submitSeq_ = 1;
    std::vector<WGPUTexture> retired_;
    WGPUTexture scratch_ = nullptr;
    WGPUTextureView scratchView_ = nullptr;
    uint32_t scratchW_ = 0, scratchH_ = 0;
    WGPUTexture box_ = nullptr;
    WGPUTextureView boxView_ = nullptr;
    uint32_t boxW_ = 0, boxH_ = 0;

    // the glass being encoded
    WGPUCommandEncoder encoder_ = nullptr;
    WGPUQueue queue_ = nullptr;
    // the frame's uniform blocks, written into chunks_ at flush
    std::vector<WGPUBuffer> chunks_;
    std::vector<float> staging_;
    int blocks_ = 0;
    std::vector<WGPUBindGroup> groups_;
    std::unordered_map<BindGroupKey, CachedBindGroup, BindGroupKeyHash> bindGroups_;
};

}  // namespace peach_composite

#endif  // PEACH_COMPOSITE_GLASS_PROGRAM_H_
