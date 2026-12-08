#include "paragraph_dimensions.h"
#include "modules/skparagraph/include/Paragraph.h"
namespace peach_text {
void measureParagraphDimensions(skia::textlayout::Paragraph& paragraph, double width,
    const ParagraphDimensionPolicy& policy, double* result) {
  std::vector<skia::textlayout::LineMetrics> lines;
  paragraph.getLineMetrics(lines);
  bool wrapped = false;
  for (const auto& line : lines)
    wrapped = wrapped || (!line.fHardBreak && line.fEndIndex < policy.textLength);
  const double intrinsic = paragraph.getMaxIntrinsicWidth();
  double longest = paragraph.getLongestLine();
  if (policy.widthPolicy == peach_text::WidthPolicy::kWidestLine && intrinsic > width &&
      !paragraph.didExceedMaxLines()) {
    longest = 0;
    for (const auto& line : lines) {
      double trailing = 0;
      if (line.fEndIndex > line.fEndExcludingWhitespaces) {
        for (const auto& box : paragraph.getRectsForRange(line.fEndExcludingWhitespaces,
            line.fEndIndex, skia::textlayout::RectHeightStyle::kTight,
            skia::textlayout::RectWidthStyle::kTight)) {
          trailing += static_cast<double>(box.rect.fRight) - static_cast<double>(box.rect.fLeft);
        }
      }
      longest = std::max(longest, line.fWidth + trailing);
    }
  }
  const double rawWidth = policy.widthPolicy == WidthPolicy::kAndroidLayoutWidth
      ? std::min(intrinsic, width) : policy.widthPolicy == WidthPolicy::kFabric && wrapped
      ? width : intrinsic > width ? std::min(longest, width) : intrinsic;
  result[0] = peach_text::roundWidth(rawWidth, policy.pixel, policy.epsilon, policy.widthPolicy);
  const double count = std::max(1.0, static_cast<double>(lines.size()));
  const double rawHeight = policy.heightPolicy == peach_text::HeightPolicy::kAndroidSystem
      ? policy.lineHeight * count + policy.paddingTop + policy.paddingBottom
      : (std::isnan(policy.lineHeight) ? paragraph.getHeight()
      : policy.lineHeight * count + policy.leading * (count - 1)) +
      (lines.size() > 1 ? lines.size() * policy.adjustment : 0) -
      (std::isnan(policy.lineHeight) ? policy.trim : 0);
  result[1] = peach_text::roundHeight(rawHeight, policy.pixel, policy.epsilon,
      policy.heightPolicy);
  result[2] = rawWidth;
  result[3] = rawHeight;
}

}
