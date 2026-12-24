#include "numeric_text.h"

#include "../pointer_lane.h"
#include "../text/attributed_paragraph.h"
#include "../text/grapheme_boundaries.h"
#include "modules/skparagraph/include/Paragraph.h"

#include <unicode/uchar.h>
#include <unicode/utf16.h>

#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>

extern "C" int peach_scene_node_valid(uint64_t node);

namespace peach_numeric_text {
namespace {
namespace para = skia::textlayout;

constexpr double kStaggerSpread = 0.1167;
// how far a clip with no neighbouring line reaches past the recording.
constexpr double kOpenClip = 1e5;

// a numeric transition clips the whole recorded paragraph once per grapheme,
// so it keeps each grapheme's extent in the recording's coordinates: its
// horizontal run, its line's box (the frame it scales and rolls in) and the
// vertical span its ink may occupy.
struct Rect { double x, width, top, height, clipTop, clipBottom; };
struct Glyph {
    std::u16string text;
    std::optional<Rect> rect;
};

// the snapshot keeps the complete shaped paragraph. glyph windows retain its
// kerning and font features.
struct Snapshot {
    std::u16string text, key;
    sk_sp<SkPicture> picture;
    std::vector<Glyph> glyphs;
    double x = 0;
};

struct State {
    uint64_t node = 0;
    Snapshot snapshot;
    std::unique_ptr<Paint> paint;
    double startedAt = 0, duration = 0, speed = 1;
};

std::unordered_map<int, State> states;
std::unordered_set<int> active;
std::u16string pendingText, pendingKey;
double frameTime = 0;
uint64_t frameRevision = 0;

bool isNumber(const std::u16string& text) {
    for (int32_t at = 0; at < static_cast<int32_t>(text.size());) {
        UChar32 point;
        U16_NEXT(text.data(), at, static_cast<int32_t>(text.size()), point);
        if (U_GET_GC_MASK(point) & U_GC_N_MASK) return true;
    }
    return false;
}

// reads the geometry from the paragraph the renderer just shaped and recorded
// at (x, y). each line's frame runs to the next line's top, and the first and
// last frames reach the content edges. ink may overflow a compact line box,
// so clips are open above the first line and below the last, and adjacent
// lines split midway between the upper line's descent and the lower ascent.
std::vector<Glyph> glyphGeometry(uintptr_t pointer, bool attributed, const std::u16string& text,
                                 double x, double y, double height) {
    if (!pointer) return {};
    auto* ordinary = reinterpret_cast<para::Paragraph*>(pointer);
    auto* rich = reinterpret_cast<peach_text::AttributedParagraph*>(pointer);
    std::vector<para::LineMetrics> lines;
    if (attributed) lines = rich->lines();
    else ordinary->getLineMetrics(lines);
    struct Band { double top, bottom, clipTop, clipBottom; };
    std::vector<Band> bands;
    double lineTop = y;
    for (size_t index = 0; index < lines.size(); ++index) {
        const auto& line = lines[index];
        const double lineBottom = lineTop + line.fHeight;
        const auto* next = index + 1 < lines.size() ? &lines[index + 1] : nullptr;
        bands.push_back({
            index == 0 ? 0 : lineTop,
            next ? lineBottom : height,
            index ? bands[index - 1].clipBottom : -kOpenClip,
            next ? y + (line.fBaseline + line.fDescent + next->fBaseline - next->fAscent) / 2
                 : kOpenClip,
        });
        lineTop = lineBottom;
    }
    int status = 0;
    const auto boundaries = peach_text::graphemeBoundaries(text, status);
    std::vector<Glyph> glyphs;
    for (size_t index = 0; index + 1 < boundaries.size(); ++index) {
        const uint32_t start = boundaries[index], end = boundaries[index + 1];
        Glyph glyph{text.substr(start, end - start), {}};
        std::optional<SkRect> rect;
        if (attributed) {
            const auto rects = rich->rects(start, end, para::RectHeightStyle::kTight,
                                           para::RectWidthStyle::kTight);
            if (!rects.empty())
                rect = SkRect::MakeLTRB(rects[0].left, rects[0].top, rects[0].right, rects[0].bottom);
        } else {
            const auto rects = ordinary->getRectsForRange(
                    start, end, para::RectHeightStyle::kTight, para::RectWidthStyle::kTight);
            if (!rects.empty()) rect = rects[0].rect;
        }
        size_t line = 0;
        while (line < lines.size() && start >= lines[line].fEndIncludingNewline) ++line;
        if (rect && !bands.empty()) {
            const Band& band = bands[line < lines.size() ? line : bands.size() - 1];
            glyph.rect = Rect{x + rect->left(), double(rect->right()) - rect->left(), band.top,
                              band.bottom - band.top, band.clipTop, band.clipBottom};
        }
        glyphs.push_back(std::move(glyph));
    }
    return glyphs;
}

// ios 27 presentation captures: independent opacity and roll springs.
void begin(State& state, Snapshot& next, double x, double fontSize, double speed, double delay,
           double direction, double now) {
    const auto& before = state.snapshot.glyphs;
    const auto& after = next.glyphs;
    const size_t count = std::max(before.size(), after.size());
    state.paint = std::make_unique<Paint>(state.snapshot.picture.get(), next.picture.get(),
                                          static_cast<int>(count));
    double* parameters = state.paint->parameters.data();
    const double header[kHeader] = {0.338707, 0.411048, 0.552979, 0.046276 + delay, 0, 0.376,
                                    fontSize * 61.904 / 144, fontSize * 25.943 / 144, direction};
    std::copy_n(header, kHeader, parameters);
    // a digit-count change rolls every digit, so only a leading symbol run
    // stays put.
    size_t prefix = 0;
    while (prefix < std::min(before.size(), after.size()) &&
           before[prefix].text == after[prefix].text &&
           (before.size() == after.size() || !isNumber(before[prefix].text)))
        ++prefix;
    int changed = 0;
    const double originOffset = state.snapshot.x - x;
    for (size_t index = 0; index < count; ++index) {
        const size_t oldIndex = index < prefix ? index : index - (count - before.size());
        const size_t newIndex = index < prefix ? index : index - (count - after.size());
        // an index left of the longer text's extra glyphs wraps past the size
        const Glyph* oldGlyph = oldIndex < before.size() && (index < prefix || oldIndex >= prefix)
                ? &before[oldIndex] : nullptr;
        const Glyph* newGlyph = newIndex < after.size() && (index < prefix || newIndex >= prefix)
                ? &after[newIndex] : nullptr;
        const Rect* oldRect = oldGlyph && oldGlyph->rect ? &*oldGlyph->rect : nullptr;
        const Rect* newRect = newGlyph && newGlyph->rect ? &*newGlyph->rect : nullptr;
        const bool unchanged = oldIndex == newIndex && newIndex < prefix;
        const double oldTop = oldRect ? oldRect->top : newRect ? newRect->top : 0;
        const double newTop = newRect ? newRect->top : oldTop;
        const double glyph[kGlyph] = {
            oldRect ? oldRect->x : 0,
            oldRect ? oldRect->width : 0,
            newRect ? newRect->x : 0,
            newRect ? newRect->width : 0,
            oldRect ? oldRect->x + originOffset : newRect ? newRect->x : 0,
            newRect ? newRect->x : oldRect ? oldRect->x + originOffset : 0,
            unchanged ? 1.0 : 0.0,
            unchanged ? 0.0 : changed++,
            oldTop,
            oldRect ? oldRect->height : 0,
            newTop,
            newRect ? newRect->height : 0,
            oldRect ? oldRect->clipTop : 0,
            oldRect ? oldRect->clipBottom : 0,
            newRect ? newRect->clipTop : 0,
            newRect ? newRect->clipBottom : 0,
        };
        std::copy_n(glyph, kGlyph, parameters + kHeader + index * kGlyph);
    }
    // ios spreads the changed glyphs' starts over one fixed interval, so each
    // glyph's offset shrinks as more of them change.
    const double safeSpeed = std::isfinite(speed) && speed > 0 ? speed : 1.0;
    const double safeDelay = std::isfinite(delay) && delay >= 0 ? delay : 0.0;
    parameters[4] = kStaggerSpread / std::max(1, changed - 1);
    state.speed = safeSpeed;
    state.startedAt = now;
    state.duration = (1.5 + safeDelay + (changed > 1 ? kStaggerSpread : 0)) / safeSpeed;
}

State* held(uint64_t node) {
    const auto found = states.find(static_cast<uint32_t>(node));
    return found != states.end() && found->second.node == node ? &found->second : nullptr;
}

}  // namespace

double time() { return frameTime; }
uint64_t clockRevision() { return frameRevision; }
void retire(int slot) {
    if (!states.empty()) states.erase(slot);
    if (!active.empty()) active.erase(slot);
}
bool hasAny() { return !states.empty() || !active.empty(); }

double operation(uint64_t node, int operation, double* data) {
    // the frame's tick: data[0] is the animation time. the slots of the texts
    // mid transition come back, their count at data[0], and a finished one
    // is listed once more so its settled text paints
    if (operation == 10) {
        if (!data) return 0;
        static std::vector<int32_t> slots;
        slots.clear();
        const double now = data[0];
        frameTime = now;
        frameRevision++;
        for (auto at = states.begin(); at != states.end();) {
            if (!peach_scene_node_valid(at->second.node)) {
                active.erase(at->first);
                at = states.erase(at);
                continue;
            }
            State& state = at->second;
            if (active.count(at->first)) {
                if ((now - state.startedAt) / 1000 >= state.duration) {
                    state.paint.reset();
                    active.erase(at->first);
                }
                slots.push_back(at->first);
            }
            ++at;
        }
        data[0] = static_cast<double>(slots.size());
        return static_cast<double>(reinterpret_cast<uintptr_t>(slots.data()));
    }
    if (operation == 11) return static_cast<double>(active.size());
    if (!peach_scene_node_valid(node)) return 0;
    const int slot = static_cast<uint32_t>(node);
    if (operation == 9) {
        retire(slot);
        return 1;
    }
    // whether the text needs a new recording: data holds its utf16 text and
    // snapshot key as pointer and length pairs
    if (operation == 7) {
        if (!data) return 0;
        const auto assignUtf16 = [](std::u16string& target, double ptrLane, double lenLane) {
            const auto* ptr = peach::lanePointer<char16_t>(ptrLane);
            const size_t len =
                std::isfinite(lenLane) && lenLane > 0 ? static_cast<size_t>(lenLane) : 0;
            if (ptr && len > 0) target.assign(ptr, len);
            else target.clear();
        };
        assignUtf16(pendingText, data[0], data[1]);
        assignUtf16(pendingKey, data[2], data[3]);
        const State* state = held(node);
        return !state || state->snapshot.key != pendingKey;
    }
    if (operation != 8 || !data) return 0;
    // data: canvas, x, y, animation time, then for a new recording its
    // picture, paragraph, attributed, text offset x and y, content height,
    // font size, speed (0 when the change does not animate), delay, direction
    const double x = data[1], now = data[3];
    State* state = held(node);
    if (auto* picture = peach::lanePointer<SkPicture>(data[4])) {
        Snapshot next{pendingText, pendingKey, sk_ref_sp(picture),
                      glyphGeometry(static_cast<uintptr_t>(data[5]), data[6] != 0, pendingText,
                                    data[7], data[8], data[9]),
                      x};
        if (!state) {
            state = &(states[slot] = State{});
            state->node = node;
            active.erase(slot);
        } else {
            state->paint.reset();
            active.erase(slot);
            if (state->snapshot.text != next.text && std::isfinite(data[11]) && data[11] > 0) {
                begin(*state, next, x, data[10], data[11], data[12], data[13], now);
                active.insert(slot);
            }
        }
        state->snapshot = std::move(next);
    }
    if (!state) return 0;
    state->snapshot.x = x;
    if (!state->paint) return 0;
    const double elapsed = (now - state->startedAt) / 1000;
    if (!std::isfinite(elapsed) || elapsed >= state->duration) {
        state->paint.reset();
        active.erase(slot);
        return 0;
    }
    SkCanvas* canvas = peach::lanePointer<SkCanvas>(data[0]);
    if (!canvas) return 0;
    state->paint->draw(canvas, x, data[2], elapsed * state->speed);
    return 1;
}

}  // namespace peach_numeric_text
