#import "PeachMacText.h"
#import "PeachMac.h"
#include "../apple/ParagraphInk.h"
#import <CoreText/CoreText.h>
#include "../closure/inline-text.h"
#include "../core/core.h"
#include "../style/text_style.h"
#include "../text/text_record.h"
#include "../peach_core_dom_text.h"
#include "../../native/scene_table.h"
#include "include/ports/SkTypeface_mac.h"
#include "peach_core_closure_fields.h"
#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <tuple>
#include <cmath>
#include <unordered_map>
#include <memory>
#include <vector>

static NSString* const PeachMacBackgroundPillAttribute = @"PeachMacBackgroundPill";
static NSString* const PeachMacFontSmoothingAttribute = @"PeachMacFontSmoothing";
static NSString* const PeachMacPillEndKernAttribute = @"PeachMacPillEndKern";

static NSString* const PeachMacSelectionFocusChanged = @"PeachMacSelectionFocusChanged";

@interface PeachMacSelectionView () <NSMenuItemValidation>
- (BOOL)lookUpAt:(NSPoint)point;
@end

BOOL PeachMacLookUpKey(NSEvent* event, NSWindow* window) {
  if (event.type != NSEventTypeKeyDown || !window.isKeyWindow) return NO;
  const auto modifiers = event.modifierFlags & NSEventModifierFlagDeviceIndependentFlagsMask;
  if (modifiers != (NSEventModifierFlagControl | NSEventModifierFlagCommand) ||
      ![event.charactersIgnoringModifiers.lowercaseString isEqualToString:@"d"]) return NO;
  const NSPoint point = [window convertPointFromScreen:NSEvent.mouseLocation];
  NSView* content = window.contentView;
  NSView* hit = [content hitTest:[content.superview convertPoint:point fromView:nil]];
  for (NSView* view = hit; view; view = view.superview)
    if ([view isKindOfClass:PeachMacSelectionView.class])
      return [(PeachMacSelectionView*)view lookUpAt:[view convertPoint:point fromView:nil]];
  return NO;
}

@implementation PeachMacSelectionView {
  BOOL _lookedUpWithPressure;
}
@dynamic selectionCore, selectionSurface, selectionOrigin;

- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)becomeFirstResponder {
  if (![super becomeFirstResponder]) return NO;
  [NSNotificationCenter.defaultCenter postNotificationName:PeachMacSelectionFocusChanged object:self.window];
  return YES;
}
- (BOOL)resignFirstResponder {
  if (![super resignFirstResponder]) return NO;
  [NSNotificationCenter.defaultCenter postNotificationName:PeachMacSelectionFocusChanged object:self.window];
  return YES;
}
- (void)focusDrawingSelection {
  uint64_t endpoints[4]{};
  peach_selection_io(self.selectionCore, self.selectionSurface, 1, nullptr, 0,
      reinterpret_cast<uint8_t*>(endpoints), sizeof endpoints);
  if (endpoints[0]) [self.window makeFirstResponder:self];
}
- (size_t)selectedTextByteCount {
  return peach_selection_io(self.selectionCore, self.selectionSurface, 2, nullptr, 0, nullptr, 0);
}
- (NSString*)selectedText {
  peach_core* core = self.selectionCore;
  const peach_surface surface = self.selectionSurface;
  const auto size = self.selectedTextByteCount;
  if (!size) return nil;
  std::string bytes(size, '\0');
  if (peach_selection_io(core, surface, 2, nullptr, 0,
      reinterpret_cast<uint8_t*>(bytes.data()), size) != size) return nil;
  return [[NSString alloc] initWithBytes:bytes.data() length:size encoding:NSUTF8StringEncoding];
}
- (NSString*)textAt:(NSPoint)point selectedOnly:(BOOL)selectedOnly box:(peach_rect*)box {
  if (!NSPointInRect(point, self.bounds)) return nil;
  const auto origin = self.selectionOrigin;
  point.x += origin.x;
  point.y += origin.y;
  peach_core* core = self.selectionCore;
  const peach_surface surface = self.selectionSurface;
  const auto size = peach_mount_text_lookup(core, surface, point.x, point.y, selectedOnly, box, nullptr, 0);
  if (!size) return nil;
  std::string bytes(size, '\0');
  if (peach_mount_text_lookup(core, surface, point.x, point.y, selectedOnly, box, bytes.data(), size) != size)
    return nil;
  box->x -= origin.x;
  box->y -= origin.y;
  return [[NSString alloc] initWithBytes:bytes.data() length:size encoding:NSUTF8StringEncoding];
}
- (void)showDefinitionOf:(NSString*)text box:(peach_rect)box {
  NSFont* font = [NSFont systemFontOfSize:MAX(1, box.height * 0.8)];
  NSAttributedString* attributed = [[NSAttributedString alloc] initWithString:text
      attributes:@{NSFontAttributeName: font}];
  [self showDefinitionForAttributedString:attributed
      atPoint:NSMakePoint(box.x, box.y + box.height + font.descender)];
}
- (BOOL)lookUpAt:(NSPoint)point {
  peach_rect box{};
  NSString* text = [self textAt:point selectedOnly:NO box:&box];
  if (!text.length) return NO;
  [self showDefinitionOf:text box:box];
  return YES;
}
- (void)quickLookWithEvent:(NSEvent*)event {
  if (![self lookUpAt:[self convertPoint:event.locationInWindow fromView:nil]])
    [super quickLookWithEvent:event];
}
- (void)pressureChangeWithEvent:(NSEvent*)event {
  if (event.stage < 2) _lookedUpWithPressure = NO;
  if (event.stage == 2 && !_lookedUpWithPressure)
    _lookedUpWithPressure = [self lookUpAt:[self convertPoint:event.locationInWindow fromView:nil]];
  if (!_lookedUpWithPressure) [super pressureChangeWithEvent:event];
}
- (id)validRequestorForSendType:(NSPasteboardType)sendType returnType:(NSPasteboardType)returnType {
  if (!returnType && [sendType isEqualToString:NSPasteboardTypeString] && self.selectedTextByteCount)
    return self;
  return [super validRequestorForSendType:sendType returnType:returnType];
}
- (BOOL)writeSelectionToPasteboard:(NSPasteboard*)pasteboard types:(NSArray<NSPasteboardType>*)types {
  if (![types containsObject:NSPasteboardTypeString]) return NO;
  NSString* text = self.selectedText;
  if (!text.length) return NO;
  [pasteboard declareTypes:@[NSPasteboardTypeString] owner:nil];
  return [pasteboard setString:text forType:NSPasteboardTypeString];
}
- (void)copy:(id)sender {
  [self writeSelectionToPasteboard:NSPasteboard.generalPasteboard types:@[NSPasteboardTypeString]];
}
- (void)selectAll:(id)sender {
  if (peach_selection_io(self.selectionCore, self.selectionSurface, 3, nullptr, 0, nullptr, 0))
    [self.window makeFirstResponder:self];
}
- (BOOL)validateMenuItem:(NSMenuItem*)item {
  if (item.action == @selector(copy:)) return self.selectedTextByteCount > 0;
  if (item.action == @selector(selectAll:))
    return peach_selection_io(self.selectionCore, self.selectionSurface, 4, nullptr, 0, nullptr, 0) > 0;
  return YES;
}
- (void)lookUpFromMenu:(NSMenuItem*)item {
  peach_rect box{};
  NSString* text = [self textAt:[item.representedObject pointValue] selectedOnly:YES box:&box];
  if (text.length) [self showDefinitionOf:text box:box];
}
- (NSMenu*)menuForEvent:(NSEvent*)event {
  const auto point = [self convertPoint:event.locationInWindow fromView:nil];
  peach_rect box{};
  NSString* text = [self textAt:point selectedOnly:YES box:&box];
  if (!text.length) return [super menuForEvent:event];
  [self.window makeFirstResponder:self];
  NSMenu* menu = [NSMenu new];
  NSMenuItem* lookup = [menu addItemWithTitle:NSLocalizedString(@"Look Up", nil)
      action:@selector(lookUpFromMenu:) keyEquivalent:@""];
  lookup.target = self;
  lookup.representedObject = [NSValue valueWithPoint:point];
  [menu addItemWithTitle:NSLocalizedString(@"Copy", nil) action:@selector(copy:) keyEquivalent:@""].target = self;
  [menu addItem:NSMenuItem.separatorItem];
  NSSharingServicePicker* picker = [[NSSharingServicePicker alloc] initWithItems:@[text]];
  [menu addItem:picker.standardShareMenuItem];
  return menu;
}
@end

