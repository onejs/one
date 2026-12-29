#pragma once
#import <AppKit/AppKit.h>
#include "../text/desktop_fonts.h"
#include "../vector/apple-glyph-outline.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <mutex>

inline constexpr NSFontWeight PeachMacFontWeights[] = {-0.8, -0.6, -0.4, 0, 0.23, 0.3, 0.4, 0.56, 0.62};
inline NSFontWeight PeachMacFontWeight(uint32_t weight) {
  return PeachMacFontWeights[(std::clamp<uint32_t>(weight, 100, 900) + 50) / 100 - 1];
}

// the family's face closest in width, slant and css weight, as css text picks it
inline NSFont* PeachMacFamilyFace(NSString* family, CGFloat size, uint32_t weight, bool italic) {
  CTFontDescriptorRef wanted = CTFontDescriptorCreateWithAttributes((__bridge CFDictionaryRef)@{(id)kCTFontFamilyNameAttribute: family});
  NSArray* faces = CFBridgingRelease(CTFontDescriptorCreateMatchingFontDescriptors(wanted, nullptr));
  CFRelease(wanted);
  id best = nil;
  double closest = INFINITY;
  for (id face in faces) {
    NSDictionary* traits = CFBridgingRelease(CTFontDescriptorCopyAttribute((__bridge CTFontDescriptorRef)face, kCTFontTraitsAttribute));
    const auto* named = std::ranges::min_element(PeachMacFontWeights, {}, [&](NSFontWeight value) {
      return std::abs(value - [traits[(id)kCTFontWeightTrait] doubleValue]);
    });
    const bool slanted = [traits[(id)kCTFontSymbolicTrait] unsignedIntValue] & kCTFontTraitItalic;
    const double distance = std::abs([traits[(id)kCTFontWidthTrait] doubleValue]) * 100000 + (slanted != italic) * 10000 +
        std::abs((named - PeachMacFontWeights + 1) * 100.0 - weight);
    if (distance < closest) { best = face; closest = distance; }
  }
  return best ? CFBridgingRelease(CTFontCreateWithFontDescriptor((__bridge CTFontDescriptorRef)best, size, nullptr)) : nil;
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
      // a postscript name is already one face
      if ([named.familyName caseInsensitiveCompare:token] == NSOrderedSame)
        font = PeachMacFamilyFace(named.familyName, size, weight, italic) ?: named;
      break;
    }
  }
  if (italic && !(font.fontDescriptor.symbolicTraits & NSFontDescriptorTraitItalic))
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
