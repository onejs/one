#import "PeachFonts.h"
#import "PeachContainer.h"
#import <CoreText/CoreText.h>

// RCTGetFontWeight: the weight a named font's suffix states, else its trait
UIFontWeight PeachNamedFontWeight(UIFont* font) {
  static NSArray<NSString*>* suffixes = @[@"normal", @"ultralight", @"extralight", @"thin", @"light",
    @"regular", @"medium", @"semibold", @"demibold", @"extrabold", @"ultrabold", @"bold", @"heavy", @"black"];
  static const UIFontWeight weights[] = {UIFontWeightRegular, UIFontWeightUltraLight, UIFontWeightUltraLight,
    UIFontWeightThin, UIFontWeightLight, UIFontWeightRegular, UIFontWeightMedium, UIFontWeightSemibold,
    UIFontWeightSemibold, UIFontWeightHeavy, UIFontWeightHeavy, UIFontWeightBold, UIFontWeightHeavy,
    UIFontWeightBlack};
  NSUInteger index = 0;
  for (NSString* suffix in suffixes) {
    const auto options = kCFCompareCaseInsensitive | kCFCompareAnchored | kCFCompareBackwards;
    if (CFStringFind((__bridge CFStringRef)font.fontName, (__bridge CFStringRef)suffix, options).location != kCFNotFound)
      return weights[index];
    ++index;
  }
  NSDictionary* traits = (__bridge_transfer NSDictionary*)CTFontCopyTraits((__bridge CTFontRef)font);
  return [traits[UIFontWeightTrait] doubleValue];
}

static BOOL isItalic(UIFont* font) { return (font.fontDescriptor.symbolicTraits & UIFontDescriptorTraitItalic) != 0; }

UIFont* PeachMatchingFace(NSArray<NSString*>* names, CGFloat size, UIFontWeight weight, BOOL italic) {
  UIFont* best = nil;
  CGFloat closest = INFINITY;
  for (NSString* name in names) {
    UIFont* font = [UIFont fontWithName:name size:size];
    if (!font || isItalic(font) != italic) continue;
    const CGFloat delta = std::fabs(PeachNamedFontWeight(font) - weight);
    if (delta < closest) {
      best = font;
      closest = delta;
    }
  }
  return best;
}

UIFont* PeachSystemFont(CGFloat size, UIFontWeight weight, BOOL italicStyle, BOOL condensed) {
  UIFont* font = [UIFont systemFontOfSize:size weight:weight];
  if (!italicStyle && !condensed) return font;
  UIFontDescriptorSymbolicTraits traits = font.fontDescriptor.symbolicTraits;
  if (italicStyle) traits |= UIFontDescriptorTraitItalic;
  if (condensed) traits |= UIFontDescriptorTraitCondensed;
  return [UIFont fontWithDescriptor:[font.fontDescriptor fontDescriptorWithSymbolicTraits:traits] size:size];
}

NSDictionary<NSString*, UIFontDescriptorSystemDesign>* PeachSystemFontDesigns() {
  static NSDictionary<NSString*, UIFontDescriptorSystemDesign>* designs = @{
    @"system-ui": UIFontDescriptorSystemDesignDefault, @"ui-sans-serif": UIFontDescriptorSystemDesignDefault,
    @"ui-serif": UIFontDescriptorSystemDesignSerif, @"ui-rounded": UIFontDescriptorSystemDesignRounded,
    @"ui-monospace": UIFontDescriptorSystemDesignMonospaced};
  return designs;
}

NSArray<NSString*>* PeachFontFamilies(NSString* raw) {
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

UIFont* PeachResolveBarFont(NSString* familyList, CGFloat size, UIFontWeight weight, BOOL italic) {
  if (!familyList.length || [familyList isEqualToString:@"System"])
    return PeachSystemFont(size, weight, italic, NO);
  NSCache<NSString*, UIFont*>* cache = PeachBarFontCache();
  NSString* key = [NSString stringWithFormat:@"%@|%.3f|%.4f|%d", familyList, size, weight, italic];
  if (UIFont* cached = [cache objectForKey:key]) return cached;
  UIFont* resolved = nil;
  for (NSString* token in PeachFontFamilies(familyList)) {
    NSString* lower = token.lowercaseString;
    if ([lower isEqualToString:@"-apple-system"] || [lower isEqualToString:@"system-ui"] ||
        [lower isEqualToString:@"ui-sans-serif"] || [lower isEqualToString:@"sans-serif"] ||
        [lower isEqualToString:@"blinkmacsystemfont"] || [lower isEqualToString:@"system"]) break;
    if ([lower isEqualToString:@"serif"] || [lower isEqualToString:@"rounded"] ||
        [lower isEqualToString:@"monospace"]) lower = [@"ui-" stringByAppendingString:lower];
    if (UIFontDescriptorSystemDesign design = PeachSystemFontDesigns()[lower]) {
      UIFont* base = PeachSystemFont(size, weight, italic, NO);
      UIFontDescriptor* designed = [base.fontDescriptor fontDescriptorWithDesign:design];
      resolved = designed ? [UIFont fontWithDescriptor:designed size:size] : base;
      break;
    }
    if (NSArray<NSString*>* names = [UIFont fontNamesForFamilyName:token]; names.count) {
      resolved = PeachMatchingFace(names, size, weight, italic);
      if (!resolved && italic) resolved = PeachMatchingFace(names, size, weight, NO);
      if (!resolved) resolved = [UIFont fontWithName:names[0] size:size];
      break;
    }
    if (UIFont* named = [UIFont fontWithName:token size:size]) {
      resolved = named;
      break;
    }
  }
  if (!resolved) resolved = PeachSystemFont(size, weight, italic, NO);
  [cache setObject:resolved forKey:key];
  return resolved;
}
