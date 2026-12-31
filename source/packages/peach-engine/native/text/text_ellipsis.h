#pragma once
#include "text_runs.h"

namespace peach_text {
enum class Ellipsis { clip, head, middle, tail };
struct ShapeStyle {
    RunTypography run;
    uint32_t textAlign = 4;
    std::optional<uint32_t> textDirection;
    RunPersonality personality;
};
constexpr double kNoLineBreakLayoutWidth = 1e7;
void clearTextWidthCache();
void dropWidgetFontWidths(uintptr_t owner);
double measureTextWidth(const std::u16string& text, const ShapeStyle& style);
// one line in the iOS system font, tracking included
double systemTextWidth(const std::u16string& text, double size, int weight, double scale);
std::optional<TextTightening> tightenText(const std::u16string& text, double maxWidth,
                                        const ShapeStyle& style, double limit);
struct TruncatingLine {
    size_t start, length;
    bool softWrap;
};
std::optional<TruncatingLine> truncatingLine(const std::u16string& text, double maxWidth,
                                             const ShapeStyle& style, int maxLines);
TailTruncation truncateTail(const std::u16string& text, double maxWidth, const ShapeStyle& style,
                            std::optional<double> untruncatedWidth = {});
std::u16string ellipsizeText(const std::u16string& text, double maxWidth, Ellipsis mode,
                            const ShapeStyle& style, int maxLines, bool evenMiddle,
                            std::optional<double> untruncatedWidth = {}, bool label = false);
TextRuns tailTruncationRuns(const TailTruncation& truncation, const RunTypography& typography,
                            const RunPersonality& personality);
void addTailTruncationRuns(peach_paragraph_program::Writer& writer, const TailTruncation& truncation,
                           const RunTypography& typography, const RunPersonality& personality);
}  // namespace peach_text
