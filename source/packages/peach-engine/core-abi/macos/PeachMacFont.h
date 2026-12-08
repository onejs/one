#pragma once
#import <AppKit/AppKit.h>
#include "../vector/apple-glyph-outline.h"
#include <algorithm>
#include <cstdint>
#include <mutex>

inline NSFontWeight PeachMacFontWeight(uint32_t weight) {
  static const NSFontWeight weights[] = {
    NSFontWeightUltraLight, NSFontWeightThin, NSFontWeightLight, NSFontWeightRegular,
    NSFontWeightMedium, NSFontWeightSemibold, NSFontWeightBold, NSFontWeightHeavy,
    NSFontWeightBlack};
  return weights[(std::clamp<uint32_t>(weight, 100, 900) + 50) / 100 - 1];
}

inline NSArray<NSString*>* splitMacFontFamilies(NSString* raw) {
  if (!raw.length) return @[];
  NSMutableArray<NSString*>* result = [NSMutableArray array];
  NSCharacterSet* ws = NSCharacterSet.whitespaceAndNewlineCharacterSet;
  const NSUInteger len = raw.length;
  NSUInteger start = 0;
  unichar quote = 0;
  auto push = [&](NSUInteger end) {
    NSString* part = [[raw substringWithRange:NSMakeRange(start, end - start)]
      stringByTrimmingCharactersInSet:ws];
    if (part.length >= 2) {
      const unichar first = [part characterAtIndex:0];
      const unichar last = [part characterAtIndex:part.length - 1];
      if ((first == '\'' || first == '"') && first == last) {
        part = [[part substringWithRange:NSMakeRange(1, part.length - 2)]
          stringByTrimmingCharactersInSet:ws];
      }
    }
    if (part.length) [result addObject:part];
  };
  for (NSUInteger i = 0; i < len; ++i) {
    const unichar c = [raw characterAtIndex:i];
    if (quote) {
      if (c == '\\' && i + 1 < len) { ++i; continue; }
      if (c == quote) quote = 0;
    } else if (c == '\'' || c == '"') {
      quote = c;
    } else if (c == ',') {
      push(i);
      start = i + 1;
    }
  }
  push(len);
  return result;
}

// appkit can answer nil when two threads look up the same face at once, so the css font warm-up and main
// resolve faces here one at a time; a descriptor appkit cannot resolve keeps the face found so far
inline NSFont* macFont(NSString* name, CGFloat size, uint32_t weight, bool italic, NSDictionary* axes = nil) {
  static std::mutex lookup;
  std::lock_guard<std::mutex> lock(lookup);
  NSFont* font = [NSFont systemFontOfSize:size weight:PeachMacFontWeight(weight)];
  NSArray<NSString*>* candidates = splitMacFontFamilies(name);
  if (candidates.count) {
    static NSDictionary<NSString*, NSFontDescriptorSystemDesign>* designs = @{
      @"system-ui": NSFontDescriptorSystemDesignDefault,
      @"ui-sans-serif": NSFontDescriptorSystemDesignDefault,
      @"ui-serif": NSFontDescriptorSystemDesignSerif,
      @"ui-rounded": NSFontDescriptorSystemDesignRounded,
      @"ui-monospace": NSFontDescriptorSystemDesignMonospaced};
    for (NSString* token in candidates) {
      NSFontDescriptorSystemDesign design = designs[token.lowercaseString];
      if (design) {
        font = [NSFont fontWithDescriptor:[font.fontDescriptor fontDescriptorWithDesign:design] size:size] ?: font;
        break;
      }
      NSFont* named = [NSFont fontWithName:token size:size];
      if (named) {
        font = named;
        break;
      }
    }
  }
  if (italic)
    font = [NSFontManager.sharedFontManager convertFont:font toHaveTrait:NSItalicFontMask];
  if (axes)
    font = [NSFont fontWithDescriptor:[font.fontDescriptor fontDescriptorByAddingAttributes:@{
      NSFontVariationAttribute: axes}] size:size] ?: font;
  return font;
}

inline void PeachMacTextOutline(const peach_vector::VectorText& text, peach_vector::GlyphOutline& output) {
  NSFont* font = macFont([[NSString alloc] initWithBytes:text.family.data() length:text.family.size()
       encoding:NSUTF8StringEncoding], text.size, text.weight, text.italic);
  peach_vector::shapeAppleVectorText(text, font, output);
}
