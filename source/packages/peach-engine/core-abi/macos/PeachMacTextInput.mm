#import "PeachMacTextInput.h"
#import "PeachMacImage.h"
#import "PeachMacText.h"
#import "OneMacosTextInputHosting.h"
#include "../core/core.h"
#include "../core/css.h"
#include "../native/DesktopFieldStyle.h"
#include <algorithm>
#include <cmath>

// lightweight placeholder for unfocused multiline inputs during frame 1 so AppKit
// does not synchronously load WritingToolsUI / SwiftUI / SpeechEngine via NSTextView.richText=NO
// before the first frame paints; materializes immediately on click, focus, or post-CA commit
@interface PeachMacDeferredTextView : NSView
@property(nonatomic, copy) NSAttributedString* displayString;
@property(nonatomic, copy) NSString* textValue;
@property(nonatomic, copy) NSString* placeholderValue;
@property(nonatomic) NSEdgeInsets contentInsets;
@property(nonatomic, copy) void (^materialize)(NSEvent* clickEvent);
@end

@implementation PeachMacDeferredTextView
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent*)event { return YES; }
- (void)drawRect:(NSRect)dirtyRect {
  if (!_displayString.length) return;
  const NSRect content = NSMakeRect(
    _contentInsets.left, _contentInsets.top,
    std::max<CGFloat>(0, self.bounds.size.width - _contentInsets.left - _contentInsets.right),
    std::max<CGFloat>(0, self.bounds.size.height - _contentInsets.top - _contentInsets.bottom));
  if (content.size.width > 0 && content.size.height > 0)
    [_displayString drawInRect:content];
}
- (void)mouseDown:(NSEvent*)event {
  void (^materialize)(NSEvent*) = _materialize;
  if (materialize) materialize(event);
}
- (BOOL)isAccessibilityElement { return YES; }
- (NSAccessibilityRole)accessibilityRole { return NSAccessibilityTextAreaRole; }
- (id)accessibilityValue { return _textValue ?: @""; }
- (NSString*)accessibilityPlaceholderValue { return _placeholderValue; }
@end

static BOOL containsResponder(OneMacosTextInputHostView* input) {
  NSResponder* responder = input.window.firstResponder;
  if (![responder isKindOfClass:NSView.class]) return NO;
  NSView* view = (NSView*)responder;
  if ([view isKindOfClass:NSTextView.class] && [(NSTextView*)view isFieldEditor]) {
    id delegate = [(NSTextView*)view delegate];
    if ([delegate isKindOfClass:NSView.class]) view = delegate;
  }
  return [view isDescendantOf:input];
}

// the field lays out at its css line height, so the editor draws its lines at
// that pitch too, with the leading split above and below the glyphs as css does
static NSDictionary* fieldLineAttributes(peach_core* core, peach_node node, NSDictionary* attributes) {
  const int slot = peach_core_impl::slotOf(core, node);
  if (slot < 0) return attributes;
  const double lineHeight = peach_core_impl::cssStyleFieldMetrics(core, slot).lineHeight;
  NSFont* font = attributes[NSFontAttributeName];
  if (!font || !std::isfinite(lineHeight) || lineHeight <= 0) return attributes;
  NSMutableParagraphStyle* paragraph = [(attributes[NSParagraphStyleAttributeName] ?: NSParagraphStyle.defaultParagraphStyle) mutableCopy];
  paragraph.minimumLineHeight = paragraph.maximumLineHeight = lineHeight;
  NSMutableDictionary* result = [attributes mutableCopy];
  result[NSParagraphStyleAttributeName] = paragraph;
  const double natural = font.ascender - font.descender + font.leading;
  result[NSBaselineOffsetAttributeName] = @((lineHeight - natural) / 2);
  return result;
}

