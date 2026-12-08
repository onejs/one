#pragma once

#import <CoreText/CoreText.h>
#import <Foundation/Foundation.h>
#include "glyph-outline.h"

namespace peach_vector {
inline void appendAppleGlyphOutline(NSAttributedString* source, const VectorText& text, GlyphOutline& output) {
  CTLineRef line = CTLineCreateWithAttributedString((__bridge CFAttributedStringRef)source);
  const CGFloat x = text.x - text.anchor * CTLineGetTypographicBounds(line, nullptr, nullptr, nullptr);
  for (id entry in (__bridge NSArray*)CTLineGetGlyphRuns(line)) {
    CTRunRef run = (__bridge CTRunRef)entry;
    CTFontRef face = (CTFontRef)CFDictionaryGetValue(CTRunGetAttributes(run), kCTFontAttributeName);
    for (CFIndex i = 0, count = CTRunGetGlyphCount(run); i < count; ++i) {
      CGGlyph glyph;
      CGPoint position;
      CTRunGetGlyphs(run, CFRangeMake(i, 1), &glyph);
      CTRunGetPositions(run, CFRangeMake(i, 1), &position);
      const auto matrix = CGAffineTransformMake(1, 0, 0, -1, x + position.x, text.y - position.y);
      CGPathRef path = CTFontCreatePathForGlyph(face, glyph, &matrix);
      if (!path) continue;
      CGPathApply(path, &output, [](void* user, const CGPathElement* item) {
        auto& out = *static_cast<GlyphOutline*>(user);
        const CGPoint* p = item->points;
        switch (item->type) {
          case kCGPathElementMoveToPoint: out.move(p[0].x, p[0].y); break;
          case kCGPathElementAddLineToPoint: out.line(p[0].x, p[0].y); break;
          case kCGPathElementAddQuadCurveToPoint: out.quad(p[0].x, p[0].y, p[1].x, p[1].y); break;
          case kCGPathElementAddCurveToPoint: out.cubic(p[0].x, p[0].y, p[1].x, p[1].y, p[2].x, p[2].y); break;
          case kCGPathElementCloseSubpath: out.close(); break;
        }
      });
      CGPathRelease(path);
    }
  }
  CFRelease(line);
}

inline void shapeAppleVectorText(const VectorText& text, id font, GlyphOutline& output) {
  NSString* value = [[NSString alloc] initWithBytes:text.text.data() length:text.text.size()
                                          encoding:NSUTF8StringEncoding];
  NSMutableDictionary* attrs = [@{(__bridge NSString*)kCTFontAttributeName: font} mutableCopy];
  if (text.spacing) attrs[(__bridge NSString*)kCTKernAttributeName] = @(text.spacing);
  NSAttributedString* source = [[NSAttributedString alloc] initWithString:value attributes:attrs];
  appendAppleGlyphOutline(source, text, output);
}
}
