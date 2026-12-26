#import <UIKit/UIKit.h>
#include "../peach_core_mount.h"
#include "../peach_core_css.h"
#include "../../native/core/containers/stack_record.h"
#include <algorithm>
#include <cmath>

typedef void (^PeachContainerEmit)(NSString* event, NSDictionary* payload);
@class PeachInputView;
@protocol PeachContainer;

@protocol PeachViewLookup <NSObject>
- (UIView*)viewForNode:(peach_node)node;
- (CGSize)layoutSizeForNode:(peach_node)node;
- (id<PeachContainer>)containerForNode:(peach_node)node;
@end

// a UIKit controller that places the committed direct children of its core box (a stack's
// routes, a tab bar's screens, a presentation's content). the mount visits those children in
// sibling order and reserves their placement for the container.
@protocol PeachContainer <NSObject>
// its container record (native/core/containers)
- (void)configureRecord:(NSData*)record emit:(PeachContainerEmit)emit;
- (void)child:(peach_node)node;
- (void)mountIn:(UIView*)container views:(id<PeachViewLookup>)views;
- (BOOL)ownsView:(UIView*)view;
- (void)detach;
@optional
// drop the mounted views while the live core node still owns the configuration
- (void)unmount;
// whether the system draws the control in its node's frame alone. one that does leaves the screen with
// its row, and its view waits for the row with the value, the text and the undo a person left in it
@property(nonatomic, readonly) BOOL staysInFrame;
- (BOOL)applyTextStyleWithFontSize:(CGFloat)fontSize color:(UIColor*)color
                           caret:(UIColor*)caret placeholder:(UIColor*)placeholder;
- (void)command:(NSString*)name payload:(NSDictionary*)payload;
// whether a control out of sight can take this record once it comes near: nobody is in it, the
// system fills nothing in, and what the record changes neither sizes it nor moves the focus
- (BOOL)canWaitFor:(NSString*)kind record:(NSData*)record;
- (PeachInputView*)inputView;
// the UIKit view that is the node's one accessibility element; the box hosting it exposes nothing
- (UIView*)accessibilityView;
// a container on a leaf node sizes it: the layout proposes a size and the container answers
// with its own, and a configure that may change that answer sets measurementChanged
- (CGSize)sizeThatFits:(CGSize)proposal;
@property(nonatomic, readonly) BOOL measurementChanged;
// the UIKit object an app may borrow through onNativeHandle, nil until mounted
- (id)nativeHandleObject;
// the named UIKit objects behind a child view the container places, such as a route's controllers
- (NSDictionary<NSString*, id>*)nativeHandlesForView:(UIView*)view;
@property(nonatomic, readonly) BOOL usesCSSColors;
- (void)updateCSSColors:(peach_node)node core:(peach_core*)core;
@end

@protocol PeachBoundContainerValues <NSObject>
@property(nonatomic, readonly) BOOL hasBoundValues;
- (void)applyBoundValues:(peach_core*)core;
@end

@protocol PeachInputProjection <NSObject>
@property(nonatomic, readonly) peach_node inputOriginNode;
@end

// a container whose content uikit lays out places the content node in the core at that frame,
// in the container node's coordinates
@protocol PeachPlacesContent <NSObject>
@property(nonatomic, copy) void (^placeContent)(peach_node content, CGRect frame);
@end

@protocol PeachScrollScreen <NSObject>
@end

static inline UIViewController* PeachContainingController(UIView* view) {
  UIResponder* responder = view;
  while (responder && ![responder isKindOfClass:UIViewController.class]) responder = responder.nextResponder;
  return static_cast<UIViewController*>(responder);
}

static inline void PeachAttachController(UIViewController* parent, UIViewController* child,
    UIView* container, bool sizeToBounds) {
  [parent addChildViewController:child];
  if (sizeToBounds) child.view.frame = container.bounds;
  [container addSubview:child.view];
  [child didMoveToParentViewController:parent];
}

static inline void PeachDetachController(UIViewController* child) {
  [child willMoveToParentViewController:nil];
  [child.viewIfLoaded removeFromSuperview];
  [child removeFromParentViewController];
}