@implementation PeachMacTextInput {
  peach_core* _core;
  NSMutableDictionary<NSNumber*, OneMacosTextInputHostView*>* _inputs;
  NSMutableDictionary<NSNumber*, PeachMacDeferredTextView*>* _deferred;
  NSMutableDictionary<NSNumber*, NSView*>* _hosts;
  NSMutableDictionary<NSNumber*, NSDictionary*>* _props;
  NSMutableDictionary<NSNumber*, NSDictionary*>* _attributes;
  NSMutableDictionary<NSNumber*, NSValue*>* _insets;
  NSMutableDictionary<NSNumber*, void (^)(NSString*, NSDictionary*)>* _emits;
  NSMutableDictionary<NSNumber*, NSMutableArray<NSArray*>*>* _commands;
  BOOL _materializeScheduled;
}
+ (BOOL)containsView:(NSView*)view {
  for (; view; view = view.superview) {
    if ([view isKindOfClass:OneMacosTextInputHostView.class] ||
        [view isKindOfClass:PeachMacDeferredTextView.class]) return YES;
  }
  return NO;
}
- (instancetype)initWithCore:(peach_core*)core {
  if ((self = [super init])) {
    _core = core;
    _inputs = [NSMutableDictionary dictionary];
    _deferred = [NSMutableDictionary dictionary];
    _hosts = [NSMutableDictionary dictionary];
    _props = [NSMutableDictionary dictionary];
    _attributes = [NSMutableDictionary dictionary];
    _insets = [NSMutableDictionary dictionary];
    _emits = [NSMutableDictionary dictionary];
    _commands = [NSMutableDictionary dictionary];
  }
  return self;
}
- (void)scheduleMaterializeAll {
  if (_materializeScheduled || !_deferred.count) return;
  _materializeScheduled = YES;
  __weak PeachMacTextInput* weak = self;
  // order 2000003 runs after Core Animation commit (2000000), default menus (2000001), and app commands (2000002)
  CFRunLoopObserverRef observer = CFRunLoopObserverCreateWithHandler(
    kCFAllocatorDefault, kCFRunLoopBeforeWaiting, false, 2000003,
    ^(CFRunLoopObserverRef selfObserver, CFRunLoopActivity) {
      CFRunLoopRemoveObserver(CFRunLoopGetMain(), selfObserver, kCFRunLoopCommonModes);
      dispatch_async(dispatch_get_main_queue(), ^{
        PeachMacTextInput* owner = weak;
        if (!owner) return;
        owner->_materializeScheduled = NO;
        for (NSNumber* key in owner->_deferred.allKeys.copy)
          [owner materializeNode:key.unsignedLongLongValue clickEvent:nil];
      });
    });
  if (observer) {
    CFRunLoopAddObserver(CFRunLoopGetMain(), observer, kCFRunLoopCommonModes);
    CFRelease(observer);
  }
}
- (OneMacosTextInputHostView*)materializeNode:(peach_node)node clickEvent:(NSEvent*)clickEvent {
  NSNumber* key = @(node);
  OneMacosTextInputHostView* input = _inputs[key];
  PeachMacDeferredTextView* deferred = _deferred[key];
  if (!input) {
    input = [OneMacosTextInputHostView new];
    input.onEvent = _emits[key];
    _inputs[key] = input;
  }
  NSView* host = _hosts[key] ?: deferred.superview;
  if (deferred) {
    NSString* axId = deferred.accessibilityIdentifier;
    NSString* axLabel = deferred.accessibilityLabel;
    NSString* axHelp = deferred.accessibilityHelp;
    [_deferred removeObjectForKey:key];
    deferred.materialize = nil;
    [deferred removeFromSuperview];
    if (_insets[key]) {
      NSEdgeInsets insets{};
      [_insets[key] getValue:&insets];
      input.contentInsets = insets;
    }
    [input configure:_props[key] attributes:_attributes[key]];
    if (host) {
      if (input.superview != host) [host addSubview:input];
      input.frame = host.bounds;
    }
    NSView* control = input.subviews.firstObject;
    NSView* peer = [control isKindOfClass:NSScrollView.class] ? [(NSScrollView*)control documentView] : control;
    if (peer) {
      if (axId) [peer setAccessibilityIdentifier:axId];
      if (axLabel) [peer setAccessibilityLabel:axLabel];
      if (axHelp) [peer setAccessibilityHelp:axHelp];
    }
    if (input.window) {
      NSArray* commands = _commands[key];
      [_commands removeObjectForKey:key];
      for (NSArray* command in commands) [self command:node name:command[0] args:command[1]];
      if (clickEvent) {
        [input.window makeFirstResponder:peer];
        [peer mouseDown:clickEvent];
      }
    }
  }
  return input;
}
- (void)configure:(peach_node)node props:(NSDictionary*)props emit:(void (^)(NSString*, NSDictionary*))emit {
  NSNumber* key = @(node);
  _emits[key] = [emit copy];
  NSMutableDictionary* config = [props mutableCopy];
  [config removeObjectsForKeys:[config allKeysForObject:NSNull.null]];
  for (NSString* colorKey in @[@"placeholderTextColor", @"selectionColor", @"cursorColor"]) {
    id color = config[colorKey];
    if (color) config[colorKey] = PeachMacColor(color);
  }
  _props[key] = config;
  OneMacosTextInputHostView* input = _inputs[key];
  if (input) {
    input.onEvent = emit;
    return;
  }
  const BOOL deferMultiline = [config[@"multiline"] boolValue] && ![config[@"autoFocus"] boolValue] && !_commands[key].count;
  if (!deferMultiline) {
    input = [OneMacosTextInputHostView new];
    input.onEvent = emit;
    _inputs[key] = input;
  }
}
- (BOOL)holds:(peach_node)node { return _inputs[@(node)] != nil || _deferred[@(node)] != nil || _props[@(node)] != nil; }
- (BOOL)focused:(peach_node)node { return containsResponder(_inputs[@(node)]); }
- (void)command:(peach_node)node name:(NSString*)name args:(NSArray*)args {
  NSNumber* key = @(node);
  OneMacosTextInputHostView* input = _inputs[key];
  if (!input && _deferred[key]) input = [self materializeNode:node clickEvent:nil];
  if (input.window) {
    if ([name isEqualToString:@"focus"] && containsResponder(input)) return;
    [input command:name args:args];
  } else {
    NSMutableArray* commands = _commands[key];
    if (!commands) _commands[key] = commands = [NSMutableArray array];
    [commands addObject:@[name, args]];
  }
}
- (NSDictionary*)attributesFor:(peach_node)node {
  const peach_text_record* record = nullptr;
  NSDictionary* attributes;
  if (_props[@(node)][@"domRevision"]) {
    const auto style = peach::desktop::resolveFieldStyle(_core, node, {});
    const auto ink = style.color.value_or(peach::desktop::FieldColor{});
    NSFont* font = macFont(@(style.family.c_str()), std::max(0.01, style.size.value_or(14)),
        style.weight ? style.weight : 400, style.italic);
    NSMutableParagraphStyle* paragraph = [NSMutableParagraphStyle new];
    if (style.align == "center") paragraph.alignment = NSTextAlignmentCenter;
    else if (style.align == "justify") paragraph.alignment = NSTextAlignmentJustified;
    else if (style.align == "right") paragraph.alignment = NSTextAlignmentRight;
    else if (style.align == "left") paragraph.alignment = NSTextAlignmentLeft;
    else {
      const bool rtl = peach::desktop::computedCssValue(_core, node, "direction") == "rtl";
      paragraph.alignment = (style.align == "end") != rtl ? NSTextAlignmentRight : NSTextAlignmentLeft;
    }
    NSMutableDictionary* field = [@{NSFontAttributeName: font, NSParagraphStyleAttributeName: paragraph,
        NSForegroundColorAttributeName: [NSColor colorWithSRGBRed:ink.r green:ink.g blue:ink.b alpha:ink.a]} mutableCopy];
    if (style.letterSpacing) field[NSKernAttributeName] = @(style.letterSpacing);
    attributes = field;
  } else if (peach_text_record_read(_core, node, &record) == PEACH_OK && record->run_count) {
    peach_text_record probe = *record;
    peach_text_run run = record->runs[0];
    probe.utf8 = " "; probe.len = 1; probe.runs = &run; probe.run_count = 1; run.start = 0; run.end = 1;
    attributes = [PeachMacAttributedText(_core, &probe) attributesAtIndex:0 effectiveRange:nil];
  } else attributes = @{NSFontAttributeName: [NSFont systemFontOfSize:14], NSForegroundColorAttributeName: NSColor.textColor};
  return fieldLineAttributes(_core, node, attributes);
}
// a font, color or spacing change moves no layer, so the mount asks for these after the css changes
- (void)restyle {
  for (NSNumber* key in _hosts.allKeys) {
    if (!_props[key][@"domRevision"]) continue;
    const peach_node node = key.unsignedLongLongValue;
    if (![[self attributesFor:node] isEqual:_attributes[key]]) [self show:_hosts[key] node:node];
  }
}
- (NSView*)show:(NSView*)host node:(peach_node)node {
  NSNumber* key = @(node);
  _hosts[key] = host;
  NSDictionary* props = _props[key];
  NSDictionary* attributes = [self attributesFor:node];
  _attributes[key] = attributes;
  peach_element_geometry geometry{};
  peach_node_read_geometry(_core, node, &geometry);
  const auto& content = geometry.content_box;
  const auto& bounds = geometry.offset_rect;
  const NSEdgeInsets insets = NSEdgeInsetsMake(content.y, content.x,
      std::max(0.0, bounds.height - content.y - content.height),
      std::max(0.0, bounds.width - content.x - content.width));
  _insets[key] = [NSValue valueWithBytes:&insets objCType:@encode(NSEdgeInsets)];
  OneMacosTextInputHostView* input = _inputs[key];
  if (!input && [props[@"multiline"] boolValue] && ![props[@"autoFocus"] boolValue] && !_commands[key].count) {
    PeachMacDeferredTextView* deferred = _deferred[key];
    if (!deferred) {
      deferred = [PeachMacDeferredTextView new];
      __weak PeachMacTextInput* weak = self;
      deferred.materialize = ^(NSEvent* event) { [weak materializeNode:node clickEvent:event]; };
      _deferred[key] = deferred;
    }
    NSString* text = [props[@"text"] isKindOfClass:NSString.class] ? props[@"text"] : @"";
    NSString* placeholder = [props[@"placeholder"] isKindOfClass:NSString.class] ? props[@"placeholder"] : @"";
    NSMutableDictionary* displayAttrs = [attributes mutableCopy];
    NSString* shown = text.length ? text : placeholder;
    if (!text.length)
      displayAttrs[NSForegroundColorAttributeName] = props[@"placeholderTextColor"] ?: NSColor.placeholderTextColor;
    deferred.textValue = text;
    deferred.placeholderValue = placeholder;
    deferred.contentInsets = insets;
    deferred.displayString = shown.length ? [[NSAttributedString alloc] initWithString:shown attributes:displayAttrs] : nil;
    if (deferred.superview != host) [host addSubview:deferred];
    if (!NSEqualRects(deferred.frame, host.bounds)) deferred.frame = host.bounds;
    [deferred setNeedsDisplay:YES];
    [self scheduleMaterializeAll];
    return deferred;
  }
  if (!input) input = [self materializeNode:node clickEvent:nil];
  input.contentInsets = insets;
  [input configure:props attributes:attributes];
  if (input.superview != host) [host addSubview:input];
  input.frame = host.bounds;
  if (input.window) {
    NSArray* commands = _commands[key];
    [_commands removeObjectForKey:key];
    for (NSArray* command in commands) [self command:node name:command[0] args:command[1]];
  }
  NSView* control = input.subviews.firstObject;
  if ([control isKindOfClass:NSScrollView.class]) return [(NSScrollView*)control documentView];
  return control;
}
- (void)forget:(peach_node)node {
  NSNumber* key = @(node);
  OneMacosTextInputHostView* input = _inputs[key];
  input.onEvent = nil;
  [input removeFromSuperview];
  [_inputs removeObjectForKey:key];
  PeachMacDeferredTextView* deferred = _deferred[key];
  deferred.materialize = nil;
  [deferred removeFromSuperview];
  [_deferred removeObjectForKey:key];
  [_hosts removeObjectForKey:key];
  [_props removeObjectForKey:key];
  [_attributes removeObjectForKey:key];
  [_insets removeObjectForKey:key];
  [_emits removeObjectForKey:key];
  [_commands removeObjectForKey:key];
}
@end
