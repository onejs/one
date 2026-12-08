#import "PeachRenderHighlights.h"
#import "PeachMount.h"
#import <QuartzCore/QuartzCore.h>
#include <algorithm>
#include <cmath>
#include <vector>

@interface PeachRenderHighlightsLayer : CALayer
@end

@implementation PeachRenderHighlightsLayer
- (CALayer*)hitTest:(CGPoint)point { return nil; }
@end

namespace {
constexpr size_t kMaxHighlights = 48;
constexpr CFTimeInterval kFadeSeconds = 0.4;

enum class Kind { Sync, Slow, Transition };

struct Highlight {
  peach_node node;
  Kind kind;
  double ms;
  NSString* label;
  // only the container rendered; children inside its box bailed out
  bool container;
};

CGRect visibleFrame(CALayer* layer, CALayer* root) {
  if (!layer || CGRectIsEmpty(layer.bounds)) return CGRectNull;
  CGRect frame = [root convertRect:layer.bounds fromLayer:layer];
  for (CALayer* ancestor = layer; ancestor; ancestor = ancestor.superlayer) {
    if (ancestor.hidden || ancestor.opacity == 0) return CGRectNull;
    if (ancestor == root) return CGRectIntersection(frame, root.bounds);
    if (ancestor.masksToBounds && ancestor != layer)
      frame = CGRectIntersection(frame, [root convertRect:ancestor.bounds fromLayer:ancestor]);
  }
  return CGRectNull;
}
}

@implementation PeachRenderHighlights {
  PeachRenderHighlightsLayer* _overlay;
  CABasicAnimation* _fade;
  std::vector<Highlight> _pending;
  CALayer* _flashes[kMaxHighlights];
  CATextLayer* _pills[kMaxHighlights];
  peach_node _nodes[kMaxHighlights];
  size_t _next;
}

- (BOOL)enqueue:(NSArray*)batch {
  const bool needsFrame = _pending.empty();
  const NSUInteger count = std::min<NSUInteger>(batch.count, kMaxHighlights);
  for (NSUInteger i = 0; i < count; ++i) {
    id row = batch[i];
    if (![row isKindOfClass:NSDictionary.class]) continue;
    id node = row[@"nodeId"];
    id ms = row[@"ms"];
    id kindValue = row[@"kind"];
    if (![node isKindOfClass:NSNumber.class] || ![ms isKindOfClass:NSNumber.class] ||
        ![kindValue isKindOfClass:NSString.class]) continue;
    const double handle = [node doubleValue];
    const double duration = [ms doubleValue];
    if (handle < 1 || handle > 9007199254740991.0 || handle != std::floor(handle) ||
        !std::isfinite(duration) || duration < 0) continue;

    Kind kind;
    if ([kindValue isEqualToString:@"sync"]) kind = Kind::Sync;
    else if ([kindValue isEqualToString:@"slow"]) kind = Kind::Slow;
    else if ([kindValue isEqualToString:@"transition"]) kind = Kind::Transition;
    else continue;

    id label = row[@"label"];
    id container = row[@"container"];
    Highlight highlight{static_cast<peach_node>(handle), kind, duration,
      [label isKindOfClass:NSString.class] && [label length] ? label : nil,
      [container isKindOfClass:NSNumber.class] && [container boolValue]};
    const auto existing = std::find_if(_pending.begin(), _pending.end(), [&](const Highlight& entry) {
      return entry.node == highlight.node;
    });
    if (existing != _pending.end()) *existing = highlight;
    else if (_pending.size() < kMaxHighlights) _pending.push_back(highlight);
  }
  return needsFrame && !_pending.empty();
}

