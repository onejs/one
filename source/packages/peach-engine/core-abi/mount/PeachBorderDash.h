#pragma once

#include <CoreGraphics/CoreGraphics.h>
#include "../../native/paint/css_border_dash.h"

inline CGPathRef PeachCssBorderPattern(CGRect bounds, CGFloat width, bool dotted) {
  const CGFloat inset = width / 2;
  const auto x = CGRectGetMinX(bounds), y = CGRectGetMinY(bounds);
  const auto w = CGRectGetWidth(bounds), h = CGRectGetHeight(bounds);
  CGMutablePathRef fill = CGPathCreateMutable();
  const auto append = [&](bool horizontal, CGFloat extent, CGFloat offset) {
    if (dotted) {
      const CGFloat step = peach_paint::cssBorderDotStep(extent, width);
      for (CGFloat at = 0; at <= extent - width; at += step) {
        CGPathAddEllipseInRect(fill, nullptr, horizontal ? CGRectMake(x + at, y + offset - inset, width, width)
                                                       : CGRectMake(x + offset - inset, y + at, width, width));
      }
      return;
    }
    CGMutablePathRef line = CGPathCreateMutable();
    if (horizontal) {
      CGPathMoveToPoint(line, nullptr, x, y + offset);
      CGPathAddLineToPoint(line, nullptr, x + w, y + offset);
    } else {
      CGPathMoveToPoint(line, nullptr, x + offset, y);
      CGPathAddLineToPoint(line, nullptr, x + offset, y + h);
    }
    const auto dash = peach_paint::cssBorderDash(extent, width);
    const CGFloat lengths[] = {dash.length, dash.gap};
    CGPathRef dashed = dash.gap > 0
        ? CGPathCreateCopyByDashingPath(line, nullptr, 0, lengths, 2) : CGPathRetain(line);
    CGPathRef stroke = CGPathCreateCopyByStrokingPath(dashed, nullptr, width, kCGLineCapButt, kCGLineJoinMiter, 4);
    CGPathAddPath(fill, nullptr, stroke);
    CGPathRelease(stroke);
    CGPathRelease(dashed);
    CGPathRelease(line);
  };
  append(true, w, inset);
  append(true, w, h - inset);
  append(false, h, inset);
  append(false, h, w - inset);
  return fill;
}