@interface PeachMacBackgroundPill : NSObject
@property(nonatomic, strong) NSColor* color;
@property(nonatomic) CGFloat radius;
@property(nonatomic) CGFloat paddingX;
@end

@implementation PeachMacBackgroundPill
- (BOOL)isEqual:(id)other {
  if (self == other) return YES;
  if (![other isKindOfClass:PeachMacBackgroundPill.class]) return NO;
  PeachMacBackgroundPill* o = (PeachMacBackgroundPill*)other;
  return self.radius == o.radius && self.paddingX == o.paddingX && [self.color isEqual:o.color];
}
- (NSUInteger)hash {
  return self.color.hash ^ static_cast<NSUInteger>(std::llround(self.radius * 16)) ^
    (static_cast<NSUInteger>(std::llround(self.paddingX * 16)) << 12);
}
@end

namespace {
NSString* makeString(const char* bytes, size_t length) {
  return [[NSString alloc] initWithBytes:bytes length:length encoding:NSUTF8StringEncoding] ?: @"";
}

NSRange utf16Range(const peach_text_record* record, size_t start, size_t end) {
  return NSMakeRange(makeString(record->utf8, start).length,
                     makeString(record->utf8 + start, end - start).length);
}

NSLineBreakMode lineBreakMode(const peach_paragraph_props& props) {
  if (!props.number_of_lines) return NSLineBreakByWordWrapping;
  switch (props.ellipsize_mode) {
    case PEACH_ELLIPSIZE_HEAD: return NSLineBreakByTruncatingHead;
    case PEACH_ELLIPSIZE_MIDDLE: return NSLineBreakByTruncatingMiddle;
    case PEACH_ELLIPSIZE_CLIP: return NSLineBreakByClipping;
    default: return NSLineBreakByTruncatingTail;
  }
}

NSTextAlignment resolveAlignment(uint32_t align) {
  switch (align) {
    case PEACH_ENUM_textAlign_center: return NSTextAlignmentCenter;
    case PEACH_ENUM_textAlign_right: case PEACH_ENUM_textAlign_end: return NSTextAlignmentRight;
    case PEACH_ENUM_textAlign_justify: return NSTextAlignmentJustified;
    default: return NSTextAlignmentNatural;
  }
}

NSDictionary* fontAxes(const peach_font_descriptor& descriptor) {
  if (!descriptor.axis_count) return nil;
  NSMutableDictionary* axes = [NSMutableDictionary dictionaryWithCapacity:descriptor.axis_count];
  for (size_t i = 0; i < descriptor.axis_count; ++i)
    axes[@(descriptor.axes[i].tag)] = @(descriptor.axes[i].value);
  return axes;
}

NSString* fontFamily(peach_core* core, const peach_font_descriptor& descriptor) {
  const char* family = nullptr;
  size_t length = 0;
  if (descriptor.family && peach_core_atom_string(core, descriptor.family, &family, &length) == PEACH_OK)
    return makeString(family, length);
  return nil;
}

NSFont* resolveFont(peach_core* core, peach_font fontId,
                    std::unordered_map<peach_font, NSFont*>* cache) {
  if (cache) {
    if (auto found = cache->find(fontId); found != cache->end()) return found->second;
  }
  const peach_font_descriptor* descriptor = nullptr;
  if (peach_font_read(core, fontId, &descriptor) != PEACH_OK) {
    NSFont* fallback = [NSFont systemFontOfSize:14];
    if (cache) (*cache)[fontId] = fallback;
    return fallback;
  }
  NSFont* font = macFont(fontFamily(core, *descriptor), descriptor->size, descriptor->weight, descriptor->italic,
      fontAxes(*descriptor));
  if (cache) (*cache)[fontId] = font;
  return font;
}

void applyMacPillKern(NSMutableAttributedString* text) {
  const NSUInteger len = text.length;
  if (!len) return;
  NSString* str = text.string;
  __block NSMutableArray<NSValue*>* ranges = nil;
  __block NSMutableArray<NSNumber*>* pads = nil;
  [text enumerateAttribute:PeachMacBackgroundPillAttribute inRange:NSMakeRange(0, len) options:0
                   usingBlock:^(PeachMacBackgroundPill* pill, NSRange range, BOOL*) {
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
        if ([text attribute:PeachMacBackgroundPillAttribute atIndex:range.location - 1 effectiveRange:nil]) {
          NSNumber* existing = [text attribute:PeachMacPillEndKernAttribute atIndex:range.location - 1 effectiveRange:nil];
          [text addAttribute:PeachMacPillEndKernAttribute value:@(existing.doubleValue + pad) range:NSMakeRange(range.location - 1, 1)];
        }
      }
    }
    const NSUInteger end = NSMaxRange(range);
    if (end < len) {
      const unichar next = [str characterAtIndex:end];
      if (next != '\n' && next != '\r') {
        addKern(end - 1, pad);
        NSNumber* existing = [text attribute:PeachMacPillEndKernAttribute atIndex:end - 1 effectiveRange:nil];
        [text addAttribute:PeachMacPillEndKernAttribute value:@(existing.doubleValue + pad) range:NSMakeRange(end - 1, 1)];
      }
    }
  }
}

