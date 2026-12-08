#include "scroll_indicator.h"

#include <cmath>

#include "../peach_core.h"

namespace peach::scroll {
namespace {
double jmax(double a, double b) {
  if (std::isnan(a) || std::isnan(b)) return NAN;
  if (a == b) return std::signbit(a) ? b : a;
  return a > b ? a : b;
}

double corner(double radius, double dx, double dy) {
  return jmax(0, radius - jmax(jmax(dx, dy), 0));
}
}

// content, viewport, leading and trailing content insets, offset, personality
void indicator_track(double* v) {
  const double leading = v[2];
  const bool ios = v[5] == PEACH_PERSONALITY_IOS;
  const double min = ios && leading != 0 ? -leading : 0;
  const double range = jmax(min, v[0] - v[1] + v[3]) - min;
  const double offset = v[4] - min;
  v[0] = min;
  v[1] = range;
  v[2] = offset;
}

// values are read before the first three entries are replaced by the result
void indicator_extent(double* v) {
  const bool ios = v[0] == PEACH_PERSONALITY_IOS, horizontal = v[1] != 0, rtl = v[2] != 0;
  double top = v[3], bottom = v[5];
  const double left = v[4], right = v[6], margin = v[7];
  if (!ios) {
    v[0] = horizontal ? left : top;
    v[1] = horizontal ? right : bottom;
    v[2] = margin;
    return;
  }
  const bool adjust = v[8] != 0, safe = v[9] != 0;
  const double clientTop = v[10], clientLeft = v[11], clientBottom = v[12], clientRight = v[13];
  const double safeTop = v[14], safeBottom = v[15];
  const bool client = v[16] != 0;
  const int edges = static_cast<int>(v[17]);
  if (adjust && safe) {
    top = clientTop + (client || (edges & 1) != 0 ? safeTop : 0);
    bottom = clientBottom + (client || (edges & 2) != 0 ? safeBottom : 0);
  }
  const double x = v[18] + v[20] - v[22];
  const double y = v[19] + v[21] - v[23];
  const double toRight = v[24] - x - v[26];
  const double toBottom = v[25] - y - v[27];
  const double side = !horizontal && rtl ? x + left : toRight + right;
  const double endCorner = corner(!horizontal && rtl ? v[30] : v[31], side, toBottom);
  double start = horizontal ? jmax(left, corner(v[30], x, toBottom))
                            : jmax(top, corner(rtl ? v[28] : v[29], side, y));
  double end = jmax(horizontal ? right : bottom, endCorner);
  if (v[32] != 0 && !horizontal) {
    const double cardY = v[21] - v[34];
    const double cardSide = rtl ? v[20] - v[33] : v[33] + v[35] - v[20] - v[39];
    const double cardBottom = v[34] + v[36] - v[21] - v[40];
    start = jmax(start, corner(rtl ? v[37] : v[38], cardSide, cardY));
    end = jmax(end, corner(rtl ? v[41] : v[42], cardSide, cardBottom));
  }
  if (adjust && (safeTop > 0 || safeBottom > 0) && v[43] != 0) {
    if (horizontal ? v[48] != 0 : v[47] != 0)
      start = jmax(start, horizontal ? v[44] - v[20] : v[45] - v[21]);
    if (horizontal ? v[50] != 0 : v[49] != 0)
      end = jmax(end, horizontal ? v[20] + v[39] - v[44] - v[46]
                                 : v[21] + v[40] - v[45] - v[51]);
  }
  v[0] = start;
  v[1] = end;
  v[2] = margin + (horizontal ? bottom : rtl ? left : right);
}
}
