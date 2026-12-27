#pragma once
#import <AppKit/AppKit.h>
#include "../text/desktop_fonts.h"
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

// appkit can answer nil when the css font warm-up and main thread look up the same face at once
inline NSFont* macFont(NSString* name, CGFloat size, uint32_t weight, bool italic, NSDictionary* axes = nil) {
  const auto families = peach::css::fontFamilyNames(name.UTF8String ?: "");
  const auto& fonts = peach::desktop::macFonts;
  static std::mutex lookup;
  std::lock_guard<std::mutex> lock(lookup);
  NSFont* font = [NSFont systemFontOfSize:size weight:PeachMacFontWeight(weight)];
  for (const auto& family : families) {
    const auto face = fonts.resolve(family);
    NSFontDescriptorSystemDesign design = nil;
    if (face == fonts.system) design = NSFontDescriptorSystemDesignDefault;
    else if (face == fonts.uiSerif) design = NSFontDescriptorSystemDesignSerif;
    else if (face == fonts.uiRounded) design = NSFontDescriptorSystemDesignRounded;
    else if (face == fonts.uiMonospace) design = NSFontDescriptorSystemDesignMonospaced;
    if (design) {
      font = [NSFont fontWithDescriptor:[font.fontDescriptor fontDescriptorWithDesign:design] size:size] ?: font;
      break;
    }
    NSString* token = [[NSString alloc] initWithBytes:face.data() length:face.size() encoding:NSUTF8StringEncoding];
    if (NSFont* named = [NSFont fontWithName:token size:size]) {
      font = named;
      break;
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
