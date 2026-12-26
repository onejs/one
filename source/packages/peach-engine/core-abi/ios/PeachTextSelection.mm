#import "PeachTextSelection.h"
#import "PeachDrawnRow.h"
#import "PeachJSC.h"
#import "PeachMount.h"
#import "PeachReactViewController.h"
#include "../peach_core_layers.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <vector>

@interface PeachTextPosition : UITextPosition
@property(nonatomic, readonly) NSInteger offset;
+ (instancetype)at:(NSInteger)offset;
@end
@implementation PeachTextPosition
+ (instancetype)at:(NSInteger)offset {
  PeachTextPosition* position = [self new];
  position->_offset = offset;
  return position;
}
@end

@interface PeachTextRange : UITextRange
+ (instancetype)from:(NSInteger)start to:(NSInteger)end;
@property(nonatomic, readonly) NSInteger from;
@property(nonatomic, readonly) NSInteger to;
@end
@implementation PeachTextRange
+ (instancetype)from:(NSInteger)start to:(NSInteger)end {
  PeachTextRange* range = [self new];
  range->_from = std::min(start, end);
  range->_to = std::max(start, end);
  return range;
}
- (UITextPosition*)start { return [PeachTextPosition at:_from]; }
- (UITextPosition*)end { return [PeachTextPosition at:_to]; }
- (BOOL)isEmpty { return _from == _to; }
@end

@interface PeachTextSelectionRect : UITextSelectionRect
@end
@implementation PeachTextSelectionRect {
  CGRect _rect;
  BOOL _containsStart, _containsEnd;
}
- (instancetype)initWithRect:(CGRect)rect start:(BOOL)start end:(BOOL)end {
  if ((self = [super init])) {
    _rect = rect;
    _containsStart = start;
    _containsEnd = end;
  }
  return self;
}
- (CGRect)rect { return _rect; }
- (NSWritingDirection)writingDirection { return NSWritingDirectionNatural; }
- (BOOL)containsStart { return _containsStart; }
- (BOOL)containsEnd { return _containsEnd; }
- (BOOL)isVertical { return NO; }
@end

namespace {
// a unit's on-screen layer, its text layer's bounds in it, and the offset between their coordinates
struct Shown {
  CALayer* layer = nil;
  CGRect bounds = CGRectNull;
  CGFloat dx = 0, dy = 0;
};

struct Unit {
  peach_node node = 0;
  NSInteger start = 0;
  NSString* text;
  // the utf-8 byte at each utf-16 index, one past the end included
  std::vector<size_t> bytes;
  bool breakBefore = false;
  NSInteger end() const { return start + NSInteger(text.length); }
};

std::vector<size_t> utf8Offsets(NSString* text) {
  std::vector<size_t> bytes(text.length + 1, 0);
  size_t byte = 0;
  for (NSUInteger index = 0; index < text.length; ++index) {
    bytes[index] = byte;
    const unichar unit = [text characterAtIndex:index];
    if (CFStringIsSurrogateHighCharacter(unit)) byte += 4;
    else if (CFStringIsSurrogateLowCharacter(unit)) continue;
    else byte += unit < 0x80 ? 1 : unit < 0x800 ? 2 : 3;
  }
  bytes[text.length] = byte;
  // a low surrogate's index sits between the bytes of its pair; give it the pair's end
  for (NSUInteger index = 0; index < text.length; ++index)
    if (CFStringIsSurrogateLowCharacter([text characterAtIndex:index])) bytes[index] = bytes[index + 1];
  return bytes;
}

CGFloat distanceTo(CGRect box, CGPoint point) {
  const CGFloat dx = point.x - std::clamp(point.x, CGRectGetMinX(box), CGRectGetMaxX(box));
  const CGFloat dy = point.y - std::clamp(point.y, CGRectGetMinY(box), CGRectGetMaxY(box));
  return dx * dx + dy * dy;
}

}  // namespace

@interface PeachTextSelectionDismissTap : UITapGestureRecognizer <UIGestureRecognizerDelegate>
@property(nonatomic, weak) UIView* selection;
@end
@implementation PeachTextSelectionDismissTap
- (BOOL)canPreventGestureRecognizer:(UIGestureRecognizer*)other { return NO; }
- (BOOL)canBePreventedByGestureRecognizer:(UIGestureRecognizer*)other { return NO; }
- (BOOL)gestureRecognizer:(UIGestureRecognizer*)recognizer shouldReceiveTouch:(UITouch*)touch {
  UIView* selection = self.selection;
  if (!selection || [touch.view isDescendantOfView:selection]) return NO;
  for (UIView* view = touch.view; view; view = view.superview)
    if ([view conformsToProtocol:@protocol(PeachInputRoot)]) return YES;
  return NO;
}
- (BOOL)gestureRecognizer:(UIGestureRecognizer*)recognizer
    shouldRecognizeSimultaneouslyWithGestureRecognizer:(UIGestureRecognizer*)other { return YES; }
@end

@class PeachTextSelectionView;
@interface PeachTextSelection ()
@property(nonatomic, weak) PeachJSC* runtime;
@property(nonatomic, copy) void (^dismissMenu)(void);
- (void)selectionCollapsed;
- (void)closeMenu;
@end

