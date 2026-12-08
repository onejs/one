#ifndef PEACH_PAINT_GLASS_TINT_H_
#define PEACH_PAINT_GLASS_TINT_H_

#include "boundary_policy.h"
#include "glass.h"
#include "../core/style/color_parse.h"

#include <unordered_map>
#include <vector>

#include "include/core/SkColorFilter.h"

// a material tint (`_liquidGlassMaterialTint`): the node's paint multiplied by
// the light or dark tint that the adaptive glass above it resolved this frame
namespace peach_glass_tint {

struct Record {
    bool set = false;
    float light[4] = {}, dark[4] = {};
};

inline std::vector<Record> records;

inline const Record* at(int slot) {
    return slot < static_cast<int>(records.size()) && records[slot].set ? &records[slot] : nullptr;
}

inline void build(int slot) {
    if (!(peach_paint::styleFacts(slot).policyBits & peach_paint::kPolicyGlassMaterialTint) && !at(slot)) return;
    const auto& tint = peach_paint::policyStyle(slot, "_liquidGlassMaterialTint");
    if (!tint.truthy() && !at(slot)) return;
    if (slot >= static_cast<int>(records.size())) records.resize(slot + 1);
    Record& record = records[slot];
    record = {};
    if (!tint.truthy()) return;
    record.set = true;
    const auto color = [&](const char* name, float* out) {
        const auto& value = tint.get(name);
        if (value.kind != peach_paint::kString ||
            !peach_style_store::parseCssColor(value.text, out))
            std::fill(out, out + 4, 0.f);
    };
    color("light", record.light);
    color("dark", record.dark);
}

// premultiplied RGBA tint resolved from the adaptive glass above `slot`,
// matching materialTintEffect(). false while no glass above it has drawn
inline bool resolvedTint(const Record& record, int slot,
                         const std::unordered_map<double, peach_glass::Ink>& inks,
                         float out[4], const float* base = nullptr) {
    const int glass = peach_paint::policyAdaptiveGlass(slot, true);
    if (glass < 0) return false;
    const auto found = inks.find(peach_paint::policyInteger(glass, peach_scene::kTag));
    if (found == inks.end()) return false;
    const float r = base ? base[0] : 1, g = base ? base[1] : 1, b = base ? base[2] : 1;
    const float t = found->second.uniforms[14];
    const float la = record.light[3], da = record.dark[3];
    out[0] = (1 - t) * (record.dark[0] * r * da) + t * (record.light[0] * r * la);
    out[1] = (1 - t) * (record.dark[1] * g * da) + t * (record.light[1] * g * la);
    out[2] = (1 - t) * (record.dark[2] * b * da) + t * (record.light[2] * b * la);
    out[3] = (1 - t) * da + t * la;
    return true;
}

inline sk_sp<SkColorFilter> colorFilter(const float rgba[4]) {
    const float m[20] = {
        rgba[0], 0, 0, 0, 0,
        0, rgba[1], 0, 0, 0,
        0, 0, rgba[2], 0, 0,
        0, 0, 0, rgba[3], 0,
    };
    return SkColorFilters::Matrix(m);
}

// the tint over the glass's appearance of this frame, carrying `base`'s colour
// when the node's one paint is its fill. null while no glass above it has drawn
inline sk_sp<SkShader> shader(const Record& record, int slot,
                              const std::unordered_map<double, peach_glass::Ink>& inks,
                              const float* base) {
    const int glass = peach_paint::policyAdaptiveGlass(slot, true);
    if (glass < 0) return nullptr;
    const auto found = inks.find(peach_paint::policyInteger(glass, peach_scene::kTag));
    const auto effect = peach_glass::materialTintEffect();
    if (found == inks.end() || !effect) return nullptr;
    const float r = base ? base[0] : 1, g = base ? base[1] : 1, b = base ? base[2] : 1;
    const float uniforms[9] = {record.light[0] * r, record.light[1] * g, record.light[2] * b,
                               record.light[3], record.dark[0] * r, record.dark[1] * g,
                               record.dark[2] * b, record.dark[3], found->second.uniforms[14]};
    return effect->makeShader(SkData::MakeWithCopy(uniforms, sizeof(uniforms)), nullptr, 0);
}

// the layer a node that paints more than its fill multiplies whole, bounded
// like a leaf's opacity layer. uses a constant diagonal color filter on the
// layer paint instead of an extra kModulate runtime-shader draw.
struct Layer {
    bool open_ = false;

    void open(SkCanvas* canvas, sk_sp<SkColorFilter> filter, double x, double y, double w, double h) {
        if (!filter) return;
        const double pad = std::max(8.0, std::max(w, h) * 0.5);
        const SkRect bounds = SkRect::MakeLTRB(
            static_cast<float>(x - pad), static_cast<float>(y - pad),
            static_cast<float>(x + w + pad), static_cast<float>(y + h + pad));
        SkPaint paint;
        paint.setColorFilter(std::move(filter));
        canvas->saveLayer(&bounds, &paint);
        open_ = true;
    }
    void close(SkCanvas* canvas) {
        if (!open_) return;
        open_ = false;
        canvas->restore();
    }
};

}  // namespace peach_glass_tint

#endif
