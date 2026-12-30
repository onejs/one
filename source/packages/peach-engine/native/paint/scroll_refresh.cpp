#include "scroll_refresh.h"
#include "damage.h"
#include "paint_facts.h"
#include "../animation/motion.h"
#include "../core/input/scroll_geometry.h"
#include "../core/input/scroll_personality_rest.h"
#include "../core/input/scroll_scene.h"
#include "../core/input/scroll_sticky.h"
#include "../core/scene_slots.h"
#include "../scene_table.h"
#include "../text/font_registry.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkColor.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkRect.h"
#include "modules/skparagraph/include/ParagraphBuilder.h"
#include "modules/skunicode/include/SkUnicode_icu.h"
#include <algorithm>
#include <cmath>

extern "C" peach_node peach_scene_node_handle(int slot);

namespace {
using namespace peach::scroll;
namespace para = skia::textlayout;

constexpr double kTitleFontSize = 12;
// batch112-uikit-refresh-control-pull-and-spoke-audit.md
constexpr double kRefreshDismissMs = 300, kRefreshDismissScale = 0.001;
// iOS 27 parent spin and child dismissal presentation transform.
constexpr double kRefreshRotation = M_PI - 0.01;

double jmin(double a, double b) {
    if (std::isnan(a) || std::isnan(b)) return NAN;
    return a == b ? std::signbit(a) ? a : b : a < b ? a : b;
}
double jmax(double a, double b) {
    if (std::isnan(a) || std::isnan(b)) return NAN;
    return a == b ? std::signbit(a) ? b : a : a > b ? a : b;
}
SkColor4f alpha(SkColor4f c, double amount) {
    c.fA = static_cast<float>(static_cast<double>(c.fA) * amount);
    return c;
}
void arc(SkCanvas& canvas, SkPaint& paint, double cx, double cy, double radius, double start,
         double sweep) {
    SkPathBuilder path;
    path.addArc(SkRect::MakeLTRB(cx - radius, cy - radius, cx + radius, cy + radius), start, sweep);
    canvas.drawPath(path.detach(), paint);
}
void petals(SkCanvas& canvas, SkPaint& paint, SkColor4f tint, double cx, double cy,
            double rotation, double step, double opacity, double instanceAlpha, double instanceOffset) {
    constexpr int count = 8;
    constexpr double stroke = 11.0 / 3, inner = 5 + stroke / 2, outer = 15 - stroke / 2, center = 1.0 / 6;
    paint.setStyle(SkPaint::kStroke_Style);
    paint.setStrokeWidth(stroke);
    for (int i = 0; i < count; ++i) {
        const double instance = std::fmod(count + i - step, count);
        const double amount = opacity * std::clamp(instanceAlpha + instance * instanceOffset, 0.0, 1.0);
        if (amount <= 0) continue;
        paint.setColor4f(alpha(tint, amount), nullptr);
        const double angle = rotation + (static_cast<double>(i) / count) * M_PI * 2 - M_PI / 2;
        const double co = std::cos(angle), si = std::sin(angle);
        canvas.drawLine(cx + co * inner - si * center, cy + si * inner + co * center,
                        cx + co * outer - si * center, cy + si * outer + co * center, paint);
    }
}
// a color the props carry as its light then dark rgba
SkColor4f schemeColor(const peach_paint::PaintValue& value, bool dark) {
    if (value.kind != peach_paint::kArray || value.elements.size() != 8) return {0, 0, 0, 0};
    const size_t at = dark ? 4 : 0;
    return {static_cast<float>(value.elements[at].number),
            static_cast<float>(value.elements[at + 1].number),
            static_cast<float>(value.elements[at + 2].number),
            static_cast<float>(value.elements[at + 3].number)};
}

// the title as react native's RefreshControl sets it: one centered line of
// the system face, built as canvaskit's ParagraphStyle defaults it
void drawTitle(SkCanvas& canvas, const std::string& title, double fontSize, SkColor4f color,
               double x, double y, double w, const peach_paint::RefreshFrame& frame) {
    para::ParagraphStyle style;
    if (!frame.android) style.turnHintingOff();
    style.turnSubpixelOff();
    style.setCoreTextGlyphs(false);
    style.setCoreTextHorizontalPhases(false);
    style.setDeferOverlongWords(!frame.android);
    style.setReplaceTabCharacters(false);
    style.setApplyRoundingHack(true);
    style.setLocalBaselineScale(0);
    style.setAdvanceRoundingScale(frame.android ? static_cast<float>(frame.scale) : 0);
    style.setEllipsis(SkString());
    style.setTextAlign(para::TextAlign::kCenter);
    style.setTextDirection(para::TextDirection::kLtr);
    style.setTextHeightBehavior(para::TextHeightBehavior::kAll);
    para::TextStyle text;
    text.setColor(color.toSkColor());
    text.setFontSize(static_cast<float>(fontSize));
#ifndef PEACH_STANDALONE_CORE
    std::vector<SkString> families;
    for (const auto& family : peach_text::resolveFontFamilies("SF Pro", frame.android))
        families.emplace_back(family.c_str());
    text.setFontFamilies(std::move(families));
#endif
    style.setTextStyle(text);
    auto builder = para::ParagraphBuilder::make(style, sk_ref_sp(frame.fonts), SkUnicodes::ICU::Make());
    if (!builder) return;
    builder->addText(title.c_str(), title.size());
    auto paragraph = builder->Build();
    if (!paragraph) return;
    paragraph->layout(static_cast<float>(w));
    paragraph->paint(&canvas, static_cast<float>(x), static_cast<float>(y));
}
}  // namespace

