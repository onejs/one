#import "PeachText.h"
#import "PeachPlatform.h"
#include "../vector/apple-glyph-outline.h"
#include "../apple/ParagraphInk.h"
#import "PeachAccessibility.h"
#import "PeachContainer.h"
#import "PeachDiagnostics.h"
#import "PeachDrawnRow.h"
#import "PeachMenu.h"
#import "PeachScroll.h"
#import <CoreText/CoreText.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include "../closure/inline-text.h"
#include "../core/core.h"
#include "../peach_core_layers.h"
#include "../text/text_record.h"
#include "../peach_core_dom_text.h"
#include "../style/text_style.h"
#include "../../native/jobs.h"
#include "../../native/scene_table.h"
#include "include/ports/SkCFObject.h"
#include "include/ports/SkTypeface_mac.h"
#include "peach_core_closure_fields.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <pthread.h>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <utility>

// the shaper follows react native's RCTTextLayoutManager, RCTAttributedTextUtils
// and RCTFontUtils (ReactCommon/react/renderer/textlayoutmanager/platform/ios)
static NSString* const PeachRunAttribute = @"PeachRun";
static NSString* const PeachLinkNodeAttribute = @"PeachLinkNode";
static NSString* const PeachBackgroundPillAttribute = @"PeachBackgroundPill";
static NSString* const PeachPillEndKernAttribute = @"PeachPillEndKern";

@interface PeachBackgroundPill : NSObject
@property(nonatomic, strong) UIColor* color;
@property(nonatomic) CGFloat radius;
@property(nonatomic) CGFloat paddingX;
@end

@implementation PeachBackgroundPill
- (BOOL)isEqual:(id)other {
  if (self == other) return YES;
  if (![other isKindOfClass:PeachBackgroundPill.class]) return NO;
  PeachBackgroundPill* o = (PeachBackgroundPill*)other;
  return self.radius == o.radius && self.paddingX == o.paddingX && [self.color isEqual:o.color];
}
- (NSUInteger)hash {
  return self.color.hash ^ static_cast<NSUInteger>(std::llround(self.radius * 16)) ^
    (static_cast<NSUInteger>(std::llround(self.paddingX * 16)) << 12);
}
@end

namespace {
NSLineBreakMode lineBreak(uint32_t ellipsize);
NSTextAlignment alignment(uint32_t align);

}

@interface PeachText ()
- (void)prepareDetachedParagraph:(const peach_text_record*)record;
@end

@interface PeachTextLinkView () <UITextViewDelegate>
@end

@implementation PeachTextLinkView
- (instancetype)init {
  NSTextContainer* container = [[NSTextContainer alloc] initWithSize:CGSizeZero];
  container.widthTracksTextView = YES;
  NSLayoutManager* layout = [NSLayoutManager new];
  NSTextStorage* storage = [NSTextStorage new];
  [layout addTextContainer:container];
  [storage addLayoutManager:layout];
  if ((self = [super initWithFrame:CGRectZero textContainer:container])) {
    self.delegate = self;
    self.editable = NO;
    self.selectable = YES;
    self.scrollEnabled = NO;
    self.backgroundColor = nil;
    self.opaque = NO;
    self.textContainerInset = UIEdgeInsetsZero;
    self.contentInsetAdjustmentBehavior = UIScrollViewContentInsetAdjustmentNever;
    self.textContainer.lineFragmentPadding = 0;
    self.layoutManager.usesFontLeading = NO;
    self.linkTextAttributes = @{
      NSForegroundColorAttributeName: UIColor.clearColor,
      NSUnderlineColorAttributeName: UIColor.clearColor,
    };
  }
  return self;
}

- (BOOL)pointInside:(CGPoint)point withEvent:(UIEvent*)event {
  if (![super pointInside:point withEvent:event] || !self.textStorage.length) return NO;
  NSLayoutManager* layout = self.layoutManager;
  NSTextContainer* container = self.textContainer;
  const NSUInteger glyph = [layout glyphIndexForPoint:point inTextContainer:container];
  if (glyph >= layout.numberOfGlyphs) return NO;
  const NSUInteger character = [layout characterIndexForGlyphAtIndex:glyph];
  return character < self.textStorage.length &&
      [self.textStorage attribute:NSLinkAttributeName atIndex:character effectiveRange:nil] &&
      CGRectContainsPoint([layout boundingRectForGlyphRange:NSMakeRange(glyph, 1)
                                             inTextContainer:container], point);
}

- (UIAction*)openActionForTextItem:(UITextItem*)item {
  if (!item.link || item.range.location >= self.textStorage.length) return nil;
  NSNumber* target = [self.textStorage attribute:PeachLinkNodeAttribute
                                        atIndex:item.range.location effectiveRange:nil];
  if (!target) return nil;
  const peach_node node = target.unsignedLongLongValue;
  __weak PeachParagraphView* owner = (PeachParagraphView*)self.superview;
  // uikit treats its default action identifier as a request to open the url itself.
  return [UIAction actionWithTitle:NSLocalizedString(@"Open Link", nil)
                            image:[UIImage systemImageNamed:@"arrow.up.right"]
                       identifier:nil handler:^(__kindof UIAction*) {
    PeachParagraphView* paragraph = owner;
    peach_core* core = paragraph.hitLifetime ? paragraph.hitCore : nullptr;
    if (core && core->textLinks.contains(node))
      peach_core_impl::event(core, {PEACH_EVENT_TEXT_LINK, peach_core_impl::nodeSurface(core, node),
                                   node, CACurrentMediaTime() * 1000});
  }];
}

- (UIAction*)textView:(UITextView*)view primaryActionForTextItem:(UITextItem*)item
       defaultAction:(UIAction*)defaultAction {
  return [self openActionForTextItem:item];
}

- (UITextItemMenuConfiguration*)textView:(UITextView*)view menuConfigurationForTextItem:(UITextItem*)item
       defaultMenu:(UIMenu*)defaultMenu {
  UIAction* open = [self openActionForTextItem:item];
  if (!open) return nil;
  NSURL* url = item.link;
  UIAction* copy = [UIAction actionWithTitle:NSLocalizedString(@"Copy Link", nil)
                                      image:[UIImage systemImageNamed:@"link"]
                                 identifier:nil handler:^(__kindof UIAction*) {
    UIPasteboard.generalPasteboard.URL = url;
  }];
  __weak UITextView* source = view;
  UIAction* share = [UIAction actionWithTitle:NSLocalizedString(@"Share", nil)
                                       image:[UIImage systemImageNamed:@"square.and.arrow.up"]
                                  identifier:nil handler:^(__kindof UIAction*) {
    UITextView* anchor = source;
    if (!anchor.window) return;
    [[[PeachPresentation alloc] initWithRoot:anchor] share:@{@"url": url.absoluteString} emit:^(NSDictionary*) {}];
  }];
  // the system web preview can open the url independently of the link action.
  return [UITextItemMenuConfiguration configurationWithPreview:nil
                                                          menu:[UIMenu menuWithChildren:@[open, copy, share]]];
}
@end

BOOL PeachTextHasLinks(peach_core* core, const peach_text_record* record) {
  if (!record || core->textLinks.empty()) return NO;
  for (size_t i = 0; i < record->run_count; ++i)
    if (core->textLinks.contains(record->runs[i].node)) return YES;
  return NO;
}

@interface PeachParagraphView ()
- (BOOL)showLinks:(NSDictionary<NSNumber*, NSURL*>*)links text:(NSAttributedString*)text
           record:(const peach_text_record*)record;
@end

@implementation PeachTextLayout {
@public
  NSTextStorage* _storage;
  NSLayoutManager* _manager;
  NSTextContainer* _container;
  uint64_t _revision;
  uint64_t _paint;
  CGSize _size;
  CGSize _measured;
  BOOL _fits;
  NSAttributedString* _source;
  peach_paragraph_props _props;
}
- (CGSize)size { return _size; }
- (NSAttributedString*)text { return _storage ?: _source; }
- (NSString*)plainString { return _source.string; }
- (void)prepareTextKit:(NSAttributedString*)text props:(const peach_paragraph_props&)props {
  _source = text;
  _props = props;
  _container = [[NSTextContainer alloc] initWithSize:_size];
  _container.lineFragmentPadding = 0;
  _container.lineBreakMode = props.number_of_lines ? lineBreak(props.ellipsize_mode) : NSLineBreakByClipping;
  _container.maximumNumberOfLines = props.number_of_lines;
  _manager = [NSLayoutManager new];
  _manager.usesFontLeading = NO;
  [_manager addTextContainer:_container];
  _storage = [[NSTextStorage alloc] initWithAttributedString:text];
  [_storage addLayoutManager:_manager];
}
- (void)ensureTextKit {
  if (_manager || !_source) return;
  [self prepareTextKit:_source props:_props];
  [_manager ensureLayoutForTextContainer:_container];
}
- (void)releaseTextKit {
  _storage = nil;
  _manager = nil;
  _container = nil;
}
@end

@interface PeachParagraphTiles : CATiledLayer
@property(nonatomic, copy) void (^drawTile)(CGContextRef);
@end

@implementation PeachParagraphTiles
+ (CFTimeInterval)fadeDuration { return 0; }
- (instancetype)initWithLayer:(id)layer {
  if ((self = [super initWithLayer:layer])) _drawTile = ((PeachParagraphTiles*)layer).drawTile;
  return self;
}
- (void)drawInContext:(CGContextRef)context {
  if (_drawTile) _drawTile(context);
}
@end

