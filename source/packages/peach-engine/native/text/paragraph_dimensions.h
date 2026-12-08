#pragma once
#include "metric_policy.h"
namespace skia::textlayout { class Paragraph; }
namespace peach_text {
struct ParagraphDimensionPolicy {
  double pixel;
  double epsilon;
  double textLength;
  double lineHeight;
  double leading;
  double adjustment;
  double trim;
  WidthPolicy widthPolicy;
  HeightPolicy heightPolicy;
  double paddingTop;
  double paddingBottom;
};
void measureParagraphDimensions(skia::textlayout::Paragraph& paragraph, double width,
                                const ParagraphDimensionPolicy& policy, double* result);
}
