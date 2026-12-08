#pragma once

#include "include/core/SkFont.h"
#include "modules/skparagraph/include/Paragraph.h"
#include <cstdint>
#include <vector>

namespace peach_paint {

// what one extendedVisit reported, as a flat record of doubles:
//   [0] the record's length in doubles, then per visit in order:
//   line, glyph count (-1 for a visit with no run), and for a run:
//   font pointer, origin x, origin y, advance width, advance height, flags,
//   then per glyph: glyph, position x, position y, bounds x, bounds y,
//   bounds width, bounds height, utf8 start.
// a run's font is a new heap SkFont copy retaining the exact shaped typeface;
// its pointer goes in the record and the reader adopts it as a Font.
inline std::vector<double>& paragraphVisitRecord() {
  static std::vector<double> record;
  return record;
}

inline const double* paragraphExtendedVisit(skia::textlayout::Paragraph& paragraph) {
  auto& out = paragraphVisitRecord();
  out.assign(1, 0);
  paragraph.extendedVisit([&](int line, const skia::textlayout::Paragraph::ExtendedVisitorInfo* info) {
    out.push_back(line);
    if (!info) {
      out.push_back(-1);
      return;
    }
    out.push_back(info->count);
    out.push_back(static_cast<double>(reinterpret_cast<uintptr_t>(new SkFont(info->font))));
    out.push_back(info->origin.x());
    out.push_back(info->origin.y());
    out.push_back(info->advance.width());
    out.push_back(info->advance.height());
    out.push_back(info->flags);
    for (int i = 0; i < info->count; ++i) {
      out.push_back(info->glyphs[i]);
      out.push_back(info->positions[i].x());
      out.push_back(info->positions[i].y());
      out.push_back(info->bounds[i].x());
      out.push_back(info->bounds[i].y());
      out.push_back(info->bounds[i].width());
      out.push_back(info->bounds[i].height());
      out.push_back(info->utf8Starts[i]);
    }
  });
  out[0] = static_cast<double>(out.size());
  return out.data();
}

}  // namespace peach_paint