namespace {
struct ParagraphImage {
  UIImage* bitmap = nil;
  PeachParagraphTiles* tiles = nil;
  explicit operator bool() const { return bitmap || tiles; }
  CGFloat scale() const { return tiles ? tiles.contentsScale : bitmap.scale; }
};

bool needsParagraphTiles(CGRect bounds, CGFloat scale) {
  return std::max(bounds.size.width, bounds.size.height) * scale > 16384;
}

size_t attachmentFrames(PeachTextLayout* layout, peach_rect* frames, size_t cap) {
  if (!layout || !cap) return 0;
  [layout ensureTextKit];
  NSLayoutManager* manager = layout->_manager;
  if (!manager) return 0;
  NSTextContainer* container = layout->_container;
  NSTextStorage* storage = layout->_storage;
  const NSRange glyphs = [manager glyphRangeForTextContainer:container];
  __block size_t attachment = 0;
  [storage enumerateAttribute:NSAttachmentAttributeName inRange:NSMakeRange(0, storage.length) options:0
                   usingBlock:^(NSTextAttachment* value, NSRange range, BOOL*) {
    if (!value || attachment >= cap) return;
    const NSRange glyph = [manager glyphRangeForCharacterRange:range actualCharacterRange:nullptr];
    const NSRange truncated = [manager truncatedGlyphRangeInLineFragmentForGlyphAtIndex:glyph.location];
    const BOOL clipped = !NSLocationInRange(glyph.location, glyphs) ||
      (truncated.location != NSNotFound && glyph.location >= truncated.location);
    CGRect frame = CGRectZero;
    if (!clipped) {
      const CGRect rect = [manager boundingRectForGlyphRange:glyph inTextContainer:container];
      UIFont* font = [storage attribute:NSFontAttributeName atIndex:range.location effectiveRange:nil];
      frame = CGRectMake(rect.origin.x, rect.origin.y + rect.size.height - value.bounds.size.height + font.descender,
        value.bounds.size.width, value.bounds.size.height);
    }
    frames[attachment++] = {frame.origin.x, frame.origin.y, frame.size.width, frame.size.height};
  }];
  return attachment;
}

// RCTGetFontWeight: the weight a named font's suffix states, else its trait
UIFontWeight namedWeight(UIFont* font) {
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

BOOL isItalic(UIFont* font) { return (font.fontDescriptor.symbolicTraits & UIFontDescriptorTraitItalic) != 0; }

UIFont* systemFont(CGFloat size, UIFontWeight weight, BOOL italicStyle, BOOL condensed) {
  UIFont* font = [UIFont systemFontOfSize:size weight:weight];
  if (!italicStyle && !condensed) return font;
  UIFontDescriptorSymbolicTraits traits = font.fontDescriptor.symbolicTraits;
  if (italicStyle) traits |= UIFontDescriptorTraitItalic;
  if (condensed) traits |= UIFontDescriptorTraitCondensed;
  return [UIFont fontWithDescriptor:[font.fontDescriptor fontDescriptorWithSymbolicTraits:traits] size:size];
}

// RCTFontFeatures: fontVariant selects these AAT features, in bit order
NSArray* variantFeatures(uint32_t variant) {
  NSMutableArray* features = [NSMutableArray array];
  const auto add = [&](int type, int selector) {
    [features addObject:@{UIFontFeatureTypeIdentifierKey: @(type), UIFontFeatureSelectorIdentifierKey: @(selector)}];
  };
  if (variant & PEACH_FONT_VARIANT_SMALL_CAPS) add(kLowerCaseType, kLowerCaseSmallCapsSelector);
  if (variant & PEACH_FONT_VARIANT_OLDSTYLE_NUMS) add(kNumberCaseType, kLowerCaseNumbersSelector);
  if (variant & PEACH_FONT_VARIANT_LINING_NUMS) add(kNumberCaseType, kUpperCaseNumbersSelector);
  if (variant & PEACH_FONT_VARIANT_TABULAR_NUMS) add(kNumberSpacingType, kMonospacedNumbersSelector);
  if (variant & PEACH_FONT_VARIANT_PROPORTIONAL_NUMS) add(kNumberSpacingType, kProportionalNumbersSelector);
  for (int index = 0; index < 20; ++index)
    if (variant & (PEACH_FONT_VARIANT_STYLISTIC_ONE << index))
      add(kStylisticAlternativesType, kStylisticAltOneOnSelector + 2 * index);
  return features;
}

UIColor* color(const float rgba[4]) {
  return [UIColor colorWithRed:rgba[0] green:rgba[1] blue:rgba[2] alpha:rgba[3]];
}

NSTextAlignment alignment(uint32_t align) {
  // RCTResolveTextAlignment for a left-to-right layout; unset stays natural
  switch (align) {
    case PEACH_ENUM_textAlign_center: return NSTextAlignmentCenter;
    case PEACH_ENUM_textAlign_right: case PEACH_ENUM_textAlign_end: return NSTextAlignmentRight;
    case PEACH_ENUM_textAlign_justify: return NSTextAlignmentJustified;
    default: return NSTextAlignmentLeft;
  }
}

NSString* transformed(NSString* string, uint32_t transform) {
  switch (transform) {
    case PEACH_ENUM_textTransform_uppercase: return string.uppercaseString;
    case PEACH_ENUM_textTransform_lowercase: return string.lowercaseString;
    case PEACH_ENUM_textTransform_capitalize: {
      NSMutableArray* words = [NSMutableArray array];
      NSNumberFormatter* number = [NSNumberFormatter new];
      for (NSString* word in [string componentsSeparatedByString:@" "])
        [words addObject:word.length && ![number numberFromString:[word substringToIndex:1]]
          ? word.capitalizedString : word.lowercaseString];
      return [words componentsJoinedByString:@" "];
    }
    default: return string;
  }
}

NSLineBreakMode lineBreak(uint32_t ellipsize) {
  switch (ellipsize) {
    case PEACH_ELLIPSIZE_HEAD: return NSLineBreakByTruncatingHead;
    case PEACH_ELLIPSIZE_MIDDLE: return NSLineBreakByTruncatingMiddle;
    case PEACH_ELLIPSIZE_CLIP: return NSLineBreakByClipping;
    default: return NSLineBreakByTruncatingTail;
  }
}

// RCTApplyBaselineOffset: lineHeight centers the font's own line in it
void applyBaselineOffset(NSMutableAttributedString* text) {
  const NSRange whole = NSMakeRange(0, text.length);
  __block CGFloat lineHeight = 0, fontLineHeight = 0;
  [text enumerateAttribute:NSParagraphStyleAttributeName inRange:whole
                   options:NSAttributedStringEnumerationLongestEffectiveRangeNotRequired
                usingBlock:^(NSParagraphStyle* style, NSRange, BOOL*) {
    lineHeight = MAX(style.maximumLineHeight, lineHeight);
  }];
  if (lineHeight == 0) return;
  [text enumerateAttribute:NSFontAttributeName inRange:whole
                   options:NSAttributedStringEnumerationLongestEffectiveRangeNotRequired
                usingBlock:^(UIFont* font, NSRange, BOOL*) {
    fontLineHeight = MAX(font.lineHeight, fontLineHeight);
  }];
  if (lineHeight < fontLineHeight) return;
  [text addAttribute:NSBaselineOffsetAttributeName value:@((lineHeight - fontLineHeight) / 2) range:whole];
}

void applyPillKern(NSMutableAttributedString* text) {
  const NSUInteger len = text.length;
  if (!len) return;
  NSString* str = text.string;
  __block NSMutableArray<NSValue*>* ranges = nil;
  __block NSMutableArray<NSNumber*>* pads = nil;
  [text enumerateAttribute:PeachBackgroundPillAttribute inRange:NSMakeRange(0, len) options:0
                   usingBlock:^(PeachBackgroundPill* pill, NSRange range, BOOL*) {
    if (!pill || pill.paddingX <= 0 || !range.length) return;
    if (!ranges) {
      ranges = [NSMutableArray array];
      pads = [NSMutableArray array];
    }
    [ranges addObject:[NSValue valueWithRange:range]];
    [pads addObject:@(pill.paddingX)];
  }];
  if (!ranges.count) return;
  const auto addKern = [&](NSUInteger idx, CGFloat delta) {
    NSNumber* existing = [text attribute:NSKernAttributeName atIndex:idx effectiveRange:nil];
    [text addAttribute:NSKernAttributeName value:@(existing.doubleValue + delta) range:NSMakeRange(idx, 1)];
  };
  for (NSUInteger i = 0; i < ranges.count; ++i) {
    const NSRange range = ranges[i].rangeValue;
    const CGFloat pad = pads[i].doubleValue;
    if (range.location > 0) {
      const unichar prev = [str characterAtIndex:range.location - 1];
      if (prev != '\n' && prev != '\r') {
        addKern(range.location - 1, pad);
        if ([text attribute:PeachBackgroundPillAttribute atIndex:range.location - 1 effectiveRange:nil]) {
          NSNumber* existing = [text attribute:PeachPillEndKernAttribute atIndex:range.location - 1 effectiveRange:nil];
          [text addAttribute:PeachPillEndKernAttribute value:@(existing.doubleValue + pad) range:NSMakeRange(range.location - 1, 1)];
        }
      }
    }
    const NSUInteger end = NSMaxRange(range);
    if (end < len) {
      const unichar next = [str characterAtIndex:end];
      if (next != '\n' && next != '\r') {
        addKern(end - 1, pad);
        NSNumber* existing = [text attribute:PeachPillEndKernAttribute atIndex:end - 1 effectiveRange:nil];
        [text addAttribute:PeachPillEndKernAttribute value:@(existing.doubleValue + pad) range:NSMakeRange(end - 1, 1)];
      }
    }
  }
}

struct PillLinePad {
  CGFloat shiftX = 0;
  CGFloat rightExtra = 0;
};

PillLinePad computePillLinePad(NSAttributedString* text, NSRange lineRange, CGFloat visWidth,
                               CGFloat maxWidth, BOOL unbounded, NSTextAlignment align) {
  PillLinePad pad;
  if (!lineRange.length || NSMaxRange(lineRange) > text.length) return pad;
  NSString* str = text.string;
  PeachBackgroundPill* firstPill = [text attribute:PeachBackgroundPillAttribute atIndex:lineRange.location effectiveRange:nil];
  const CGFloat wantLeft = (firstPill && firstPill.paddingX > 0 && align == NSTextAlignmentLeft) ? firstPill.paddingX : 0;
  CGFloat wantRight = 0;
  NSUInteger end = NSMaxRange(lineRange);
  while (end > lineRange.location) {
    const unichar ch = [str characterAtIndex:end - 1];
    if (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r') --end;
    else break;
  }
  if (end > lineRange.location) {
    PeachBackgroundPill* lastPill = [text attribute:PeachBackgroundPillAttribute atIndex:end - 1 effectiveRange:nil];
    if (lastPill && lastPill.paddingX > 0 &&
        ![text attribute:PeachPillEndKernAttribute atIndex:end - 1 effectiveRange:nil]) {
      wantRight = lastPill.paddingX;
    }
  }
  if (unbounded) return {wantLeft, wantRight};
  const CGFloat slack = MAX(0.0, maxWidth - visWidth);
  if (wantLeft > 0) {
    pad.shiftX = slack >= wantLeft + wantRight
      ? wantLeft
      : (wantRight > 0 ? MIN(wantLeft, slack * 0.5) : MIN(wantLeft, slack));
  }
  if (wantRight > 0) pad.rightExtra = MIN(wantRight, MAX(0.0, slack - pad.shiftX));
  return pad;
}

void pillVerticalBounds(CGFloat lineTop, CGFloat lineBottom, CGFloat baseline, UIFont* font,
                        CGFloat* outTop, CGFloat* outBottom) {
  const CGFloat lineH = lineBottom - lineTop;
  const CGFloat capH = font ? font.capHeight : lineH * 0.55;
  const CGFloat desc = font ? std::fabs(font.descender) : lineH * 0.16;
  const CGFloat vPadTop = MAX(2.0, MIN(3.0, capH * 0.28));
  const CGFloat vPadBottom = MAX(desc + 0.5, vPadTop);
  constexpr CGFloat minGap = 1.0;
  CGFloat top = MAX(lineTop + minGap, baseline - capH - vPadTop);
  CGFloat bottom = MIN(lineBottom - minGap, baseline + vPadBottom);
  if (bottom <= top) {
    top = lineTop + 0.5;
    bottom = lineBottom - 0.5;
  }
  *outTop = top;
  *outBottom = bottom;
}

void fillRoundedPill(CGContextRef context, CGRect rect, CGFloat radius, UIColor* fillColor) {
  if (rect.size.width <= 0 || rect.size.height <= 0 || !fillColor) return;
  CGContextSetFillColorWithColor(context, fillColor.CGColor);
  const CGFloat r = MIN(radius, MIN(rect.size.width, rect.size.height) * 0.5);
  if (r > 0) {
    CGPathRef path = CGPathCreateWithRoundedRect(rect, r, r, nullptr);
    CGContextAddPath(context, path);
    CGContextFillPath(context);
    CGPathRelease(path);
  } else {
    CGContextFillRect(context, rect);
  }
}

// internal_roundTextMeasurementToPixelGrid
CGFloat pixelCeil(CGFloat value, CGFloat scale) { return std::ceil((value + 0.001) * scale) / scale; }

struct Paragraph {
  uint64_t revision = 0;
  uint64_t paint = 0;
  NSAttributedString* text;
  BOOL empty = NO;
  BOOL hasBackground = NO;
  PeachTextLayout* layout;
  PeachTextLayout* prepared;
  std::vector<PeachTextLayout*> measurements;
};

struct InlineInk {
  std::vector<peach_inline::Glyphs> glyphs;
  std::vector<peach_core_impl::InlineDecorationStroke> decorations;
  std::vector<SkRect> selectionRects;
  UIColor* color;
  UIColor* selectionColor;
  UIColor* selectionBackground;
  uint64_t revision = 0;
};

struct InlineTextPaint {
  const std::vector<peach_inline::Glyphs>* glyphs = nullptr;
  peach_core_impl::InlineTextInk inkState;
  const peach_core_impl::TextFace* face = nullptr;
  std::vector<peach_core_impl::InlineDecorationStroke> decorations;
  std::vector<SkRect> selectionRects;
  UIColor* color = nil;
  UIColor* selectionColor = nil;
  UIColor* selectionBackground = nil;
  bool shadow() const { return face && face->textShadowColor[3] > 0; }
};

InlineTextPaint inlineTextPaint(peach_core* core, const peach_mount_node* node) {
  InlineTextPaint paint;
  peach_core_impl::CssSelectionPaint selection;
  paint.glyphs = peach_core_impl::painterInlineGlyphs(core, node->node, paint.inkState, paint.decorations,
      selection, paint.selectionRects);
  paint.face = paint.inkState.face;
  if (!paint.glyphs) return paint;
  paint.color = paint.face->set & peach_core_impl::kSetFillColor
    ? color(paint.face->textFillColor)
    : [UIColor colorWithRed:node->color[0] green:node->color[1] blue:node->color[2] alpha:node->color[3]];
  paint.selectionBackground = selection.background ? color(selection.background->data()) : nil;
  paint.selectionColor = selection.color ? color(selection.color->data()) : nil;
  return paint;
}

void applyInlineTextShadow(CALayer* layer, const InlineTextPaint& paint) {
  if (!paint.shadow()) {
    if (layer.shadowOpacity > 0) {
      layer.shadowOpacity = 0;
      layer.shadowPath = nil;
    }
    return;
  }
  CGMutablePathRef path = CGPathCreateMutable();
  for (const auto& run : *paint.glyphs) {
    CTFontRef typeface = SkTypeface_GetCTFontRef(run.font.getTypeface());
    if (!typeface) continue;
    CTFontRef font = CTFontCreateCopyWithAttributes(typeface, run.font.getSize(), nullptr, nullptr);
    for (size_t index = 0; index < run.ids.size(); ++index) {
      const auto& position = run.positions[index];
      const CGAffineTransform origin = CGAffineTransformMake(1, 0, 0, -1, position.x(), position.y());
      if (CGPathRef glyph = CTFontCreatePathForGlyph(font, run.ids[index], &origin)) {
        CGPathAddPath(path, nullptr, glyph);
        CGPathRelease(glyph);
      }
    }
    CFRelease(font);
  }
  layer.shadowPath = path;
  CGPathRelease(path);
  const auto& face = *paint.face;
  const auto* color = face.textShadowColor;
  layer.shadowColor = [UIColor colorWithRed:color[0] green:color[1] blue:color[2] alpha:1].CGColor;
  layer.shadowOpacity = color[3];
  layer.shadowOffset = CGSizeMake(face.textShadowOffsetX, face.textShadowOffsetY);
  layer.shadowRadius = face.textShadowRadius * 0.5;
}

struct ParagraphRaster {
  PeachParagraphView* view;
  // found by node at use: the pass can forget the node before it flushes.
  BOOL fromParagraph;
  peach_paragraph_props props;
  CGRect bounds;
  CGSize size;
  CGPoint origin;
  CGFloat scale;
  BOOL opaque;
  PeachTextLayout* layout;
  const InlineInk* inlineInk = nullptr;
  BOOL tinted = NO;
  PeachPassiveParagraphLayer* layer = nil;
  peach_node node = 0;
  std::shared_ptr<const InlineInk> ownedInk;
};

struct InlineRaster {
  size_t index;
  CGRect bounds;
  CGFloat scale;
  bool opaque;
  bool trim;
  std::span<const peach_inline::Glyphs> glyphs;
  std::span<const peach_core_impl::InlineDecorationStroke> decorations;
  std::span<const SkRect> selectionRects;
  CGColorRef color;
  CGColorRef selectionColor;
  CGColorRef selectionBackground;
};

struct PreparedRowItem {
  ParagraphRaster raster;
  std::mutex mu;
  std::condition_variable cv;
  // 0 = pending, 1 = worker drawing, 2 = worker done, 3 = claimed by main / cancelled
  uint8_t state = 0;
  bool applied = false;
  ParagraphImage image;
};

struct PreparedRowBatch {
  std::atomic<bool> cancelled{false};
  std::vector<std::shared_ptr<PreparedRowItem>> items;
};

static dispatch_queue_t textPrerasterQueue() {
  static dispatch_queue_t queue = dispatch_queue_create("one.ios.text-preraster",
      dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_CONCURRENT, QOS_CLASS_USER_INITIATED, 0));
  return queue;
}

ParagraphImage rasterParagraph(const ParagraphRaster& raster, bool trim = true);
InlineRaster inlineRaster(const ParagraphRaster& raster, size_t index, bool trim = true);
sk_cfp<CGImageRef> rasterInline(const InlineRaster& raster, CGColorSpaceRef space);
UIImage* paragraphImage(CGImageRef image, CGFloat scale);
CGColorSpaceRef srgbColorSpace();
UIImage* rasterImage(CGRect bounds, CGFloat scale, BOOL opaque, void (^draw)(CGContextRef));
// a stroke below the line box, like a double underline's second line, draws past it
CGRect decoratedBounds(CGRect bounds, std::span<const peach_core_impl::InlineDecorationStroke> decorations) {
  if (decorations.empty()) return bounds;
  SkRect ink = SkRect::MakeXYWH(bounds.origin.x, bounds.origin.y, bounds.size.width, bounds.size.height);
  peach_inline::includeDecorationBounds(ink, decorations);
  bounds.size.height = std::max<CGFloat>(bounds.size.height, ink.bottom() - bounds.origin.y);
  return bounds;
}
void setParagraphContents(CALayer* layer, UIImage* image, CGSize raster) {
  if (image && layer.contentsScale != image.scale) layer.contentsScale = image.scale;
  // a bitmap cropped to its glyphs, or one carrying decoration ink below its box, keeps its size
  const bool unsized = image && (image.size.width < raster.width ||
      image.size.height * image.scale > std::ceil(raster.height * image.scale));
  CALayerContentsGravity gravity = unsized ? kCAGravityTopLeft : kCAGravityResize;
  if (layer.contentsGravity != gravity && ![layer.contentsGravity isEqualToString:gravity])
    layer.contentsGravity = gravity;
  layer.contents = (__bridge id)image.CGImage;
}
void drawParagraph(PeachTextLayout* layout, CGPoint origin, CGContextRef context);
void drawInlineInk(const InlineInk& ink, CGContextRef context, BOOL tinted);
void drawParagraphWithFades(PeachTextLayout* layout, CGPoint origin, CGContextRef context,
                            std::span<const peach_text::WordFadeSpan> fades, bool tile = false);

ParagraphImage tiledParagraph(const ParagraphRaster& raster,
                             std::span<const peach_text::WordFadeSpan> fades = {}) {
  auto* tiles = [PeachParagraphTiles layer];
  tiles.contentsScale = raster.scale;
  tiles.bounds = raster.bounds;
  tiles.anchorPoint = CGPointZero;
  tiles.position = raster.bounds.origin;
  tiles.tileSize = CGSizeMake(1024, 1024);
  if (raster.inlineInk) {
    auto ink = std::make_shared<const InlineInk>(*raster.inlineInk);
    const BOOL tinted = raster.tinted;
    tiles.drawTile = ^(CGContextRef context) { drawInlineInk(*ink, context, tinted); };
  } else if (raster.layout) {
    // tiled layers draw concurrently; keep their textkit stack separate from layout and hit testing.
    PeachTextLayout* source = raster.layout;
    PeachTextLayout* layout = [PeachTextLayout new];
    layout->_size = source->_size;
    layout->_source = [source->_source copy];
    layout->_props = source->_props;
    const CGPoint origin = raster.origin;
    const std::vector<peach_text::WordFadeSpan> spans(fades.begin(), fades.end());
    tiles.drawTile = ^(CGContextRef context) {
      @synchronized (layout) { drawParagraphWithFades(layout, origin, context, spans, true); }
    };
  }
  [tiles setNeedsDisplay];
  return {.tiles = tiles};
}

void installTiles(PeachParagraphTiles* __strong& current, PeachParagraphTiles* next, CALayer* host) {
  if (current == next && (!next || next.superlayer == host)) return;
  [current removeFromSuperlayer];
  current = next;
  if (next) [host insertSublayer:next atIndex:0];
}

static bool sameInlineGlyphs(const std::vector<peach_inline::Glyphs>& a, const std::vector<peach_inline::Glyphs>& b) {
  return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const auto& x, const auto& y) {
    return x.font == y.font && x.ids == y.ids && x.positions == y.positions;
  });
}

// plain glyph ink can be drawn once as coverage and filled with its color
static bool inlineInkTints(const InlineTextPaint& paint) {
  return paint.glyphs && !paint.glyphs->empty() && paint.selectionRects.empty() && paint.decorations.empty() &&
      !paint.shadow();
}

static bool monochromeGlyphs(const std::vector<peach_inline::Glyphs>& glyphs) {
  return std::ranges::none_of(glyphs, [](const auto& run) {
    CTFontRef font = SkTypeface_GetCTFontRef(run.font.getTypeface());
    return font && (CTFontGetSymbolicTraits(font) & kCTFontColorGlyphsTrait);
  });
}

static bool inlineInkMatchesPaint(const InlineInk& existing, const InlineTextPaint& paint) {
  if (!paint.glyphs) return false;
  if (existing.glyphs.size() != paint.glyphs->size() ||
      existing.decorations.size() != paint.decorations.size() ||
      existing.selectionRects != paint.selectionRects)
    return false;
  if ((existing.color != paint.color) && (!existing.color || !paint.color || ![existing.color isEqual:paint.color]))
    return false;
  if ((existing.selectionBackground != paint.selectionBackground) &&
      (!existing.selectionBackground || !paint.selectionBackground ||
       ![existing.selectionBackground isEqual:paint.selectionBackground]))
    return false;
  for (size_t i = 0; i < existing.decorations.size(); ++i) {
    const auto& a = existing.decorations[i];
    const auto& b = paint.decorations[i];
    if (a.style != b.style || a.strike != b.strike || a.bounds != b.bounds || a.color != b.color)
      return false;
  }
  return sameInlineGlyphs(existing.glyphs, *paint.glyphs);
}

PeachTextLayout* cachedLayout(Paragraph& paragraph, CGSize size) {
  const auto matches = [&](PeachTextLayout* candidate) -> PeachTextLayout* {
    if (!candidate || candidate->_revision != paragraph.revision || candidate->_paint != paragraph.paint)
      return nil;
    if (candidate->_size.width == size.width &&
        (CGSizeEqualToSize(candidate->_size, size) || (candidate->_fits && candidate->_measured.height <= size.height)))
      return candidate;
    return nil;
  };
  if (PeachTextLayout* found = matches(paragraph.layout)) return found;
  for (PeachTextLayout* cached : paragraph.measurements) {
    if (PeachTextLayout* found = matches(cached)) return paragraph.layout = found;
  }
  return nil;
}

std::unordered_map<peach_core*, __weak PeachText*>& iosTextRegistry() {
  static auto* registry = new std::unordered_map<peach_core*, __weak PeachText*>();
  return *registry;
}

NSDictionary<NSString*, UIFontDescriptorSystemDesign>* systemDesigns() {
  static NSDictionary<NSString*, UIFontDescriptorSystemDesign>* designs = @{
    @"system-ui": UIFontDescriptorSystemDesignDefault, @"ui-sans-serif": UIFontDescriptorSystemDesignDefault,
    @"ui-serif": UIFontDescriptorSystemDesignSerif, @"ui-rounded": UIFontDescriptorSystemDesignRounded,
    @"ui-monospace": UIFontDescriptorSystemDesignMonospaced};
  return designs;
}

NSArray<NSString*>* splitFontFamilies(NSString* raw) {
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

using peach_core_impl::TextIntrinsicMeasurement;
}  // namespace

@interface PeachParagraphView ()
- (BOOL)hasRasterForLayout:(PeachTextLayout*)layout;
- (BOOL)displayRaster;
- (void)showRaster:(const ParagraphImage&)image layout:(PeachTextLayout*)layout bounds:(CGRect)bounds;
@end

@interface PeachText ()
- (void)queueInlineRaster:(PeachParagraphView*)view ink:(const InlineInk&)ink tinted:(BOOL)tinted;
@end