static inline UIView* PeachTakeControllerView(id<PeachViewLookup> views, peach_node node) {
  UIView* view = [views viewForNode:node];
  // uikit checks the view's existing ancestors when adding its new controller.
  [view removeFromSuperview];
  return view;
}

// colors cross as react native's processed 0xAARRGGBB numbers or {semantic: [names]} objects.
static inline UIColor* PeachProcessedColor(id value) {
  if ([value isKindOfClass:NSNumber.class]) {
    const uint32_t argb = [value unsignedIntValue];
    return [UIColor colorWithRed:((argb >> 16) & 255) / 255.0 green:((argb >> 8) & 255) / 255.0
                            blue:(argb & 255) / 255.0 alpha:((argb >> 24) & 255) / 255.0];
  }
  if ([value isKindOfClass:NSDictionary.class])
    for (NSString* name in value[@"semantic"]) {
      // rctconvert resolves a semantic name through UIColor's class selector, with or without "Color".
      for (NSString* candidate in @[[name stringByAppendingString:@"Color"], name]) {
        const SEL selector = NSSelectorFromString(candidate);
        if ([UIColor respondsToSelector:selector])
          return ((UIColor* (*)(id, SEL))[UIColor methodForSelector:selector])(UIColor.class, selector);
      }
    }
  return nil;
}

static inline NSString* PeachRecordString(const std::string& value) {
  return value.empty() ? @"" : [[NSString alloc] initWithBytes:value.data() length:value.size() encoding:NSUTF8StringEncoding];
}

static inline NSString* PeachRecordString(const std::optional<std::string>& value) {
  return value ? PeachRecordString(*value) : nil;
}

static inline UIColor* PeachRecordColor(const peach_container::Color& color) {
  using Type = peach_container::Color::Type;
  if (color.type == Type::argb) return PeachProcessedColor(@(color.argb));
  if (color.type == Type::semantic)
    return PeachProcessedColor(@{@"semantic": [PeachRecordString(color.names) componentsSeparatedByString:@" "]});
  return nil;
}

static inline NSNumber* PeachBlurStyle(NSString* name) {
  NSDictionary<NSString*, NSNumber*>* styles = @{
    @"extraLight": @(UIBlurEffectStyleExtraLight), @"light": @(UIBlurEffectStyleLight), @"dark": @(UIBlurEffectStyleDark),
    @"regular": @(UIBlurEffectStyleRegular), @"prominent": @(UIBlurEffectStyleProminent),
    @"systemUltraThinMaterial": @(UIBlurEffectStyleSystemUltraThinMaterial), @"systemThinMaterial": @(UIBlurEffectStyleSystemThinMaterial),
    @"systemMaterial": @(UIBlurEffectStyleSystemMaterial), @"systemThickMaterial": @(UIBlurEffectStyleSystemThickMaterial),
    @"systemChromeMaterial": @(UIBlurEffectStyleSystemChromeMaterial),
    @"systemUltraThinMaterialLight": @(UIBlurEffectStyleSystemUltraThinMaterialLight),
    @"systemThinMaterialLight": @(UIBlurEffectStyleSystemThinMaterialLight), @"systemMaterialLight": @(UIBlurEffectStyleSystemMaterialLight),
    @"systemThickMaterialLight": @(UIBlurEffectStyleSystemThickMaterialLight),
    @"systemChromeMaterialLight": @(UIBlurEffectStyleSystemChromeMaterialLight),
    @"systemUltraThinMaterialDark": @(UIBlurEffectStyleSystemUltraThinMaterialDark),
    @"systemThinMaterialDark": @(UIBlurEffectStyleSystemThinMaterialDark), @"systemMaterialDark": @(UIBlurEffectStyleSystemMaterialDark),
    @"systemThickMaterialDark": @(UIBlurEffectStyleSystemThickMaterialDark),
    @"systemChromeMaterialDark": @(UIBlurEffectStyleSystemChromeMaterialDark)};
  return styles[name];
}