bool peach_paint::refreshShows(int slot) {
    const auto& facts = nodeFacts(slot);
    return ((facts.flags & kNodeOnRefresh) && !(facts.flags & kNodeRefreshDisabled)) ||
           (facts.flags & kNodeRefreshHolding) || facts.refreshPull > 0;
}

namespace peach_paint {
static bool renderRefresh(SkCanvas* canvas, int slot, double x, double y, double w, double h,
                          const RefreshFrame& frame, peach_damage::Damage* bounds) {
    if ((!bounds && !canvas) || !refreshShows(slot)) return false;
    const auto& facts = nodeFacts(slot);
    const bool holding = (facts.flags & kNodeRefreshHolding) != 0;
    const double progress = std::isnan(facts.refreshPull) ? 0 : facts.refreshPull;
    const auto node = peach_scene_node_handle(slot);
    if (!holding && progress <= 0) {
        if (!bounds && !frame.android) {
            if (auto* state = peach_core_scene::sceneSlots().scrollChrome(node, false)) {
                state->refresh_reveal_pull.reset();
                state->refresh_started.reset();
                state->refresh_dismiss_begin.reset();
            }
        }
        return false;
    }
    const auto& props = nodeProps(slot);
    const auto& titleValue = props.get("__refreshTitle");
    const auto& fontValue = props.get("__refreshTitleFontSize");
    const double rawFontSize =
            fontValue.defined() && fontValue.kind != kNull ? fontValue.numericValue() : kTitleFontSize;
    const double fontSize = std::isfinite(rawFontSize) && rawFontSize > 0 ? rawFontSize : kTitleFontSize;
    const auto& sizeValue = props.get("__refreshSize");
    const int size = sizeValue.kind == kString && sizeValue.text == "large" ? 1
                     : sizeValue.kind == kNumber && sizeValue.number == 0 ? 2
                                                                          : 0;
    const auto* record = peach_core_scene::sceneSlots().record(node);
    // a uikit control draws its own title and only asks for the room.
    const bool hasTitle = titleValue.truthy() ||
            (record && record->scrollConfig.size() > kScrollRefreshHasTitle && record->scrollConfig[kScrollRefreshHasTitle]);
    const double rawProgressOffset =
            record && record->scrollConfig.size() > kScrollRefreshProgressViewOffset
                    ? record->scrollConfig[kScrollRefreshProgressViewOffset]
                    : 0;
    const double progressOffset = std::isfinite(rawProgressOffset) ? rawProgressOffset : 0;
    const double rawColorBits = props.get("__refreshColorBits").number;
    const int colors = std::isfinite(rawColorBits) ? static_cast<int>(rawColorBits) : 0;
    const SkColor4f tint = schemeColor(props.get("__refreshTint"), frame.dark);
    const SkColor4f titleColor =
            colors & 4 ? schemeColor(props.get("__refreshTitleColor"), frame.dark) : SkColor4f{0, 0, 0, 1};
    const SkColor4f androidColor =
            colors & 8   ? schemeColor(props.get("__refreshColor"), frame.dark)
            : colors & 1 ? tint
                         : SkColor4f{26.f / 255, 115.f / 255, 232.f / 255, 1};
    const SkColor4f background =
            colors & 16 ? schemeColor(props.get("__refreshBackground"), frame.dark) : SkColor4f{1, 1, 1, 1};
    const double rawInset = record && record->scrollConfig.size() > kScrollRefreshBaseTopInset
                                    ? record->scrollConfig[kScrollRefreshBaseTopInset]
                                    : 0;
    const double inset = std::isfinite(rawInset) ? rawInset : 0;
    const double rawOffset = peach_scene::scene_doubles[slot * peach_scene::kF64Stride + peach_scene::kScrollY];
    const double offset = std::isfinite(rawOffset) ? rawOffset : 0;
    const int platform = frame.android ? PEACH_PERSONALITY_ANDROID : PEACH_PERSONALITY_IOS;
    const double scale = std::isfinite(frame.scale) && frame.scale > 0 ? frame.scale : 1;

    const ScrollPersonality scroll(static_cast<peach_personality>(platform));
    const double minOffset = scroll_start_offset(platform, inset);
    const double held = frame.android && (holding || progress > 0)
                                ? holding ? refresh_hold_offset(scroll, hasTitle, 12, hasTitle ? scale : 1)
                                          : progress * refresh_trigger_threshold(scroll, h, hasTitle, fontSize,
                                                                                 hasTitle ? scale : 1)
                                : 0;
    const double overscroll = jmax(minOffset - offset, held);
    if (overscroll <= 0) return false;
    auto* stored = peach_core_scene::sceneSlots().scrollChrome(node, true);
    if (!stored) return false;
    auto& state = *stored;
    SkPaint paint;
    paint.setAntiAlias(true);
    paint.setStrokeCap(SkPaint::kRound_Cap);
    const double cx = x + w / 2;
    if (frame.android) {
        const double diameter = size == 1 || size == 2 ? 56 : 40;
        const double radius = diameter / 2;
        const double stroke = jmax(3, std::floor(diameter * 0.09 + 0.5));
        const double cy = y + progressOffset + jmax(radius + 8, jmin(overscroll, 72));
        if (bounds) {
            *bounds = {cx-radius-1, cy-radius-1, cx+radius+1, cy+radius+1, false, false};
            return false;
        }
        paint.setStyle(SkPaint::kFill_Style);
        paint.setColor4f(alpha(background, jmin(1, progress * 1.5)), nullptr);
        canvas->drawCircle(cx, cy, radius, paint);
        paint.setStyle(SkPaint::kStroke_Style);
        paint.setStrokeWidth(stroke);
        paint.setColor4f(androidColor, nullptr);
        if (holding || progress >= 1) {
            if (std::isfinite(frame.now)) {
                if (!state.refresh_started) state.refresh_started = frame.now;
                const double elapsed = std::max(0.0, frame.now - *state.refresh_started);
                arc(*canvas, paint, cx, cy, radius - stroke, std::fmod(elapsed / 5, 360) - 90, 270);
            } else {
                arc(*canvas, paint, cx, cy, radius - stroke, -90, 270);
            }
            return true;
        }
        const double clamped = jmin(1, progress);
        arc(*canvas, paint, cx, cy, radius - stroke, -90 + clamped * 180, jmax(8, clamped * 300));
        state.refresh_started.reset();
        return false;
    }
    const double cy = y + progressOffset - minOffset +
        refresh_hold_offset(scroll, hasTitle, fontSize, hasTitle ? scale : 1) / 2;
    if (bounds) {
        if (titleValue.truthy()) *bounds = {x, y, x+w, y+h, false, false};
        else if (holding || state.refresh_started || overscroll > kRefreshHiddenHeight)
            *bounds = {cx-16, cy-16, cx+16, cy+16, false, false};
        return false;
    }
    const double maximum = refresh_maximum_snapping_height(h, hasTitle, fontSize, scale);
    const SkColor4f secondaryLabel = frame.dark ? SkColor4f{235.f / 255, 235.f / 255, 245.f / 255, 0.6f}
                                                : SkColor4f{60.f / 255, 60.f / 255, 67.f / 255, 0.6f};
    const SkColor4f seedTint = colors & 2 ? tint : secondaryLabel;
    // the replicator multiplies its tint into the identically tinted seed.
    const SkColor4f effectiveTint = {
        seedTint.fR * seedTint.fR, seedTint.fG * seedTint.fG, seedTint.fB * seedTint.fB, seedTint.fA};
    state.syncRefresh(holding, progress > 0 && overscroll > kRefreshHiddenHeight, overscroll,
                      frame.now);
    const bool dismissing = state.refresh_dismiss_begin.has_value();
    if (state.refresh_started) {
        double dismissal = 0;
        if (dismissing) {
            const double phase = (frame.now - *state.refresh_dismiss_begin) / kRefreshDismissMs;
            if (phase >= 1 || overscroll <= kRefreshHiddenHeight) {
                state.refresh_started.reset();
                state.refresh_dismiss_begin.reset();
                return false;
            }
            dismissal = peach_motion::sampleCubicBezierEasing(std::max(0.0, phase), .42, 0, .58, 1);
        }
        const double elapsed = std::max(0.0, frame.now - *state.refresh_started);
        const double seed = dismissing ? 0 : std::fmod(std::floor(elapsed / 125), 8);
        // iOS 27 presentation samples of the four-second instance-color spring.
        const double phase = M_PI * elapsed / 1000;
        const double instanceAlpha = elapsed < 4000 ? (1 + phase) * std::exp(-phase) : 0;
        const double rotation = kRefreshRotation * (1 - instanceAlpha + dismissal);
        {
            SkAutoCanvasRestore restore(canvas, dismissing);
            if (dismissing) {
                const double shrink = std::lerp(1.0, kRefreshDismissScale, dismissal);
                canvas->translate(cx, cy);
                canvas->scale(shrink, shrink);
                canvas->translate(-cx, -cy);
            }
            petals(*canvas, paint, effectiveTint, cx, cy, rotation, seed, 1, instanceAlpha,
                   static_cast<double>(0.08f) * (1 - instanceAlpha));
        }
    } else if (overscroll > kRefreshHiddenHeight && state.refresh_reveal_pull && maximum > 0 &&
               std::isfinite(maximum)) {
        const double time = std::min(1.0, overscroll / maximum);
        const double begin = std::min(1.0, *state.refresh_reveal_pull / maximum);
        const double reveal = peach_motion::sampleCubicBezierEasing(
            std::max(0.0, time - begin), .42, 0, .58, 1);
        petals(*canvas, paint, effectiveTint, cx, cy, 0, 0, reveal, 1, reveal - 1);
    }
    if (titleValue.kind == kString && titleValue.truthy() && frame.text && frame.fonts) {
        const double titleAlpha =
                holding ? 1 : (maximum > 0 && std::isfinite(maximum) ? jmin(1, overscroll / maximum) : 0);
        drawTitle(*canvas, titleValue.text, fontSize, alpha(titleColor, titleAlpha), x,
                  cy - 50 + std::ceil(36.5 * scale) / scale + 32, w, frame);
    }
    return holding || dismissing;
}

bool drawScrollRefresh(SkCanvas* canvas, int slot, double x, double y, double w,
                       double h, const RefreshFrame& frame) {
    return renderRefresh(canvas, slot, x, y, w, h, frame, nullptr);
}

void advanceRefreshPaint(double now, const peach::scroll::ChromeDamage& damage) {
    const auto& device = peach_core_scene::sceneDevice();
    RefreshFrame frame{device.personality == PEACH_PERSONALITY_ANDROID, false, false, now,
                       device.scale > 0 ? device.scale : 1, nullptr};
    auto& slots = peach_core_scene::sceneSlots();
    for (auto it = refreshPaintBoxes.begin(); it != refreshPaintBoxes.end();) {
        const int slot = it->first;
        if (slot < 0 || static_cast<size_t>(slot) >= slots.capacity() ||
            slots.resolve(slots.handle(slot)) != slot) {
            it = refreshPaintBoxes.erase(it);
            continue;
        }
        const auto& b = it->second;
        const peach_damage::Damage previous{b[0], b[1], b[2], b[3], false, b[2] <= b[0] || b[3] <= b[1]};
        auto next = peach_damage::kNoDamage;
        const double* d = peach_scene::scene_doubles + slot * peach_scene::kF64Stride;
        const bool active = renderRefresh(
            nullptr, slot, 0, 0, d[peach_scene::kWidth], d[peach_scene::kHeight], frame, &next);
        damage(slot, peach_damage::join(previous, next));
        const auto& facts = nodeFacts(slot);
        if (!active && !(facts.flags & kNodeRefreshHolding) && !(facts.refreshPull > 0)) {
            it = refreshPaintBoxes.erase(it);
        } else {
            it->second = {next.left, next.top, next.right, next.bottom};
            ++it;
        }
    }
}
} // namespace peach_paint