static void updateDocumentSelection(CAShapeLayer* __strong& selection, CALayer* backing,
    UIColor* tint, peach_node node, peach_core* core) {
  const size_t count = node ? peach_selection_highlights(core, node, nullptr, 0) : 0;
  if (!count) {
    [selection removeFromSuperlayer];
    selection = nil;
    return;
  }
  std::vector<peach_rect> boxes(count);
  peach_selection_highlights(core, node, boxes.data(), count);
  UIBezierPath* path = [UIBezierPath bezierPath];
  for (const auto& box : boxes)
    [path appendPath:[UIBezierPath bezierPathWithRect:CGRectMake(box.x, box.y, box.width, box.height)]];
  if (!selection) {
    selection = [CAShapeLayer layer];
    [backing addSublayer:selection];
  }
  {
    PeachDisableActionsScope noActions;
    selection.fillColor = [tint colorWithAlphaComponent:0.24].CGColor;
    selection.frame = backing.bounds;
    selection.path = path.CGPath;
  }
}

@interface PeachPassiveParagraphLayer ()
- (void)showInk:(const ParagraphImage&)image tinted:(BOOL)tinted;
- (BOOL)retintInk:(const InlineTextPaint&)paint bounds:(CGRect)bounds scale:(CGFloat)scale;
@end

@implementation PeachPassiveParagraphLayer {
@public
  PeachTextLayout* rasterLayout;
  CGRect rasterBounds;
  CGPoint rasterOrigin;
  BOOL rasterDiscarded;
  InlineInk inlineInk;
  uint64_t rasterInkRevision;
  peach_core* accessibilityCore;
  peach_node accessibilityNode;
  __weak id accessibilityLifetime;
  UIAccessibilityElement* accessibilityElement;
  __weak UIView* lastAccessibilityContainer;
  NSString* lastAccessibilityLabel;
  CGRect lastAccessibilityFrame;
  CAShapeLayer* documentSelection;
  // monochrome glyph coverage filled with the text color, so a color change only retints it
  CALayer* tintedInk;
  PeachParagraphTiles* tiles;
}

- (void)showInk:(const ParagraphImage&)image tinted:(BOOL)tinted {
  if (!tinted) {
    if (tintedInk) {
      [tintedInk removeFromSuperlayer];
      tintedInk = nil;
    }
    installTiles(tiles, image.tiles, self);
    if (tiles && self.contentsScale != tiles.contentsScale) self.contentsScale = tiles.contentsScale;
    setParagraphContents(self, image.bitmap, rasterBounds.size);
    return;
  }
  if (!tintedInk) {
    tintedInk = [CALayer layer];
    tintedInk.mask = [CALayer layer];
    [self insertSublayer:tintedInk atIndex:0];
  }
  if (image && self.contentsScale != image.scale()) self.contentsScale = image.scale();
  if (self.contents) self.contents = nil;
  if (!CGRectEqualToRect(tintedInk.frame, self.bounds)) tintedInk.frame = self.bounds;
  if (!CGRectEqualToRect(tintedInk.mask.frame, tintedInk.bounds)) tintedInk.mask.frame = tintedInk.bounds;
  installTiles(tiles, image.tiles, tintedInk.mask);
  setParagraphContents(tintedInk.mask, image.bitmap, rasterBounds.size);
  CGColorRef tint = inlineInk.color.CGColor;
  if (tintedInk.backgroundColor != tint &&
      (!tintedInk.backgroundColor || !tint || !CGColorEqualToColor(tintedInk.backgroundColor, tint)))
    tintedInk.backgroundColor = tint;
}

- (void)setInkTint:(UIColor*)tint {
  if (![inlineInk.color isEqual:tint]) {
    inlineInk.color = tint;
    tintedInk.backgroundColor = tint.CGColor;
    PeachDrawnRowContentsChanged(self);
  }
}

- (BOOL)retintInlineInk:(peach_node)node core:(peach_core*)core scale:(CGFloat)scale {
  if (node != accessibilityNode || !rasterInkRevision || !tintedInk.mask.contents || rasterDiscarded ||
      self.contentsScale != scale || !CGRectEqualToRect(rasterBounds, self.bounds)) return NO;
  const auto* rgba = peach_core_impl::painterInlineTint(core, node, rasterInkRevision);
  if (!rgba) return NO;
  [self setInkTint:color(rgba)];
  return YES;
}

- (BOOL)retintInk:(const InlineTextPaint&)paint bounds:(CGRect)bounds scale:(CGFloat)scale {
  if (!tintedInk.mask.contents || rasterLayout || !CGRectEqualToRect(rasterBounds, bounds) ||
      self.contentsScale != scale || !inlineInkTints(paint) || !sameInlineGlyphs(inlineInk.glyphs, *paint.glyphs))
    return NO;
  [self setInkTint:paint.color];
  rasterInkRevision = paint.inkState.decorated ? 0 : paint.inkState.revision;
  return YES;
}

- (BOOL)hasInk { return self.contents || tintedInk.mask.contents || tiles; }

- (void)setBounds:(CGRect)bounds {
  const BOOL sizeChanged = !CGSizeEqualToSize(bounds.size, self.bounds.size);
  [super setBounds:bounds];
  if (sizeChanged && self.contents && [self.contentsGravity isEqualToString:kCAGravityTopLeft]) [self discardRaster];
}

- (void)discardRaster {
  if (!self.hasInk) return;
  PeachDisableActionsScope noActions;
  rasterDiscarded = YES;
  installTiles(tiles, nil, nil);
  self.contents = nil;
  tintedInk.mask.contents = nil;
  [self setNeedsDisplay];
}

- (void)display {
  if (!std::exchange(rasterDiscarded, NO)) return;
  PeachDisableActionsScope noActions;
  const BOOL tinted = tintedInk != nil;
  ParagraphImage image = rasterParagraph({.bounds = rasterBounds, .origin = rasterOrigin, .scale = self.contentsScale,
      .layout = rasterLayout, .inlineInk = rasterLayout ? nullptr : &inlineInk, .tinted = tinted, .layer = self},
      CGSizeEqualToSize(rasterBounds.size, self.bounds.size));
  [self showInk:image tinted:tinted];
  PeachDrawnRowContentsChanged(self);
  [rasterLayout releaseTextKit];
}

- (BOOL)hasRasterLayout { return rasterLayout != nil; }

- (UIAccessibilityElement*)accessibilityElementInView:(UIView*)view {
  if (!accessibilityLifetime || CGRectIsEmpty(self.bounds)) return nil;
  BOOL hidden = NO;
  std::vector<CGRect> clips;
  if (!rasterLayout) {
    for (UIView* ancestor = view; ancestor && ![ancestor isKindOfClass:UIWindow.class]; ancestor = ancestor.superview) {
      if (PeachViewAccessibilityHidden(ancestor)) {
        hidden = YES;
        break;
      }
      const BOOL clipsBounds = [ancestor isKindOfClass:PeachScrollView.class]
        ? static_cast<PeachScrollView*>(ancestor).clipsProgrammaticScroll : ancestor.clipsToBounds;
      if (clipsBounds) clips.push_back([ancestor convertRect:ancestor.bounds toView:view]);
    }
  }
  return [self accessibilityElementInView:view ancestorHidden:hidden ancestorClips:clips.data() clipCount:clips.size()];
}

- (UIAccessibilityElement*)accessibilityElementInView:(UIView*)view
                                       ancestorHidden:(BOOL)ancestorHidden
                                        ancestorClips:(const CGRect*)clips
                                            clipCount:(size_t)clipCount {
  id lifetime = accessibilityLifetime;
  if (!lifetime || CGRectIsEmpty(self.bounds)) return nil;
  if (!rasterLayout && ancestorHidden) return nil;
  NSString* label = [rasterLayout plainString];
  if (!label) {
    peach_mount_node node;
    if (peach_layers_node(accessibilityCore, peach_layers_id(accessibilityNode), &node) != PEACH_OK ||
        node.node != accessibilityNode || !node.text_len) return nil;
    if (lastAccessibilityLabel &&
        [lastAccessibilityLabel lengthOfBytesUsingEncoding:NSUTF8StringEncoding] == node.text_len &&
        memcmp(lastAccessibilityLabel.UTF8String, node.text, node.text_len) == 0) {
      label = lastAccessibilityLabel;
    } else {
      label = [[NSString alloc] initWithBytes:node.text length:node.text_len encoding:NSUTF8StringEncoding];
    }
  }
  if (!label.length) return nil;
  if (!accessibilityElement || lastAccessibilityContainer != view) {
    accessibilityElement = [[UIAccessibilityElement alloc] initWithAccessibilityContainer:view];
    accessibilityElement.accessibilityTraits = UIAccessibilityTraitStaticText;
    accessibilityElement.accessibilityIdentifier = PeachAccessibilityDefaultIdentifier(accessibilityNode);
    lastAccessibilityContainer = view;
    lastAccessibilityLabel = nil;
    lastAccessibilityFrame = CGRectNull;
  }
  CGRect frame = [self convertRect:self.bounds toLayer:view.layer];
  if (!rasterLayout) {
    for (CALayer* ancestor = self.superlayer; ancestor && ancestor != view.layer; ancestor = ancestor.superlayer) {
      if (!ancestor.masksToBounds) continue;
      const CGRect clipped = CGRectIntersection(frame, [ancestor convertRect:ancestor.bounds toLayer:view.layer]);
      if (!CGRectIsNull(clipped)) frame = clipped;
    }
    for (size_t i = 0; i < clipCount; ++i) {
      const CGRect clipped = CGRectIntersection(frame, clips[i]);
      if (!CGRectIsNull(clipped)) frame = clipped;
    }
  }
  if (lastAccessibilityLabel != label && ![lastAccessibilityLabel isEqualToString:label]) {
    lastAccessibilityLabel = [label copy];
    accessibilityElement.accessibilityLabel = lastAccessibilityLabel;
  }
  if (!CGRectEqualToRect(lastAccessibilityFrame, frame)) {
    lastAccessibilityFrame = frame;
    accessibilityElement.accessibilityFrameInContainerSpace = frame;
  }
  return accessibilityElement;
}
@end

void PeachTextOutline(const peach_vector::VectorText& text, peach_vector::GlyphOutline& output) {
  NSString* family = [[NSString alloc] initWithBytes:text.family.data() length:text.family.size()
                                            encoding:NSUTF8StringEncoding];
  UIFont* font = family.length ? [UIFont fontWithName:family size:text.size] : nil;
  if (!font) font = systemFont(text.size, PeachFontWeight(text.weight), text.italic, NO);
  peach_vector::shapeAppleVectorText(text, font, output);
}

struct ParagraphStyleKey {
  uint8_t align;
  uint8_t direction;
  bool hasLineHeight;
  uint64_t scaledLineHeightBits;
  bool operator==(const ParagraphStyleKey&) const = default;
};

struct ParagraphStyleKeyHash {
  size_t operator()(const ParagraphStyleKey& key) const {
    const size_t h = size_t(key.align) | (size_t(key.direction) << 8) | (size_t(key.hasLineHeight) << 16);
    return h ^ std::hash<uint64_t>{}(key.scaledLineHeightBits);
  }
};

@implementation PeachText {
  peach_core* _core;
  CGFloat _scale;
  CGFloat _multiplier;
  CGFloat _bodyScale;
  std::map<std::pair<peach_font, CGFloat>, UIFont*> _fonts;
  std::map<std::pair<uint8_t, CGFloat>, CGFloat> _rampMultipliers;
  std::unordered_map<ParagraphStyleKey, NSParagraphStyle*, ParagraphStyleKeyHash> _paragraphStyles;
  std::unordered_map<peach_node, Paragraph> _paragraphs;
  std::vector<ParagraphRaster> _rasters;
  std::vector<std::pair<peach_node, PeachTextLayout*>> _rastered;
  std::unordered_map<peach_node, std::shared_ptr<PreparedRowBatch>> _preparedRasters;
  // families resolved so far, and those that fell back to the system font
  NSMutableDictionary<NSString*, NSNumber*>* _families;
  std::unordered_set<peach_atom> _missed;
}

- (instancetype)initWithCore:(peach_core*)core {
  self = [super init];
  if (!self) return nil;
  static dispatch_once_t icuWarmOnce;
  dispatch_once(&icuWarmOnce, ^{
    // warm CoreNLP/ICU's binary word-boundary tokenizer off main so first UITextView selection does not stall ~97 ms.
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(1.5 * NSEC_PER_SEC)),
                   dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
      CFStringRef sample = CFSTR("hello world");
      CFStringTokenizerRef tokenizer = CFStringTokenizerCreate(
          kCFAllocatorDefault, sample, CFRangeMake(0, CFStringGetLength(sample)),
          kCFStringTokenizerUnitWord, nullptr);
      if (tokenizer) {
        CFStringTokenizerAdvanceToNextToken(tokenizer);
        CFRelease(tokenizer);
      }
    });
  });
  _core = core;
  _scale = UIScreen.mainScreen.scale;
  _multiplier = [self contentSizeMultiplier];
  _bodyScale = PeachBodyTextScale(UIApplication.sharedApplication.preferredContentSizeCategory);
  iosTextRegistry()[core] = self;
  peach_text_shaper shaper{};
  shaper.user = (__bridge void*)self;
  shaper.measure = [](void* user, const peach_text_record* record, double width, peach_measure_mode widthMode,
                       double height, peach_measure_mode heightMode, peach_text_layout* out) {
    const PeachStallPhaseScope textPhase(PeachStallPhase::Text);
    PeachText* text = (__bridge PeachText*)user;
    const CGSize size = CGSizeMake(widthMode == PEACH_MEASURE_UNDEFINED ? CGFLOAT_MAX : width,
        heightMode == PEACH_MEASURE_UNDEFINED ? CGFLOAT_MAX : height);
    out->width = size.width;
    out->height = size.height;
    out->attachment_count = attachmentFrames([text layout:record size:size], out->attachments, out->attachment_count);
    return PEACH_OK;
  };
  shaper.hit = [](void* user, const peach_text_record* record, double width, double height, double x, double y,
                   size_t* run, size_t* offset) {
    [(__bridge PeachText*)user hit:record size:CGSizeMake(width, height) point:CGPointMake(x, y) run:run offset:offset];
    return PEACH_OK;
  };
  shaper.rects = [](void* user, const peach_text_record* record, double width, double height, size_t start,
                     size_t end, peach_rect* out, size_t cap, size_t* count) {
    *count = [(__bridge PeachText*)user rects:record size:CGSizeMake(width, height) start:start end:end out:out cap:cap];
    return PEACH_OK;
  };
  if (peach_core_impl::textSetShaper(core, &shaper, [](void* user, peach_node node) {
    [(__bridge PeachText*)user forget:node];
  }, [](void* user, const peach_text_record* record) {
    [(__bridge PeachText*)user prepareDetachedParagraph:record];
  }, true, nullptr, {
    [](void* user, const peach_text_record* record, double maximum) {
      const PeachStallPhaseScope textPhase(PeachStallPhase::Text);
      return [(__bridge PeachText*)user measure:record maximum:maximum];
    }
  }) != PEACH_OK) return nil;
  peach_core_impl::textSetFadeMotionQuery(core, [](void*) -> bool {
    return UIAccessibilityIsReduceMotionEnabled();
  });
  _families = [NSMutableDictionary dictionary];
  [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(contentSizeChanged)
    name:UIContentSizeCategoryDidChangeNotification object:nil];
  [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(familyLoaded:)
    name:PeachFontFamilyLoaded object:nil];
  [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(invalidateMeasurements)
    name:NSCurrentLocaleDidChangeNotification object:nil];
  [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(clearMeasurementCache)
    name:UIApplicationDidReceiveMemoryWarningNotification object:nil];
  return self;
}

- (void)dealloc {
  if (_core) iosTextRegistry().erase(_core);
  [NSNotificationCenter.defaultCenter removeObserver:self];
}

// RCTFontSizeMultiplier
- (CGFloat)contentSizeMultiplier {
  static NSDictionary<UIContentSizeCategory, NSNumber*>* mapping = @{
    UIContentSizeCategoryExtraSmall: @0.823, UIContentSizeCategorySmall: @0.882,
    UIContentSizeCategoryMedium: @0.941, UIContentSizeCategoryLarge: @1.0,
    UIContentSizeCategoryExtraLarge: @1.118, UIContentSizeCategoryExtraExtraLarge: @1.235,
    UIContentSizeCategoryExtraExtraExtraLarge: @1.353, UIContentSizeCategoryAccessibilityMedium: @1.786,
    UIContentSizeCategoryAccessibilityLarge: @2.143, UIContentSizeCategoryAccessibilityExtraLarge: @2.643,
    UIContentSizeCategoryAccessibilityExtraExtraLarge: @3.143,
    UIContentSizeCategoryAccessibilityExtraExtraExtraLarge: @3.571};
  return mapping[UIApplication.sharedApplication.preferredContentSizeCategory].floatValue;
}

- (void)contentSizeChanged {
  const CGFloat multiplier = [self contentSizeMultiplier];
  if (multiplier == _multiplier) return;
  _multiplier = multiplier;
  [self invalidateMeasurements];
}

- (void)setBodyScale:(CGFloat)scale {
  if (scale == _bodyScale) return;
  _bodyScale = scale;
  [self invalidateMeasurements];
}

- (void)clearMeasurementCache {
  peach_core_impl::textClearMeasurements(_core);
  _rampMultipliers.clear();
  _paragraphStyles.clear();
}

- (void)invalidateMeasurements {
  if (!NSThread.isMainThread) {
    __weak PeachText* weakSelf = self;
    dispatch_async(dispatch_get_main_queue(), ^{ [weakSelf invalidateMeasurements]; });
    return;
  }
  _fonts.clear();
  _paragraphs.clear();
  [self clearMeasurementCache];
  for (const auto& [surface, state] : _core->surfaces) {
    const peach_core_impl::SurfaceScope scope(_core, surface);
    if (scope) peach_core_text_invalidate(_core);
  }
}