// an open menu shows what it lifted through a view of its own, above the app and of the same size
static UIView* menuCopyOf(UIView* lifted) {
  const CGSize size = lifted.bounds.size;
  for (UIView* root in lifted.window.subviews.reverseObjectEnumerator) {
    if ([lifted isDescendantOfView:root]) break;
    NSMutableArray<UIView*>* views = [NSMutableArray arrayWithObject:root];
    for (NSUInteger index = 0; index < views.count; ++index) {
      const CGSize other = views[index].bounds.size;
      if (std::abs(other.width - size.width) < 1 && std::abs(other.height - size.height) < 1) return views[index];
      [views addObjectsFromArray:views[index].subviews];
    }
  }
  return nil;
}

// passes every touch the selection does not take to the menu below
@interface PeachLiftedTextWindow : UIWindow
@end
@implementation PeachLiftedTextWindow
- (UIView*)hitTest:(CGPoint)point withEvent:(UIEvent*)event {
  UIView* hit = [super hitTest:point withEvent:event];
  return hit == self || hit == self.rootViewController.view ? nil : hit;
}
@end

@interface PeachTextSelectionView : UIView <UITextInput, UIEditMenuInteractionDelegate,
    UITextSelectionDisplayInteractionDelegate, UIGestureRecognizerDelegate>
@property(nonatomic, weak) PeachTextSelection* owner;
@property(nonatomic, weak) PeachMount* mount;
@property(nonatomic) peach_core* core;
@property(nonatomic) BOOL pressing;
// a context menu's copy of `content`; the text is touched and marked where the copy shows it
@property(nonatomic, weak) UIView* content;
@property(nonatomic, weak) UIView* lifted;
@property(nonatomic, weak) UITextSelectionDisplayInteraction* display;
@property(nonatomic, weak) UIEditMenuInteraction* menu;
@end

@implementation PeachTextSelectionView {
 @public
  std::vector<Unit> _units;
  NSInteger _length;
  NSInteger _from, _to;
  UITextInputStringTokenizer* _tokenizer;
  UIPanGestureRecognizer* _handlePan;
  UITapGestureRecognizer* _tap;
  UITextLoupeSession* _loupe;
  NSInteger _fixed;
  CGPoint _grab, _touchStart, _handle;
  CADisplayLink* _autoscroll;
}
@synthesize inputDelegate = _inputDelegate;
@synthesize markedTextStyle = _markedTextStyle;

- (instancetype)initWithFrame:(CGRect)frame {
  if ((self = [super initWithFrame:frame])) {
    self.backgroundColor = nil;
    self.opaque = NO;
    self.accessibilityElementsHidden = YES;
    _tokenizer = [[UITextInputStringTokenizer alloc] initWithTextInput:self];
    _handlePan = [[UIPanGestureRecognizer alloc] initWithTarget:self action:@selector(handlePanned:)];
    _handlePan.delegate = self;
    [self addGestureRecognizer:_handlePan];
    _tap = [[UITapGestureRecognizer alloc] initWithTarget:self action:@selector(tapped:)];
    _tap.delegate = self;
    [self addGestureRecognizer:_tap];
  }
  return self;
}

- (void)setUnits:(std::vector<Unit>)units {
  _units = std::move(units);
  NSInteger offset = 0;
  for (size_t index = 0; index < _units.size(); ++index) {
    if (index && _units[index].breakBefore) ++offset;
    _units[index].start = offset;
    offset = _units[index].end();
  }
  _length = offset;
}

// the unit holding a document offset; an offset on a block break belongs to the unit before it
- (size_t)unitAt:(NSInteger)offset {
  size_t found = 0;
  for (size_t index = 0; index < _units.size() && _units[index].start <= offset; ++index) found = index;
  return found;
}

// where a unit's text shows in this window: its own layer, or the drawn row's layer while its row is
// drawn, with the offset from the text layer's coordinates to the shown layer's
- (Shown)shownOf:(const Unit&)unit {
  CALayer* layer = [self.mount renderLayerForNode:unit.node];
  if (!layer) return {};
  CGRect bounds = layer.bounds;
  if (UIView* content = self.content) {
    bounds = [content.layer convertRect:bounds fromLayer:layer];
    return {layer, bounds, bounds.origin.x - layer.bounds.origin.x, bounds.origin.y - layer.bounds.origin.y};
  }
  CALayer* shown = PeachDrawnRowShowing(layer, &bounds);
  if (!shown) {
    shown = layer;
    bounds = layer.bounds;
  }
  CALayer* window = self.window.layer;
  for (CALayer* at = shown; at; at = at.superlayer)
    if (at == window)
      return {shown, bounds, bounds.origin.x - layer.bounds.origin.x, bounds.origin.y - layer.bounds.origin.y};
  return {};
}

- (CGRect)rect:(CGRect)rect from:(const Shown&)shown {
  if (UIView* lifted = self.lifted) return [self convertRect:[lifted convertRect:rect toView:nil] fromView:nil];
  return [self.layer convertRect:rect fromLayer:shown.layer];
}

- (CGPoint)point:(CGPoint)point to:(const Shown&)shown {
  if (UIView* lifted = self.lifted) return [lifted convertPoint:[self convertPoint:point toView:nil] fromView:nil];
  return [self.layer convertPoint:point toLayer:shown.layer];
}

- (BOOL)textContains:(CGPoint)point {
  for (const Unit& unit : _units) {
    const Shown shown = [self shownOf:unit];
    if (shown.layer && CGRectContainsPoint([self rect:shown.bounds from:shown], point)) return YES;
  }
  return NO;
}

