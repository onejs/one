#ifndef PEACH_PAINT_SDF_DISPLACEMENT_H_
#define PEACH_PAINT_SDF_DISPLACEMENT_H_

#include "glass.h"
#include "glass_material.h"
#include <array>
#include <cmath>

namespace peach_uikit_glass {

// a synchronous union-field draw over pooled siblings of the caller's surface.
class SdfDisplacementDraw {
public:
    static void clearCache() { fieldCache().clear(); }
    static void disposeCache(SkSurface* parent) {
        std::erase_if(fieldCache(), [parent](const CachedField& entry) {
            return entry.parent == parent;
        });
    }

    SdfDisplacementDraw(SkSurface* parent, double width, double height, double dpr,
                        double ax, double ay, double aw, double ah,
                        double bx, double by, double bw, double bh, double gaussian)
            : parent_(parent) {
        using peach_js::max;
        using peach_js::min;
        content_ = peach_glass::sdfContentSurfaces.acquire(parent, std::ceil(width * dpr),
                                                         std::ceil(height * dpr));
        heldContent_ = sk_ref_sp(content_);
        if (!content_) return;
        const double margin = 3 * max(0, gaussian) * dpr + 2;
        const double left = std::floor(min(ax, bx) * dpr - margin);
        const double top = std::floor(min(ay, by) * dpr - margin);
        const double right = std::ceil(max(ax + aw, bx + bw) * dpr + margin);
        const double bottom = std::ceil(max(ay + ah, by + bh) * dpr + margin);
        left_ = left;
        top_ = top;
        fieldW_ = static_cast<int>(max(1, right - left));
        fieldH_ = static_cast<int>(max(1, bottom - top));
    }

    ~SdfDisplacementDraw() {
        restore();
        peach_glass::sdfContentSurfaces.release(content_);
        if (field_) peach_glass::sdfFieldSurfaces.release(field_);
    }

    SkCanvas* canvas() { return content_->getCanvas(); }

    int prepare(double x, double y, double dpr) {
        if (!content_) return 1;
        x_ = x;
        y_ = y;
        dpr_ = dpr;
        auto canvas = content_->getCanvas();
        canvas->clear(SK_ColorTRANSPARENT);
        canvas->save();
        saved_ = true;
        canvas->scale(dpr, dpr);
        canvas->translate(-x, -y);
        return 0;
    }

    void restore() {
        if (!saved_) return;
        content_->getCanvas()->restore();
        saved_ = false;
    }

    bool draw(SkCanvas* canvas, const float* values) {
        float first[8], second[8];
        shape(values, first);
        shape(values + 5, second);
        std::array<float, 18> generated{};
        std::copy(first, first + 8, generated.begin());
        std::copy(second, second + 8, generated.begin() + 8);
        generated[16] = dpr_;
        generated[17] = values[12] > 0 ? 2.799999952316284f * values[12] + 1 / dpr_ : -1;
        const auto compositor = sampledSdfWarpEffect();
        if (!compositor) return false;
        const float sigma = std::max(0.0f, values[12]) * dpr_;
        const CachedField::Key key = {left_, top_, fieldW_, fieldH_, sigma, generated};
        auto& cache = fieldCache();
        sk_sp<SkImage> map;
        float scale = 1;
        auto found = std::find_if(cache.begin(), cache.end(), [&](const CachedField& entry) {
            return entry.parent == parent_ && entry.key == key;
        });
        if (found != cache.end()) {
            map = found->map;
            scale = found->scale;
        } else {
            field_ = peach_glass::sdfFieldSurfaces.acquire(parent_, fieldW_, fieldH_,
                                                           kRGBA_F16_SkColorType);
            heldField_ = sk_ref_sp(field_);
            if (!field_) return false;
            auto sourceField = SdfField::generate(field_, generated.data(), left_, top_);
            if (!sourceField) return false;
            map = SdfField::filter(field_, sourceField, sigma, scale);
            if (!map) return false;
            if (cache.size() >= 8) cache.erase(cache.begin());
            cache.push_back({parent_, key, map, scale});
        }
        SkPaint paint;
        auto source = peach_surface_snapshot::snapshot(content_);
        if (!source || !map) return false;
        const auto sampling = SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kNone);
        const auto fieldTransform = SkMatrix::MakeAll(scale, 0, left_, 0, scale, top_, 0, 0, 1);
        sk_sp<SkShader> children[] = {
            source->makeShader(SkTileMode::kDecal, SkTileMode::kDecal, sampling),
            map->makeShader(SkTileMode::kClamp, SkTileMode::kClamp, sampling, &fieldTransform),
        };
        if (!children[0] || !children[1]) return false;
        // the compositor's shape uniforms: centre, half size, radius and px
        float uniforms[26];
        std::copy(first, first + 5, uniforms);
        uniforms[5] = first[7];
        const float transforms[] = {1 / dpr_, 0, 0, 1 / dpr_, 0, 0,
                                    dpr_, 0, 0, dpr_, 0, 0,
                                    std::max(1e-6f, values[10]), 1, 0, 0,
                                    1, 0, 0, values[11]};
        std::copy(transforms, transforms + 20, uniforms + 6);
        auto shader = compositor->makeShader(SkData::MakeWithCopy(uniforms, sizeof(uniforms)),
                                             children, 2);
        if (!shader) return false;
        paint.setShader(shader);
        paint.setBlendMode(SkBlendMode::kSrcOver);
        canvas->save();
        canvas->translate(x_, y_);
        canvas->scale(1 / dpr_, 1 / dpr_);
        canvas->drawRect(SkRect::MakeWH(content_->width(), content_->height()), paint);
        canvas->restore();
        return true;
    }

private:
    struct CachedField {
        struct Key {
            float left, top;
            int width, height;
            float sigma;
            std::array<float, 18> generated;
            bool operator==(const Key&) const = default;
        };
        SkSurface* parent;
        Key key;
        sk_sp<SkImage> map;
        float scale;
    };
    static std::vector<CachedField>& fieldCache() {
        static std::vector<CachedField> cache;
        return cache;
    }
    void shape(const float* input, float* output) const {
        const float hx = input[2] / 2, hy = input[3] / 2;
        const float values[] = {input[0] + hx, input[1] + hy, hx, hy,
                                input[4], 0, 0, 1 / dpr_};
        std::copy(values, values + 8, output);
    }
    SkSurface* parent_ = nullptr;
    SkSurface* content_ = nullptr;
    SkSurface* field_ = nullptr;
    sk_sp<SkSurface> heldContent_, heldField_;
    int fieldW_ = 1, fieldH_ = 1;
    float left_ = 0, top_ = 0;
    float x_ = 0, y_ = 0, dpr_ = 1;
    bool saved_ = false;
};
}
#endif