// a loaded family, and every family that fell back, resolve again and re-measure
- (void)familyLoaded:(NSNotification*)notification {
  std::unordered_set<peach_atom> families = std::move(_missed);
  _missed.clear();
  if (NSNumber* atom = _families[notification.object]) families.insert(atom.unsignedIntValue);
  if (families.empty()) return;
  [self clearMeasurementCache];
  for (auto entry = _fonts.begin(); entry != _fonts.end();) {
    const peach_font_descriptor* descriptor = nullptr;
    const BOOL stale = peach_font_read(_core, entry->first.first, &descriptor) == PEACH_OK &&
      families.count(descriptor->family);
    entry = stale ? _fonts.erase(entry) : std::next(entry);
  }
  for (peach_atom family : families) peach_core_font_registered(_core, family);
}

- (CGFloat)multiplierForRun:(const peach_text_run&)run {
  if (!run.allow_font_scaling) return 1;
  CGFloat multiplier = _multiplier;
  if (run.dynamic_type_ramp == PEACH_ENUM__dynamicTypeRamp_oneBody) {
    multiplier = _bodyScale;
  } else if (run.dynamic_type_ramp) {
    static NSString* styles[] = {nil, UIFontTextStyleCaption2, UIFontTextStyleCaption1,
      UIFontTextStyleFootnote, UIFontTextStyleSubheadline, UIFontTextStyleCallout,
      UIFontTextStyleBody, UIFontTextStyleHeadline, UIFontTextStyleTitle3, UIFontTextStyleTitle2,
      UIFontTextStyleTitle1, UIFontTextStyleLargeTitle};
    static constexpr CGFloat baseSizes[] = {0, 11, 12, 13, 15, 16, 17, 17, 20, 22, 28, 34};
    static_assert(std::size(styles) == PEACH_ENUM__dynamicTypeRamp_oneBody);
    CGFloat size = baseSizes[run.dynamic_type_ramp];
    const peach_font_descriptor* descriptor = nullptr;
    if (run.font_size_specified && peach_font_read(_core, run.font, &descriptor) == PEACH_OK)
      size = descriptor->size;
    const auto key = std::make_pair(uint8_t(run.dynamic_type_ramp), size);
    auto found = _rampMultipliers.find(key);
    if (found != _rampMultipliers.end()) {
      multiplier = found->second;
    } else {
      multiplier = [[UIFontMetrics metricsForTextStyle:styles[run.dynamic_type_ramp]] scaledValueForValue:size] / size;
      if (_rampMultipliers.size() < 256) _rampMultipliers.emplace(key, multiplier);
    }
  }
  return run.max_font_size_multiplier >= 1 ? MIN(run.max_font_size_multiplier, multiplier) : multiplier;
}

// RCTFontWithFontProperties
- (UIFont*)font:(peach_font)id multiplier:(CGFloat)multiplier {
  auto& cached = _fonts[{id, multiplier}];
  if (cached) return cached;
  const peach_font_descriptor* descriptor = nullptr;
  if (peach_font_read(_core, id, &descriptor) != PEACH_OK) return cached = [UIFont systemFontOfSize:14 * multiplier];
  NSString* family = @"";
  if (descriptor->family) {
    const char* bytes = nullptr;
    size_t length = 0;
    if (peach_core_atom_string(_core, descriptor->family, &bytes, &length) == PEACH_OK)
      family = [[NSString alloc] initWithBytes:bytes length:length encoding:NSUTF8StringEncoding] ?: @"";
    if (family.length) _families[family] = @(descriptor->family);
  }
  const CGFloat size = descriptor->size * multiplier;
  const UIFontWeight weight = PeachFontWeight(descriptor->weight);
  const BOOL italicStyle = descriptor->italic != 0;
  static NSString* systemFamily = [UIFont systemFontOfSize:14].familyName;
  UIFont* font = nil;
  NSArray<NSString*>* candidates = splitFontFamilies(family);
  if (!candidates.count) {
    font = systemFont(size, weight, italicStyle, NO);
  } else {
    for (NSString* token in candidates) {
      _families[token] = @(descriptor->family);
      UIFontDescriptorSystemDesign design = systemDesigns()[token.lowercaseString];
      if (design) {
        font = systemFont(size, weight, italicStyle, NO);
        font = [UIFont fontWithDescriptor:[font.fontDescriptor fontDescriptorWithDesign:design] size:size];
        break;
      }
      if ([token isEqualToString:systemFamily]) {
        font = systemFont(size, weight, italicStyle, NO);
        break;
      }
      if ([token isEqualToString:@"SystemCondensed"]) {
        font = systemFont(size, weight, italicStyle, YES);
        break;
      }
      NSArray<NSString*>* names = [UIFont fontNamesForFamilyName:token];
      UIFontWeight wanted = weight;
      UIFont* named = nil;
      if (!names.count) {
        // a font name rather than a family, as "Helvetica Light Oblique"
        named = [UIFont fontWithName:token size:size];
        if (named) {
          names = [UIFont fontNamesForFamilyName:named.familyName];
          // fontWeight ?: RCTGetFontWeight(font): regular is 0, so it takes the named face's weight
          if (wanted == UIFontWeightRegular) wanted = namedWeight(named);
        }
      }
      if (names.count) {
        CGFloat closest = INFINITY;
        for (NSString* name in names) {
          UIFont* match = [UIFont fontWithName:name size:size];
          if (isItalic(match) != italicStyle) continue;
          const CGFloat candidate = namedWeight(match);
          if (std::fabs(candidate - wanted) < std::fabs(closest - wanted)) {
            font = match;
            closest = candidate;
          }
        }
        if (!font) font = named ?: [UIFont fontWithName:names[0] size:size];
        break;
      }
    }
    if (!font) {
      font = systemFont(size, weight, italicStyle, NO);
      _missed.insert(descriptor->family);
    }
  }
  if (descriptor->variant) {
    font = [UIFont fontWithDescriptor:[font.fontDescriptor fontDescriptorByAddingAttributes:@{
      UIFontDescriptorFeatureSettingsAttribute: variantFeatures(descriptor->variant)}] size:size];
  }
  if (descriptor->axis_count) {
    NSMutableDictionary<NSNumber*, NSNumber*>* axes = [NSMutableDictionary dictionary];
    for (uint32_t index = 0; index < descriptor->axis_count; ++index)
      axes[@(descriptor->axes[index].tag)] = @(descriptor->axes[index].value);
    font = [UIFont fontWithDescriptor:[font.fontDescriptor fontDescriptorByAddingAttributes:@{
      (UIFontDescriptorAttributeName)kCTFontVariationAttribute: axes}] size:size];
  }
  return cached = font;
}

// RCTNSTextAttributesFromTextAttributes
- (void)applyAttributes:(NSMutableDictionary<NSAttributedStringKey, id>*)attributes
                     run:(const peach_text_run*)run paragraph:(const peach_paragraph_props*)paragraph {
  const CGFloat multiplier = [self multiplierForRun:*run];
  attributes[NSFontAttributeName] = [self font:run->font multiplier:multiplier];
  attributes[NSForegroundColorAttributeName] = color(run->color);
  if (run->background[3] > 0) {
    if (run->background_radius > 0 || run->background_padding_x > 0) {
      PeachBackgroundPill* pill = [PeachBackgroundPill new];
      pill.color = color(run->background);
      pill.radius = run->background_radius;
      pill.paddingX = run->background_padding_x;
      attributes[PeachBackgroundPillAttribute] = pill;
    } else {
      attributes[NSBackgroundColorAttributeName] = color(run->background);
    }
  }
  if (!std::isnan(run->letter_spacing)) attributes[NSKernAttributeName] = @(run->letter_spacing);
  const bool hasAlignment = paragraph->text_align != PEACH_ENUM_textAlign_COUNT;
  const bool hasDirection = paragraph->writing_direction != PEACH_ENUM_writingDirection_auto;
  const bool hasLineHeight = !std::isnan(run->line_height);
  if (hasAlignment || hasDirection || hasLineHeight) {
    double scaledLineHeight = hasLineHeight ? double(run->line_height * multiplier) : 0.0;
    if (scaledLineHeight == 0.0) scaledLineHeight = 0.0;
    uint64_t lineHeightBits = 0;
    if (hasLineHeight) std::memcpy(&lineHeightBits, &scaledLineHeight, sizeof(lineHeightBits));
    const ParagraphStyleKey styleKey{
      hasAlignment ? uint8_t(paragraph->text_align) : uint8_t(PEACH_ENUM_textAlign_COUNT),
      hasDirection ? uint8_t(paragraph->writing_direction) : uint8_t(PEACH_ENUM_writingDirection_auto),
      hasLineHeight,
      lineHeightBits,
    };
    auto found = _paragraphStyles.find(styleKey);
    if (found != _paragraphStyles.end()) {
      attributes[NSParagraphStyleAttributeName] = found->second;
    } else {
      NSMutableParagraphStyle* style = [NSMutableParagraphStyle new];
      if (hasAlignment) style.alignment = alignment(paragraph->text_align);
      if (hasDirection)
        style.baseWritingDirection = paragraph->writing_direction == PEACH_ENUM_writingDirection_rtl
          ? NSWritingDirectionRightToLeft : NSWritingDirectionLeftToRight;
      if (hasLineHeight) style.minimumLineHeight = style.maximumLineHeight = scaledLineHeight;
      NSParagraphStyle* immutable = [style copy];
      if (_paragraphStyles.size() < 256) _paragraphStyles.emplace(styleKey, immutable);
      attributes[NSParagraphStyleAttributeName] = immutable;
    }
  }
  if (run->decoration) {
    NSUnderlineStyle line = run->decoration_style == PEACH_ENUM_textDecorationStyle_double
      ? NSUnderlineStyleDouble : run->decoration_style == PEACH_ENUM_textDecorationStyle_dotted
      ? NSUnderlineStyleSingle | NSUnderlinePatternDot : run->decoration_style == PEACH_ENUM_textDecorationStyle_dashed
      ? NSUnderlineStyleSingle | NSUnderlinePatternDash : NSUnderlineStyleSingle;
    UIColor* lineColor = run->decoration_color[3] > 0 ? color(run->decoration_color) : nil;
    if (run->decoration & PEACH_TEXT_DECORATION_UNDERLINE) {
      attributes[NSUnderlineStyleAttributeName] = @(line);
      if (lineColor) attributes[NSUnderlineColorAttributeName] = lineColor;
    }
    if (run->decoration & PEACH_TEXT_DECORATION_LINE_THROUGH) {
      attributes[NSStrikethroughStyleAttributeName] = @(line);
      if (lineColor) attributes[NSStrikethroughColorAttributeName] = lineColor;
    }
  }
  if (run->shadow_color[3] > 0 || run->shadow_offset[0] || run->shadow_offset[1] || run->shadow_radius) {
    NSShadow* shadow = [NSShadow new];
    shadow.shadowOffset = CGSizeMake(run->shadow_offset[0], run->shadow_offset[1]);
    shadow.shadowBlurRadius = run->shadow_radius;
    if (run->shadow_color[3] > 0) shadow.shadowColor = color(run->shadow_color);
    attributes[NSShadowAttributeName] = shadow;
  }
}

- (NSDictionary<NSAttributedStringKey, id>*)attributes:(const peach_text_run*)run
                                             paragraph:(const peach_paragraph_props*)paragraph {
  NSMutableDictionary<NSAttributedStringKey, id>* attributes = [NSMutableDictionary dictionary];
  [self applyAttributes:attributes run:run paragraph:paragraph];
  return attributes;
}

// RCTNSAttributedStringFromAttributedString, cached per record revision
- (Paragraph&)paragraph:(const peach_text_record*)record {
  Paragraph& paragraph = _paragraphs[record->node];
  if (paragraph.text && paragraph.revision == record->revision && paragraph.paint == record->paint_revision)
    return paragraph;
  auto measurements = paragraph.revision == record->revision
    ? std::move(paragraph.measurements) : std::vector<PeachTextLayout*>{};
  PeachTextLayout* existingLayout = (paragraph.revision == record->revision && paragraph.paint == record->paint_revision)
    ? paragraph.layout : nil;
  paragraph = Paragraph{record->revision, record->paint_revision};
  paragraph.layout = existingLayout;
  paragraph.measurements = std::move(measurements);
  paragraph.empty = record->len == 0;
  if (record->run_count == 1 && record->runs[0].kind != PEACH_TEXT_RUN_ATTACHMENT) {
    const peach_text_run& run = record->runs[0];
    if (run.background[3] > 0) paragraph.hasBackground = YES;
    const bool hasPillPadding = !paragraph.empty && run.background[3] > 0 && run.background_padding_x > 0;
    const bool hasLineHeight = !std::isnan(run.line_height);
    NSMutableDictionary<NSAttributedStringKey, id>* attributes = [NSMutableDictionary dictionaryWithCapacity:6];
    attributes[PeachRunAttribute] = @0;
    [self applyAttributes:attributes run:&run paragraph:&record->paragraph];
    if (hasLineHeight && !hasPillPadding) {
      NSParagraphStyle* ps = attributes[NSParagraphStyleAttributeName];
      UIFont* font = attributes[NSFontAttributeName];
      const CGFloat lh = ps ? ps.maximumLineHeight : 0;
      const CGFloat flh = font ? font.lineHeight : 0;
      if (lh > 0 && lh >= flh) {
        attributes[NSBaselineOffsetAttributeName] = @((lh - flh) / 2);
      }
    }
    NSString* string = paragraph.empty ? @"I"
      : [[NSString alloc] initWithBytes:record->utf8 + run.start length:run.end - run.start
                               encoding:NSUTF8StringEncoding] ?: @"";
    if (!hasPillPadding) {
      paragraph.text = [[NSAttributedString alloc] initWithString:transformed(string, run.transform)
                                                       attributes:attributes];
      return paragraph;
    }
    NSMutableAttributedString* text =
      [[NSMutableAttributedString alloc] initWithString:transformed(string, run.transform)
                                             attributes:attributes];
    applyPillKern(text);
    if (hasLineHeight) applyBaselineOffset(text);
    paragraph.text = text;
    return paragraph;
  }
  NSMutableAttributedString* text = [NSMutableAttributedString new];
  [text beginEditing];
  bool hasPillPadding = false;
  bool hasLineHeight = false;
  for (size_t index = 0; index < record->run_count; ++index) {
    const peach_text_run& run = record->runs[index];
    if (run.background[3] > 0) paragraph.hasBackground = YES;
    if (run.kind == PEACH_TEXT_RUN_ATTACHMENT) {
      NSTextAttachment* attachment = [NSTextAttachment new];
      static UIImage* placeholder = [UIImage new];
      attachment.image = placeholder;
      attachment.bounds = CGRectMake(0, 0, run.attachment_size[0], run.attachment_size[1]);
      NSMutableAttributedString* fragment =
        [[NSAttributedString attributedStringWithAttachment:attachment] mutableCopy];
      [fragment addAttribute:PeachRunAttribute value:@(index) range:NSMakeRange(0, fragment.length)];
      [text appendAttributedString:fragment];
      continue;
    }
    NSMutableDictionary<NSAttributedStringKey, id>* attributes = [NSMutableDictionary dictionary];
    attributes[PeachRunAttribute] = @(index);
    [self applyAttributes:attributes run:&run paragraph:&record->paragraph];
    hasPillPadding |= run.background[3] > 0 && run.background_padding_x > 0;
    hasLineHeight |= !std::isnan(run.line_height);
    NSString* string = paragraph.empty ? @"I"
      : [[NSString alloc] initWithBytes:record->utf8 + run.start length:run.end - run.start
                               encoding:NSUTF8StringEncoding] ?: @"";
    [text appendAttributedString:[[NSAttributedString alloc] initWithString:transformed(string, run.transform)
                                                                  attributes:attributes]];
    if (paragraph.empty) break;
  }
  [text endEditing];
  if (!paragraph.empty && hasPillPadding) applyPillKern(text);
  if (hasLineHeight) applyBaselineOffset(text);
  paragraph.text = text;
  return paragraph;
}

// _textStorageAndLayoutManagerWithAttributesString
- (PeachTextLayout*)layoutText:(Paragraph&)paragraph props:(const peach_paragraph_props&)props size:(CGSize)size {
  PeachTextLayout* layout = std::exchange(paragraph.prepared, nil);
  if (layout) {
    layout->_container.size = size;
  } else {
    layout = [PeachTextLayout new];
    layout->_size = size;
    [layout prepareTextKit:paragraph.text props:props];
  }
  layout->_revision = paragraph.revision;
  layout->_paint = paragraph.paint;
  layout->_size = size;
  return layout;
}

- (void)prepareDetachedParagraph:(const peach_text_record*)record {
  if (!record->len) return;
  auto& paragraph = [self paragraph:record];
  if (!paragraph.prepared && !paragraph.layout && paragraph.measurements.empty()) {
    if (record->len <= 128 && record->run_count == 1 && record->runs[0].kind == PEACH_TEXT_RUN_TEXT) {
      const CGFloat width = std::ceil([paragraph.text size].width) + 1;
      if (std::isfinite(width) && width > 1) {
        double metrics[peach_layout::kHostMeasureResultCount];
        peach_core_impl::textMeasure(_core, peach_core_impl::slotOf(_core, record->node),
            width, PEACH_MEASURE_AT_MOST, 0, PEACH_MEASURE_UNDEFINED, metrics);
        return;
      }
    }
    paragraph.prepared = [self layoutText:paragraph props:record->paragraph
      size:CGSizeMake(CGFLOAT_MAX, CGFLOAT_MAX)];
  }
}

