#pragma once

#include <TargetConditionals.h>
#if TARGET_OS_OSX
#import <AppKit/AppKit.h>
#else
#import <UIKit/UIKit.h>
#endif
#import <CoreText/CoreText.h>
#include "../../native/text/word_fade.h"
#include <cmath>
#include <deque>
#include <span>

namespace peach::paragraph_ink {

constexpr CGFloat minFadeAlpha = 0.004;

template <typename Draw>
void drawRanges(NSRange range, std::span<const peach_text::WordFadeSpan> fades, Draw draw) {
  const NSUInteger end = NSMaxRange(range);
  NSUInteger cursor = range.location;
  NSUInteger opaqueStart = cursor;
  for (const auto& span : fades) {
    if (span.end <= cursor) continue;
    if (span.start >= end) break;
    const NSUInteger start = MAX(cursor, span.start);
    const NSUInteger stop = MIN(end, span.end);
    const CGFloat opacity = span.alpha;
    if (opacity < 1 && stop > start) {
      if (start > opaqueStart) draw(opaqueStart, start, 1);
      draw(start, stop, opacity);
      opaqueStart = stop;
    }
    cursor = stop;
  }
  if (opaqueStart < end) draw(opaqueStart, end, 1);
}

inline void drawTextKitRanges(CGContextRef context, NSLayoutManager* manager, NSRange glyphs,
                       NSRange chars, CGPoint point, std::span<const peach_text::WordFadeSpan> fades) {
  if (fades.empty()) {
    [manager drawBackgroundForGlyphRange:glyphs atPoint:point];
    [manager drawGlyphsForGlyphRange:glyphs atPoint:point];
    return;
  }
  drawRanges(chars, fades, [&](NSUInteger a, NSUInteger b, CGFloat opacity) {
    if (opacity <= minFadeAlpha) return;
    const NSRange span = [manager glyphRangeForCharacterRange:NSMakeRange(a, b - a) actualCharacterRange:nil];
    const NSRange clipped = NSIntersectionRange(span, glyphs);
    if (!clipped.length) return;
    CGContextSaveGState(context);
    CGContextSetAlpha(context, opacity);
    [manager drawBackgroundForGlyphRange:clipped atPoint:point];
    [manager drawGlyphsForGlyphRange:clipped atPoint:point];
    CGContextRestoreGState(context);
  });
}

template <typename Offset, typename Fill>
void drawPill(CGContextRef context, CGRect rect, NSRange range,
              std::span<const peach_text::WordFadeSpan> fades, Offset offset, Fill fill) {
  if (rect.size.width <= 0 || rect.size.height <= 0) return;
  drawRanges(range, fades, [&](NSUInteger a, NSUInteger b, CGFloat opacity) {
    if (opacity <= minFadeAlpha) return;
    if (a == range.location && b == NSMaxRange(range) && opacity == 1) {
      fill(rect);
      return;
    }
    // clip the original contour so only the outside edges keep the rounding
    const CGRect clip = CGRectInset(rect, -1, -1);
    const CGFloat left = a == range.location ? CGRectGetMinX(clip) : MAX(CGRectGetMinX(rect), offset(a));
    const CGFloat right = b == NSMaxRange(range) ? CGRectGetMaxX(clip) : MIN(CGRectGetMaxX(rect), offset(b));
    if (right <= left) return;
    CGContextSaveGState(context);
    CGContextClipToRect(context, CGRectMake(left, clip.origin.y, right - left, clip.size.height));
    CGContextSetAlpha(context, opacity);
    fill(rect);
    CGContextRestoreGState(context);
  });
}

inline CTFontRef sizedCTFont(CTFontRef face, CGFloat size) {
  if (std::abs(CTFontGetSize(face) - size) <= 0.01) return face;
  struct Entry {
    CTFontRef face;
    CTFontRef font;
    CGFloat size;
    Entry(CTFontRef f, CTFontRef c, CGFloat s) : face(f), font(c), size(s) { CFRetain(face); }
    ~Entry() {
      if (face) CFRelease(face);
      if (font) CFRelease(font);
    }
    Entry(const Entry&) = delete;
    Entry& operator=(const Entry&) = delete;
    Entry(Entry&& o) noexcept : face(o.face), font(o.font), size(o.size) { o.face = o.font = nullptr; }
  };
  thread_local std::deque<Entry> cache;
  for (const auto& entry : cache)
    if (entry.face == face && entry.size == size) return entry.font;
  CTFontRef font = CTFontCreateCopyWithAttributes(face, size, nullptr, nullptr);
  if (!font) return face;
  if (cache.size() == 64) cache.pop_front();
  cache.emplace_back(face, font, size);
  return cache.back().font;
}

}  // namespace peach::paragraph_ink