static inline UIBlurEffect* PeachBlurEffect(NSString* name) {
  if ([name isEqualToString:@"none"]) return nil;
  NSNumber* style = PeachBlurStyle(name);
  if (!style) [NSException raise:NSInvalidArgumentException format:@"presentation blur %@ is not a UIKit blur", name];
  return [UIBlurEffect effectWithStyle:static_cast<UIBlurEffectStyle>(style.integerValue)];
}

static inline UIFontWeight PeachFontWeight(uint32_t weight) {
  static const UIFontWeight weights[] = {UIFontWeightUltraLight, UIFontWeightThin, UIFontWeightLight,
    UIFontWeightRegular, UIFontWeightMedium, UIFontWeightSemibold, UIFontWeightBold, UIFontWeightHeavy,
    UIFontWeightBlack};
  return weights[(std::clamp<uint32_t>(weight, 100, 900) + 50) / 100 - 1];
}

inline NSCache<NSString*, UIFont*>* PeachBarFontCache() {
  static NSCache<NSString*, UIFont*>* cache = nil;
  static dispatch_once_t onceToken;
  dispatch_once(&onceToken, ^{
    cache = [[NSCache alloc] init];
    cache.countLimit = 64;
    [NSNotificationCenter.defaultCenter addObserverForName:@"PeachFontFamilyLoaded"
                                                    object:nil
                                                     queue:nil
                                                usingBlock:^(__unused NSNotification* note) {
                                                  [cache removeAllObjects];
                                                }];
  });
  return cache;
}

inline void PeachClearBarFontCache() {
  [PeachBarFontCache() removeAllObjects];
}

inline UIFont* PeachResolveBarFont(NSString* familyList, CGFloat size, UIFontWeight weight) {
  if (!familyList.length || [familyList isEqualToString:@"System"])
    return [UIFont systemFontOfSize:size weight:weight];
  NSCache<NSString*, UIFont*>* cache = PeachBarFontCache();
  static NSDictionary<NSString*, UIFontDescriptorSystemDesign>* designs = nil;
  static dispatch_once_t onceToken;
  dispatch_once(&onceToken, ^{
    designs = @{
      @"ui-serif": UIFontDescriptorSystemDesignSerif,
      @"serif": UIFontDescriptorSystemDesignSerif,
      @"ui-rounded": UIFontDescriptorSystemDesignRounded,
      @"rounded": UIFontDescriptorSystemDesignRounded,
      @"ui-monospace": UIFontDescriptorSystemDesignMonospaced,
      @"monospace": UIFontDescriptorSystemDesignMonospaced,
    };
  });
  NSString* key = [NSString stringWithFormat:@"%@|%.3f|%.4f", familyList, size, weight];
  if (UIFont* cached = [cache objectForKey:key]) return cached;
  UIFont* resolved = nil;
  NSCharacterSet* trim = [NSCharacterSet whitespaceAndNewlineCharacterSet];
  NSCharacterSet* quotes = [NSCharacterSet characterSetWithCharactersInString:@"\"'"];
  for (NSString* part in [familyList componentsSeparatedByString:@","]) {
    NSString* token = [[part stringByTrimmingCharactersInSet:trim] stringByTrimmingCharactersInSet:quotes];
    token = [token stringByTrimmingCharactersInSet:trim];
    if (!token.length) continue;
    NSString* lower = token.lowercaseString;
    if ([lower isEqualToString:@"-apple-system"] || [lower isEqualToString:@"system-ui"] ||
        [lower isEqualToString:@"ui-sans-serif"] || [lower isEqualToString:@"sans-serif"] ||
        [lower isEqualToString:@"blinkmacsystemfont"] || [lower isEqualToString:@"system"]) {
      resolved = [UIFont systemFontOfSize:size weight:weight];
      break;
    }
    if (UIFontDescriptorSystemDesign design = designs[lower]) {
      UIFont* base = [UIFont systemFontOfSize:size weight:weight];
      UIFontDescriptor* designed = [base.fontDescriptor fontDescriptorWithDesign:design];
      resolved = designed ? [UIFont fontWithDescriptor:designed size:size] : base;
      break;
    }
    if (NSArray<NSString*>* names = [UIFont fontNamesForFamilyName:token]; names.count) {
      UIFont* best = nil;
      CGFloat bestDelta = INFINITY;
      for (NSString* name in names) {
        UIFont* candidate = [UIFont fontWithName:name size:size];
        if (!candidate) continue;
        NSDictionary* traits = candidate.fontDescriptor.fontAttributes[UIFontDescriptorTraitsAttribute];
        if (([traits[UIFontSymbolicTrait] unsignedIntValue] & UIFontDescriptorTraitItalic) != 0) continue;
        const CGFloat candidateWeight = [traits[UIFontWeightTrait] doubleValue];
        const CGFloat delta = fabs(candidateWeight - weight);
        if (delta < bestDelta) {
          best = candidate;
          bestDelta = delta;
        }
      }
      resolved = best ?: [UIFont fontWithName:names[0] size:size];
      break;
    }
    if (UIFont* named = [UIFont fontWithName:token size:size]) {
      resolved = named;
      break;
    }
  }
  if (!resolved) resolved = [UIFont systemFontOfSize:size weight:weight];
  [cache setObject:resolved forKey:key];
  return resolved;
}