- (TextIntrinsicMeasurement)measureParagraphTextKit:(Paragraph&)paragraph record:(const peach_text_record*)record
                                   maximum:(CGFloat)maximum outLayout:(PeachTextLayout* __autoreleasing*)outLayout {
  PeachTextLayout* layout = [self layoutText:paragraph props:record->paragraph size:CGSizeMake(maximum, CGFLOAT_MAX)];
  NSLayoutManager* manager = layout->_manager;
  NSTextContainer* container = layout->_container;
  NSTextStorage* storage = layout->_storage;
  [manager ensureLayoutForTextContainer:container];
  const NSRange glyphs = [manager glyphRangeForTextContainer:container];
  const NSUInteger maxLines = record->paragraph.number_of_lines;
  __block BOOL wrapped = NO;
  __block BOOL complete = NO;
  __block NSUInteger lines = 0;
  __block CGFloat linesHeight = 0, firstBaseline = 0, lastBaseline = 0, ascender = 0, pillWidth = 0;
  const BOOL unbounded = (!std::isfinite(maximum) || maximum >= CGFLOAT_MAX * 0.5);
  const NSTextAlignment align = record->paragraph.text_align != PEACH_ENUM_textAlign_COUNT
    ? alignment(record->paragraph.text_align) : NSTextAlignmentLeft;
  NSString* string = storage.string;
  [manager enumerateLineFragmentsForGlyphRange:glyphs usingBlock:^(CGRect rect, CGRect used,
      NSTextContainer*, NSRange lineGlyphs, BOOL*) {
    const NSRange range = [manager characterRangeForGlyphRange:lineGlyphs actualGlyphRange:nil];
    if (!range.length) return;
    if (paragraph.hasBackground) {
      const PillLinePad lp = computePillLinePad(storage, range, used.size.width, maximum, unbounded, align);
      if (lp.shiftX > 0 || lp.rightExtra > 0)
        pillWidth = MAX(pillWidth, unbounded ? (lp.shiftX + used.size.width + lp.rightExtra)
                                             : MIN(maximum, lp.shiftX + used.size.width + lp.rightExtra));
    }
    const NSUInteger last = range.location + range.length - 1;
    if ([string characterAtIndex:last] != '\n' && string.length > last + 1) wrapped = YES;
    const CGFloat baseline = rect.origin.y + [manager locationForGlyphAtIndex:lineGlyphs.location].y;
    if (!lines) {
      firstBaseline = baseline;
      complete = range.location == 0 && NSMaxRange(range) == string.length &&
        MAX(CGRectGetMaxX(used), pillWidth) < maximum &&
        [manager truncatedGlyphRangeInLineFragmentForGlyphAtIndex:lineGlyphs.location].location == NSNotFound;
      // getLinesForAttributedString reads the font at the line's first character
      ascender = static_cast<UIFont*>([storage attribute:NSFontAttributeName atIndex:range.location effectiveRange:nil]).ascender;
    }
    if (lines++ < maxLines) linesHeight = used.origin.y + used.size.height;
    if (!maxLines || lines <= maxLines) lastBaseline = baseline;
  }];
  CGSize size = [manager usedRectForTextContainer:container].size;
  if (pillWidth > size.width) size.width = pillWidth;
  if (wrapped) size.width = container.size.width;
  if (maxLines) {
    if (lines < maxLines) linesHeight += manager.extraLineFragmentUsedRect.size.height;
    size.height = linesHeight;
  }
  size = CGSizeMake(pixelCeil(size.width, _scale), pixelCeil(size.height, _scale));
  if (paragraph.empty) size.width = 0;
  layout->_measured = size;
  layout->_fits = !wrapped || !maxLines;
  const bool singleLine = complete && lines == 1 && manager.extraLineFragmentUsedRect.size.height == 0;
  if (outLayout) *outLayout = layout;
  const auto lineCount = static_cast<uint32_t>(maxLines ? MIN(lines, maxLines) : lines);
  return {{size.width, size.height, firstBaseline, lastBaseline, ascender, lineCount, nullptr, 0}, singleLine};
}

// _measureTextStorage
- (TextIntrinsicMeasurement)measureParagraph:(Paragraph&)paragraph record:(const peach_text_record*)record
                            maximum:(CGFloat)maximum {
  if (!paragraph.text.length) return {};
  PeachTextLayout* layout = nil;
  const auto result = [self measureParagraphTextKit:paragraph record:record maximum:maximum outLayout:&layout];
  if (layout) {
    if (paragraph.measurements.size() == 3) paragraph.measurements.erase(paragraph.measurements.begin());
    paragraph.measurements.push_back(layout);
    if (maximum != CGFLOAT_MAX) paragraph.layout = layout;
  }
  return result;
}

- (TextIntrinsicMeasurement)measure:(const peach_text_record*)record maximum:(double)maximum {
  return [self measureParagraph:[self paragraph:record] record:record maximum:maximum];
}

- (void)prepareMeasurements:(const std::vector<const peach_text_record*>&)records width:(double)width {
  for (const auto* record : records) {
    auto& paragraph = [self paragraph:record];
    if (std::ranges::any_of(paragraph.measurements, [&](PeachTextLayout* layout) {
      return layout.size.width == width && layout->_paint == paragraph.paint;
    })) continue;
    PeachTextLayout* layout = nil;
    const auto measurement = [self measureParagraphTextKit:paragraph record:record maximum:width outLayout:&layout];
    if (paragraph.measurements.size() == 3)
      paragraph.measurements.erase(paragraph.measurements.begin());
    paragraph.measurements.push_back(layout);
    if (width != CGFLOAT_MAX) paragraph.layout = layout;
    peach_core_impl::textSeedMeasurement(_core, *record, width, measurement);
  }
}

- (PeachTextLayout*)layout:(const peach_text_record*)record size:(CGSize)size {
  if (!record->len) return nil;
  auto foundPara = _paragraphs.find(record->node);
  if (foundPara != _paragraphs.end() &&
      foundPara->second.revision == record->revision &&
      foundPara->second.paint == record->paint_revision) {
    if (PeachTextLayout* cached = cachedLayout(foundPara->second, size)) return cached;
  }
  Paragraph& paragraph = [self paragraph:record];
  if (paragraph.empty) return nil;
  if (PeachTextLayout* cached = cachedLayout(paragraph, size)) return cached;
  PeachTextLayout* layout = [self layoutText:paragraph props:record->paragraph size:size];
  [layout->_manager ensureLayoutForTextContainer:layout->_container];
  layout->_fits = YES;
  layout->_measured = size;
  paragraph.layout = layout;
  return layout;
}

- (void)queueParagraphRaster:(ParagraphRaster)raster insets:(UIEdgeInsets)insets
                      record:(const peach_text_record*)record {
  const CGSize size = UIEdgeInsetsInsetRect(raster.bounds, insets).size;
  if (!record->len || CGRectIsEmpty(raster.bounds)) {
    if (raster.view) raster.view.layout = [self layout:record size:size];
    else {
      raster.layer->rasterLayout = nil;
      raster.layer->rasterDiscarded = NO;
      [raster.layer showInk:{} tinted:NO];
    }
    return;
  }
  const CGPoint origin = CGPointMake(insets.left, insets.top);
  PeachTextLayout* layout = nil;
  auto foundPara = _paragraphs.find(record->node);
  if (foundPara != _paragraphs.end() &&
      foundPara->second.revision == record->revision &&
      foundPara->second.paint == record->paint_revision) {
    layout = cachedLayout(foundPara->second, size);
  }
  if (!layout) layout = cachedLayout([self paragraph:record], size);
  if (layout && [raster.view hasRasterForLayout:layout]) return;
  if (PeachPassiveParagraphLayer* layer = raster.layer; layout && layer && layer.hasInk &&
      layer->rasterLayout == layout && layer.contentsScale == raster.scale &&
      CGRectEqualToRect(layer->rasterBounds, raster.bounds) && CGPointEqualToPoint(layer->rasterOrigin, origin)) return;
  raster.fromParagraph = YES;
  raster.props = record->paragraph;
  raster.size = size;
  raster.origin = origin;
  raster.layout = layout;
  raster.node = record->node;
  _rasters.push_back(std::move(raster));
}

- (void)queueParagraph:(PeachParagraphView*)view record:(const peach_text_record*)record {
  if (view) [self queueParagraphRaster:{.view = view, .bounds = view.bounds, .scale = view.contentScaleFactor,
      .opaque = view.opaque} insets:view.contentInsets record:record];
}

- (BOOL)showLinksInParagraph:(PeachParagraphView*)view record:(const peach_text_record*)record {
  if (!PeachTextHasLinks(_core, record)) return [view showLinks:nil text:nil record:nullptr];
  NSMutableDictionary<NSNumber*, NSURL*>* links = [NSMutableDictionary dictionary];
  const auto& paragraph = [self paragraph:record];
  for (size_t index = 0; index < record->run_count; ++index) {
    const auto link = _core->textLinks.find(record->runs[index].node);
    if (link == _core->textLinks.end()) continue;
    const auto& target = link->second;
    NSString* url = [[NSString alloc] initWithBytes:target.data() length:target.size()
                                           encoding:NSUTF8StringEncoding];
    NSURL* destination = url ? [NSURL URLWithString:url] : nil;
    if (destination) links[@(index)] = destination;
  }
  return [view showLinks:links text:paragraph.text record:record];
}

- (void)queuePassiveParagraph:(PeachPassiveParagraphLayer*)layer node:(const peach_mount_node*)node
                       record:(const peach_text_record*)record core:(peach_core*)core scale:(CGFloat)scale
                     tintColor:(UIColor*)tintColor lifetime:(id)lifetime {
  if (layer->accessibilityNode != node->node) {
    layer->accessibilityElement = nil;
    layer->rasterLayout = nil;
    layer->rasterDiscarded = NO;
    layer->rasterInkRevision = 0;
  }
  layer->accessibilityCore = core;
  layer->accessibilityNode = node->node;
  layer->accessibilityLifetime = lifetime;
  auto paint = inlineTextPaint(core, node);
  updateDocumentSelection(layer->documentSelection, layer, tintColor, paint.glyphs ? 0 : node->node, core);
  applyInlineTextShadow(layer, paint);
  const CGRect bounds = layer.bounds;
  if (paint.glyphs && !CGRectIsEmpty(bounds)) {
    if ([layer retintInk:paint bounds:bounds scale:scale]) return;
    if ((layer.contents || layer->tiles) && !layer->tintedInk && !layer->rasterLayout && layer.contentsScale == scale &&
        CGRectEqualToRect(layer->rasterBounds, bounds) && inlineInkMatchesPaint(layer->inlineInk, paint))
      return;
    // the first color change of unchanged plain glyphs keeps their coverage from then on
    const bool tinted = inlineInkTints(paint) && layer.hasInk && !layer->rasterLayout &&
        sameInlineGlyphs(layer->inlineInk.glyphs, *paint.glyphs) && monochromeGlyphs(*paint.glyphs);
    layer->inlineInk = {.glyphs = *paint.glyphs, .decorations = std::move(paint.decorations),
        .selectionRects = std::move(paint.selectionRects), .color = paint.color,
        .selectionColor = paint.selectionColor, .selectionBackground = paint.selectionBackground,
        .revision = paint.inkState.decorated ? 0 : paint.inkState.revision};
    _rasters.push_back({.bounds = bounds, .scale = scale, .inlineInk = &layer->inlineInk, .tinted = tinted,
      .layer = layer, .node = node->node});
  } else if (record) {
    const double* insets = record->content_insets;
    [self queueParagraphRaster:{.bounds = bounds, .scale = scale, .layer = layer}
        insets:UIEdgeInsetsMake(insets[0], insets[3], insets[2], insets[1]) record:record];
  } else {
    layer->rasterLayout = nil;
    layer->rasterDiscarded = NO;
    [layer showInk:{} tinted:NO];
  }
}

- (void)queueInlineRaster:(PeachParagraphView*)view ink:(const InlineInk&)ink tinted:(BOOL)tinted {
  _rasters.push_back({.view = view, .bounds = view.bounds, .scale = view.contentScaleFactor,
      .opaque = view.opaque, .inlineInk = &ink, .tinted = tinted, .node = view.peachNode});
}

- (Paragraph*)paragraphOfRaster:(const ParagraphRaster&)raster {
  if (!raster.fromParagraph) return nullptr;
  const auto found = _paragraphs.find(raster.node);
  return found == _paragraphs.end() ? nullptr : &found->second;
}

- (void)prepareRasterLayout:(ParagraphRaster&)raster {
  auto* paragraph = [self paragraphOfRaster:raster];
  if (!paragraph || raster.layout) return;
  // NSTextStorage can synchronously notify a main-queue observer during layout setup.
  PeachTextLayout* layout = [self layoutText:*paragraph props:raster.props size:raster.size];
  [layout->_manager ensureLayoutForTextContainer:layout->_container];
  layout->_fits = YES;
  layout->_measured = raster.size;
  raster.layout = layout;
}

- (BOOL)prepareParagraphRastersForRow:(peach_node)row nodes:(std::span<const peach_node>)nodes {
  auto& batchSlot = _preparedRasters[row];
  std::shared_ptr<PreparedRowBatch> batch = batchSlot;
  std::vector<std::shared_ptr<PreparedRowItem>> toPreraster;
  auto kept = _rasters.begin();
  for (auto next = _rasters.begin(); next != _rasters.end(); ++next) {
    auto& raster = *next;
    if (!std::binary_search(nodes.begin(), nodes.end(), raster.node)) {
      if (kept != next) *kept = std::move(raster);
      ++kept;
      continue;
    }
    [self prepareRasterLayout:raster];
    if (!raster.inlineInk && !raster.layout) continue;
    if (auto* paragraph = [self paragraphOfRaster:raster]) paragraph->layout = raster.layout;
    raster.fromParagraph = NO;
    if (raster.inlineInk) {
      raster.ownedInk = std::make_shared<InlineInk>(*raster.inlineInk);
      raster.inlineInk = raster.ownedInk.get();
    }
    if (!batch) {
      batch = std::make_shared<PreparedRowBatch>();
      batchSlot = batch;
    }
    auto item = std::make_shared<PreparedRowItem>();
    item->raster = std::move(raster);
    // only inlineInk rasters own an immutable copy safe to draw off main;
    // TextKit layouts share NSLayoutManager/NSTextStorage with main.
    const bool safeOffMain = item->raster.inlineInk != nullptr;
    batch->items.push_back(item);
    if (safeOffMain) toPreraster.push_back(std::move(item));
  }
  _rasters.erase(kept, _rasters.end());
  if (!batch) {
    _preparedRasters.erase(row);
    return NO;
  }
  if (!toPreraster.empty()) {
    auto capturedBatch = batch;
    auto capturedItems = std::move(toPreraster);
    dispatch_async(textPrerasterQueue(), ^{
      for (const auto& item : capturedItems) {
        if (capturedBatch->cancelled.load(std::memory_order_relaxed)) break;
        {
          std::lock_guard lock(item->mu);
          if (item->state != 0) continue;
          item->state = 1;
        }
        ParagraphImage image;
        @autoreleasepool {
          image = rasterParagraph(item->raster);
        }
        {
          std::lock_guard lock(item->mu);
          item->image = image;
          item->state = 2;
        }
        item->cv.notify_all();
      }
    });
  }
  return YES;
}

- (void)applyRaster:(const ParagraphRaster&)raster image:(const ParagraphImage&)prepared {
  if (auto* paragraph = [self paragraphOfRaster:raster]) paragraph->layout = raster.layout;
  ParagraphImage image = prepared;
  if (PeachPassiveParagraphLayer* layer = raster.layer) {
    if (image.bitmap && image.bitmap.size.width < raster.bounds.size.width &&
        !CGSizeEqualToSize(layer.bounds.size, raster.bounds.size)) image = rasterParagraph(raster, false);
    layer->rasterLayout = raster.layout;
    layer->rasterBounds = raster.bounds;
    layer->rasterOrigin = raster.origin;
    layer->rasterDiscarded = NO;
    layer->rasterInkRevision = raster.tinted ? raster.inlineInk->revision : 0;
    [layer showInk:image tinted:raster.tinted];
    PeachDrawnRowContentsChanged(layer);
    [self releaseTextKit:raster.node layout:raster.layout];
  } else {
    [raster.view showRaster:image layout:raster.layout bounds:raster.bounds];
    PeachDrawnRowContentsChanged(raster.view.layer);
  }
}

// a passive paragraph's ink is final, so its TextKit objects go until a hit test or redraw needs them;
// they go on the next main-queue turn so the frame that shows the ink commits first
- (void)releaseTextKit:(peach_node)node layout:(PeachTextLayout*)layout {
  if (_rastered.empty()) {
    __weak PeachText* weakSelf = self;
    dispatch_async(dispatch_get_main_queue(), ^{ [weakSelf releaseRasteredTextKit]; });
  }
  _rastered.emplace_back(node, layout);
}

- (void)releaseRasteredTextKit {
  for (auto& [node, layout] : std::exchange(_rastered, {})) {
    [layout releaseTextKit];
    const auto found = _paragraphs.find(node);
    if (found == _paragraphs.end()) continue;
    for (PeachTextLayout* measured : found->second.measurements) [measured releaseTextKit];
    [found->second.layout releaseTextKit];
  }
}

- (void)publishPreparedParagraphRastersForRow:(peach_node)row {
  auto found = _preparedRasters.find(row);
  if (found == _preparedRasters.end()) return;
  auto batch = std::move(found->second);
  _preparedRasters.erase(found);
  for (const auto& item : batch->items) {
    if (item->applied) continue;
    if (std::ranges::any_of(_rasters, [&](const auto& next) { return next.node == item->raster.node; })) {
      std::lock_guard lock(item->mu);
      if (item->state == 0) item->state = 3;
      continue;
    }
    ParagraphImage readyImage;
    bool ready = false;
    bool runOnMain = false;
    {
      std::unique_lock lock(item->mu);
      if (item->state == 0) {
        item->state = 3;
        runOnMain = true;
      } else if (item->state == 1) {
        item->cv.wait(lock, [&] { return item->state == 2; });
        readyImage = item->image;
        ready = true;
      } else if (item->state == 2) {
        readyImage = item->image;
        ready = true;
      }
    }
    if (ready) {
      item->applied = true;
      [self applyRaster:item->raster image:readyImage];
    } else if (runOnMain) {
      _rasters.push_back(std::move(item->raster));
    }
  }
}

