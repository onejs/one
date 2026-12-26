#pragma once
#include "../core/peach_core.h"
#include "text_measure.h"
#include <string>
#include <string_view>
#include <vector>
#ifdef PEACH_GUEST
#include <mutex>
#endif


namespace peach_text {
#ifdef PEACH_GUEST
extern std::mutex guestTextMutex;
#endif

struct TextMeasureEnvironment {
  double fontManager, surfaceWidth, surfaceHeight;
  int direction, flags;
  bool synchronous = false;
};

struct DetachedTextRun {
  std::string_view text;
  std::vector<peach_style_entry> style;
  double width = 0, height = 0, baselineOffset = 0;
  double paragraphSpacing = 0, paragraphSpacingBefore = 0;
  double drop = 0;  // an image's baseline above its bottom, negative when it hangs below
};
peach_status configureScratchRuns(std::span<const DetachedTextRun> runs, std::u16string& text);

TextMeasureEnvironment frameMeasureEnvironment(int surface, double fontManager, int flags);
TextMeasureEnvironment detachedMeasureEnvironment();
peach_status measureDetachedText(const TextMeasureEnvironment&, std::span<uint8_t> request);
peach_status measureDetachedText(const TextMeasureEnvironment&, std::span<const uint8_t> style,
    std::string_view text, double width, double height, int lines, double leading, double ascent,
    bool reportLines, TextMeasureResultPtr& result, bool includeInk = false,
    const double* scratchOptions = nullptr, bool allowFontScaling = true,
    std::span<const DetachedTextRun> runs = {}, bool pushOut = false);
double measureDetachedTextWidth(const TextMeasureEnvironment&, std::span<const peach_style_entry>,
                                std::string_view text);
peach_status measureSceneParagraph(peach_node, TextMeasureEnvironment, double width, int lines,
                                   double (&size)[2]);
void prepareInlineAttachments(int slot, const TextMeasureEnvironment& environment);
void publishLayoutTextAccessibility(peach_node node);
void invalidateHostTextMeasure(int slot);
void restoreLayoutTextLines(int slot, double height);
void measureLayoutNode(int slot, const TextMeasureEnvironment& environment,
                       double width, int widthMode, double height, int heightMode,
                       unsigned revision, bool publishOnly, double* result);
void stageLayoutLines(peach_node node, const TextMeasureEnvironment* environment, double width);
bool hasLayoutLines(peach_node node);
bool changedLayoutLines(peach_node node);
TextLayoutLinesPtr takeLayoutLines(peach_node node);
// json text of the dispatched lines event, empty when the node is gone or the write fails
std::string resolveLayoutLines(peach_node node, const TextLayoutLines& lines);
}