// rects of a unit's utf-16 range in this view
- (std::vector<CGRect>)rectsIn:(const Unit&)unit from:(NSInteger)from to:(NSInteger)to {
  std::vector<CGRect> result;
  const Shown shown = [self shownOf:unit];
  if (!shown.layer || from >= to) return result;
  const size_t start = unit.bytes[std::clamp<NSInteger>(from, 0, unit.text.length)];
  const size_t end = unit.bytes[std::clamp<NSInteger>(to, 0, unit.text.length)];
  std::vector<peach_rect> boxes(8);
  size_t count = 0;
  if (peach_text_paragraph_rects(_core, unit.node, start, end, boxes.data(), boxes.size(), &count) != PEACH_OK)
    return result;
  if (count > boxes.size()) {
    boxes.resize(count);
    if (peach_text_paragraph_rects(_core, unit.node, start, end, boxes.data(), boxes.size(), &count) != PEACH_OK)
      return result;
  }
  for (size_t index = 0; index < std::min(count, boxes.size()); ++index) {
    const auto& box = boxes[index];
    const CGRect rect = [self rect:CGRectMake(box.x + shown.dx, box.y + shown.dy, box.width, box.height) from:shown];
    // a line's glyph boxes join into one rect, as UITextView reports a line
    if (!result.empty() && std::abs(CGRectGetMidY(result.back()) - CGRectGetMidY(rect)) < 0.5 &&
        CGRectGetMinX(rect) >= CGRectGetMinX(result.back()) - 0.5)
      result.back() = CGRectUnion(result.back(), rect);
    else result.push_back(rect);
  }
  return result;
}

- (CGRect)caretAt:(NSInteger)offset {
  if (_units.empty()) return CGRectNull;
  const Unit& unit = _units[[self unitAt:offset]];
  const NSInteger local = std::clamp<NSInteger>(offset - unit.start, 0, unit.text.length);
  if (!unit.text.length) return CGRectNull;
  bool trailing = local == NSInteger(unit.text.length);
  const auto boxesAt = [&](NSInteger index) {
    const NSRange glyph = [unit.text rangeOfComposedCharacterSequenceAtIndex:index];
    return [self rectsIn:unit from:glyph.location to:NSMaxRange(glyph)];
  };
  auto boxes = boxesAt(trailing ? local - 1 : local);
  // text an ellipsis hides has no rects, so its start is the end of what shows
  if (boxes.empty() && !trailing && local) {
    trailing = true;
    boxes = boxesAt(local - 1);
  }
  if (boxes.empty()) return CGRectNull;
  const CGRect box = trailing ? boxes.back() : boxes.front();
  return CGRectMake(trailing ? CGRectGetMaxX(box) : CGRectGetMinX(box), CGRectGetMinY(box), 2, CGRectGetHeight(box));
}

- (NSInteger)offsetNear:(CGPoint)point from:(NSInteger)low to:(NSInteger)high {
  // the nearest paragraph up or down comes first, so a point beside a short one is not a longer neighbor's
  std::pair<CGFloat, CGFloat> best{CGFLOAT_MAX, CGFLOAT_MAX};
  NSInteger offset = NSNotFound;
  for (const Unit& unit : _units) {
    if (unit.end() < low || unit.start > high) continue;
    const Shown shown = [self shownOf:unit];
    if (!shown.layer) continue;
    const CGRect box = [self rect:shown.bounds from:shown];
    const std::pair distance{distanceTo(box, CGPointMake(CGRectGetMinX(box), point.y)), distanceTo(box, point)};
    if (distance >= best) continue;
    const CGPoint local = [self point:point to:shown];
    size_t byte = SIZE_MAX;
    const auto status = peach_text_paragraph_caret(_core, unit.node, local.x - shown.dx, local.y - shown.dy, &byte);
    if (status != PEACH_OK || byte == SIZE_MAX)
      continue;
    best = distance;
    const auto at = std::lower_bound(unit.bytes.begin(), unit.bytes.end(), byte);
    offset = unit.start + NSInteger(at - unit.bytes.begin());
  }
  return offset == NSNotFound ? NSNotFound : std::clamp(offset, low, high);
}

- (NSString*)textFrom:(NSInteger)from to:(NSInteger)to {
  NSMutableString* text = [NSMutableString string];
  for (const Unit& unit : _units) {
    if (unit.breakBefore && unit.start > from && unit.start <= to) [text appendString:@"\n"];
    const NSInteger start = std::max(from, unit.start), end = std::min(to, unit.end());
    if (start < end) [text appendString:[unit.text substringWithRange:NSMakeRange(start - unit.start, end - start)]];
  }
  return text;
}

- (void)updateSelectionFrom:(NSInteger)from to:(NSInteger)to {
  from = std::clamp<NSInteger>(from, 0, _length);
  to = std::clamp<NSInteger>(to, 0, _length);
  if (from == _from && to == _to) return;
  [_inputDelegate selectionWillChange:self];
  _from = std::min(from, to);
  _to = std::max(from, to);
  [_inputDelegate selectionDidChange:self];
  [_display setNeedsSelectionUpdate];
  if (_from == _to && !_pressing) [self.owner selectionCollapsed];
}

// a selection ends with its screen, so no first responder is left off-window
- (void)didMoveToWindow {
  [super didMoveToWindow];
  if (!self.window) [self.owner selectionCollapsed];
}

- (void)refreshSelection {
  [_inputDelegate selectionWillChange:self];
  [_inputDelegate selectionDidChange:self];
  [_display setNeedsSelectionUpdate];
}

#pragma mark handles