struct MacPillLinePad {
  CGFloat shiftX = 0;
  CGFloat rightExtra = 0;
};

MacPillLinePad computeMacPillLinePad(NSAttributedString* text, NSRange lineRange, CGFloat visWidth,
                                     CGFloat maxWidth, BOOL unbounded, NSTextAlignment align) {
  MacPillLinePad pad;
  if (!lineRange.length || NSMaxRange(lineRange) > text.length) return pad;
  NSString* str = text.string;
  PeachMacBackgroundPill* firstPill = [text attribute:PeachMacBackgroundPillAttribute atIndex:lineRange.location effectiveRange:nil];
  const BOOL left = (align == NSTextAlignmentLeft || align == NSTextAlignmentNatural);
  const CGFloat wantLeft = (firstPill && firstPill.paddingX > 0 && left) ? firstPill.paddingX : 0;
  CGFloat wantRight = 0;
  NSUInteger end = NSMaxRange(lineRange);
  while (end > lineRange.location) {
    const unichar ch = [str characterAtIndex:end - 1];
    if (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r') --end;
    else break;
  }
  if (end > lineRange.location) {
    PeachMacBackgroundPill* lastPill = [text attribute:PeachMacBackgroundPillAttribute atIndex:end - 1 effectiveRange:nil];
    if (lastPill && lastPill.paddingX > 0 &&
        ![text attribute:PeachMacPillEndKernAttribute atIndex:end - 1 effectiveRange:nil]) {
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

void macPillVerticalBounds(CGFloat lineTop, CGFloat lineBottom, CGFloat baseline, NSFont* font,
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

void fillMacRoundedPill(CGContextRef context, CGRect rect, CGFloat radius, NSColor* fillColor) {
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

NSAttributedString* buildAttributedText(peach_core* core, const peach_text_record* record,
                                        std::unordered_map<peach_font, NSFont*>* fontCache) {
  NSMutableAttributedString* text =
    [[NSMutableAttributedString alloc] initWithString:makeString(record->utf8, record->len)];
  [text beginEditing];
  const NSTextAlignment align = resolveAlignment(record->paragraph.text_align);
  for (size_t index = 0; index < record->run_count; ++index) {
    const peach_text_run& run = record->runs[index];
    NSFont* font = resolveFont(core, run.font, fontCache);
    NSMutableParagraphStyle* paragraph = [NSMutableParagraphStyle new];
    paragraph.alignment = align;
    if (std::isfinite(run.line_height) && run.line_height > 0)
      paragraph.minimumLineHeight = paragraph.maximumLineHeight = run.line_height;
    NSMutableDictionary* attributes = [@{
      NSFontAttributeName: font,
      NSParagraphStyleAttributeName: paragraph,
      NSForegroundColorAttributeName: [NSColor colorWithSRGBRed:run.color[0] green:run.color[1]
                                                           blue:run.color[2] alpha:run.color[3]]
    } mutableCopy];
    if (std::isfinite(run.letter_spacing)) attributes[NSKernAttributeName] = @(run.letter_spacing);
    if (run.font_smoothing) attributes[PeachMacFontSmoothingAttribute] = @(run.font_smoothing);
    if (run.background[3]) {
      NSColor* bg = [NSColor colorWithSRGBRed:run.background[0]
                                        green:run.background[1]
                                         blue:run.background[2]
                                        alpha:run.background[3]];
      if (run.background_radius > 0 || run.background_padding_x > 0) {
        PeachMacBackgroundPill* pill = [PeachMacBackgroundPill new];
        pill.color = bg;
        pill.radius = run.background_radius;
        pill.paddingX = run.background_padding_x;
        attributes[PeachMacBackgroundPillAttribute] = pill;
      } else {
        attributes[NSBackgroundColorAttributeName] = bg;
      }
    }
    if (run.decoration & PEACH_TEXT_DECORATION_UNDERLINE)
      attributes[NSUnderlineStyleAttributeName] = @(NSUnderlineStyleSingle);
    if (run.decoration & PEACH_TEXT_DECORATION_LINE_THROUGH)
      attributes[NSStrikethroughStyleAttributeName] = @(NSUnderlineStyleSingle);
    if (run.kind == PEACH_TEXT_RUN_ATTACHMENT) {
      NSTextAttachment* attachment = [NSTextAttachment new];
      attachment.bounds = NSMakeRect(0, 0, run.attachment_size[0], run.attachment_size[1]);
      attributes[NSAttachmentAttributeName] = attachment;
    }
    [text addAttributes:attributes range:utf16Range(record, run.start, run.end)];
  }
  [text endEditing];
  applyMacPillKern(text);
  return text;
}

void drawInlineDecorations(CGContextRef context,
    const std::vector<peach_core_impl::InlineDecorationStroke>& strokes, bool strike) {
  for (const auto& stroke : strokes) {
    if (stroke.strike != strike) continue;
    const SkRect& bounds = stroke.bounds;
    const CGFloat thickness = bounds.height();
    const bool dotted = stroke.style == PEACH_ENUM_textDecorationStyle_dotted;
    const bool dashed = stroke.style == PEACH_ENUM_textDecorationStyle_dashed;
    const auto& color = stroke.color;
    CGContextSaveGState(context);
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
    CGContextRestoreGState(context);
  }
}

}  // namespace

NSAttributedString* PeachMacAttributedText(peach_core* core, const peach_text_record* record) {
  return buildAttributedText(core, record, nullptr);
}

static void applyFontSmoothing(CGContextRef context, uint8_t smoothing) {
  CGContextSetShouldAntialias(context, smoothing != PEACH_ENUM_WebkitFontSmoothing_none);
  CGContextSetShouldSmoothFonts(context, smoothing == PEACH_ENUM_WebkitFontSmoothing_subpixel_antialiased);
}

@interface PeachMacLayoutManager : NSLayoutManager
@end

@implementation PeachMacLayoutManager
- (void)showCGGlyphs:(const CGGlyph*)glyphs positions:(const CGPoint*)positions count:(NSInteger)count
                font:(NSFont*)font textMatrix:(CGAffineTransform)matrix
          attributes:(NSDictionary<NSAttributedStringKey, id>*)attributes inContext:(CGContextRef)context {
  const uint8_t smoothing = [attributes[PeachMacFontSmoothingAttribute] unsignedCharValue];
  if (smoothing) {
    CGContextSaveGState(context);
    applyFontSmoothing(context, smoothing);
  }
  [super showCGGlyphs:glyphs positions:positions count:count font:font textMatrix:matrix
           attributes:attributes inContext:context];
  if (smoothing) CGContextRestoreGState(context);
}
@end

@interface PeachMacTextLayout : NSObject {
@public
  NSTextStorage* _storage;
  NSLayoutManager* _manager;
  NSTextContainer* _container;
  NSAttributedString* _source;
  peach_paragraph_props _props;
  NSSize _size;
}
- (void)ensureTextKit;
@end

@implementation PeachMacTextLayout
- (void)ensureTextKit {
  if (_manager) return;
  _storage = [[NSTextStorage alloc] initWithAttributedString:_source ?: [NSAttributedString new]];
  _manager = [PeachMacLayoutManager new];
  _manager.usesFontLeading = YES;
  _container = [[NSTextContainer alloc] initWithContainerSize:_size];
  _container.lineFragmentPadding = 0;
  _container.maximumNumberOfLines = _props.number_of_lines;
  _container.lineBreakMode = lineBreakMode(_props);
  [_storage addLayoutManager:_manager];
  [_manager addTextContainer:_container];
  [_manager ensureLayoutForTextContainer:_container];
}
@end

static PeachMacTextLayout* layoutTextKit(NSAttributedString* text, const peach_paragraph_props& props, NSSize size) {
  PeachMacTextLayout* result = [PeachMacTextLayout new];
  result->_source = text;
  result->_props = props;
  result->_size = size;
  [result ensureTextKit];
  return result;
}

using PeachMacTextLayoutRef = std::shared_ptr<PeachMacTextLayout*>;

struct PeachMacTextRecord {
  uint64_t revision = 0, paint = 0;
  NSAttributedString* text = nil;
  std::vector<PeachMacTextLayoutRef> layouts;
};

static auto paragraphKey(const peach_paragraph_props& p) {
  return std::tie(p.number_of_lines, p.ellipsize_mode, p.adjusts_font_size_to_fit,
      p.minimum_font_scale, p.text_align, p.writing_direction, p.include_font_padding,
      p.text_align_vertical, p.metrics, p.selectable);
}

struct PeachMacMeasuredText {
  std::string content;
  peach_text_run run{};
  peach_paragraph_props paragraph{};
  double width = 0;
  double height = 0;
  peach_measure_mode widthMode{};
  peach_measure_mode heightMode{};
  peach_text_layout answer{};

  static auto runKey(const peach_text_run& r) {
    const auto number = [](double x) { return std::isnan(x) ? std::pair(true, 0.0) : std::pair(false, x); };
    const auto color = [](const float (&values)[4]) { return std::to_array(values); };
    return std::tuple(r.font, color(r.color), color(r.background), r.background_radius,
        r.background_padding_x, number(r.letter_spacing), number(r.line_height), r.decoration,
        r.decoration_style, color(r.decoration_color), color(r.shadow_color), r.shadow_offset[0],
        r.shadow_offset[1], r.shadow_radius, r.transform, r.allow_font_scaling, r.dynamic_type_ramp,
        r.font_size_specified, r.font_smoothing, number(r.max_font_size_multiplier));
  }

  void supply(peach_text_layout& layout) const {
    layout.width = answer.width;
    layout.height = answer.height;
    layout.first_baseline = answer.first_baseline;
    layout.last_baseline = answer.last_baseline;
    layout.first_line_ascender = answer.first_line_ascender;
    layout.lines = answer.lines;
  }
};

// texts with equal content, paragraph props and constraint share one layout, so a list of
// repeated labels builds one text storage rather than one per node
struct PeachMacSharedLayoutKey {
  NSAttributedString* text;
  peach_paragraph_props props;
  NSSize size;
  bool operator==(const PeachMacSharedLayoutKey& other) const {
    return size.width == other.size.width && size.height == other.size.height &&
        paragraphKey(props) == paragraphKey(other.props) && [text isEqualToAttributedString:other.text];
  }
};
struct PeachMacSharedLayoutHash {
  size_t operator()(const PeachMacSharedLayoutKey& key) const {
    return key.text.string.hash ^ (std::hash<double>{}(key.size.width) * 31) ^
        (std::hash<double>{}(key.size.height) * 131) ^ key.props.number_of_lines;
  }
};
constexpr size_t kPeachMacSharedLayouts = 512;

@interface PeachMacText ()
- (PeachMacTextLayoutRef)layout:(const peach_text_record*)record size:(NSSize)size;
@end

static NSDictionary<NSString*, id<CAAction>>* peachParagraphLayerActions() {
  static NSDictionary<NSString*, id<CAAction>>* const actions = @{
    @"bounds": NSNull.null, @"position": NSNull.null, @"contents": NSNull.null,
    @"transform": NSNull.null, @"opacity": NSNull.null, @"backgroundColor": NSNull.null,
    @"borderWidth": NSNull.null, @"borderColor": NSNull.null, @"cornerRadius": NSNull.null,
    @"masksToBounds": NSNull.null, @"shadowOpacity": NSNull.null, @"shadowRadius": NSNull.null,
    @"shadowOffset": NSNull.null, @"shadowColor": NSNull.null,
  };
  return actions;
}

static void drawMacTextKitParagraph(PeachMacTextLayout* layout,
                                 CGPoint origin, CGContextRef context, NSRange glyphs,
                                 std::span<const peach_text::WordFadeSpan> fades) {
  NSLayoutManager* manager = layout->_manager;
  NSTextStorage* storage = layout->_storage;
  __block BOOL hasPills = NO;
  [storage enumerateAttribute:PeachMacBackgroundPillAttribute inRange:NSMakeRange(0, storage.length)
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
  const NSTextAlignment align = resolveAlignment(layout->_props.text_align);
  NSString* str = storage.string;
  [manager enumerateLineFragmentsForGlyphRange:glyphs usingBlock:^(NSRect rect, NSRect,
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
      ? NSMaxX([manager boundingRectForGlyphRange:[manager glyphRangeForCharacterRange:visRange actualCharacterRange:nil]
                                  inTextContainer:tc])
      : 0;
    const MacPillLinePad lp = computeMacPillLinePad(storage, lineRange, visW, drawW, unbounded, align);
    const CGFloat lineOriginX = origin.x + lp.shiftX;
    [storage enumerateAttribute:PeachMacBackgroundPillAttribute inRange:lineRange options:0
                     usingBlock:^(PeachMacBackgroundPill* pill, NSRange pillRange, BOOL*) {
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
      NSRect br = [manager boundingRectForGlyphRange:gr inTextContainer:tc];
      NSNumber* endKern = [storage attribute:PeachMacPillEndKernAttribute atIndex:NSMaxRange(trimmed) - 1 effectiveRange:nil];
      if (endKern) br.size.width = MAX(0.0, br.size.width - endKern.doubleValue);
      CGFloat pLeft = MAX(origin.x, lineOriginX + br.origin.x - pill.paddingX);
      CGFloat pRight = lineOriginX + NSMaxX(br) + pill.paddingX;
      if (!unbounded) pRight = MIN(origin.x + drawW, pRight);
      const CGFloat baseline = origin.y + rect.origin.y + [manager locationForGlyphAtIndex:gr.location].y;
      NSFont* codeFont = [storage attribute:NSFontAttributeName atIndex:trimmed.location effectiveRange:nil];
      CGFloat pTop = 0, pBottom = 0;
      macPillVerticalBounds(origin.y + rect.origin.y, origin.y + NSMaxY(rect), baseline, codeFont, &pTop, &pBottom);
      const CGRect bounds = CGRectMake(pLeft, pTop, pRight - pLeft, pBottom - pTop);
      const auto offset = [&](NSUInteger index) {
        const NSRange tail = NSMakeRange(index, NSMaxRange(trimmed) - index);
        const NSRange tailGlyphs = [manager glyphRangeForCharacterRange:tail actualCharacterRange:nil];
        return lineOriginX + CGRectGetMinX([manager boundingRectForGlyphRange:tailGlyphs inTextContainer:tc]);
      };
      peach::paragraph_ink::drawPill(context, bounds, trimmed, fades, offset,
        [&](CGRect rect) { fillMacRoundedPill(context, rect, pill.radius, pill.color); });
    }];
    peach::paragraph_ink::drawTextKitRanges(context, manager, lineGlyphs, lineRange,
                                            CGPointMake(lineOriginX, origin.y), fades);
  }];
}

@implementation PeachMacParagraphLayer {
  std::vector<peach_inline::Glyphs> _inlineGlyphs;
  std::vector<peach_core_impl::InlineDecorationStroke> _decorations;
  std::vector<SkRect> _selectionRects;
  std::vector<peach_rect> _paragraphSelection;
  std::vector<peach_text::WordFadeSpan> _fadeSpans;
  NSColor* _inlineColor;
  NSColor* _selectionBackground;
  NSColor* _selectionColor;
  std::array<float, 4> _inlineRGBA;
  std::optional<std::array<float, 4>> _selectionBgRGBA, _selectionFgRGBA;
  uint64_t _inlineRevision;
  uint8_t _inlineSmoothing;
  BOOL _hasInline;
  __weak NSWindow* _selectionWindow;
  PeachMacTextLayoutRef _layout;
  CGSize _layoutBounds;
  NSEdgeInsets _insets;
  peach_node _node;
  uint64_t _revision, _paint;
  BOOL _tableRowEmphasized;
}
- (instancetype)init {
  if ((self = [super init])) {
    self.anchorPoint = CGPointZero;
    self.actions = peachParagraphLayerActions();
  }
  return self;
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
  [self setNeedsDisplay];
}

- (void)setBounds:(CGRect)bounds {
  // preserve previous _layout until update: replaces it so live window resize never flashes blank
  [super setBounds:bounds];
}
- (BOOL)tableRowEmphasized { return _tableRowEmphasized; }
- (void)setTableRowEmphasized:(BOOL)emphasized {
  if (_tableRowEmphasized == emphasized) return;
  _tableRowEmphasized = emphasized;
  [self setNeedsDisplay];
}
- (void)update:(PeachMacText*)text record:(const peach_text_record*)record scale:(CGFloat)scale {
  const NSEdgeInsets insets = NSEdgeInsetsMake(record->content_insets[0], record->content_insets[3],
                                               record->content_insets[2], record->content_insets[1]);
  const BOOL scaleChanged = self.contentsScale != scale;
  const BOOL sizeChanged = !CGSizeEqualToSize(_layoutBounds, self.bounds.size);
  if (_layout && !sizeChanged && _node == record->node && _revision == record->revision &&
      _paint == record->paint_revision && NSEdgeInsetsEqual(_insets, insets) && !scaleChanged) return;
  const peach_node prevNode = _node;
  _node = record->node;
  _revision = record->revision;
  _paint = record->paint_revision;
  _insets = insets;
  _layoutBounds = self.bounds.size;
  _inlineColor = nil;
  _selectionBackground = nil;
  _selectionColor = nil;
  _selectionBgRGBA.reset();
  _selectionFgRGBA.reset();
  _hasInline = NO;
  _inlineRevision = 0;
  if (scaleChanged) self.contentsScale = scale;
  _layout = [text layout:record size:NSMakeSize(
    MAX(0, self.bounds.size.width - insets.left - insets.right),
    MAX(0, self.bounds.size.height - insets.top - insets.bottom))];
  if (!_fadeSpans.empty() && prevNode != record->node) {
    _fadeSpans.clear();
  }
  [self setNeedsDisplay];
}
- (void)observeSelectionInView:(NSView*)view {
  NSWindow* window = nil;
  if (!_selectionRects.empty() || !_paragraphSelection.empty()) {
    for (CALayer* layer = self; layer && !window; layer = layer.superlayer)
      if ([layer.delegate isKindOfClass:NSView.class]) window = ((NSView*)layer.delegate).window;
    if (!window) window = view.window;
  }
  if (window == _selectionWindow) return;
  NSNotificationCenter* center = NSNotificationCenter.defaultCenter;
  [center removeObserver:self];
  _selectionWindow = window;
  if (!window) return;
  for (NSString* name in @[NSWindowDidBecomeKeyNotification, NSWindowDidResignKeyNotification,
                           PeachMacSelectionFocusChanged])
    [center addObserver:self selector:@selector(selectionAppearanceChanged:) name:name object:window];
}
- (void)selectionAppearanceChanged:(NSNotification*)notification { [self setNeedsDisplay]; }
- (BOOL)selectionEmphasized {
  NSWindow* window = _selectionWindow;
  return window.isKeyWindow && [window.firstResponder isKindOfClass:PeachMacSelectionView.class];
}
- (NSColor*)selectionBackground {
  return self.selectionEmphasized ? NSColor.selectedTextBackgroundColor : NSColor.unemphasizedSelectedTextBackgroundColor;
}
- (void)showSelection:(peach_node)node core:(peach_core*)core inView:(NSView*)view {
  _selectionRects.clear();
  const size_t count = peach_selection_highlights(core, node, nullptr, 0);
  if (!count && _paragraphSelection.empty() && !_selectionWindow) return;
  _paragraphSelection.resize(count);
  if (count) peach_selection_highlights(core, node, _paragraphSelection.data(), count);
  [self observeSelectionInView:view];
  [self setNeedsDisplay];
}
- (void)showInline:(const peach_mount_node&)node core:(peach_core*)core scale:(CGFloat)scale inView:(NSView*)view {
  peach_core_impl::InlineTextInk ink;
  peach_core_impl::CssSelectionPaint selection;
  std::vector<peach_core_impl::InlineDecorationStroke> nextDecorations;
  std::vector<SkRect> nextSelectionRects;
  const auto* glyphs = peach_core_impl::painterInlineGlyphs(core, node.node, ink, nextDecorations, selection, nextSelectionRects, true);
  const auto* face = ink.face;
  const uint8_t smoothing = face ? face->fontSmoothing : PEACH_ENUM_WebkitFontSmoothing_auto;
  const bool hasGlyphs = glyphs != nullptr;
  std::array<float, 4> nextRGBA{};
  if (hasGlyphs) {
    if (face->set & peach_core_impl::kSetFillColor) {
      for (size_t i = 0; i < 4; ++i) nextRGBA[i] = face->textFillColor[i];
    } else {
      for (size_t i = 0; i < 4; ++i) nextRGBA[i] = static_cast<float>(node.color[i]);
    }
  }
  const bool sameDecorations = nextDecorations.size() == _decorations.size() &&
      std::equal(nextDecorations.begin(), nextDecorations.end(), _decorations.begin(),
          [](const auto& a, const auto& b) {
            return a.bounds == b.bounds && a.color == b.color && a.style == b.style && a.strike == b.strike;
          });
  const bool sameGlyphs = _hasInline && !_layout && _node == node.node && hasGlyphs &&
      ink.revision != 0 && ink.revision == _inlineRevision &&
      glyphs->size() == _inlineGlyphs.size();
  const bool unchanged = _hasInline && !_layout && _node == node.node &&
      _paragraphSelection.empty() && self.contentsScale == scale &&
      CGSizeEqualToSize(_layoutBounds, self.bounds.size) &&
      nextSelectionRects == _selectionRects &&
      selection.background == _selectionBgRGBA && selection.color == _selectionFgRGBA &&
      sameDecorations &&
      ((!hasGlyphs && _inlineGlyphs.empty() && !_inlineColor) ||
       (sameGlyphs && nextRGBA == _inlineRGBA && smoothing == _inlineSmoothing));
  if (unchanged) {
    [self observeSelectionInView:view];
    return;
  }
  _node = node.node;
  _layoutBounds = self.bounds.size;
  _hasInline = YES;
  _inlineRevision = hasGlyphs ? ink.revision : 0;
  _inlineRGBA = nextRGBA;
  _inlineSmoothing = smoothing;
  _selectionBgRGBA = hasGlyphs ? selection.background : std::nullopt;
  _selectionFgRGBA = hasGlyphs ? selection.color : std::nullopt;
  _selectionBackground = _selectionBgRGBA
      ? [NSColor colorWithSRGBRed:(*_selectionBgRGBA)[0] green:(*_selectionBgRGBA)[1]
                             blue:(*_selectionBgRGBA)[2] alpha:(*_selectionBgRGBA)[3]]
      : nil;
  _selectionColor = _selectionFgRGBA
      ? [NSColor colorWithSRGBRed:(*_selectionFgRGBA)[0] green:(*_selectionFgRGBA)[1]
                             blue:(*_selectionFgRGBA)[2] alpha:(*_selectionFgRGBA)[3]]
      : nil;
  _selectionRects = std::move(nextSelectionRects);
  _paragraphSelection.clear();
  _decorations = std::move(nextDecorations);
  if (hasGlyphs) {
    if (!sameGlyphs) _inlineGlyphs = *glyphs;
    _inlineColor = [NSColor colorWithSRGBRed:nextRGBA[0] green:nextRGBA[1] blue:nextRGBA[2] alpha:nextRGBA[3]];
  } else {
    _inlineGlyphs.clear();
    _decorations.clear();
    _inlineColor = nil;
  }
  _layout.reset();
  [self observeSelectionInView:view];
  if (self.contentsScale != scale) self.contentsScale = scale;
  [self setNeedsDisplay];
}
- (void)drawInContext:(CGContextRef)context {
  const BOOL unflipped = CGContextGetCTM(context).d > 0;
  if (unflipped) {
    CGContextSaveGState(context);
    CGContextTranslateCTM(context, 0, self.bounds.size.height);
    CGContextScaleCTM(context, 1, -1);
  }
  if (_inlineColor) {
    if (!_selectionRects.empty()) {
      CGContextSetFillColorWithColor(context, (_selectionBackground ?: self.selectionBackground).CGColor);
      for (const auto& bounds : _selectionRects)
        CGContextFillRect(context, CGRectMake(bounds.x(), bounds.y(), bounds.width(), bounds.height()));
    }
    drawInlineDecorations(context, _decorations, false);
    const auto draw = [&](NSColor* color) {
      CGContextSaveGState(context);
      if (_inlineSmoothing) applyFontSmoothing(context, _inlineSmoothing);
      CGContextScaleCTM(context, 1, -1);
      CGContextSetFillColorWithColor(context, color.CGColor);
      CGPoint stackPositions[128];
      std::vector<CGPoint> heapPositions;
      for (const auto& run : _inlineGlyphs) {
        CTFontRef face = SkTypeface_GetCTFontRef(run.font.getTypeface());
        if (!face) continue;
        CTFontRef font = peach::paragraph_ink::sizedCTFont(face, run.font.getSize());
        const size_t n = run.positions.size();
        CGPoint* positions = stackPositions;
        if (n > std::size(stackPositions)) {
          heapPositions.resize(n);
          positions = heapPositions.data();
        }
        for (size_t i = 0; i < n; ++i) positions[i] = CGPointMake(run.positions[i].x(), -run.positions[i].y());
        CTFontDrawGlyphs(font, run.ids.data(), positions, n, context);
      }
      CGContextRestoreGState(context);
    };
    NSColor* normalColor = _tableRowEmphasized ? NSColor.alternateSelectedControlTextColor : _inlineColor;
    if (!_selectionRects.empty()) {
      CGContextSaveGState(context);
      const CGRect clip = CGContextGetClipBoundingBox(context);
      const CGRect outer = CGRectIsInfinite(clip) ? self.bounds : clip;
      for (const auto& bounds : _selectionRects) {
        CGContextAddRect(context, outer);
        CGContextAddRect(context, CGRectMake(bounds.x(), bounds.y(), bounds.width(), bounds.height()));
        CGContextEOClip(context);
      }
      draw(normalColor);
      CGContextRestoreGState(context);
      if (!_selectionFgRGBA || (*_selectionFgRGBA)[3] > 0.0f) {
        CGContextSaveGState(context);
        for (const auto& bounds : _selectionRects)
          CGContextAddRect(context, CGRectMake(bounds.x(), bounds.y(), bounds.width(), bounds.height()));
        CGContextClip(context);
        draw(_selectionColor ?: (self.selectionEmphasized ? NSColor.selectedTextColor : NSColor.unemphasizedSelectedTextColor));
        CGContextRestoreGState(context);
      }
    } else {
      draw(normalColor);
    }
    drawInlineDecorations(context, _decorations, true);
  } else if (_layout) {
    if (!_paragraphSelection.empty()) {
      CGContextSetFillColorWithColor(context, self.selectionBackground.CGColor);
      for (const auto& box : _paragraphSelection)
        CGContextFillRect(context, CGRectMake(box.x, box.y, box.width, box.height));
    }
    const NSPoint origin = NSMakePoint(_insets.left, _insets.top);
    [NSGraphicsContext saveGraphicsState];
    NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithCGContext:context flipped:YES];
    const auto current = _layout;
    PeachMacTextLayout* layout = *current;
    [layout->_manager ensureLayoutForTextContainer:layout->_container];
    const NSRange glyphs = [layout->_manager glyphRangeForTextContainer:layout->_container];
    const NSRange characters = NSMakeRange(0, layout->_storage.length);
    if (_tableRowEmphasized)
      [layout->_manager addTemporaryAttribute:NSForegroundColorAttributeName
        value:NSColor.alternateSelectedControlTextColor forCharacterRange:characters];
    drawMacTextKitParagraph(layout, origin, context, glyphs,
                            _fadeSpans);
    if (_tableRowEmphasized)
      [layout->_manager removeTemporaryAttribute:NSForegroundColorAttributeName forCharacterRange:characters];
    [NSGraphicsContext restoreGraphicsState];
  }
  if (unflipped) CGContextRestoreGState(context);
}
@end

@implementation PeachMacParagraph
- (BOOL)isFlipped { return YES; }
- (NSView*)hitTest:(NSPoint)point { return nil; }
- (CALayer*)makeBackingLayer { return [PeachMacParagraphLayer layer]; }
- (void)update:(PeachMacText*)text record:(const peach_text_record*)record {
  [(PeachMacParagraphLayer*)self.layer update:text record:record scale:self.window.backingScaleFactor ?: 1];
}
- (void)showInline:(const peach_mount_node&)node core:(peach_core*)core {
  [(PeachMacParagraphLayer*)self.layer showInline:node core:core scale:self.window.backingScaleFactor ?: 1 inView:self];
}
@end

@implementation PeachMacText {
  peach_core* _core;
  std::unordered_map<peach_font, NSFont*> _fonts;
  std::array<PeachMacMeasuredText, 16> _recentMeasures;
  size_t _nextMeasure;
  std::unordered_map<peach_node, PeachMacTextRecord> _paragraphs;
  std::unordered_map<PeachMacSharedLayoutKey, PeachMacTextLayoutRef, PeachMacSharedLayoutHash> _shared;
}

- (PeachMacTextRecord&)paragraph:(const peach_text_record*)record {
  auto& paragraph = _paragraphs[record->node];
  if (!paragraph.text || paragraph.revision != record->revision || paragraph.paint != record->paint_revision) {
    paragraph.revision = record->revision;
    paragraph.paint = record->paint_revision;
    paragraph.text = buildAttributedText(_core, record, &_fonts);
    paragraph.layouts.clear();
  }
  return paragraph;
}

- (PeachMacTextLayoutRef)layout:(const peach_text_record*)record size:(NSSize)size {
  auto foundPara = _paragraphs.find(record->node);
  if (foundPara != _paragraphs.end() &&
      foundPara->second.revision == record->revision &&
      foundPara->second.paint == record->paint_revision) {
    for (const auto& cached : foundPara->second.layouts) {
      PeachMacTextLayout* layout = *cached;
      const NSSize constraint = layout->_container.size;
      if (constraint.width != size.width || constraint.height < size.height) continue;
      [layout->_manager ensureLayoutForTextContainer:layout->_container];
      if (constraint.height == size.height ||
          NSMaxY([layout->_manager usedRectForTextContainer:layout->_container]) <= size.height)
        return cached;
    }
  }

  auto& paragraph = [self paragraph:record];
  PeachMacTextLayoutRef previous;
  if (paragraph.layouts.size() == 2) {
    previous = std::move(paragraph.layouts.front());
    paragraph.layouts.erase(paragraph.layouts.begin());
  }
  const PeachMacSharedLayoutKey key{paragraph.text, record->paragraph, size};
  auto shared = _shared.find(key);
  if (shared == _shared.end()) {
    if (_shared.size() >= kPeachMacSharedLayouts) _shared.clear();
    // recycle only a layout that no layer or other paragraph can still draw.
    if (previous && previous.use_count() == 2) {
      PeachMacTextLayout* layout = *previous;
      auto entry = _shared.find({layout->_source, layout->_props, layout->_container.size});
      if (entry != _shared.end() && entry->second == previous) _shared.erase(entry);
    }
    if (previous && previous.use_count() == 1) {
      PeachMacTextLayout* layout = *previous;
      layout->_container.size = size;
      [layout->_manager ensureLayoutForTextContainer:layout->_container];
    } else {
      previous = std::make_shared<PeachMacTextLayout*>(layoutTextKit(paragraph.text, record->paragraph, size));
    }
    shared = _shared.emplace(key, std::move(previous)).first;
  }
  paragraph.layouts.push_back(shared->second);
  return shared->second;
}

- (void)forget:(peach_node)node {
  _paragraphs.erase(node);
}

// textkit's first layout in a font loads the font and the text system. laying out one character in each
// font css reaches, off the main thread, leaves both ready by the time layout measures
- (void)prepareFonts:(const peach_font*)fonts count:(size_t)count {
  struct Face { NSString* name; CGFloat size; uint32_t weight; bool italic; NSDictionary* axes; };
  auto faces = std::make_shared<std::vector<Face>>();
  for (size_t i = 0; i < count; ++i) {
    const peach_font_descriptor* descriptor = nullptr;
    if (peach_font_read(_core, fonts[i], &descriptor) != PEACH_OK) continue;
    faces->push_back({fontFamily(_core, *descriptor), descriptor->size, descriptor->weight, descriptor->italic != 0,
        fontAxes(*descriptor)});
  }
  if (faces->empty()) return;
  // textkit is safe off the main thread and macFont takes its lookups one at a time; nsfontmanager, which
  // macFont uses for italics, is not, so an italic face warms its upright lookup and main converts it
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
    for (const auto& face : *faces) {
      NSFont* font = macFont(face.name, face.size, face.weight, false, face.axes);
      layoutTextKit([[NSAttributedString alloc] initWithString:@"x" attributes:@{NSFontAttributeName: font}],
          peach_paragraph_props{}, NSMakeSize(CGFLOAT_MAX, CGFLOAT_MAX));
    }
  });
}

- (instancetype)initWithCore:(peach_core*)core {
  self = [super init];
  if (!self) return nil;
  _core = core;
  peach_text_shaper shaper{};
  shaper.user = (__bridge void*)self;
  shaper.measure = [](void* user, const peach_text_record* record, double width, peach_measure_mode widthMode,
      double height, peach_measure_mode heightMode, peach_text_layout* out) {
    PeachMacText* text = (__bridge PeachMacText*)user;
    const peach_text_run* single = record->run_count == 1 && record->len > 0 && record->len <= 96 &&
        record->runs[0].kind == PEACH_TEXT_RUN_TEXT && record->runs[0].start == 0 &&
        record->runs[0].end == record->len ? record->runs : nullptr;
    if (single) {
      const std::string_view content(record->utf8, record->len);
      for (const auto& cached : text->_recentMeasures) {
        if (cached.content != content || cached.width != width || cached.height != height ||
            cached.widthMode != widthMode || cached.heightMode != heightMode ||
            paragraphKey(cached.paragraph) != paragraphKey(record->paragraph) ||
            PeachMacMeasuredText::runKey(cached.run) != PeachMacMeasuredText::runKey(*single)) continue;
        cached.supply(*out);
        return PEACH_OK;
      }
    }
    const NSSize constraint = NSMakeSize(widthMode == PEACH_MEASURE_UNDEFINED ? CGFLOAT_MAX : width,
                                         heightMode == PEACH_MEASURE_UNDEFINED ? CGFLOAT_MAX : height);
    const auto layout = [text layout:record size:constraint];
    PeachMacTextLayout* result = *layout;
    NSRect used = [result->_manager usedRectForTextContainer:result->_container];
    out->width = widthMode == PEACH_MEASURE_EXACTLY ? width : std::ceil(used.size.width);
    out->height = heightMode == PEACH_MEASURE_EXACTLY ? height : std::ceil(used.size.height);
    if (widthMode == PEACH_MEASURE_AT_MOST) out->width = std::min(width, out->width);
    if (heightMode == PEACH_MEASURE_AT_MOST) out->height = std::min(height, out->height);
    __block uint32_t lines = 0;
    __block double first = 0, last = 0, ascender = 0;
    [result->_manager enumerateLineFragmentsForGlyphRange:[result->_manager glyphRangeForTextContainer:result->_container]
      usingBlock:^(NSRect rect, NSRect, NSTextContainer*, NSRange glyphs, BOOL*) {
        NSFont* font = [result->_storage attribute:NSFontAttributeName
                                           atIndex:[result->_manager characterIndexForGlyphAtIndex:glyphs.location]
                                    effectiveRange:nullptr];
        const NSPoint location = [result->_manager locationForGlyphAtIndex:glyphs.location];
        if (!lines) { first = rect.origin.y + location.y; ascender = font.ascender; }
        last = rect.origin.y + location.y;
        ++lines;
      }];
    out->first_baseline = first;
    out->last_baseline = last;
    out->first_line_ascender = ascender;
    out->lines = lines;
    size_t attachment = 0;
    for (size_t i = 0; i < record->run_count; ++i) {
      if (record->runs[i].kind == PEACH_TEXT_RUN_ATTACHMENT && attachment < out->attachment_count) {
        const NSRange characters = utf16Range(record, record->runs[i].start, record->runs[i].end);
        const NSRect rect = [result->_manager boundingRectForGlyphRange:
          [result->_manager glyphRangeForCharacterRange:characters actualCharacterRange:nullptr]
          inTextContainer:result->_container];
        out->attachments[attachment++] = {rect.origin.x, rect.origin.y, rect.size.width, rect.size.height};
      }
    }
    if (single) {
      auto& cached = text->_recentMeasures[text->_nextMeasure];
      cached.content.assign(record->utf8, record->len);
      cached.run = *single;
      cached.paragraph = record->paragraph;
      cached.width = width;
      cached.height = height;
      cached.widthMode = widthMode;
      cached.heightMode = heightMode;
      cached.answer = *out;
      cached.answer.attachments = nullptr;
      cached.answer.attachment_count = 0;
      text->_nextMeasure = (text->_nextMeasure + 1) % text->_recentMeasures.size();
    }
    return PEACH_OK;
  };
  shaper.hit = [](void* user, const peach_text_record* record, double width, double height,
      double x, double y, size_t* run, size_t* offset) {
    const auto layout = [(__bridge PeachMacText*)user layout:record size:NSMakeSize(width, height)];
    PeachMacTextLayout* result = *layout;
    *run = *offset = SIZE_MAX;
    if (x < 0 || y < 0 || x >= width || y >= height || !record->len) return PEACH_OK;
    const NSUInteger index = [result->_manager characterIndexForPoint:NSMakePoint(x, y)
                                                      inTextContainer:result->_container
                             fractionOfDistanceBetweenInsertionPoints:nullptr];
    if (index >= result->_storage.length) return PEACH_OK;
    *offset = [[result->_storage.string substringToIndex:index] lengthOfBytesUsingEncoding:NSUTF8StringEncoding];
    for (size_t i = 0; i < record->run_count; ++i)
      if (*offset >= record->runs[i].start && *offset < record->runs[i].end) { *run = i; break; }
    return PEACH_OK;
  };
  shaper.rects = [](void* user, const peach_text_record* record, double width, double height,
      size_t start, size_t end, peach_rect* out, size_t cap, size_t* count) {
    const auto layout = [(__bridge PeachMacText*)user layout:record size:NSMakeSize(width, height)];
    PeachMacTextLayout* result = *layout;
    *count = 0;
    const NSRange chars = utf16Range(record, start, end);
    if (!chars.length) return PEACH_OK;
    const NSRange glyphs = [result->_manager glyphRangeForCharacterRange:chars actualCharacterRange:nullptr];
    [result->_manager enumerateEnclosingRectsForGlyphRange:glyphs
                                  withinSelectedGlyphRange:NSMakeRange(NSNotFound, 0)
                                           inTextContainer:result->_container
      usingBlock:^(NSRect rect, BOOL*) {
        if (*count < cap) out[*count] = {rect.origin.x, rect.origin.y, rect.size.width, rect.size.height};
        ++*count;
      }];
    return PEACH_OK;
  };
  if (peach_core_impl::textSetShaper(core, &shaper, [](void* user, peach_node node) {
    [(__bridge PeachMacText*)user forget:node];
  }, nullptr, true, [](void* user, const peach_font* fonts, size_t count) {
    [(__bridge PeachMacText*)user prepareFonts:fonts count:count];
  }) != PEACH_OK) return nil;
  peach_core_impl::textSetFadeMotionQuery(core, [](void*) -> bool {
    return NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion;
  });
  return self;
}
@end
