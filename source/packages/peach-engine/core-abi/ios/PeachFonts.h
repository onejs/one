#pragma once
#import <UIKit/UIKit.h>

UIFontWeight PeachNamedFontWeight(UIFont* font);
UIFont* PeachMatchingFace(NSArray<NSString*>* names, CGFloat size, UIFontWeight weight, BOOL italic);
UIFont* PeachSystemFont(CGFloat size, UIFontWeight weight, BOOL italicStyle, BOOL condensed);
NSDictionary<NSString*, UIFontDescriptorSystemDesign>* PeachSystemFontDesigns();
// the names in a css font-family list, without their quotes
NSArray<NSString*>* PeachFontFamilies(NSString* raw);