// the reach of a handle around its caret, as UIKit's grabbers take touches beside the stem
static constexpr CGFloat kHandleReach = 22;

- (BOOL)gestureRecognizer:(UIGestureRecognizer*)recognizer shouldReceiveTouch:(UITouch*)touch {
  // a pan begins only after the touch moved; its handle is the one under the touch-down
  if (recognizer == _handlePan) _touchStart = [touch locationInView:self];
  return YES;
}

- (BOOL)gestureRecognizerShouldBegin:(UIGestureRecognizer*)recognizer {
  if (recognizer == _tap) return _from != _to || self.lifted;
  if (_from == _to) return recognizer != _handlePan && self.lifted;
  if (recognizer != _handlePan) return YES;
  const CGPoint point = _touchStart;
  const CGRect start = [self caretAt:_from], end = [self caretAt:_to];
  const CGFloat toStart = CGRectIsNull(start) ? INFINITY : distanceTo(CGRectInset(start, 0, -kHandleReach / 2), point);
  const CGFloat toEnd = CGRectIsNull(end) ? INFINITY : distanceTo(CGRectInset(end, 0, -kHandleReach / 2), point);
  if (std::min(toStart, toEnd) > kHandleReach * kHandleReach) return NO;
  const BOOL movesEnd = toEnd <= toStart;
  const CGRect caret = movesEnd ? end : start;
  _fixed = movesEnd ? _from : _to;
  _grab = CGPointMake(CGRectGetMidX(caret) - point.x, CGRectGetMidY(caret) - point.y);
  return YES;
}