- (void)presentInMount:(PeachMount*)mount {
  if (_pending.empty()) return;
  UIView* root = mount.rootView;
  const CGFloat scale = root.traitCollection.displayScale;
  if (scale <= 0 || CGRectIsEmpty(root.bounds)) return;

  [CATransaction begin];
  [CATransaction setDisableActions:YES];
  for (const auto& highlight : _pending) {
    CALayer* target = [mount renderLayerForNode:highlight.node];
    CGRect frame = visibleFrame(target, root.layer);
    if (CGRectIsEmpty(frame) || CGRectIsInfinite(frame)) continue;

    if (!_overlay) {
      _overlay = [PeachRenderHighlightsLayer layer];
      _overlay.masksToBounds = YES;
      _overlay.zPosition = 1000000;
      [root.layer addSublayer:_overlay];
      _fade = [CABasicAnimation animationWithKeyPath:@"opacity"];
      _fade.fromValue = @1;
      _fade.toValue = @0;
      _fade.duration = kFadeSeconds;
      _fade.timingFunction = [CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseIn];
    }
    _overlay.frame = root.bounds;
    frame = [_overlay convertRect:frame fromLayer:root.layer];
    const CGAffineTransform toPixels = CGAffineTransformMakeScale(scale, scale);
    frame = CGRectApplyAffineTransform(CGRectIntegral(CGRectApplyAffineTransform(frame, toPixels)),
      CGAffineTransformInvert(toPixels));

    const auto existing = std::find(std::begin(_nodes), std::end(_nodes), highlight.node);
    size_t index = existing - std::begin(_nodes);
    if (index == kMaxHighlights) {
      index = _next;
      _next = (_next + 1) % kMaxHighlights;
      _nodes[index] = highlight.node;
    }
    CALayer* flash = _flashes[index];
    if (!flash) {
      flash = _flashes[index] = [CALayer layer];
      flash.opacity = 0;
      [_overlay addSublayer:flash];
    }
    const bool sync = highlight.kind == Kind::Sync;
    const bool transition = highlight.kind == Kind::Transition;
    static UIColor* red = [UIColor colorWithRed:1 green:59.0 / 255 blue:48.0 / 255 alpha:1];
    static UIColor* amber = [UIColor colorWithRed:1 green:159.0 / 255 blue:10.0 / 255 alpha:1];
    static UIColor* blue = [UIColor colorWithRed:10.0 / 255 green:132.0 / 255 blue:1 alpha:1];
    UIColor* color = sync ? red : transition ? blue : amber;
    flash.frame = frame;
    flash.borderColor = (highlight.container ? [color colorWithAlphaComponent:0.5] : color).CGColor;
    flash.borderWidth = highlight.container ? 1 : sync ? 2 : transition ? 1 : 1.5;
    flash.backgroundColor =
      sync && !highlight.container ? [color colorWithAlphaComponent:0.12].CGColor : nil;

    CATextLayer* pill = _pills[index];
    pill.hidden = transition;
    if (!transition) {
      UIFont* font = [UIFont monospacedDigitSystemFontOfSize:10 weight:UIFontWeightSemibold];
      if (!pill) {
        pill = _pills[index] = [CATextLayer layer];
        pill.alignmentMode = kCAAlignmentCenter;
        pill.truncationMode = kCATruncationEnd;
        pill.cornerRadius = 4;
        [flash addSublayer:pill];
      }
      NSString* timing = [NSString stringWithFormat:@"%.1fms%@", highlight.ms, sync ? @" SYNC" : @""];
      NSString* title = highlight.label ? [NSString stringWithFormat:@"%@ %@", highlight.label, timing] : timing;
      NSDictionary* attributes = @{NSFontAttributeName: font,
        NSForegroundColorAttributeName: sync ? UIColor.whiteColor : UIColor.blackColor};
      const CGFloat width = ceil([title sizeWithAttributes:attributes].width) + 10;
      const CGFloat x = std::max<CGFloat>(0, std::min(frame.origin.x + 2, CGRectGetWidth(_overlay.bounds) - width));
      const CGFloat y = frame.origin.y >= 16 ? -16 : 2;
      pill.frame = CGRectMake(x - frame.origin.x, y, std::min(width, CGRectGetWidth(_overlay.bounds)), 15);
      pill.contentsScale = scale;
      pill.string = [[NSAttributedString alloc] initWithString:title attributes:attributes];
      pill.backgroundColor = color.CGColor;
    }
    [flash addAnimation:_fade forKey:@"fade"];
  }
  [CATransaction commit];
  _pending.clear();
}

- (void)dealloc { [_overlay removeFromSuperlayer]; }
@end