- (void)discardPreparedParagraphRastersForRow:(peach_node)row {
  auto found = _preparedRasters.find(row);
  if (found == _preparedRasters.end()) return;
  found->second->cancelled.store(true, std::memory_order_relaxed);
  _preparedRasters.erase(found);
}

- (BOOL)rasterPreparedParagraphsForRow:(peach_node)row deadline:(CFTimeInterval)deadline {
  const auto found = _preparedRasters.find(row);
  if (found == _preparedRasters.end()) return YES;
  auto& batch = found->second;
  bool remaining = false;
  for (const auto& item : batch->items) {
    if (item->applied) continue;
    if (CACurrentMediaTime() >= deadline) {
      remaining = true;
      break;
    }
    ParagraphImage readyImage;
    bool ready = false;
    bool runOnMain = false;
    {
      std::lock_guard lock(item->mu);
      if (item->state == 0) {
        item->state = 3;
        runOnMain = true;
      } else if (item->state == 2) {
        readyImage = item->image;
        ready = true;
      } else if (item->state == 1) {
        remaining = true;
      }
    }
    if (ready) {
      item->applied = true;
      [self applyRaster:item->raster image:readyImage];
    } else if (runOnMain) {
      item->applied = true;
      @autoreleasepool {
        [self applyRaster:item->raster image:rasterParagraph(item->raster)];
      }
    }
  }
  if (remaining) return NO;
  _preparedRasters.erase(found);
  return YES;
}

- (void)flushParagraphs {
  const size_t count = _rasters.size();
  if (!count) return;
  std::vector<InlineRaster> work;
  for (size_t i = 0; i < count; ++i) {
    auto& raster = _rasters[i];
    [self prepareRasterLayout:raster];
    if (raster.inlineInk && !needsParagraphTiles(raster.bounds, raster.scale)) work.push_back(inlineRaster(raster, i));
  }
  std::vector<sk_cfp<CGImageRef>> images(work.size());
  const CGColorSpaceRef space = srgbColorSpace();
  const std::span<const InlineRaster> input = work;
  // avoid dispatch_apply wake/ulock_wait overhead on small batches, and keep large bursts coarse.
  const size_t grain = input.size() < 6 ? input.size() : std::max<size_t>(2, (input.size() + 3) / 4);
  peach_jobs::parallel_for(input.size(), grain, [&](size_t first, size_t last) {
    for (size_t i = first; i < last; ++i) images[i] = rasterInline(input[i], space);
  });
  size_t nextInline = 0;
  for (size_t i = 0; i < count; ++i) {
    @autoreleasepool {
      const auto& raster = _rasters[i];
      if (!raster.inlineInk && !raster.layout) continue;
      ParagraphImage image;
      if (nextInline < input.size() && input[nextInline].index == i) {
        image.bitmap = paragraphImage(images[nextInline++].get(), raster.scale);
      } else {
        image = rasterParagraph(raster);
      }
      [self applyRaster:raster image:image];
    }
  }
  _rasters.clear();
}

// getEventEmitterWithAttributeString: the run whose glyphs hold the point
- (void)hit:(const peach_text_record*)record size:(CGSize)size point:(CGPoint)point run:(size_t*)run
     offset:(size_t*)offset {
  PeachTextLayout* layout = [self layout:record size:size];
  *run = *offset = SIZE_MAX;
  if (!layout) return;
  [layout ensureTextKit];
  NSTextStorage* storage = layout->_storage;
  if (!storage) return;
  CGFloat fraction = 0;
  const NSUInteger index = [layout->_manager characterIndexForPoint:point inTextContainer:layout->_container
                           fractionOfDistanceBetweenInsertionPoints:&fraction];
  if (!storage.length ||
      !((fraction > 0 || index > 0) && (fraction < 1 || index < storage.length - 1)))
    return;
  NSRange range;
  NSNumber* found = [storage attribute:PeachRunAttribute atIndex:index effectiveRange:&range];
  if (!found || found.unsignedLongValue >= record->run_count) return;
  const peach_text_run& hit = record->runs[found.unsignedLongValue];
  const size_t bytes = [[storage.string substringWithRange:NSMakeRange(range.location, index - range.location)]
    lengthOfBytesUsingEncoding:NSUTF8StringEncoding];
  *run = found.unsignedLongValue;
  *offset = hit.kind == PEACH_TEXT_RUN_ATTACHMENT ? hit.start : MIN(hit.start + bytes, hit.end);
}

// one rect per line fragment the byte range's glyphs reach, in reading order
- (size_t)rects:(const peach_text_record*)record size:(CGSize)size start:(size_t)start end:(size_t)end
            out:(peach_rect*)out cap:(size_t)cap {
  PeachTextLayout* layout = [self layout:record size:size];
  if (!layout || start >= end) return 0;
  [layout ensureTextKit];
  NSTextStorage* storage = layout->_storage;
  NSLayoutManager* manager = layout->_manager;
  if (!storage || !manager) return 0;
  std::vector<NSRange> ranges(record->run_count, NSMakeRange(NSNotFound, 0));
  NSRange* slots = ranges.data();
  [storage enumerateAttribute:PeachRunAttribute inRange:NSMakeRange(0, storage.length) options:0
                   usingBlock:^(NSNumber* value, NSRange range, BOOL*) {
    if (value && value.unsignedLongValue < ranges.size()) slots[value.unsignedLongValue] = range;
  }];
  const auto character = [&](size_t byte) -> NSUInteger {
    for (size_t index = 0; index < record->run_count; ++index) {
      const peach_text_run& run = record->runs[index];
      const NSRange range = ranges[index];
      if (byte > run.end || range.location == NSNotFound) continue;
      if (byte <= run.start) return range.location;
      if (run.kind == PEACH_TEXT_RUN_ATTACHMENT) return NSMaxRange(range);
      NSString* prefix = [[NSString alloc] initWithBytes:record->utf8 + run.start length:byte - run.start
                                                encoding:NSUTF8StringEncoding];
      return range.location + MIN(prefix.length, range.length);
    }
    return storage.length;
  };
  const NSRange characters = NSMakeRange(character(start), character(end) - character(start));
  if (!characters.length) return 0;
  const NSRange glyphs = [manager glyphRangeForCharacterRange:characters actualCharacterRange:nil];
  __block size_t count = 0;
  [manager enumerateLineFragmentsForGlyphRange:glyphs usingBlock:^(CGRect, CGRect, NSTextContainer* container,
      NSRange line, BOOL*) {
    const NSRange part = NSIntersectionRange(line, glyphs);
    if (!part.length) return;
    const CGRect rect = [manager boundingRectForGlyphRange:part inTextContainer:container];
    if (count < cap) out[count] = {rect.origin.x, rect.origin.y, rect.size.width, rect.size.height};
    ++count;
  }];
  return count;
}

- (void)forget:(peach_node)node {
  _paragraphs.erase(node);
  for (auto& [row, batch] : _preparedRasters) {
    std::erase_if(batch->items, [&](const std::shared_ptr<PreparedRowItem>& item) {
      if (item->raster.node != node) return false;
      std::lock_guard lock(item->mu);
      if (item->state == 0) item->state = 3;
      return true;
    });
  }
}
@end

void PeachTextSetBodyScale(peach_core* core, CGFloat scale) {
  const auto found = iosTextRegistry().find(core);
  if (found != iosTextRegistry().end()) [found->second setBodyScale:scale];
}

@implementation PeachTextSelectionPress
- (BOOL)selectsRange { return NO; }
@end

@interface PeachParagraphView () <UIEditMenuInteractionDelegate>
- (UIColor*)inlineTint;
- (BOOL)inlineInkSuppressed;
- (void)drawInline:(CGContextRef)context tinted:(BOOL)tinted;
- (CGRect)inkBounds:(CGRect)bounds;
- (void)drawInContext:(CGContextRef)context;
- (BOOL)drawsInLayer:(CALayer*)layer;
@end

@interface PeachParagraphLayer : CALayer {
@public
  PeachParagraphTiles* tiles;
}
@property(nonatomic, weak) PeachParagraphView* paragraph;
- (void)attachImage:(const ParagraphImage&)image tint:(UIColor*)tint;
@end

@interface PeachParagraphView (RasterLifetime)
- (void)discardRasterInLayer:(PeachParagraphLayer*)layer;
@end

static void discardTextRasters(CALayer* layer) {
  if ([layer isKindOfClass:PeachPassiveParagraphLayer.class]) {
    [static_cast<PeachPassiveParagraphLayer*>(layer) discardRaster];
  } else if ([layer isKindOfClass:PeachParagraphLayer.class]) {
    auto* ink = static_cast<PeachParagraphLayer*>(layer);
    PeachParagraphView* view = ink.paragraph ?: (PeachParagraphView*)ink.delegate;
    [view discardRasterInLayer:ink];
  }
  if ([layer.delegate isKindOfClass:PeachDrawnRowView.class]) {
    // a drawn row's source layers live outside the screen's layer tree.
    auto* row = (PeachDrawnRowView*)layer.delegate;
    discardTextRasters(row.shelf.layer);
  }
  for (CALayer* child in layer.sublayers) discardTextRasters(child);
}

void PeachDiscardTextRasters(CALayer* layer) {
  if (!layer) return;
  PeachDisableActionsScope noActions;
  discardTextRasters(layer);
}

static bool outsideParagraphClip(CALayer* layer) {
  CGRect visible = layer.bounds;
  for (CALayer* parent = layer.superlayer; parent; parent = parent.superlayer) {
    visible = [parent convertRect:visible fromLayer:layer];
    if (parent.masksToBounds) {
      visible = CGRectIntersection(visible, parent.bounds);
      if (CGRectIsEmpty(visible)) return true;
    }
    layer = parent;
  }
  return false;
}

@interface PeachParagraphView (TiledDrawing)
- (ParagraphImage)tiledImage;
@end

@implementation PeachParagraphLayer
- (void)display {
  PeachParagraphView* view = self.paragraph ?: (PeachParagraphView*)self.delegate;
  const CGRect bounds = self.bounds;
  if (![view drawsInLayer:self] || CGRectIsEmpty(bounds)) {
    installTiles(tiles, nil, nil);
    self.contents = nil;
    if (self.paragraph && self.mask) {
      self.mask = nil;
      self.backgroundColor = nil;
    }
    return;
  }
  if ([view displayRaster]) return;
  if (view.isFading && outsideParagraphClip(self) &&
      outsideParagraphClip(self.presentationLayer ?: self)) return;
  UIColor* tint = [view inlineTint];
  if (needsParagraphTiles(bounds, view.contentScaleFactor)) {
    [self attachImage:[view tiledImage] tint:tint];
    return;
  }
  UIImage* image = rasterImage(tint || view.opaque ? bounds : [view inkBounds:bounds], view.contentScaleFactor, view.opaque,
      ^(CGContextRef context) {
    if (tint) [view drawInline:context tinted:YES];
    else [view drawInContext:context];
  });
  [self attachImage:{.bitmap = image} tint:tint];
}

- (void)attachImage:(const ParagraphImage&)image tint:(UIColor*)tint {
  PeachParagraphView* view = self.paragraph ?: (PeachParagraphView*)self.delegate;
  if (image) self.contentsScale = image.scale();
  // supplying the pixels avoids a separate core animation backing store.
  if (tint) {
    const CGRect bounds = self.bounds;
    CALayer* ink = self.mask ?: [CALayer layer];
    ink.bounds = bounds;
    ink.position = CGPointMake(CGRectGetMidX(bounds), CGRectGetMidY(bounds));
    ink.contentsScale = self.contentsScale;
    installTiles(tiles, image.tiles, ink);
    ink.contents = (__bridge id)image.bitmap.CGImage;
    self.contents = nil;
    self.mask = ink;
    self.backgroundColor = [view inlineInkSuppressed] ? nil : tint.CGColor;
  } else {
    if (self.paragraph && self.mask) {
      self.mask = nil;
      self.backgroundColor = nil;
    }
    installTiles(tiles, image.tiles, self);
    setParagraphContents(self, image.bitmap, self.bounds.size);
  }
}
@end

@interface PeachParagraphAccessibilityElement : UIAccessibilityElement <AXCustomContentProvider>
@property(nonatomic, copy) NSArray<AXCustomContent*>* accessibilityCustomContent;
@property(nonatomic, copy) AXCustomContentReturnBlock accessibilityCustomContentBlock;
@end
@implementation PeachParagraphAccessibilityElement
@end

@implementation PeachParagraphView {
  PeachParagraphLayer* _ink;
  CAShapeLayer* _documentSelection;
  PeachParagraphAccessibilityElement* _element;
  ParagraphImage _raster;
  CGRect _rasterBounds;
  UIEdgeInsets _rasterInsets;
  NSString* _inlineText;
  std::string _inlineSource;
  BOOL _tintsInlineInk;
  BOOL _inlineInkSuppressed;
  uint64_t _inlineInkRevision;
  InlineInk _inlineInk;
  std::vector<peach_text::WordFadeSpan> _fadeSpans;
  UIEditMenuInteraction* _editMenu;
  PeachTextSelectionPress* _copyGesture;
  PeachTextLinkView* _linkView;
  NSAttributedString* _linkSource;
  NSDictionary<NSNumber*, NSURL*>* _links;
}
+ (Class)layerClass { return PeachParagraphLayer.class; }

- (instancetype)initWithFrame:(CGRect)frame {
  self = [super initWithFrame:frame];
  if (self) {
    self.opaque = NO;
    self.contentMode = UIViewContentModeRedraw;
    self.userInteractionEnabled = NO;
    _accessible = YES;
  }
  return self;
}

- (void)mountInkSeparately:(BOOL)separate {
  if (separate && !_ink) {
    installTiles(static_cast<PeachParagraphLayer*>(self.layer)->tiles, nil, nil);
    self.layer.contents = nil;
    _ink = [PeachParagraphLayer layer];
    _ink.paragraph = self;
    _ink.anchorPoint = CGPointZero;
    [self.layer addSublayer:_ink];
  } else if (!separate && _ink) {
    [_ink removeFromSuperlayer];
    _ink = nil;
    [self setNeedsDisplay];
  }
  if (_ink && !CGRectEqualToRect(_ink.bounds, self.bounds)) {
    _ink.position = self.bounds.origin;
    _ink.bounds = self.bounds;
    [_ink setNeedsDisplay];
  }
}

- (BOOL)drawsInLayer:(CALayer*)layer { return layer == (_ink ?: self.layer); }

- (void)discardRasterInLayer:(PeachParagraphLayer*)layer {
  if (![self drawsInLayer:layer] || (!_raster && !layer.contents && !layer.mask.contents)) return;
  PeachDisableActionsScope noActions;
  _raster = {};
  installTiles(layer->tiles, nil, nil);
  layer.contents = nil;
  layer.mask.contents = nil;
  [layer setNeedsDisplay];
}

- (void)resetForReuse {
  [self showLinks:nil text:nil record:nullptr];
  [self cancelFade];
  [_documentSelection removeFromSuperlayer];
  _documentSelection = nil;
  [self mountInkSeparately:NO];
  _inlineText = nil;
  _inlineSource.clear();
  _tintsInlineInk = NO;
  _inlineInkSuppressed = NO;
  _inlineInkRevision = 0;
  _inlineInk = {};
  _element = nil;
  _layout = nil;
  _raster = {};
  _contentInsets = UIEdgeInsetsZero;
  self.accessible = YES;
  self.paragraphAccessibilityIdentifier = nil;
  [super resetForReuse];
}

- (BOOL)showLinks:(NSDictionary<NSNumber*, NSURL*>*)links text:(NSAttributedString*)text
           record:(const peach_text_record*)record {
  if (!links.count) {
    [_linkView removeFromSuperview];
    _linkView = nil;
    _linkSource = nil;
    _links = nil;
    return NO;
  }
  if (!_linkView) {
    _linkView = [PeachTextLinkView new];
    [self addSubview:_linkView];
  }
  const double* insets = record->content_insets;
  const CGRect frame = UIEdgeInsetsInsetRect(self.bounds, UIEdgeInsetsMake(insets[0], insets[3], insets[2], insets[1]));
  if (!CGRectEqualToRect(_linkView.frame, frame)) _linkView.frame = frame;
  if (text == _linkSource && [links isEqualToDictionary:_links]) return YES;
  _linkSource = text;
  _links = links;
  // uikit owns link interaction while the paragraph layer draws the original text.
  NSMutableAttributedString* attributed = [text mutableCopy];
  const NSRange full = NSMakeRange(0, text.length);
  [attributed addAttributes:@{
    NSForegroundColorAttributeName: UIColor.clearColor,
    NSUnderlineColorAttributeName: UIColor.clearColor,
    NSStrikethroughColorAttributeName: UIColor.clearColor,
  } range:full];
  [attributed removeAttribute:NSShadowAttributeName range:full];
  [attributed removeAttribute:NSBackgroundColorAttributeName range:full];
  [text enumerateAttribute:PeachRunAttribute inRange:full options:0
                usingBlock:^(NSNumber* index, NSRange range, BOOL*) {
    if (!index) return;
    NSURL* url = links[index];
    if (url) [attributed addAttributes:@{
      NSLinkAttributeName: url,
      PeachLinkNodeAttribute: @(record->runs[index.unsignedIntegerValue].node),
    } range:range];
  }];
  const auto& props = record->paragraph;
  _linkView.textContainer.maximumNumberOfLines = props.number_of_lines;
  _linkView.textContainer.lineBreakMode = props.number_of_lines ? lineBreak(props.ellipsize_mode) : NSLineBreakByClipping;
  _linkView.attributedText = attributed;
  return YES;
}

