#ifndef PEACH_PAINT_SDF_FIELD_H_
#define PEACH_PAINT_SDF_FIELD_H_

#include "continuous_shape.h"
#include "surface_snapshot.h"
#include "src/shaders/SkImageShader.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkSamplingOptions.h"
#include "include/core/SkShader.h"
#include "include/core/SkTileMode.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkData.h"
#include "include/core/SkImage.h"
#include "include/core/SkPaint.h"
#include "include/core/SkSurface.h"
#include "include/effects/SkRuntimeEffect.h"
#include <algorithm>
#include <array>
#if defined(__EMSCRIPTEN__) && defined(SK_GRAPHITE)
#include <bit>
extern "C" bool peach_graphite_reuses_glass_captures(const skgpu::graphite::Recorder*);
extern "C" bool peach_graphite_rounds_glass_fields(const skgpu::graphite::Recorder*);
#endif
#include <cmath>
#include <vector>
#if PEACH_CPU_GLASS_RASTER
#include "src/core/SkVx.h"
#endif

namespace peach_uikit_glass {

inline SkCanvas::SaveLayerFlags backdropF16Flag(const SkCanvas* canvas) {
    (void)canvas;
#if defined(__EMSCRIPTEN__) && defined(SK_GRAPHITE)
    // keep browser Graphite seeded backdrop layers at surface precision: avoids
    // 2x RGBA16F VRAM and 30+ duplicate RGBA16F Metal/WebGPU pipeline compiles.
    return 0;
#else
    return SkCanvas::kF16ColorType;
#endif
}

inline sk_sp<SkRuntimeEffect> sdfUnionEffect() {
    static const auto effect = SkRuntimeEffect::MakeForShader(SkString(
        (std::string(kContinuousSdf) + R"(
uniform float4 firstRect;
uniform float4 firstCorner;
uniform float4 secondRect;
uniform float4 secondCorner;
uniform float deviceScale;
uniform float fieldPadding;
float3 element(float2 p, float4 rect, float4 corner) {
  if (rect.z <= 0 || rect.w <= 0) return float3(10000, 0, 0);
  float radius = min(corner.x, min(rect.z, rect.w));
  return continuousShapeSdf(p - rect.xy, rect.zw, radius);
}
half4 main(float2 p) {
  float3 a = element(p / deviceScale, firstRect, firstCorner);
  float3 b = element(p / deviceScale, secondRect, secondCorner);
  if (fieldPadding < 0) return half4(a.x < b.x ? a : b, 1);
  float2 q = p / deviceScale;
  bool av = abs(q.x - firstRect.x) <= firstRect.z + fieldPadding &&
            abs(q.y - firstRect.y) <= firstRect.w + fieldPadding;
  bool bv = abs(q.x - secondRect.x) <= secondRect.z + fieldPadding &&
            abs(q.y - secondRect.y) <= secondRect.w + fieldPadding;
  if (!av && !bv) return half4(0);
  return half4(av && (!bv || a.x < b.x) ? a : b, 1);
}
)").c_str())).effect;
    return effect;
}

// the distance/normal field's quartzcore gaussian pyramid, shared by the
// material contour and the content displacement. it never blurs painted glass.
class SdfField {
public:
    static sk_sp<SkSurface> target(SkSurface* parent, int width, int height,
                                   SkColorType color, bool kept = false) {
        const auto info = SkImageInfo::Make(width, height, color,
                                            kPremul_SkAlphaType, SkColorSpace::MakeSRGB());
#ifdef SK_GRAPHITE
        // bucket the backing texture across animation frames. the shader samples only
        // the logical field, including when a kernel tap extends past its edge. a budgeted
        // target is scratch: graphite hands its texture to later work once the recording
        // has read it, so an image kept past this recording owns its texture.
        if (auto recorder = parent->recorder()) {
            return skgpu::graphite::Surface::Make(recorder, info, "GlassField",
                    kept ? skgpu::Budgeted::kNo : skgpu::Budgeted::kYes, skgpu::Mipmapped::kNo,
                    SkBackingFit::kApprox);
        }
#endif
        return parent->makeSurface(info);
    }

private:
    static sk_sp<SkSurface> target(SkSurface* parent, int width, int height, bool kept) {
        if (!parent) return nullptr;
#if defined(__EMSCRIPTEN__) && defined(SK_GRAPHITE)
        // webkit retains retired textures across frames. reuse the large field
        // intermediates while keeping kernel taps inside the logical subset.
        if (peach_graphite_rounds_glass_fields(parent->recorder())) {
            if (width > 512 && width < 2048) width = std::bit_ceil(unsigned(width));
            if (height > 512 && height < 2048) height = std::bit_ceil(unsigned(height));
        }
#endif
        return target(parent, width, height, kRGBA_F16_SkColorType, kept);
    }

    static sk_sp<SkImage> generate(SkSurface* parent, int width, int height, const float* values,
                                    float left, float top, bool kept, float initScale = 1) {
        auto surface = target(parent, width, height, kept);
        const auto effect = sdfUnionEffect();
        if (!effect || !surface) return nullptr;
        auto shader = effect->makeShader(SkData::MakeWithCopy(values, 18 * sizeof(float)), nullptr, 0);
        if (!shader) return nullptr;
        SkPaint paint;
        paint.setShader(shader);
        paint.setBlendMode(SkBlendMode::kSrc);
        auto canvas = surface->getCanvas();
        canvas->save();
        if (initScale != 1) canvas->scale(1.0f / initScale, 1.0f / initScale);
        canvas->translate(-left, -top);
        canvas->drawRect(SkRect::MakeXYWH(left, top, width * initScale, height * initScale), paint);
        canvas->restore();
        return peach_surface_snapshot::take(std::move(surface));
    }

public:
    static sk_sp<SkRuntimeEffect> kernelEffect() {
        static const auto effect = SkRuntimeEffect::MakeForShader(SkString(R"(
uniform shader fieldInput;
uniform float4 sampling;
uniform float4 offsets[4];
uniform float4 weights[2];
float4 pair(float2 center, float2 offset) {
  return float4(fieldInput.eval(center + offset)) +
         float4(fieldInput.eval(center - offset));
}
half4 main(float2 p) {
  float2 center = p * sampling.xy;
  bool downsample = sampling.z > 0;
  float4 first = weights[0], second = weights[1];
  float4 sum = downsample ? float4(fieldInput.eval(center)) * first.x : float4(0);
  sum += pair(center, offsets[0].xy) * (downsample ? first.y : first.x);
  sum += pair(center, offsets[0].zw) * (downsample ? first.z : first.y);
  sum += pair(center, offsets[1].xy) * (downsample ? first.w : first.z);
  sum += pair(center, offsets[1].zw) * (downsample ? second.x : first.w);
  sum += pair(center, offsets[2].xy) * (downsample ? second.y : second.x);
  sum += pair(center, offsets[2].zw) * (downsample ? second.z : second.y);
  sum += pair(center, offsets[3].xy) * (downsample ? second.w : second.z);
  return half4(sum);
}
)")).effect;
        return effect;
    }

private:
    struct Kernel {
        std::array<float, 16> offsets{};
        std::array<float, 8> weights{};
        bool downsample = false;
    };

    static Kernel downsampleKernel(int factor, int axis) {
        // original quartzcore tables, ios 27 24a434; no fitted sigma.
        constexpr float down4[] = {1.971685648f, 3.943552256f, 5.915776253f,
                                  7.888525486f, 9.861953735f, 11.836200714f};
        constexpr float down2[] = {1.951326489f, 3.903566837f, 5.857567310f};
        Kernel kernel;
        kernel.downsample = true;
        if (factor == 4) {
            kernel.weights = {0.1889936924f, 0.1690071374f, 0.1208575517f,
                              0.0691098869f, 0.03159967065f, 0.01155237015f,
                              0.003376520006f, 0};
            for (int i = 0; i < 6; i++) kernel.offsets[2 * i + axis] = down4[i];
        } else {
            kernel.weights = {0.2534249127f, 0.2094564736f, 0.1182464585f,
                              0.04558461905f, 0, 0, 0, 0};
            for (int i = 0; i < 3; i++) kernel.offsets[2 * i + axis] = down2[i];
        }
        return kernel;
    }

    static Kernel narrowKernel(float variance, int axis) {
        double gaussian[14];
        double total = 0;
        for (int i = 0; i < 14; i++) {
            gaussian[i] = std::exp(-0.5 * i * i / variance);
            if (i > 0) total += gaussian[i];
        }
        total = gaussian[0] + 2 * total;
        for (double& weight : gaussian) weight /= total;
        Kernel kernel;
        kernel.offsets[axis] = gaussian[1] / (gaussian[1] + gaussian[0] * 0.5);
        double retained[6] = {};
        for (int i = 2; i <= 12; i += 2) {
            const double weight = gaussian[i] + gaussian[i + 1];
            if (weight < 0.002) continue;
            const int pair = i / 2;
            retained[pair - 1] = weight;
            kernel.offsets[pair * 2 + axis] = i + gaussian[i + 1] / weight;
            kernel.weights[pair] = weight;
        }
        kernel.weights[0] = 0.5 - ((retained[0] + retained[1] + retained[2]) +
                                   (retained[3] + retained[4]) + retained[5]);
        return kernel;
    }

#if PEACH_CPU_GLASS_RASTER
    // the other coordinate is always a texel center. keep the shader's pair order
    // and let skia store each pass at its original half precision.
    static void filterRaster(SkSurface* dst, const SkPixmap& src, const Kernel& kernel,
                             int axis, int factor) {
        const int size = axis ? src.height() : src.width();
        const auto info = dst->imageInfo().makeWH(dst->width(), 1).makeColorType(kRGBA_F32_SkColorType);
        std::vector<skvx::float4> row(dst->width());
        for (int y = 0; y < dst->height(); ++y) {
            for (int x = 0; x < dst->width(); ++x) {
                const auto load = [&](int i) {
                    i = std::clamp(i, 0, size - 1);
                    return skvx::from_half(skvx::half4::Load(axis ? src.addr(x, i) : src.addr(i, y)));
                };
                const float center = ((axis ? y : x) + 0.5f) * factor;
                const auto sample = [&](float p) {
                    const int i = std::floor(p - 0.5f);
                    const float frac = p + 0.5f - std::floor(p + 0.5f);
                    return load(i) * (1 - frac) + load(i + 1) * frac;
                };
                skvx::float4 sum = 0.0f;
                if (kernel.downsample) sum = sample(center) * kernel.weights[0];
                for (int i = 0; i < 7; ++i) {
                    const float weight = kernel.weights[i + kernel.downsample];
                    if (weight == 0) break;
                    const float offset = kernel.offsets[2 * i + axis];
                    sum += (sample(center + offset) + sample(center - offset)) * weight;
                }
                row[x] = sum;
            }
            dst->writePixels(SkPixmap(info, row.data(), info.minRowBytes()), 0, y);
        }
    }
#endif

public:
    static sk_sp<SkShader> shader(SkSurface* parent, int width, int height, const float* values,
                                   float left, float top, float radius, double unit, SkTileMode tile) {
        // evaluate the analytical union field directly at the first coarse reduction
        // scale when the gaussian is wide enough, avoiding full-res f16 generation + downsampling.
        float scale = 1;
        double variance = radius > 0 ? static_cast<double>(radius) * radius : 0;
        const bool large = variance > 100;
        if (radius > 0 && variance >= 400 && variance / 16 - 1.1025 >= (large ? 7.5 : 3.5)) {
            scale = 4;
            width = (width + 3) / 4;
            height = (height + 3) / 4;
            variance /= 16;
        } else if (radius > 0 && variance >= 100 && variance > (large ? 56.25 : 12.25)) {
            scale = 2;
            width = (width + 1) / 2;
            height = (height + 1) / 2;
            variance /= 4;
        }
        auto input = generate(parent, width, height, values, left, top, radius <= 0, scale);
        if (!input) return nullptr;
        const auto sample = [&](SkTileMode mode, const SkMatrix* matrix) {
            return SkImageShader::MakeSubset(input, SkRect::MakeIWH(width, height), mode, mode,
                    SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kNone), matrix);
        };
        const auto result = [&] {
            const auto transform = SkMatrix::MakeAll(scale / unit, 0, left / unit,
                    0, scale / unit, top / unit, 0, 0, 1);
            return sample(tile, &transform);
        };
        if (radius <= 0) return result();
#if !PEACH_CPU_GLASS_RASTER
        const auto effect = kernelEffect();
        if (!effect) return nullptr;
#endif
        const auto stage = [&](const Kernel& kernel, int axis, int factor, bool kept) -> bool {
#if !PEACH_CPU_GLASS_RASTER
            const auto child = sample(SkTileMode::kClamp, nullptr);
            if (!child) return false;
#endif
            if (axis == 0) width = (width + factor - 1) / factor;
            else height = (height + factor - 1) / factor;
            auto surface = target(parent, width, height, kept);
            if (!surface) return false;
#if PEACH_CPU_GLASS_RASTER
            SkPixmap pixels;
            if (!input->peekPixels(&pixels) || pixels.colorType() != kRGBA_F16_SkColorType) return false;
            filterRaster(surface.get(), pixels, kernel, axis, factor);
#else
            float uniforms[28] = {axis == 0 ? static_cast<float>(factor) : 1,
                                  axis == 1 ? static_cast<float>(factor) : 1,
                                  kernel.downsample ? 1.0f : 0.0f, 0};
            std::copy(kernel.offsets.begin(), kernel.offsets.end(), uniforms + 4);
            std::copy(kernel.weights.begin(), kernel.weights.end(), uniforms + 20);
            sk_sp<SkShader> children[] = {child};
            auto shader = effect->makeShader(SkData::MakeWithCopy(uniforms, sizeof(uniforms)),
                                             children, 1);
            if (!shader) return false;
            SkPaint paint;
            paint.setBlendMode(SkBlendMode::kSrc);
            paint.setShader(shader);
            surface->getCanvas()->drawRect(SkRect::MakeIWH(width, height), paint);
#endif
            input = peach_surface_snapshot::take(std::move(surface));
            return input != nullptr;
        };
        while (variance / 16 - 1.1025 >= (large ? 7.5 : 3.5)) {
            for (int axis = 0; axis < 2; axis++)
                if (!stage(downsampleKernel(4, axis), axis, 4, false)) return nullptr;
            variance = variance / 16 - 1.1025;
            scale *= 4;
        }
        while (variance > (large ? 56.25 : 12.25)) {
            for (int axis = 0; axis < 2; axis++)
                if (!stage(downsampleKernel(2, axis), axis, 2, false)) return nullptr;
            variance = variance / 4 - 2.56;
            scale *= 2;
        }
        for (int axis = 0; axis < 2; axis++)
            if (!stage(narrowKernel(static_cast<float>(variance), axis), axis, 1, axis == 1)) return nullptr;
        return result();
    }

};

class SdfFieldCache {
public:
    struct Key {
        float left, top;
        int width, height;
        float sigma;
        std::array<float, 18> generated;
        double unit;
        SkTileMode tile;
        bool operator==(const Key&) const = default;
    };

    void clear() { entries_.clear(); }
    void dispose(uintptr_t parent) {
        std::erase_if(entries_, [parent](const Entry& entry) {
            return reinterpret_cast<uintptr_t>(entry.parent) == parent;
        });
    }

    sk_sp<SkShader> get(SkSurface* parent, int slot, const Key& key) {
        for (const auto& entry : entries_) {
            if (entry.parent == parent && entry.key == key) return entry.shader;
        }
        // release the previous contour before graphite allocates the next animation frame.
        if (slot >= 0) {
            std::erase_if(entries_, [parent, slot](const Entry& entry) {
                return entry.parent == parent && entry.slot == slot;
            });
        }
        auto shader = SdfField::shader(parent, key.width, key.height, key.generated.data(),
                                       key.left, key.top, key.sigma, key.unit, key.tile);
        if (!shader) return nullptr;
        if (entries_.size() >= 8) entries_.erase(entries_.begin());
        entries_.push_back({parent, slot, key, shader});
        return shader;
    }

private:
    struct Entry {
        SkSurface* parent;
        int slot;
        Key key;
        sk_sp<SkShader> shader;
    };
    std::vector<Entry> entries_;
};
}
#endif