static inline peach_container::BarTextStyle PeachResolveBarTextStyle(
    peach_core* core, peach_node routeNode, const peach_container::BarTextStyle& authored) {
  if (!authored.className || authored.className->empty() || !routeNode) return authored;
#ifndef PEACH_NO_CSS_CASCADE
  peach_css_class_text_style resolved{};
  if (!peach_node_css_class_text_style(core, routeNode, "h1", 2,
          authored.className->data(), authored.className->size(), &resolved)) {
    return authored;
  }
  peach_container::BarTextStyle out = authored;
  if (!out.color && resolved.has_color) {
    const auto byte = [](double c) -> uint32_t {
      return static_cast<uint32_t>(std::lround(std::clamp(c, 0.0, 1.0) * 255.0));
    };
    out.color.type = peach_container::Color::Type::argb;
    out.color.argb = (byte(resolved.color[3]) << 24) | (byte(resolved.color[0]) << 16) |
                     (byte(resolved.color[1]) << 8) | byte(resolved.color[2]);
  }
  if (!out.font.family && resolved.font_family_size > 0)
    out.font.family = std::string(resolved.font_family, resolved.font_family_size);
  if (!out.font.size && resolved.has_font_size && resolved.font_size > 0)
    out.font.size = resolved.font_size;
  if (!out.font.weight && resolved.has_font_weight && resolved.font_weight > 0)
    out.font.weight = resolved.font_weight;
  return out;
#else
  return authored;
#endif
}

static inline peach_container::StackHeader PeachResolveStackHeader(
    peach_core* core, peach_node routeNode, const peach_container::StackHeader& authored) {
  const bool hasTitleClass = authored.titleStyle && authored.titleStyle->className && !authored.titleStyle->className->empty();
  const bool hasLargeClass = authored.largeTitleStyle && authored.largeTitleStyle->className && !authored.largeTitleStyle->className->empty();
  if (!hasTitleClass && !hasLargeClass) return authored;
  peach_container::StackHeader out = authored;
  if (hasTitleClass) out.titleStyle = PeachResolveBarTextStyle(core, routeNode, *out.titleStyle);
  if (hasLargeClass) out.largeTitleStyle = PeachResolveBarTextStyle(core, routeNode, *out.largeTitleStyle);
  return out;
}

static inline NSDictionary* PeachBarTitleAttributes(const peach_container::BarTextStyle& style, CGFloat defaultSize,
                                                     UIFontWeight defaultWeight) {
  NSMutableDictionary* attributes = [NSMutableDictionary dictionary];
  if (style.color) attributes[NSForegroundColorAttributeName] = PeachRecordColor(style.color);
  const auto& text = style.font;
  if (text.any()) {
    CGFloat size = text.size.value_or(0) ?: defaultSize;
    UIFontWeight weight = text.weight ? PeachFontWeight(unsigned(*text.weight)) : defaultWeight;
    UIFont* font = [UIFont systemFontOfSize:size weight:weight];
    if (NSString* family = PeachRecordString(text.family))
      font = PeachResolveBarFont(family, size, weight);
    attributes[NSFontAttributeName] = font;
  }
  return attributes;
}

