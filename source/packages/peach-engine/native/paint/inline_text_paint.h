#pragma once

#include "../core/node_table.h"
#include "../core/peach_core_text.h"
#include "../core/style/peach_core_closure_fields.h"
#include "../layout/inline_layout.h"
#include "../layout/layout.h"
#include "../scene_table.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkFontMetrics.h"
#include "include/core/SkImage.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPicture.h"
#include "include/core/SkPictureRecorder.h"
#include "include/core/SkSurface.h"
#include "include/effects/SkDashPathEffect.h"

#include <algorithm>
#include <cmath>
#include <span>

namespace peach_inline {

struct DecorationStyle {
  uint32_t line;
  uint32_t style;
  SkColor4f color;
  float fontSize;
  peach_block::Length thickness{};
  peach_block::Length underlineOffset{};
};

struct DecorationStroke {
  SkColor4f color;
  SkRect bounds;
  uint32_t style;
  bool strike;
};

template <class ReadStyle>
std::vector<DecorationStroke> decorationStrokes(int slot, const std::vector<Glyphs>& glyphs,
    peach_core_scene::Table& table, ReadStyle readStyle, bool* hasDecorations = nullptr) {
  const auto* fragments = peach_layout::inlineFragments(slot);
  if (!fragments || glyphs.empty()) return {};
  std::vector<DecorationStyle> decorations;
  for (int at = slot; at >= 0; at = table.integers(at)[peach_scene::kParent]) {
    if (!(table.integers(at)[peach_scene::kFlags] & peach_scene::kDisplayContents)) {
      if (auto style = readStyle(at)) decorations.push_back(*style);
    }
    if (peach_layout::stopsTextDecoration(at)) break;
  }
  if (hasDecorations) *hasDecorations = !decorations.empty();

  std::vector<DecorationStroke> strokes;
  for (auto entry = decorations.rbegin(); entry != decorations.rend(); ++entry) {
    if (entry->color.fA == 0) continue;
    SkFont font = glyphs.front().font;
    font.setSize(entry->fontSize);
    SkFontMetrics metrics;
    font.getMetrics(&metrics);
    const float size = font.getSize();
    const auto emLength = [size](peach_block::Length length) {
      return length.unit == peach_block::kPercent ? length.value * size / 100 : length.value;
    };
    float thickness = size / 10;
    const auto width = entry->thickness;
    if (width.unit != peach_block::kUnset) {
      if (width.value == -1) metrics.hasUnderlineThickness(&thickness);
      else thickness = std::round(emLength(width));
    }
    thickness = std::max(1.0f, thickness);
    const auto offset = entry->underlineOffset;
    const float underlineOffset = offset.unit == peach_block::kUnset
        ? std::ceil(thickness / 2) : std::round(emLength(offset));
    const float strikeOffset = metrics.fAscent / 3 - thickness / 2;
    for (const auto& piece : *fragments) {
      const auto run = std::find_if(glyphs.begin(), glyphs.end(), [&](const auto& run) {
        return run.baseline >= piece.y && run.baseline < piece.y + piece.height;
      });
      if (run == glyphs.end() || piece.width <= 0) continue;
      if (entry->line & PEACH_TEXT_DECORATION_UNDERLINE) {
        const float y = std::round(run->baseline + underlineOffset);
        strokes.push_back({entry->color, SkRect::MakeXYWH(piece.x, y, piece.width, thickness),
            entry->style, false});
      }
      if (entry->line & PEACH_TEXT_DECORATION_LINE_THROUGH) {
        const float y = std::round(run->baseline + strikeOffset);
        strokes.push_back({entry->color, SkRect::MakeXYWH(piece.x, y, piece.width, thickness),
            entry->style, true});
      }
    }
  }
  return strokes;
}

inline SkRect secondDecorationStroke(const SkRect& bounds) {
  return bounds.makeOffset(0, std::floor(bounds.height()) + 1);
}

inline void includeDecorationBounds(SkRect& ink, std::span<const DecorationStroke> strokes) {
  for (const auto& stroke : strokes) {
    ink.join(stroke.bounds);
    if (stroke.style == PEACH_ENUM_textDecorationStyle_double)
      ink.join(secondDecorationStroke(stroke.bounds));
  }
}

inline void drawDecorations(SkCanvas* canvas, std::span<const DecorationStroke> strokes, bool strike) {
  for (const auto& stroke : strokes) {
    if (stroke.strike != strike) continue;
    SkPaint paint;
    paint.setColor4f(stroke.color);
    const bool dotted = stroke.style == PEACH_ENUM_textDecorationStyle_dotted;
    const bool dashed = stroke.style == PEACH_ENUM_textDecorationStyle_dashed;
    const auto& bounds = stroke.bounds;
    if (dotted || dashed) {
      const float thickness = bounds.height();
      const float intervals[] = {thickness * (dotted ? 1 : 3), thickness * (dotted ? 1 : 2)};
      paint.setAntiAlias(true);
      paint.setStrokeWidth(thickness);
      paint.setPathEffect(SkDashPathEffect::Make(intervals, 0));
      canvas->drawLine(bounds.left(), bounds.centerY(), bounds.right(), bounds.centerY(), paint);
    } else {
      canvas->drawRect(bounds, paint);
      if (stroke.style == PEACH_ENUM_textDecorationStyle_double)
        canvas->drawRect(secondDecorationStroke(bounds), paint);
    }
  }
}

inline sk_sp<SkPicture> rasterPicture(const sk_sp<SkPicture>& picture, SkRect bounds, double scale,
    double viewportWidth, double viewportHeight) {
  if (!picture || scale <= 0) return picture;
  bounds.fLeft = std::floor(bounds.left() * scale) / scale;
  bounds.fTop = std::floor(bounds.top() * scale) / scale;
  const double width = std::ceil(bounds.width() * scale);
  const double height = std::ceil(bounds.height() * scale);
  if (!(width > 0 && width <= std::ceil(viewportWidth * scale) &&
        height > 0 && height <= std::ceil(viewportHeight * scale))) return picture;
  const SkSurfaceProps props(SkSurfaceProps::kIosTextMask_Flag, kUnknown_SkPixelGeometry, 0, 1);
  const auto info = SkImageInfo::Make(static_cast<int>(width), static_cast<int>(height),
      kRGBA_8888_SkColorType, kPremul_SkAlphaType, SkColorSpace::MakeSRGB());
  auto backing = SkSurfaces::Raster(info, &props);
  if (!backing) return picture;
  auto* canvas = backing->getCanvas();
  canvas->scale(scale, scale);
  canvas->translate(-bounds.left(), -bounds.top());
  canvas->drawPicture(picture);
  const auto rasterBounds = SkRect::MakeXYWH(bounds.left(), bounds.top(),
      static_cast<float>(width / scale), static_cast<float>(height / scale));
  SkPictureRecorder recorder;
  // uikit samples the local image when the layer lands at a fractional origin.
  recorder.beginRecording(rasterBounds)->drawImageRect(backing->makeImageSnapshot(), rasterBounds,
      SkSamplingOptions(SkFilterMode::kLinear));
  return recorder.finishRecordingAsPicture();
}

}  // namespace peach_inline
