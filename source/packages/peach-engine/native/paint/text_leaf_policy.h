#pragma once
#include "../core/js_math.h"
#include <cmath>
namespace peach_text_paint {
struct LeafMetrics {
  double width, height, dpr;
  double padLeft, padTop, padRight, padBottom;
  double offsetX, offsetY, shiftX, shiftY, clipOffset, fittedHeight, baseline, lastBaseline;
  bool clips, hostClip, uikit, backing, swift, core, input, transformed;
};
struct LeafPlacement {
  double padLeft, padTop, clipOffset, offsetX, offsetY, flags, width, height;
};
inline LeafPlacement leafPlacement(const LeafMetrics& m) {
  const bool backing = m.uikit || m.backing || m.transformed;
  const bool hostClip = m.clips && m.hostClip;
  const double left = hostClip ? m.padLeft : 0, top = hostClip ? m.padTop : 0;
  const double right = hostClip ? m.padRight : 0, bottom = hostClip ? m.padBottom : 0;
  const double fitted = m.clips ? m.fittedHeight : m.height;
  LeafPlacement p{m.padLeft - left, m.padTop - top, m.clipOffset,
      left + m.offsetX + m.shiftX, top + m.offsetY + m.shiftY,
      double((m.clips ? 1 : 0) | (backing ? 2 : 0) |
          (m.swift || (m.core && !m.backing) ? 4 : 0) | (m.input ? 8 : 0)),
      m.width + (left + right), fitted + top + (fitted < m.height ? 0 : bottom)};
  // align the backing on the layout grid before compositing its glyphs.
  if (m.swift && backing) {
    p.padLeft += m.shiftX;
    p.padTop += m.shiftY;
    p.offsetX -= m.shiftX;
    p.offsetY -= m.shiftY;
  }
  if (m.uikit) {
    const double pixelHeight = std::ceil(p.height * m.dpr - 1.0 / 1024);
    const double extra = pixelHeight - p.height * m.dpr;
    // the last line stands on a pixel already unless paragraph gaps or line heights placed the first there
    const double last = (m.lastBaseline + p.offsetY) * m.dpr;
    const double baseline = std::abs(last - peach_js::round(last)) < 1e-3 ? m.lastBaseline : m.baseline;
    if (extra > 1.0 / 1024) {
      p.offsetY = std::ceil((baseline + p.offsetY) * m.dpr + extra) / m.dpr - baseline;
      p.padTop -= extra / (2 * m.dpr);
    } else p.offsetY = peach_js::round((baseline + p.offsetY) * m.dpr) / m.dpr - baseline;
    p.width = std::ceil(p.width * m.dpr) / m.dpr;
    p.height = pixelHeight / m.dpr;
  }
  return p;
}
}