- (UIView*)hitTest:(CGPoint)point withEvent:(UIEvent*)event {
  if (_linkView && (self.peachHit & PEACH_MOUNT_HIT_CHILDREN) && self.userInteractionEnabled &&
      !self.hidden && self.alpha >= 0.01 && (!self.ancestorClip || [self.ancestorClip containsPoint:point])) {
    if (UIView* hit = [_linkView hitTest:[_linkView convertPoint:point fromView:self] withEvent:event])
      return hit;
  }
  return [super hitTest:point withEvent:event];
}

- (void)setNeedsDisplay {
  if (_ink) [_ink setNeedsDisplay];
  else [super setNeedsDisplay];
}

- (void)setLayout:(PeachTextLayout*)layout {
  if (layout == _layout) return;
  if (!layout) [self cancelFade];
  _layout = layout;
  _raster = {};
  [self setNeedsDisplay];
}

- (BOOL)hasRasterForLayout:(PeachTextLayout*)layout {
  return layout == _layout && (self.isFading || (_raster &&
    _raster.scale() == self.contentScaleFactor &&
    CGRectEqualToRect(_rasterBounds, self.bounds) &&
    UIEdgeInsetsEqualToEdgeInsets(_rasterInsets, _contentInsets)));
}

- (BOOL)displayRaster {
  if (self.isFading || ![self hasRasterForLayout:_layout]) return NO;
  PeachParagraphLayer* layer = _ink ?: static_cast<PeachParagraphLayer*>(self.layer);
  UIColor* tint = [self inlineTint];
  if (layer->tiles != _raster.tiles || (tint ? layer.mask.contents : layer.contents) != (__bridge id)_raster.bitmap.CGImage)
    [layer attachImage:_raster tint:tint];
  else if (tint) {
    CGColorRef color = _inlineInkSuppressed ? nil : tint.CGColor;
    if (layer.backgroundColor != color) layer.backgroundColor = color;
  }
  return YES;
}

- (void)showRaster:(const ParagraphImage&)image layout:(PeachTextLayout*)layout bounds:(CGRect)bounds {
  self.layout = layout;
  _raster = image;
  _rasterBounds = bounds;
  _rasterInsets = _contentInsets;
  [self displayRaster];
}

- (UIColor*)inlineTint { return _tintsInlineInk ? _inlineInk.color : nil; }
- (BOOL)inlineInkSuppressed { return _inlineInkSuppressed; }

- (CALayer*)inlineInkMask:(uint64_t*)revision {
  if (!_tintsInlineInk || !_inlineInkRevision || _ink.needsDisplay ||
      !_ink.mask.contents || self.isSelectable) return nil;
  *revision = _inlineInkRevision;
  return _ink.mask;
}

- (void)setInlineInkColor:(UIColor*)color {
  _inlineInk.color = color;
  if (_tintsInlineInk && _ink.mask && !_inlineInkSuppressed)
    _ink.backgroundColor = color.CGColor;
}

- (void)suppressInlineInk:(BOOL)suppressed {
  if (_inlineInkSuppressed == suppressed) return;
  _inlineInkSuppressed = suppressed;
  if (_tintsInlineInk && _ink.mask)
    _ink.backgroundColor = suppressed ? nil : _inlineInk.color.CGColor;
}

- (void)showDocumentSelection:(peach_node)node core:(peach_core*)core {
  updateDocumentSelection(_documentSelection, self.layer, self.tintColor, node, core);
}

- (BOOL)showInlineText:(const peach_mount_node*)node core:(peach_core*)core decorated:(BOOL)decorated text:(PeachText*)text {
  auto paint = inlineTextPaint(core, node);
  const auto* glyphs = paint.glyphs;
  if (!glyphs && !_inlineText) {
    [self mountInkSeparately:decorated];
    return NO;
  }
  _inlineInkRevision = paint.inkState.decorated ? 0 : paint.inkState.revision;
  if (glyphs) {
    [self showDocumentSelection:0 core:core];
    self.layout = nil;
    const bool canTint = inlineInkTints(paint);
    const bool sameInk = canTint && _inlineText && sameInlineGlyphs(*glyphs, _inlineInk.glyphs);
    const bool reuseMask = _tintsInlineInk && sameInk;
    const bool promote = sameInk && ![_inlineInk.color isEqual:paint.color];
    const bool reuseBitmap = sameInk && !promote &&
        _inlineInk.decorations.empty() && _inlineInk.selectionRects.empty();
    if (!reuseMask) {
      _tintsInlineInk = canTint && (_tintsInlineInk || promote) && monochromeGlyphs(*glyphs);
    }
    if (!sameInk) _inlineInk.glyphs = *glyphs;
    _inlineInk.decorations = std::move(paint.decorations);
    _inlineInk.selectionRects = std::move(paint.selectionRects);
    _inlineInk.selectionBackground = paint.selectionBackground;
    _inlineInk.selectionColor = paint.selectionColor;
    const std::string_view source(node->text_len ? node->text : "", node->text_len);
    if (!_inlineText || _inlineSource != source) {
      _inlineSource = source;
      _inlineText = [[NSString alloc] initWithBytes:source.data() length:source.size() encoding:NSUTF8StringEncoding];
    }
    _inlineInk.color = paint.color;
    [self mountInkSeparately:decorated || _tintsInlineInk || paint.shadow()];
    if ((reuseMask || reuseBitmap) && [self displayRaster]) {
      applyInlineTextShadow(_ink, paint);
      return YES;
    }
    if (reuseMask && _ink.mask && CGRectEqualToRect(_ink.mask.bounds, self.bounds) &&
        _ink.mask.contentsScale == self.contentScaleFactor) {
      if (!_inlineInkSuppressed) _ink.backgroundColor = paint.color.CGColor;
      return YES;
    }
  } else {
    _inlineInk = {};
    _inlineText = nil;
    _inlineSource.clear();
    _inlineInkRevision = 0;
    _tintsInlineInk = NO;
    [self mountInkSeparately:decorated];
  }
  applyInlineTextShadow(_ink, paint);
  _raster = {};
  if (glyphs && !CGRectIsEmpty(self.bounds)) [text queueInlineRaster:self ink:_inlineInk tinted:_tintsInlineInk];
  else [self setNeedsDisplay];
  return glyphs != nullptr;
}

- (void)cancelFade {
  if (!_fadeSpans.empty()) {
    _fadeSpans.clear();
    [self setNeedsDisplay];
  }
}

- (void)applyFades:(std::span<const peach_text::WordFadeSpan>)fades {
  if (_fadeSpans.empty() && fades.empty()) return;
  _fadeSpans.assign(fades.begin(), fades.end());
  _raster = {};
  [self setNeedsDisplay];
}

- (void)didMoveToWindow {
  [super didMoveToWindow];
  if (self.window) return;
  [self cancelFade];
}

- (BOOL)isFading { return !_fadeSpans.empty(); }
- (BOOL)isSelectable { return _editMenu != nil; }

- (void)setSelectable:(BOOL)selectable {
  if (self.isSelectable == selectable) return;
  self.userInteractionEnabled = selectable;
  if (selectable) {
    _editMenu = [[UIEditMenuInteraction alloc] initWithDelegate:self];
    _copyGesture = [[PeachTextSelectionPress alloc] initWithTarget:self action:@selector(longPressed:)];
    [self addInteraction:_editMenu];
    [self addGestureRecognizer:_copyGesture];
  } else {
    [_editMenu dismissMenu];
    [self removeInteraction:_editMenu];
    [self removeGestureRecognizer:_copyGesture];
    _editMenu = nil;
    _copyGesture = nil;
  }
}

- (void)longPressed:(UILongPressGestureRecognizer*)gesture {
  if (gesture.state != UIGestureRecognizerStateBegan) return;
  [_editMenu presentEditMenuWithConfiguration:[UIEditMenuConfiguration configurationWithIdentifier:nil
    sourcePoint:[gesture locationInView:self]]];
}

- (BOOL)canBecomeFirstResponder { return self.isSelectable; }

- (BOOL)canPerformAction:(SEL)action withSender:(id)sender {
  return (self.isSelectable && action == @selector(copy:)) || [super canPerformAction:action withSender:sender];
}

- (void)copy:(id)sender {
  NSAttributedString* text = _inlineText
    ? [[NSAttributedString alloc] initWithString:_inlineText attributes:@{NSForegroundColorAttributeName: _inlineInk.color}]
    : [_layout text];
  if (!text.length) return;
  NSMutableDictionary* item = [@{UTTypeUTF8PlainText.identifier: text.string} mutableCopy];
  NSData* richText = [text dataFromRange:NSMakeRange(0, text.length)
    documentAttributes:@{NSDocumentTypeDocumentAttribute: NSRTFDTextDocumentType} error:nil];
  if (richText) item[UTTypeFlatRTFD.identifier] = richText;
  UIPasteboard.generalPasteboard.items = @[item];
}

// RCTParagraphComponentView: the paragraph is a container whose first element
// covers it, labeled with its text unless accessibilityLabel is set
- (NSArray*)accessibilityElements {
  if (self.accessibilityOrder || !_accessible || (!_layout && !_inlineText.length))
    return [super accessibilityElements];
  if (_linkView) {
    _linkView.accessibilityIdentifier = self.paragraphAccessibilityIdentifier;
    return @[_linkView];
  }
  if (!_element) {
    _element = [[PeachParagraphAccessibilityElement alloc] initWithAccessibilityContainer:self];
  }
  _element.accessibilityLabel = self.accessibilityLabel ?: (_inlineText ?: [_layout plainString]);
  _element.accessibilityTraits = self.accessibilityTraits | UIAccessibilityTraitStaticText;
  _element.accessibilityHint = self.accessibilityHint;
  _element.accessibilityValue = self.accessibilityValue;
  _element.accessibilityIdentifier = self.paragraphAccessibilityIdentifier;
  _element.accessibilityLanguage = self.accessibilityLanguage;
  _element.accessibilityCustomActions = self.accessibilityCustomActions;
  _element.accessibilityCustomContentBlock = self.accessibilityCustomContentBlock;
  CGRect frame = self.bounds;
  if (_inlineText) {
    for (UIView* ancestor = self; ancestor && ![ancestor isKindOfClass:UIWindow.class]; ancestor = ancestor.superview) {
      if (PeachViewAccessibilityHidden(ancestor)) return @[];
      const BOOL clips = [ancestor isKindOfClass:PeachScrollView.class]
        ? static_cast<PeachScrollView*>(ancestor).clipsProgrammaticScroll : ancestor.clipsToBounds;
      if (clips) {
        const CGRect clipped = CGRectIntersection(frame, [ancestor convertRect:ancestor.bounds toView:self]);
        if (!CGRectIsNull(clipped)) frame = clipped;
      }
    }
  }
  _element.accessibilityFrameInContainerSpace = frame;
  return @[_element];
}

- (void)setContentInsets:(UIEdgeInsets)insets {
  if (UIEdgeInsetsEqualToEdgeInsets(insets, _contentInsets)) return;
  _contentInsets = insets;
  [self setNeedsDisplay];
}

- (ParagraphImage)tiledImage {
  return tiledParagraph({.bounds = self.bounds, .origin = CGPointMake(_contentInsets.left, _contentInsets.top),
      .scale = self.contentScaleFactor, .layout = _layout, .inlineInk = _inlineText ? &_inlineInk : nullptr,
      .tinted = _tintsInlineInk}, _fadeSpans);
}

- (CGRect)inkBounds:(CGRect)bounds {
  return _inlineText ? decoratedBounds(bounds, _inlineInk.decorations) : bounds;
}

- (void)drawInline:(CGContextRef)context tinted:(BOOL)tinted {
  drawInlineInk(_inlineInk, context, tinted);
}

- (void)drawInContext:(CGContextRef)context {
  if (!context) return;
  if (_inlineText) drawInlineInk(_inlineInk, context, NO);
  else if (!_fadeSpans.empty()) drawParagraphWithFades(_layout, CGPointMake(_contentInsets.left, _contentInsets.top), context, _fadeSpans);
  else drawParagraph(_layout, CGPointMake(_contentInsets.left, _contentInsets.top), context);
}

// drawAttributedString:paragraphAttributes:frame:drawHighlightPath:
- (void)drawRect:(CGRect)rect {
  [self drawInContext:UIGraphicsGetCurrentContext()];
}
@end