- (void)handlePanned:(UIPanGestureRecognizer*)pan {
  const CGPoint location = [pan locationInView:self];
  const CGPoint point = CGPointMake(location.x + _grab.x, location.y + _grab.y);
  switch (pan.state) {
    case UIGestureRecognizerStateBegan:
      _pressing = YES;
      [self.menu dismissMenu];
      _loupe = [UITextLoupeSession beginLoupeSessionAtPoint:point fromSelectionWidgetView:nil inView:self];
      return;
    case UIGestureRecognizerStateChanged:
      _handle = point;
      [self extendTo:point];
      if (!_autoscroll && !self.lifted) {
        _autoscroll = [CADisplayLink displayLinkWithTarget:self selector:@selector(autoscrolled:)];
        [_autoscroll addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
      }
      return;
    default:
      _pressing = NO;
      [_autoscroll invalidate];
      _autoscroll = nil;
      [_loupe invalidate];
      _loupe = nil;
      [self presentMenuAt:location];
      return;
  }
}

- (void)extendTo:(CGPoint)point {
  const NSInteger offset = [self offsetNear:point from:0 to:_length];
  if (offset == NSNotFound) return;
  if (offset != _fixed) [self updateSelectionFrom:_fixed to:offset];
  [_loupe moveToPoint:point withCaretRect:[self caretAt:offset] trackingCaret:YES];
}

// a handle held past the edge of a scroll view around the moving end scrolls it, faster the farther past,
// as UITextView scrolls under a dragged handle
- (void)autoscrolled:(CADisplayLink*)link {
  if (_units.empty()) return;
  const Shown shown = [self shownOf:_units[[self unitAt:_fixed == _from ? _to : _from]]];
  BOOL moved = NO;
  for (CALayer* layer = shown.layer; layer; layer = layer.superlayer) {
    auto* scroll = (UIScrollView*)layer.delegate;
    if (![scroll isKindOfClass:UIScrollView.class] || !scroll.scrollEnabled) continue;
    const CGRect visible = [scroll convertRect:scroll.bounds toView:self];
    const CGFloat past[2] = {_handle.x - std::clamp(_handle.x, CGRectGetMinX(visible), CGRectGetMaxX(visible)),
                             _handle.y - std::clamp(_handle.y, CGRectGetMinY(visible), CGRectGetMaxY(visible))};
    if (!past[0] && !past[1]) continue;
    const UIEdgeInsets inset = scroll.adjustedContentInset;
    const CGPoint from = scroll.contentOffset;
    CGPoint to = from;
    const CGFloat step = link.targetTimestamp - link.timestamp;
    if (past[0])
      to.x = std::clamp<CGFloat>(from.x + std::copysign(std::min<CGFloat>(80 + std::abs(past[0]) * 12, 2400) * step, past[0]),
          -inset.left, std::max<CGFloat>(-inset.left, scroll.contentSize.width + inset.right - CGRectGetWidth(scroll.bounds)));
    if (past[1])
      to.y = std::clamp<CGFloat>(from.y + std::copysign(std::min<CGFloat>(80 + std::abs(past[1]) * 12, 2400) * step, past[1]),
          -inset.top, std::max<CGFloat>(-inset.top, scroll.contentSize.height + inset.bottom - CGRectGetHeight(scroll.bounds)));
    if (CGPointEqualToPoint(to, from)) continue;
    scroll.contentOffset = to;
    moved = YES;
  }
  if (moved) [self extendTo:_handle];
}

- (void)tapped:(UITapGestureRecognizer*)tap {
  const CGPoint point = [tap locationInView:self];
  if (self.lifted && ![self selectionContains:point]) {
    if (_from == _to) [self.owner closeMenu];
    else [self updateSelectionFrom:_from to:_from];
    return;
  }
  [self presentMenuAt:point];
}

- (void)presentMenuAt:(CGPoint)point {
  UIEditMenuConfiguration* configuration = [UIEditMenuConfiguration configurationWithIdentifier:nil sourcePoint:point];
  // the context menu is above or below its lifted text, so this one takes the other side
  UIView* lifted = self.lifted;
  for (UIView* beside in lifted.superview.subviews) {
    if (CGRectGetMaxY(beside.frame) <= CGRectGetMinY(lifted.frame))
      configuration.preferredArrowDirection = UIEditMenuArrowDirectionUp;
    else if (CGRectGetMinY(beside.frame) >= CGRectGetMaxY(lifted.frame))
      configuration.preferredArrowDirection = UIEditMenuArrowDirectionDown;
  }
  [self.menu presentEditMenuWithConfiguration:configuration];
}

- (BOOL)selectionContains:(CGPoint)point {
  if (_from == _to) return NO;
  const CGFloat reach = 22;
  for (const CGRect caret : {[self caretAt:_from], [self caretAt:_to]})
    if (!CGRectIsNull(caret) && CGRectContainsPoint(CGRectInset(caret, -reach, -reach), point)) return YES;
  for (UITextSelectionRect* rect in [self selectionRectsForRange:self.selectedTextRange])
    if (CGRectContainsPoint(rect.rect, point)) return YES;
  return NO;
}

// the selection and its handles take touches, and so does lifted text; everything else stays with the app
- (UIView*)hitTest:(CGPoint)point withEvent:(UIEvent*)event {
  return [self selectionContains:point] || (self.lifted && [self textContains:point]) ? self : nil;
}

#pragma mark responder

- (BOOL)canBecomeFirstResponder { return !_units.empty(); }
- (BOOL)resignFirstResponder {
  const BOOL resigned = [super resignFirstResponder];
  if (resigned) [self.owner selectionCollapsed];
  return resigned;
}
- (BOOL)canPerformAction:(SEL)action withSender:(id)sender {
  if (action == @selector(copy:)) return _from < _to;
  if (action == @selector(selectAll:) || action == @selector(paste:) || action == @selector(cut:) ||
      action == @selector(delete:)) return NO;
  return [super canPerformAction:action withSender:sender];
}
- (void)copy:(id)sender {
  NSString* text = [self textFrom:_from to:_to];
  if (text.length) UIPasteboard.generalPasteboard.string = text;
  if (self.lifted) [self.owner closeMenu];
}
- (BOOL)isEditable { return NO; }

#pragma mark UIEditMenuInteractionDelegate

- (CGRect)editMenuInteraction:(UIEditMenuInteraction*)interaction
    targetRectForConfiguration:(UIEditMenuConfiguration*)configuration {
  if (UIView* lifted = self.lifted) return [self convertRect:[lifted convertRect:lifted.bounds toView:nil] fromView:nil];
  CGRect selected = CGRectNull;
  for (UITextSelectionRect* rect in [self selectionRectsForRange:self.selectedTextRange])
    selected = CGRectUnion(selected, rect.rect);
  return selected;
}

#pragma mark UIKeyInput

- (BOOL)hasText { return _length > 0; }
- (void)insertText:(NSString*)text {}
- (void)deleteBackward {}

#pragma mark UITextInput

- (NSString*)textInRange:(UITextRange*)range {
  if (![range isKindOfClass:PeachTextRange.class]) return @"";
  const auto* r = static_cast<PeachTextRange*>(range);
  return [self textFrom:std::max<NSInteger>(0, r.from) to:std::min(_length, r.to)];
}
- (void)replaceRange:(UITextRange*)range withText:(NSString*)text {}
- (UITextRange*)selectedTextRange { return [PeachTextRange from:_from to:_to]; }
- (void)setSelectedTextRange:(UITextRange*)range {
  if (![range isKindOfClass:PeachTextRange.class]) return;
  const auto* r = static_cast<PeachTextRange*>(range);
  [self updateSelectionFrom:r.from to:r.to];
}
- (UITextRange*)markedTextRange { return nil; }
- (void)setMarkedText:(NSString*)markedText selectedRange:(NSRange)selectedRange {}
- (void)unmarkText {}
- (UITextPosition*)beginningOfDocument { return [PeachTextPosition at:0]; }
- (UITextPosition*)endOfDocument { return [PeachTextPosition at:_length]; }
- (UITextRange*)textRangeFromPosition:(UITextPosition*)from toPosition:(UITextPosition*)to {
  if (![from isKindOfClass:PeachTextPosition.class] || ![to isKindOfClass:PeachTextPosition.class]) return nil;
  return [PeachTextRange from:static_cast<PeachTextPosition*>(from).offset to:static_cast<PeachTextPosition*>(to).offset];
}
- (UITextPosition*)positionFromPosition:(UITextPosition*)position offset:(NSInteger)offset {
  if (![position isKindOfClass:PeachTextPosition.class]) return nil;
  const NSInteger at = static_cast<PeachTextPosition*>(position).offset + offset;
  return at < 0 || at > _length ? nil : [PeachTextPosition at:at];
}
- (UITextPosition*)positionFromPosition:(UITextPosition*)position inDirection:(UITextLayoutDirection)direction
                                 offset:(NSInteger)offset {
  if (![position isKindOfClass:PeachTextPosition.class]) return nil;
  const NSInteger at = static_cast<PeachTextPosition*>(position).offset;
  switch (direction) {
    case UITextLayoutDirectionRight: return [self positionFromPosition:position offset:offset];
    case UITextLayoutDirectionLeft: return [self positionFromPosition:position offset:-offset];
    case UITextLayoutDirectionUp:
    case UITextLayoutDirectionDown: {
      CGRect caret = [self caretAt:at];
      if (CGRectIsNull(caret)) return nil;
      const CGFloat step = direction == UITextLayoutDirectionDown ? 1 : -1;
      CGPoint point = CGPointMake(CGRectGetMidX(caret), CGRectGetMidY(caret));
      NSInteger found = at;
      for (NSInteger line = 0; line < offset; ++line) {
        point.y += step * CGRectGetHeight(caret);
        const NSInteger next = [self offsetNear:point from:0 to:_length];
        if (next == NSNotFound) break;
        found = next;
      }
      return [PeachTextPosition at:found];
    }
  }
  return nil;
}
- (NSComparisonResult)comparePosition:(UITextPosition*)position toPosition:(UITextPosition*)other {
  const NSInteger a = static_cast<PeachTextPosition*>(position).offset;
  const NSInteger b = static_cast<PeachTextPosition*>(other).offset;
  return a < b ? NSOrderedAscending : a > b ? NSOrderedDescending : NSOrderedSame;
}
- (NSInteger)offsetFromPosition:(UITextPosition*)from toPosition:(UITextPosition*)to {
  return static_cast<PeachTextPosition*>(to).offset - static_cast<PeachTextPosition*>(from).offset;
}
- (id<UITextInputTokenizer>)tokenizer { return _tokenizer; }
- (UITextPosition*)positionWithinRange:(UITextRange*)range farthestInDirection:(UITextLayoutDirection)direction {
  return direction == UITextLayoutDirectionLeft || direction == UITextLayoutDirectionUp ? range.start : range.end;
}
- (UITextRange*)characterRangeByExtendingPosition:(UITextPosition*)position inDirection:(UITextLayoutDirection)direction {
  const NSInteger at = static_cast<PeachTextPosition*>(position).offset;
  const bool back = direction == UITextLayoutDirectionLeft || direction == UITextLayoutDirectionUp;
  return [PeachTextRange from:at to:std::clamp<NSInteger>(at + (back ? -1 : 1), 0, _length)];
}
- (NSWritingDirection)baseWritingDirectionForPosition:(UITextPosition*)position inDirection:(UITextStorageDirection)direction {
  return NSWritingDirectionNatural;
}
- (void)setBaseWritingDirection:(NSWritingDirection)writingDirection forRange:(UITextRange*)range {}
- (CGRect)firstRectForRange:(UITextRange*)range {
  NSArray<UITextSelectionRect*>* rects = [self selectionRectsForRange:range];
  return rects.count ? rects.firstObject.rect : CGRectNull;
}
- (CGRect)caretRectForPosition:(UITextPosition*)position {
  return [self caretAt:static_cast<PeachTextPosition*>(position).offset];
}
- (NSArray<UITextSelectionRect*>*)selectionRectsForRange:(UITextRange*)range {
  if (![range isKindOfClass:PeachTextRange.class]) return @[];
  const auto* r = static_cast<PeachTextRange*>(range);
  std::vector<CGRect> boxes;
  for (const Unit& unit : _units) {
    const NSInteger from = std::max(r.from, unit.start), to = std::min(r.to, unit.end());
    if (from >= to) continue;
    const auto rects = [self rectsIn:unit from:from - unit.start to:to - unit.start];
    boxes.insert(boxes.end(), rects.begin(), rects.end());
  }
  NSMutableArray<UITextSelectionRect*>* result = [NSMutableArray arrayWithCapacity:boxes.size()];
  for (size_t index = 0; index < boxes.size(); ++index)
    [result addObject:[[PeachTextSelectionRect alloc] initWithRect:boxes[index] start:index == 0
                                                               end:index + 1 == boxes.size()]];
  return result;
}
- (UITextPosition*)closestPositionToPoint:(CGPoint)point {
  const NSInteger offset = [self offsetNear:point from:0 to:_length];
  return offset == NSNotFound ? nil : [PeachTextPosition at:offset];
}
- (UITextPosition*)closestPositionToPoint:(CGPoint)point withinRange:(UITextRange*)range {
  if (![range isKindOfClass:PeachTextRange.class]) return nil;
  const auto* r = static_cast<PeachTextRange*>(range);
  const NSInteger offset = [self offsetNear:point from:r.from to:r.to];
  return offset == NSNotFound ? nil : [PeachTextPosition at:offset];
}
- (UITextRange*)characterRangeAtPoint:(CGPoint)point {
  const NSInteger offset = [self offsetNear:point from:0 to:_length];
  if (offset == NSNotFound) return nil;
  return [PeachTextRange from:offset to:std::min(offset + 1, _length)];
}
- (UIView*)textInputView { return self; }
@end

static UITextRange* wordAt(PeachTextSelectionView* view, UITextPosition* position) {
  if (!position) return nil;
  id<UITextInputTokenizer> tokenizer = view.tokenizer;
  const auto enclosing = [&](UITextPosition* at) {
    return [tokenizer rangeEnclosingPosition:at withGranularity:UITextGranularityWord
                                 inDirection:UITextStorageDirectionForward] ?:
      [tokenizer rangeEnclosingPosition:at withGranularity:UITextGranularityWord
                            inDirection:UITextStorageDirectionBackward];
  };
  UITextRange* word = enclosing(position);
  if (!word || [view selectionRectsForRange:word].count) return word;
  // an ellipsis hides this word, so the one before it is the one held
  UITextPosition* before = [tokenizer positionFromPosition:position toBoundary:UITextGranularityWord
                                               inDirection:UITextStorageDirectionBackward];
  return before ? enclosing(before) : nil;
}

@implementation PeachTextSelection {
  PeachTextSelectionView* _view;
  UITextInteraction* _interaction;
  UITextSelectionDisplayInteraction* _display;
  UIEditMenuInteraction* _menu;
  PeachTextSelectionDismissTap* _dismissTap;
  UITextLoupeSession* _loupe;
  UITextRange* _anchorWord;
  PeachLiftedTextWindow* _window;
}

- (instancetype)initWithRuntime:(PeachJSC*)runtime {
  if ((self = [super init])) _runtime = runtime;
  return self;
}

- (std::vector<Unit>)scopeOf:(peach_node)paragraph {
  peach_core* core = self.runtime.core;
  std::vector<Unit> units;
  const size_t total = peach_text_selection_scope(core, paragraph, nullptr, nullptr, 0);
  if (!total) return units;
  std::vector<peach_node> nodes(total);
  std::vector<uint8_t> breaks(total);
  peach_text_selection_scope(core, paragraph, nodes.data(), breaks.data(), total);
  std::string utf8;
  for (size_t index = 0; index < total; ++index) {
    utf8.resize(peach_text_paragraph_text(core, nodes[index], nullptr, 0));
    peach_text_paragraph_text(core, nodes[index], utf8.data(), utf8.size());
    NSString* text = [[NSString alloc] initWithBytes:utf8.data() length:utf8.size() encoding:NSUTF8StringEncoding];
    if (!text.length) continue;
    Unit unit;
    unit.node = nodes[index];
    unit.text = text;
    unit.bytes = utf8Offsets(text);
    unit.breakBefore = breaks[index] != 0;
    units.push_back(std::move(unit));
  }
  return units;
}

// the selection scrolls with its text: it mounts in the nearest scroll view above the pressed text
- (UIView*)containerFor:(CALayer*)layer {
  UIView* view = nil;
  for (CALayer* at = layer; at && !view; at = at.superlayer)
    if ([at.delegate isKindOfClass:UIView.class]) view = (UIView*)at.delegate;
  for (UIView* at = view; at; at = at.superview)
    if ([at isKindOfClass:UIScrollView.class]) return at;
  return self.runtime.mount.rootView;
}

- (void)fitView {
  UIView* container = _view.superview;
  CGSize size = container.bounds.size;
  if ([container isKindOfClass:UIScrollView.class]) {
    const CGSize content = static_cast<UIScrollView*>(container).contentSize;
    size = CGSizeMake(std::max(size.width, content.width), std::max(size.height, content.height));
  }
  const CGRect frame = {CGPointZero, size};
  if (!CGRectEqualToRect(_view.frame, frame)) _view.frame = frame;
}

- (BOOL)mountFor:(peach_node)paragraph at:(UIGestureRecognizer*)press {
  [self end];
  auto units = [self scopeOf:paragraph];
  if (units.empty()) return NO;
  PeachMount* mount = self.runtime.mount;
  UIView* window = mount.rootView.window;
  if (!window) return NO;
  CALayer* pressed = nil;
  CGFloat best = std::numeric_limits<CGFloat>::infinity();
  for (const Unit& unit : units) {
    CALayer* layer = [mount renderLayerForNode:unit.node];
    if (!layer) continue;
    CGRect bounds = layer.bounds;
    if (CALayer* drawn = PeachDrawnRowShowing(layer, &bounds)) layer = drawn;
    const CGFloat distance = distanceTo([window.layer convertRect:bounds fromLayer:layer],
                                        [press locationInView:window]);
    if (distance < best) {
      best = distance;
      pressed = layer;
    }
  }
  if (!pressed) return NO;
  [self mountUnits:std::move(units) in:[self containerFor:pressed]];
  _dismissTap = [[PeachTextSelectionDismissTap alloc] initWithTarget:self action:@selector(selectionCollapsed)];
  _dismissTap.delegate = _dismissTap;
  _dismissTap.selection = _view;
  _dismissTap.cancelsTouchesInView = NO;
  _dismissTap.delaysTouchesBegan = NO;
  _dismissTap.delaysTouchesEnded = NO;
  [window addGestureRecognizer:_dismissTap];
  return YES;
}

- (void)liftText:(peach_node)paragraph content:(UIView*)content lifted:(UIView*)lifted dismiss:(void (^)(void))dismiss {
  [self end];
  PeachMount* mount = self.runtime.mount;
  auto units = [self scopeOf:paragraph];
  std::erase_if(units, [&](const Unit& unit) {
    for (CALayer* at = [mount renderLayerForNode:unit.node]; at; at = at.superlayer)
      if (at == content.layer) return false;
    return true;
  });
  UIView* shown = menuCopyOf(lifted);
  UIWindow* menu = shown.window;
  if (units.empty() || !menu) return;
  _window = [[PeachLiftedTextWindow alloc] initWithWindowScene:menu.windowScene];
  _window.frame = menu.frame;
  _window.windowLevel = menu.windowLevel + 1;
  _window.rootViewController = [UIViewController new];
  _window.hidden = NO;
  self.dismissMenu = dismiss;
  [self mountUnits:std::move(units) in:_window.rootViewController.view];
  _view.content = content;
  _view.lifted = shown;
  // a bubble can have the tint's own color, so the selection takes the color of its text
  peach_mount_node node;
  if (peach_layers_node(self.runtime.core, peach_layers_id(paragraph), &node) == PEACH_OK && node.node == paragraph)
    _view.tintColor = [UIColor colorWithRed:node.color[0] green:node.color[1] blue:node.color[2] alpha:node.color[3]];
  [_view addGestureRecognizer:[[UILongPressGestureRecognizer alloc] initWithTarget:self action:@selector(extendPress:)]];
}

- (void)closeMenu {
  if (self.dismissMenu) self.dismissMenu();
}

- (void)mountUnits:(std::vector<Unit>)units in:(UIView*)container {
  PeachTextSelectionView* view = [[PeachTextSelectionView alloc] initWithFrame:container.bounds];
  view.owner = self;
  view.mount = self.runtime.mount;
  view.core = self.runtime.core;
  [view setUnits:std::move(units)];
  [container addSubview:view];
  _view = view;
  [self fitView];
  // the edit menu takes its system actions (Look Up, Translate, Share) from the text interaction
  _interaction = [UITextInteraction textInteractionForMode:UITextInteractionModeNonEditable];
  _interaction.textInput = view;
  [view addInteraction:_interaction];
  _display = [[UITextSelectionDisplayInteraction alloc] initWithTextInput:view delegate:view];
  [view addInteraction:_display];
  _display.activated = YES;
  view.display = _display;
  _menu = [[UIEditMenuInteraction alloc] initWithDelegate:view];
  [view addInteraction:_menu];
  view.menu = _menu;
}

- (void)press:(UILongPressGestureRecognizer*)press paragraph:(peach_node)paragraph {
  if (press.state == UIGestureRecognizerStateBegan && ![self mountFor:paragraph at:press]) return;
  [self extendPress:press];
}

- (void)extendPress:(UILongPressGestureRecognizer*)press {
  switch (press.state) {
    case UIGestureRecognizerStateBegan: {
      PeachTextSelectionView* view = _view;
      const CGPoint point = [press locationInView:view];
      _anchorWord = wordAt(view, [view closestPositionToPoint:point]);
      if (!_anchorWord) {
        [self clear];
        return;
      }
      view.pressing = YES;
      [view becomeFirstResponder];
      view.selectedTextRange = _anchorWord;
      _loupe = [UITextLoupeSession beginLoupeSessionAtPoint:point fromSelectionWidgetView:nil inView:view];
      return;
    }
    case UIGestureRecognizerStateChanged: {
      PeachTextSelectionView* view = _view;
      if (!view) return;
      const CGPoint point = [press locationInView:view];
      if (UITextRange* word = wordAt(view, [view closestPositionToPoint:point])) {
        UITextPosition* start = [view comparePosition:word.start toPosition:_anchorWord.start] == NSOrderedAscending
          ? word.start : _anchorWord.start;
        UITextPosition* end = [view comparePosition:word.end toPosition:_anchorWord.end] == NSOrderedDescending
          ? word.end : _anchorWord.end;
        view.selectedTextRange = [view textRangeFromPosition:start toPosition:end];
      }
      [_loupe moveToPoint:point withCaretRect:[view caretRectForPosition:[view closestPositionToPoint:point]]
           trackingCaret:NO];
      return;
    }
    case UIGestureRecognizerStateEnded: {
      PeachTextSelectionView* view = _view;
      if (!view) return;
      view.pressing = NO;
      [_loupe invalidate];
      _loupe = nil;
      [view presentMenuAt:[press locationInView:view]];
      return;
    }
    default:
      [self clear];
      return;
  }
}

// lifted text stays ready for another press until its menu closes
- (void)clear {
  if (!_window) {
    [self end];
    return;
  }
  [_loupe invalidate];
  _loupe = nil;
  [_menu dismissMenu];
  _view.pressing = NO;
  [_view updateSelectionFrom:0 to:0];
}

- (void)mounted {
  PeachTextSelectionView* view = _view;
  if (!view || view.pressing) return;
  peach_core* core = self.runtime.core;
  std::string utf8;
  for (const Unit& unit : view->_units) {
    utf8.resize(peach_text_paragraph_text(core, unit.node, nullptr, 0));
    peach_text_paragraph_text(core, unit.node, utf8.data(), utf8.size());
    if (utf8.size() != unit.bytes.back() ||
        ![unit.text isEqualToString:[[NSString alloc] initWithBytes:utf8.data() length:utf8.size()
                                                           encoding:NSUTF8StringEncoding]]) {
      [self end];
      return;
    }
  }
  [self fitView];
  [view refreshSelection];
}

// ends after the current UIKit callback, which may still be reading the selection
- (void)selectionCollapsed {
  PeachTextSelectionView* view = _view;
  if (!view) return;
  __weak PeachTextSelection* weakSelf = self;
  dispatch_async(dispatch_get_main_queue(), ^{
    PeachTextSelection* selection = weakSelf;
    if (selection && selection->_view == view) [selection clear];
  });
}

- (void)end {
  [_loupe invalidate];
  _loupe = nil;
  _anchorWord = nil;
  [_dismissTap.view removeGestureRecognizer:_dismissTap];
  _dismissTap = nil;
  PeachTextSelectionView* view = _view;
  if (!view) return;
  _view = nil;
  _interaction = nil;
  _display = nil;
  _menu = nil;
  view.owner = nil;
  [view resignFirstResponder];
  [view removeFromSuperview];
  _window.hidden = YES;
  _window = nil;
  self.dismissMenu = nil;
}
@end