static inline BOOL PeachSameNavigationValue(id current, id next) {
  return current == next || [current isEqual:next];
}

static inline UINavigationBarAppearance* PeachNativeHeaderAppearance(UINavigationBarAppearance* base,
    UINavigationBarAppearance* normal, const peach_container::StackHeader& header,
    const peach_container::StackColors& colors, BOOL edge, UIImage* indicator) {
  UIColor* background = PeachRecordColor(edge && header.largeBackgroundColor ? header.largeBackgroundColor
                                                                              : colors.background);
  const auto shadow = edge && header.largeTitleShadowVisible ? header.largeTitleShadowVisible : header.shadowVisible;
  const auto transparent = header.transparent;
  NSString* blur = PeachRecordString(header.blurEffect);
  const bool title = header.titleStyle && (header.titleStyle->color || header.titleStyle->font.any());
  const bool largeTitle = header.largeTitleStyle && (header.largeTitleStyle->color || header.largeTitleStyle->font.any());
  if (!background && !shadow && !transparent && !blur && !title && !largeTitle && !indicator) return nil;
  UINavigationBarAppearance* appearance = [(base ?: normal) copy];
  if (transparent.value_or(false) || (background && CGColorGetAlpha(background.CGColor) == 0) ||
      (edge && !base && !background && !transparent))
    [appearance configureWithTransparentBackground];
  else if (background || transparent)
    [appearance configureWithOpaqueBackground];
  if (background) appearance.backgroundColor = background;
  if (shadow && !*shadow) appearance.shadowColor = nil;
  if (blur && ![blur isEqualToString:@"systemDefault"]) appearance.backgroundEffect = PeachBlurEffect(blur);
  if (title) appearance.titleTextAttributes = PeachBarTitleAttributes(*header.titleStyle, 17, UIFontWeightSemibold);
  if (largeTitle) appearance.largeTitleTextAttributes = PeachBarTitleAttributes(*header.largeTitleStyle, 34, UIFontWeightBold);
  if (indicator) [appearance setBackIndicatorImage:indicator transitionMaskImage:indicator];
  return appearance;
}

static inline void PeachApplyNativeHeaderAppearance(UINavigationItem* item, UINavigationBar* bar,
    const peach_container::StackHeader& header, const peach_container::StackColors& colors, UIImage* indicator) {
  UINavigationBarAppearance* standard = bar.standardAppearance;
  UINavigationBarAppearance* regular = PeachNativeHeaderAppearance(standard, standard, header, colors, NO, indicator);
  UINavigationBarAppearance* compactBase = bar.compactAppearance ?: standard;
  UINavigationBarAppearance* compact = PeachNativeHeaderAppearance(compactBase, standard, header, colors, NO, indicator);
  UINavigationBarAppearance* edge = PeachNativeHeaderAppearance(bar.scrollEdgeAppearance, standard, header, colors, YES, indicator);
  UINavigationBarAppearance* compactEdge = PeachNativeHeaderAppearance(bar.compactScrollEdgeAppearance ?: bar.scrollEdgeAppearance,
    compactBase, header, colors, YES, indicator);
  if (!PeachSameNavigationValue(item.standardAppearance, regular)) item.standardAppearance = regular;
  if (!PeachSameNavigationValue(item.compactAppearance, compact)) item.compactAppearance = compact;
  if (!PeachSameNavigationValue(item.scrollEdgeAppearance, edge)) item.scrollEdgeAppearance = edge;
  if (!PeachSameNavigationValue(item.compactScrollEdgeAppearance, compactEdge)) item.compactScrollEdgeAppearance = compactEdge;
}