namespace {
void drawInlineDecorations(CGContextRef context,
    std::span<const peach_core_impl::InlineDecorationStroke> strokes, bool strike) {
  if (strokes.empty()) return;
  CGContextSaveGState(context);
  for (const auto& stroke : strokes) {
    if (stroke.strike != strike) continue;
    const SkRect& bounds = stroke.bounds;
    const CGFloat thickness = bounds.height();
    const bool dotted = stroke.style == PEACH_ENUM_textDecorationStyle_dotted;
    const bool dashed = stroke.style == PEACH_ENUM_textDecorationStyle_dashed;
    const auto& color = stroke.color;
    if (dotted || dashed) {
      const CGFloat intervals[] = {thickness * (dotted ? 1 : 3), thickness * (dotted ? 1 : 2)};
      CGContextSetRGBStrokeColor(context, color.fR, color.fG, color.fB, color.fA);
      CGContextSetLineWidth(context, thickness);
      CGContextSetLineDash(context, 0, intervals, 2);
      CGContextMoveToPoint(context, bounds.left(), bounds.centerY());
      CGContextAddLineToPoint(context, bounds.right(), bounds.centerY());
      CGContextStrokePath(context);
    } else {
      CGContextSetRGBFillColor(context, color.fR, color.fG, color.fB, color.fA);
      const CGRect rect = CGRectMake(bounds.x(), bounds.y(), bounds.width(), thickness);
      CGContextFillRect(context, rect);
      if (stroke.style == PEACH_ENUM_textDecorationStyle_double)
        CGContextFillRect(context, CGRectOffset(rect, 0, std::floor(thickness) + 1));
    }
  }
  CGContextRestoreGState(context);
}

static CTFontRef sizedCTFont(CTFontRef face, CGFloat size) {
  if (std::abs(CTFontGetSize(face) - size) <= 0.01) return face;
  struct SizedFontEntry {
    sk_cfp<CTFontRef> face;
    sk_cfp<CTFontRef> font;
    CGFloat size;
  };
  thread_local std::deque<SizedFontEntry> cache;
  for (const auto& entry : cache)
    if (entry.face.get() == face && entry.size == size) return entry.font.get();
  sk_cfp<CTFontRef> font(CTFontCreateCopyWithAttributes(face, size, nullptr, nullptr));
  if (!font) return face;
  if (cache.size() == 64) cache.pop_front();
  cache.push_back({sk_cfp<CTFontRef>(SkCFSafeRetain(face)), std::move(font), size});
  return cache.back().font.get();
}

void drawInlineInk(const InlineRaster& ink, CGContextRef context) {
  if (ink.selectionBackground) {
    CGContextSetFillColorWithColor(context, ink.selectionBackground);
    for (const auto& bounds : ink.selectionRects)
      CGContextFillRect(context, CGRectMake(bounds.x(), bounds.y(), bounds.width(), bounds.height()));
  }
  drawInlineDecorations(context, ink.decorations, false);
  const auto draw = [&](CGColorRef color) {
    CGContextSaveGState(context);
    CGContextScaleCTM(context, 1, -1);
    CGContextSetFillColorWithColor(context, color);
    for (const auto& run : ink.glyphs) {
      CTFontRef face = SkTypeface_GetCTFontRef(run.font.getTypeface());
      if (!face) continue;
      CTFontRef font = sizedCTFont(face, run.font.getSize());
      const size_t n = run.positions.size();
      CGPoint stackPositions[128];
      std::vector<CGPoint> heapPositions;
      CGPoint* positions = stackPositions;
      if (n > std::size(stackPositions)) {
        heapPositions.resize(n);
        positions = heapPositions.data();
      }
      for (size_t i = 0; i < n; ++i)
        positions[i] = CGPointMake(run.positions[i].x(), -run.positions[i].y());
      CTFontDrawGlyphs(font, run.ids.data(), positions, n, context);
    }
    CGContextRestoreGState(context);
  };
  draw(ink.color);
  if (ink.selectionColor && !ink.selectionRects.empty()) {
    CGContextSaveGState(context);
    for (const auto& bounds : ink.selectionRects)
      CGContextAddRect(context, CGRectMake(bounds.x(), bounds.y(), bounds.width(), bounds.height()));
    CGContextClip(context);
    draw(ink.selectionColor);
    CGContextRestoreGState(context);
  }
  drawInlineDecorations(context, ink.decorations, true);
}

static CGRect trimmedInlineBounds(const InlineRaster& raster) {
  CGRect bounds = raster.bounds;
  const CGFloat scale = raster.scale;
  if (!(scale > 0)) return bounds;
  const CGFloat fullW = bounds.size.width * scale;
  const CGFloat fullH = bounds.size.height * scale;
  if (fullW != std::floor(fullW) || fullH != std::floor(fullH) || !(fullW > 2)) return bounds;
  double right = bounds.origin.x;
  bool hasInk = false;
  for (const auto& run : raster.glyphs) {
    CTFontRef face = SkTypeface_GetCTFontRef(run.font.getTypeface());
    const size_t n = run.ids.size();
    if (!face || !n) continue;
    if (n != run.positions.size()) return bounds;
    CTFontRef font = sizedCTFont(face, run.font.getSize());
    if (n <= 128) {
      CGRect rects[128];
      CTFontGetBoundingRectsForGlyphs(font, kCTFontOrientationDefault, run.ids.data(), rects, CFIndex(n));
      for (size_t i = 0; i < n; ++i) {
        if (CGRectIsEmpty(rects[i])) continue;
        right = std::max(right, double(run.positions[i].x()) + CGRectGetMaxX(rects[i]));
        hasInk = true;
      }
    } else {
      const CGRect box = CTFontGetBoundingBox(font);
      if (!std::isfinite(box.size.width)) return bounds;
      const double edgeX = std::max<double>(0, CGRectGetMaxX(box));
      for (const auto& pos : run.positions) right = std::max(right, double(pos.x()) + edgeX);
      hasInk = true;
    }
  }
  for (const auto& stroke : raster.decorations) {
    right = std::max<double>(right, stroke.bounds.right());
    hasInk = true;
  }
  for (const auto& sel : raster.selectionRects) {
    right = std::max<double>(right, sel.right());
    hasInk = true;
  }
  if (!hasInk) return bounds;
  const CGFloat pxW = std::max<CGFloat>(2, std::ceil((right - bounds.origin.x) * scale) + 2);
  if (pxW < fullW) bounds.size.width = pxW / scale;
  return bounds;
}

InlineRaster inlineRaster(const ParagraphRaster& raster, size_t index, bool trim) {
  const auto& ink = *raster.inlineInk;
  const bool tinted = raster.tinted;
  const auto decorations = tinted ? std::span<const peach_core_impl::InlineDecorationStroke>{}
                                  : std::span<const peach_core_impl::InlineDecorationStroke>(ink.decorations);
  const CGRect bounds = raster.opaque ? raster.bounds : decoratedBounds(raster.bounds, decorations);
  return {index, bounds, raster.scale, bool(raster.opaque), trim && !raster.opaque && !tinted, ink.glyphs,
    decorations,
    ink.selectionRects, (tinted ? UIColor.whiteColor : ink.color).CGColor,
    tinted ? nullptr : ink.selectionColor.CGColor, tinted ? nullptr : ink.selectionBackground.CGColor};
}

void drawInlineInk(const InlineInk& ink, CGContextRef context, BOOL tinted) {
  drawInlineInk(inlineRaster({.inlineInk = &ink, .tinted = tinted}, 0), context);
}

static void drawTextKitParagraph(PeachTextLayout* layout,
                                 CGPoint origin, CGContextRef context, NSRange glyphs,
                                 std::span<const peach_text::WordFadeSpan> fades) {
  NSLayoutManager* manager = layout->_manager;
  NSTextStorage* storage = layout->_storage;
  __block BOOL hasPills = NO;
  [storage enumerateAttribute:PeachBackgroundPillAttribute inRange:NSMakeRange(0, storage.length)
                      options:NSAttributedStringEnumerationLongestEffectiveRangeNotRequired
                   usingBlock:^(id value, NSRange, BOOL* stop) {
    if (value) { hasPills = YES; *stop = YES; }
  }];
  if (!hasPills) {
    peach::paragraph_ink::drawTextKitRanges(context, manager, glyphs, NSMakeRange(0, storage.length),
                                            origin, fades);
    return;
  }
  const CGFloat drawW = layout->_size.width;
  const BOOL unbounded = (!std::isfinite(drawW) || drawW >= CGFLOAT_MAX * 0.5);
  const NSTextAlignment align = layout->_props.text_align != PEACH_ENUM_textAlign_COUNT
    ? alignment(layout->_props.text_align) : NSTextAlignmentLeft;
  NSString* str = storage.string;
  [manager enumerateLineFragmentsForGlyphRange:glyphs usingBlock:^(CGRect rect, CGRect,
      NSTextContainer* tc, NSRange lineGlyphs, BOOL*) {
    const NSRange lineRange = [manager characterRangeForGlyphRange:lineGlyphs actualGlyphRange:nil];
    if (!lineRange.length) return;
    NSRange visRange = lineRange;
    while (visRange.length > 0) {
      const unichar ch = [str characterAtIndex:NSMaxRange(visRange) - 1];
      if (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r') visRange.length -= 1;
      else break;
    }
    const CGFloat visW = visRange.length
      ? CGRectGetMaxX([manager boundingRectForGlyphRange:[manager glyphRangeForCharacterRange:visRange actualCharacterRange:nil]
                                       inTextContainer:tc])
      : 0;
    const PillLinePad lp = computePillLinePad(storage, lineRange, visW, drawW, unbounded, align);
    const CGFloat lineOriginX = origin.x + lp.shiftX;
    [storage enumerateAttribute:PeachBackgroundPillAttribute inRange:lineRange options:0
                     usingBlock:^(PeachBackgroundPill* pill, NSRange pillRange, BOOL*) {
      if (!pill || !pillRange.length) return;
      NSRange trimmed = pillRange;
      while (trimmed.length > 0) {
        const unichar ch = [str characterAtIndex:NSMaxRange(trimmed) - 1];
        if (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r') trimmed.length -= 1;
        else break;
      }
      if (!trimmed.length) return;
      const NSRange gr = [manager glyphRangeForCharacterRange:trimmed actualCharacterRange:nil];
      if (!gr.length) return;
      CGRect br = [manager boundingRectForGlyphRange:gr inTextContainer:tc];
      NSNumber* endKern = [storage attribute:PeachPillEndKernAttribute atIndex:NSMaxRange(trimmed) - 1 effectiveRange:nil];
      if (endKern) br.size.width = MAX(0.0, br.size.width - endKern.doubleValue);
      CGFloat pLeft = MAX(origin.x, lineOriginX + br.origin.x - pill.paddingX);
      CGFloat pRight = lineOriginX + CGRectGetMaxX(br) + pill.paddingX;
      if (!unbounded) pRight = MIN(origin.x + drawW, pRight);
      const CGFloat baseline = origin.y + rect.origin.y + [manager locationForGlyphAtIndex:gr.location].y;
      UIFont* codeFont = [storage attribute:NSFontAttributeName atIndex:trimmed.location effectiveRange:nil];
      CGFloat pTop = 0, pBottom = 0;
      pillVerticalBounds(origin.y + rect.origin.y, origin.y + CGRectGetMaxY(rect), baseline, codeFont, &pTop, &pBottom);
      const CGRect bounds = CGRectMake(pLeft, pTop, pRight - pLeft, pBottom - pTop);
      const auto offset = [&](NSUInteger index) {
        const NSRange tail = NSMakeRange(index, NSMaxRange(trimmed) - index);
        const NSRange tailGlyphs = [manager glyphRangeForCharacterRange:tail actualCharacterRange:nil];
        return lineOriginX + CGRectGetMinX([manager boundingRectForGlyphRange:tailGlyphs inTextContainer:tc]);
      };
      peach::paragraph_ink::drawPill(context, bounds, trimmed, fades, offset,
        [&](CGRect rect) { fillRoundedPill(context, rect, pill.radius, pill.color); });
    }];
    peach::paragraph_ink::drawTextKitRanges(context, manager, lineGlyphs, lineRange,
                                            CGPointMake(lineOriginX, origin.y), fades);
  }];
}

void drawParagraphWithFades(PeachTextLayout* layout, CGPoint origin, CGContextRef context,
                            std::span<const peach_text::WordFadeSpan> fades, bool tile) {
  if (!layout || !context) return;
  [layout ensureTextKit];
  NSLayoutManager* manager = layout->_manager;
  if (!manager) return;
  NSTextContainer* container = layout->_container;
  NSTextStorage* storage = layout->_storage;
  const CGRect clip = CGRectOffset(CGContextGetClipBoundingBox(context), -origin.x, -origin.y);
  const NSRange glyphs = tile && !container.maximumNumberOfLines
    ? [manager glyphRangeForBoundingRect:clip inTextContainer:container]
    : [manager glyphRangeForTextContainer:container];
  if (container.maximumNumberOfLines > 0) {
    // processTruncatedAttributedText: the ellipsis takes the color before it
    __block NSUInteger line = 0;
    [manager enumerateLineFragmentsForGlyphRange:glyphs usingBlock:^(CGRect, CGRect, NSTextContainer*,
        NSRange lineGlyphs, BOOL*) {
      if (line++ != container.maximumNumberOfLines - 1) return;
      const NSRange truncated = [manager truncatedGlyphRangeInLineFragmentForGlyphAtIndex:lineGlyphs.location];
      if (truncated.location == NSNotFound) return;
      const NSRange characters = [manager characterRangeForGlyphRange:truncated actualGlyphRange:nil];
      if (!characters.location || !characters.length) return;
      for (NSAttributedStringKey key in @[NSForegroundColorAttributeName, NSBackgroundColorAttributeName]) {
        [storage removeAttribute:key range:characters];
        id value = [storage attribute:key atIndex:characters.location - 1 effectiveRange:nil];
        if (value) [storage addAttribute:key value:value range:characters];
      }
      [storage removeAttribute:PeachBackgroundPillAttribute range:characters];
      [storage removeAttribute:PeachPillEndKernAttribute range:characters];
    }];
  }
  UIGraphicsPushContext(context);
  drawTextKitParagraph(layout, origin, context, glyphs, fades);
  UIGraphicsPopContext();
}

void drawParagraph(PeachTextLayout* layout, CGPoint origin, CGContextRef context) {
  drawParagraphWithFades(layout, origin, context, {});
}

CGColorSpaceRef srgbColorSpace() {
  static CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
  return space;
}

static dispatch_queue_t textRasterTeardownQueue() {
  static dispatch_queue_t queue = dispatch_queue_create("one.ios.text-teardown",
      dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_UTILITY, 0));
  return queue;
}

static void releaseTextRasterPixels(void*, const void* data, size_t size) {
  void* ptr = const_cast<void*>(data);
  // large allocations (>= 32 KB) can trigger vm_deallocate/munmap; free them off the main thread.
  if (size >= 32768 && pthread_main_np()) {
    dispatch_async(textRasterTeardownQueue(), ^{ std::free(ptr); });
  } else {
    std::free(ptr);
  }
}

// black and white ink is exact in gray plus alpha, at half the bytes of premultiplied BGRA
static sk_cfp<CGImageRef> grayRaster(const uint8_t* pixels, size_t width, size_t height, size_t stride) {
  for (size_t y = 0; y < height; ++y) {
    const auto* row = reinterpret_cast<const uint32_t*>(pixels + y * stride);
    uint32_t mismatch = 0;
    for (size_t x = 0; x < width; ++x) {
      const uint32_t v = row[x];
      mismatch |= (v & 0x00FFFFFFu) ? v ^ ((v >> 24) * 0x01010101u) : 0;
    }
    if (mismatch) return {};
  }
  const size_t grayStride = (width * 2 + 63) & ~size_t(63);
  const size_t grayBytes = grayStride * height;
  auto* gray = static_cast<uint8_t*>(std::malloc(grayBytes));
  if (!gray) return {};
  for (size_t y = 0; y < height; ++y) {
    const auto* row = reinterpret_cast<const uint32_t*>(pixels + y * stride);
    auto* out = reinterpret_cast<uint16_t*>(gray + y * grayStride);
    for (size_t x = 0; x < width; ++x) out[x] = static_cast<uint16_t>(row[x] >> 16);
  }
  CGDataProviderRef provider = CGDataProviderCreateWithData(nullptr, gray, grayBytes, releaseTextRasterPixels);
  if (!provider) {
    releaseTextRasterPixels(nullptr, gray, grayBytes);
    return {};
  }
  static CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceGenericGrayGamma2_2);
  CGImageRef image = CGImageCreate(width, height, 8, 16, grayStride, space, kCGImageAlphaPremultipliedLast,
      provider, nullptr, true, kCGRenderingIntentDefault);
  CGDataProviderRelease(provider);
  return sk_cfp<CGImageRef>(image);
}

template <typename Draw>
sk_cfp<CGImageRef> rasterBitmap(CGRect bounds, CGFloat scale, bool opaque,
                                CGColorSpaceRef space, const Draw& draw) {
  const CGFloat effectiveScale = scale > 0 ? scale : 1.0;
  const double rawW = bounds.size.width * effectiveScale;
  const double rawH = bounds.size.height * effectiveScale;
  if (!(rawW > 0) || !(rawH > 0)) return {};
  const size_t pxW = static_cast<size_t>(std::ceil(rawW));
  const size_t pxH = static_cast<size_t>(std::ceil(rawH));
  if (!pxW || !pxH) return {};
  const size_t bytesPerRow = (pxW * 4 + 63) & ~size_t(63);
  const size_t totalBytes = bytesPerRow * pxH;
  void* pixels = std::calloc(1, totalBytes);
  if (!pixels) return {};
  const CGBitmapInfo bitmapInfo = kCGBitmapByteOrder32Little |
      (opaque ? kCGImageAlphaNoneSkipFirst : kCGImageAlphaPremultipliedFirst);
  CGContextRef ctx = CGBitmapContextCreate(pixels, pxW, pxH, 8, bytesPerRow, space, bitmapInfo);
  if (!ctx) {
    releaseTextRasterPixels(nullptr, pixels, totalBytes);
    return {};
  }
  CGContextTranslateCTM(ctx, 0, static_cast<CGFloat>(pxH));
  CGContextScaleCTM(ctx, effectiveScale, -effectiveScale);
  CGContextTranslateCTM(ctx, -bounds.origin.x, -bounds.origin.y);
  draw(ctx);
  CGContextRelease(ctx);
  if (!opaque) {
    if (auto gray = grayRaster(static_cast<const uint8_t*>(pixels), pxW, pxH, bytesPerRow)) {
      releaseTextRasterPixels(nullptr, pixels, totalBytes);
      return gray;
    }
  }
  CGDataProviderRef provider = CGDataProviderCreateWithData(nullptr, pixels, totalBytes, releaseTextRasterPixels);
  if (!provider) {
    releaseTextRasterPixels(nullptr, pixels, totalBytes);
    return {};
  }
  CGImageRef cgImage = CGImageCreate(pxW, pxH, 8, 32, bytesPerRow, space, bitmapInfo,
      provider, nullptr, true, kCGRenderingIntentDefault);
  CGDataProviderRelease(provider);
  return sk_cfp<CGImageRef>(cgImage);
}

UIImage* paragraphImage(CGImageRef image, CGFloat scale) {
  if (!image) return nil;
  return [UIImage imageWithCGImage:image scale:scale > 0 ? scale : 1.0
                      orientation:UIImageOrientationUp];
}

UIImage* rasterImage(CGRect bounds, CGFloat scale, BOOL opaque, void (^draw)(CGContextRef)) {
  const auto image = rasterBitmap(bounds, scale, opaque, srgbColorSpace(), draw);
  return paragraphImage(image.get(), scale);
}

sk_cfp<CGImageRef> rasterInline(const InlineRaster& raster, CGColorSpaceRef space) {
  const CGRect bounds = raster.trim ? trimmedInlineBounds(raster) : raster.bounds;
  return rasterBitmap(bounds, raster.scale, raster.opaque, space, [&](CGContextRef context) {
    drawInlineInk(raster, context);
  });
}

ParagraphImage rasterParagraph(const ParagraphRaster& raster, bool trim) {
  if (needsParagraphTiles(raster.bounds, raster.scale)) return tiledParagraph(raster);
  if (raster.inlineInk) {
    const auto image = rasterInline(inlineRaster(raster, 0, trim), srgbColorSpace());
    return {.bitmap = paragraphImage(image.get(), raster.scale)};
  }
  CGRect bounds = raster.bounds;
  PeachTextLayout* layout = raster.layout;
  const CGFloat width = bounds.size.width * raster.scale;
  const CGFloat height = bounds.size.height * raster.scale;
  if (trim && raster.layer && layout && !raster.opaque && raster.scale > 0 && width == std::floor(width) &&
      height == std::floor(height)) {
    [layout ensureTextKit];
    NSTextStorage* storage = layout->_storage;
    NSString* text = storage.string;
    UniChar characters[128];
    CGGlyph coverage[std::size(characters)];
    if (text.length && text.length <= std::size(characters) &&
        [text canBeConvertedToEncoding:NSASCIIStringEncoding]) {
      NSRange run;
      NSDictionary* attributes = [storage attributesAtIndex:0 effectiveRange:&run];
      UIFont* font = attributes[NSFontAttributeName];
      if (run.length == storage.length && !attributes[PeachBackgroundPillAttribute] &&
          !attributes[NSShadowAttributeName] && !attributes[NSBackgroundColorAttributeName] &&
          !attributes[NSAttachmentAttributeName] && !attributes[NSStrokeWidthAttributeName] && font) {
        CTFontRef face = (__bridge CTFontRef)font;
        [text getCharacters:characters range:NSMakeRange(0, text.length)];
        if (CTFontGetGlyphsForCharacters(face, characters, coverage, text.length)) {
          NSLayoutManager* manager = layout->_manager;
          NSTextContainer* container = layout->_container;
          const NSRange glyphs = [manager glyphRangeForTextContainer:container];
          const CGRect layoutBounds = [manager boundingRectForGlyphRange:glyphs inTextContainer:container];
          // textkit's glyph bounds can miss a swash beyond the advance.
          const CGFloat edge = CGRectGetMaxX(CTFontGetBoundingBox(face));
          if (!CGRectIsNull(layoutBounds) && std::isfinite(edge)) {
            const CGFloat right = CGRectGetMaxX(layoutBounds) + std::max<CGFloat>(0, edge) +
                raster.origin.x - bounds.origin.x;
            const CGFloat pixels = std::max<CGFloat>(2, std::ceil(right * raster.scale) + 2);
            bounds.size.width = std::min(width, pixels) / raster.scale;
          }
        }
      }
    }
  }
  const bool cropped = bounds.size.width < raster.bounds.size.width;
  return {.bitmap = rasterImage(bounds, raster.scale, raster.opaque, ^(CGContextRef context) {
    if (cropped) {
      CGRect ink = bounds;
      ink.size.width -= 1 / raster.scale;
      CGContextClipToRect(context, ink);
    }
    drawParagraph(raster.layout, raster.origin, context);
  })};
}
}
