#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// yoga's text measurement: the box a text takes at a width, its lines and
// guides, and the paragraph a node keeps so native relayout can resize it.
// peach_scene_text operations 36 to 39 on a text slot, or slot -1 for the
// scratch typography a nodeless measurement wrote.
//
// 36 stages a measurement. data: the kStage* flags, the width and height
// bound, the line limit, the fabric epsilon, the utf16 text pointer and
// length, a scratch style's numberOfLines and ellipsize mode (clip 0, head 1,
// middle 2, tail 3), then the font collection pointer. returns the shape key's utf16 pointer with its
// length in data[0]; equal keys measure equally at equal widths.
// 37 measures the staged text into the kOut* lanes; returns 0 when no
// paragraph could be built.
// 38 settles the measured paragraph: data[0] 0 keeps or drops it (data[1]
// set when no face loaded while it shaped), 1 forgets the slot's relayout
// recipe, 2 hands the recipe to layout at text revision data[1], 3 rereads
// lines and guides after native relayout gave the slot height data[1].
// 39 forgets the kept paragraph of the slot in data[0].
namespace peach_text {
inline bool pushOutLines(std::string_view strategy, bool label, double lines) {
    return strategy == "standard" || strategy == "push-out" || (strategy.empty() && label && lines > 1);
}


enum TextMeasureStage {
    kStageInk = 1,
    kStageReportsLines = 2,
    kStagePaperText = 4,
    kStageFitsFontSize = 8,
    kStageReactNativeText = 16,
    kStageSwiftUIText = 32,
    kStageRetains = 64,
    kStageAttachments = 128,
    kStageEmojiReady = 256,
    kStageEmptyContent = 512,
    kStagePushOut = 1024,
    kStageTightening = 2048,
};

enum TextMeasureOut {
    kOutWidth = 0,
    kOutHeight,
    kOutRawWidth,
    kOutRawHeight,
    kOutFontScale,
    kOutLineCenter,
    kOutFirstBaseline,
    kOutLastBaseline,
    kOutInkLeft,
    kOutInkTop,
    kOutInkRight,
    kOutInkBottom,
    kOutIntrinsicWidth,
    kOutSingleLine,
    kOutSpaceTop,
    kOutSpaceBottom,
    kOutSpaceLeading,
    // json receipt lanes used only by the detached shape export
    kOutLines,
    kOutLinesLength,
    kOutLanes,
};

struct TextLayoutLine {
    struct Metrics {
        double ascender, capHeight, descender, height, width, x, xHeight, y;
    } metrics;
    std::u16string text;
};

struct TextLayoutLines {
    std::vector<TextLayoutLine> values;
};
using TextLayoutLinesPtr = std::shared_ptr<const TextLayoutLines>;

struct TextMeasureResult {
    std::array<double, kOutLanes> values{};
    std::u16string layoutKey;
    TextLayoutLinesPtr lines;
};
using TextMeasureResultPtr = std::shared_ptr<const TextMeasureResult>;

TextMeasureResultPtr cachedTextMeasurement();
void rememberTextMeasurement(TextMeasureResultPtr result);
void publishTextMeasurements();
std::span<const uint8_t> takeTextMeasurementPacket();
void seedTextMeasurements(std::span<const uint8_t> packet);

std::string encodeTextLayoutLines(const TextLayoutLines& lines, double yOffset = 0);
double textMeasureOperation(int32_t slot, int operation, double* data, TextLayoutLinesPtr* lines = nullptr);
void forgetTextMeasure(int32_t slot);
void forgetTextMeasures();
void dropWidgetFontMeasurements(uintptr_t owner);
void retireTextMeasure(int32_t slot);
bool hasAnyTextMeasure();
// bumps when a font or provider change empties the measurement caches
double textMeasureGeneration();

}  // namespace peach_text
