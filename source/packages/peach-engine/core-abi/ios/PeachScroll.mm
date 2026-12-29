#import "PeachScroll.h"
#import "PeachAccessibility.h"
#import "PeachDiagnostics.h"
#import "PeachGestures.h"
#import "PeachImage.h"
#import "PeachText.h"
#include "../core/core.h"
#include "../peach_core_list.h"
#include "../peach_core_mount.h"
#include "../peach_core_value.h"
#include "../input/host_scroll.h"
#include "../value/values.h"
#include "../../native/composite/layer_tree.h"
#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>
using namespace peach_composite;

@implementation PeachScrollView {
  peach_core* _core;
  peach_surface _surface;
  peach_node _node;
  BOOL _horizontal, _snapToStart, _snapToEnd, _disableIntervalMomentum, _dragging, _mounting, _reportScheduled;
  double _snapInterval;
  peach_snap_alignment _snapAlignment;
  std::vector<double> _snapOffsets;
  CGPoint _last, _cssOffset, _dragEndVelocity;
  CGPoint _cssDragStart;
  uint32_t _cssAxes;
  BOOL _css;
  BOOL _userDecelerating, _programmaticAnimation, _settingOffset, _settingInset, _layoutAnimation;
  CFTimeInterval _lastTime;
  NSUInteger _continuousScrollTicks;
  double _lastTravel;
  CFTimeInterval _lastScrollEventTime;
  CFTimeInterval _scrollEventInterval;
  peach_event _pendingScrollMove;
  NSTimer* _scrollEventTimer;
  CGPoint _appliedContentShift, _reportedContentOffset;
  UIEdgeInsets _authoredInset, _safeAreaCorrection, _contentPadding;
  NSDictionary* _options;
  BOOL _paddingScheduled, _adjustingSafeArea, _mounted, _startedAtEnd, _hasScrolled;
  CGFloat _adjustedLeadingInset;
  std::optional<CGPoint> _initialOffset;
  BOOL _initialScrollToEnd;
  // the reader's exact place beside the whole pixel shown during an end seek
  BOOL _seeking;
  double _seekPosition, _seekShown;
  CGPoint _velocity;
  double _dragStart, _dragTravel;
  BOOL _peachAccessibilityElementsHidden;
  BOOL _resizingContent;
  CGSize _lastSafeAreaLayoutSize;
  BOOL _gestureHoldX, _gestureHoldY;
  CGFloat _gestureHoldTargetX, _gestureHoldTargetY;
}

- (instancetype)initWithCore:(peach_core*)core surface:(peach_surface)surface node:(peach_node)node {
  self = [super initWithFrame:CGRectZero];
  if (self) {
    _peachHit = PEACH_MOUNT_HIT_SELF | PEACH_MOUNT_HIT_CHILDREN;
    _core = core;
    _surface = surface;
    _node = node;
    // insets are opt in as in react native. a css overflow scroller keeps uikit's
    // content touch delay, so a drag that starts first never reaches its content
    self.contentInsetAdjustmentBehavior = UIScrollViewContentInsetAdjustmentNever;
    self.semanticContentAttribute = UISemanticContentAttributeForceLeftToRight;
    self.delegate = self;
  }
  return self;
}
- (void)didMoveToWindow {
  [super didMoveToWindow];
  if (self.window) PeachNotifyContentScrollView(self);
}
- (void)willMoveToSuperview:(UIView*)newSuperview {
  [super willMoveToSuperview:newSuperview];
  PeachNotifyContentScrollViewOnDetach(self, newSuperview);
}
- (UIView*)hitTest:(CGPoint)point withEvent:(UIEvent*)event {
  if (_css && !PeachCSSViewportContainsPoint(self, point)) return nil;
  return PeachHitTest(self, _peachHit, point, event);
}
- (BOOL)peachAccessibilityElementsHidden { return _peachAccessibilityElementsHidden; }
- (BOOL)cssScroll { return _css; }
- (BOOL)isActivelyScrolling {
  return self.dragging || self.decelerating ||
      (!_programmaticAnimation && !_settingOffset && _continuousScrollTicks >= 2 &&
       _lastTime > 0 && (CACurrentMediaTime() - _lastTime) < 0.05);
}
- (BOOL)gestureRecognizerShouldBegin:(UIGestureRecognizer*)recognizer {
  if (![super gestureRecognizerShouldBegin:recognizer]) return NO;
  if (recognizer != self.panGestureRecognizer) return YES;

  const CGPoint translation = [self.panGestureRecognizer translationInView:self];
  const CGPoint motion = CGPointEqualToPoint(translation, CGPointZero)
    ? [self.panGestureRecognizer velocityInView:self] : translation;
  namespace action = peach::input::touch_action;
  const uint8_t direction = action::pan_direction(motion.x, motion.y);
  const peach_core_impl::SurfaceScope scope(_core, _surface);
  const int slot = peach_core_impl::slotOf(_core, _node);
  // uikit owns every other rule of a scroll view that is not a css overflow box
  if (!_css) return !scope || slot < 0 || _core->active->input->allows_scroll_pan(slot, direction, true);
  const BOOL horizontal = (direction & action::kPanX) != 0;
  if (!(_cssAxes & (horizontal ? kScrollCssUserX : kScrollCssUserY))) return NO;
  const BOOL towardEnd = (direction & (action::kPanRight | action::kPanDown)) != 0;
  const UIEdgeInsets inset = self.adjustedContentInset;
  const CGSize viewport = self.bounds.size, content = self.contentSize;
  const CGFloat min = horizontal ? -inset.left : -inset.top;
  const CGFloat max = horizontal ? content.width - viewport.width + inset.right
                                 : content.height - viewport.height + inset.bottom;
  const CGFloat offset = horizontal ? self.contentOffset.x : self.contentOffset.y;
  const BOOL canScroll = max > min && (towardEnd ? offset < max : offset > min);
  if (!canScroll && !(_cssAxes & (horizontal ? kScrollCssBounceX : kScrollCssBounceY))) return NO;
  return scope && slot >= 0 && _core->active->input->allows_scroll_pan(slot, direction, canScroll);
}
- (void)setAccessibilityElementsHidden:(BOOL)hidden {
  _peachAccessibilityElementsHidden = hidden;
  [super setAccessibilityElementsHidden:hidden];
}
- (id)accessibilityContainer { return PeachAccessibilityContainer(self, super.accessibilityContainer); }
- (NSArray*)accessibilityElements {
  return super.accessibilityElements ?: PeachAccessibilityChildren(self);
}

- (BOOL)touchesShouldCancelInContentView:(UIView*)view {
  return ![_options[@"usesNativeTouchCancellation"] boolValue] ||
    [super touchesShouldCancelInContentView:view];
}
// the touches go straight to the input root: once the pan fails, uikit stops passing a scroll
// view's touches on through the plain views between them
- (void)touchesBegan:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
  [self endSeek];
  [super touchesBegan:touches withEvent:event];
  [PeachInputRootOf(self) touchesBegan:touches withEvent:event];
}
- (void)touchesMoved:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
  [super touchesMoved:touches withEvent:event];
  [PeachInputRootOf(self) touchesMoved:touches withEvent:event];
}
- (void)touchesEnded:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
  [super touchesEnded:touches withEvent:event];
  [PeachInputRootOf(self) touchesEnded:touches withEvent:event];
}
- (void)touchesCancelled:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
  [super touchesCancelled:touches withEvent:event];
  [PeachInputRootOf(self) touchesCancelled:touches withEvent:event];
}
- (BOOL)adjustsKeyboardInsets {
  return !_horizontal && [_options[@"automaticallyAdjustKeyboardInsets"] boolValue];
}

- (BOOL)clipsProgrammaticScroll {
  return _css && !self.scrollEnabled;
}

- (void)setContentInset:(UIEdgeInsets)inset {
  const BOOL changed = !UIEdgeInsetsEqualToEdgeInsets(self.contentInset, inset);
  const BOOL settingInset = std::exchange(_settingInset, YES);
  [super setContentInset:inset];
  _settingInset = settingInset;
  if (changed && self.onInsetsChanged) self.onInsetsChanged(_node, inset);
}

- (void)setKeyboardInset:(CGFloat)inset {
  const CGFloat delta = inset - _keyboardInset;
  if (delta == 0) return;
  const UIEdgeInsets adjusted = self.adjustedContentInset;
  const CGFloat contentEnd = self.contentSize.height - self.bounds.size.height + adjusted.bottom;
  const CGFloat previousEnd = MAX(-adjusted.top, contentEnd);
  const BOOL followsEnd = !_horizontal && !self.isTracking && !self.isDragging &&
    !self.isDecelerating && !_userDecelerating && !_programmaticAnimation && !_layoutAnimation &&
    std::abs(self.contentOffset.y - previousEnd) <= 1;
  _keyboardInset = inset;
  {
    const peach_core_impl::SurfaceScope scope(_core, _surface);
    const int slot = peach_core_impl::slotOf(_core, _node);
    if (scope && slot >= 0) {
      if (inset) _core->active->scrollKeyboardInsets[slot] = inset;
      else _core->active->scrollKeyboardInsets.erase(slot);
    }
  }
  const BOOL settingInset = std::exchange(_settingInset, YES);
  UIEdgeInsets content = self.contentInset, indicators = self.verticalScrollIndicatorInsets;
  content.bottom += delta; indicators.bottom += delta;
  self.contentInset = content;
  self.verticalScrollIndicatorInsets = indicators;
  if (followsEnd) {
    const UIEdgeInsets next = self.adjustedContentInset;
    const CGPoint offset = self.contentOffset;
    const CGFloat end = MAX(-next.top, self.contentSize.height - self.bounds.size.height + next.bottom);
    if (end != offset.y) {
      _last.y += end - offset.y;
      self.contentOffset = CGPointMake(offset.x, end);
    }
  }
  _settingInset = settingInset;
}

- (void)applyIndicatorInsets:(const std::vector<double>&)values {
  const NSDictionary* authored = _options[@"scrollIndicatorInsets"];
  const double* padding = values.empty() ? nullptr : values.data() + kScrollIndicatorInset;
  UIEdgeInsets inset = UIEdgeInsetsMake(
    [authored[@"top"] doubleValue] + (padding ? padding[0] : 0),
    [authored[@"left"] doubleValue] + (padding ? padding[1] : 0),
    [authored[@"bottom"] doubleValue] + (padding ? padding[2] : 0),
    [authored[@"right"] doubleValue] + (padding ? padding[3] : 0));
  if (!UIEdgeInsetsEqualToEdgeInsets(self.horizontalScrollIndicatorInsets, inset))
    self.horizontalScrollIndicatorInsets = inset;
  inset.bottom += _keyboardInset;
  if (!UIEdgeInsetsEqualToEdgeInsets(self.verticalScrollIndicatorInsets, inset))
    self.verticalScrollIndicatorInsets = inset;
}

- (void)updateSafeAreaPadding {
  if (_adjustingSafeArea) return;
  const auto behavior = self.contentInsetAdjustmentBehavior;
  const BOOL padsCrossAxis = behavior == UIScrollViewContentInsetAdjustmentAutomatic ||
    behavior == UIScrollViewContentInsetAdjustmentAlways;
  if (behavior == UIScrollViewContentInsetAdjustmentNever &&
      UIEdgeInsetsEqualToEdgeInsets(_safeAreaCorrection, UIEdgeInsetsZero) &&
      UIEdgeInsetsEqualToEdgeInsets(_contentPadding, UIEdgeInsetsZero)) return;
  const UIEdgeInsets adjusted = self.adjustedContentInset, current = self.contentInset;
  const UIEdgeInsets safe = self.safeAreaInsets;
  const UIEdgeInsets system = UIEdgeInsetsMake(adjusted.top - current.top, adjusted.left - current.left,
    adjusted.bottom - current.bottom, adjusted.right - current.right);
  UIEdgeInsets correction = UIEdgeInsetsZero;
  UIEdgeInsets padding = UIEdgeInsetsZero;
  if (padsCrossAxis)
    correction = _horizontal ? UIEdgeInsetsMake(system.top, 0, system.bottom, 0)
                             : UIEdgeInsetsMake(0, system.left, 0, system.right);
  if (behavior != UIScrollViewContentInsetAdjustmentNever)
    padding = _horizontal ? UIEdgeInsetsMake(padsCrossAxis ? safe.top : 0, -system.left,
                                             padsCrossAxis ? safe.bottom : 0, -system.right)
                          : UIEdgeInsetsMake(-system.top, padsCrossAxis ? safe.left : 0,
                                             -system.bottom, padsCrossAxis ? safe.right : 0);

  const UIEdgeInsets prior = _safeAreaCorrection;
  if (!UIEdgeInsetsEqualToEdgeInsets(prior, correction)) {
    // contentInset can synchronously notify us; record only our contribution first.
    _safeAreaCorrection = correction;
    _adjustingSafeArea = YES;
    self.contentInset = UIEdgeInsetsMake(current.top + (prior.top - correction.top),
      current.left + (prior.left - correction.left), current.bottom + (prior.bottom - correction.bottom),
      current.right + (prior.right - correction.right));
    CGPoint offset = self.contentOffset;
    if (_horizontal && offset.y <= -adjusted.top) offset.y = -self.adjustedContentInset.top;
    if (!_horizontal && offset.x <= -adjusted.left) offset.x = -self.adjustedContentInset.left;
    if (!CGPointEqualToPoint(offset, self.contentOffset)) self.contentOffset = offset;
    _adjustingSafeArea = NO;
  }

  const CGFloat scale = self.window.screen.scale ?: 1;
  padding = UIEdgeInsetsMake(std::round(padding.top * scale) / scale,
    std::round(padding.left * scale) / scale, std::round(padding.bottom * scale) / scale,
    std::round(padding.right * scale) / scale);
  if (UIEdgeInsetsEqualToEdgeInsets(_contentPadding, padding)) return;
  _contentPadding = padding;
  if (_paddingScheduled) return;
  _paddingScheduled = YES;
  __weak PeachScrollView* weakSelf = self;
  dispatch_async(dispatch_get_main_queue(), ^{
    PeachScrollView* owner = weakSelf;
    if (!owner) return;
    owner->_paddingScheduled = NO;
    const auto inset = owner->_contentPadding;
    const float edges[] = {float(inset.top), float(inset.right), float(inset.bottom), float(inset.left)};
    peach_mount_scroll_content_padding(owner->_core, owner->_node, edges);
  });
}

- (void)safeAreaInsetsDidChange {
  [super safeAreaInsetsDidChange];
  if (!_mounting) [self updateSafeAreaPadding];
}

- (void)adjustedContentInsetDidChange {
  [super adjustedContentInsetDidChange];
  const CGFloat previous = _adjustedLeadingInset;
  const UIEdgeInsets adjusted = self.adjustedContentInset;
  const CGFloat current = _horizontal ? adjusted.left : adjusted.top;
  _adjustedLeadingInset = current;
  if (!_mounting && _mounted && !_css && previous != current &&
      !_dragging && !_userDecelerating && !_programmaticAnimation && !_startedAtEnd &&
      !self.isTracking && ![_options[@"startsAtEnd"] boolValue]) {
    const CGFloat offset = _horizontal ? self.contentOffset.x : self.contentOffset.y;
    if (!_hasScrolled || std::abs(offset + previous) < 1.0) {
      self.contentOffset = _horizontal ? CGPointMake(-current, self.contentOffset.y)
                                       : CGPointMake(self.contentOffset.x, -current);
    }
  }
  if (!_mounting) [self updateSafeAreaPadding];
}

- (void)setContentSize:(CGSize)size {
  const BOOL resizing = std::exchange(_resizingContent, PeachScrollKeepsOffsetOnResize(self));
  [super setContentSize:size];
  _resizingContent = resizing;
}

- (void)setContentOffset:(CGPoint)offset {
  if (!_resizingContent) [super setContentOffset:offset];
}

- (void)layoutSubviews {
  [super layoutSubviews];
  CALayer* mask = _css ? self.layer.mask : nil;
  if (mask && !CGRectEqualToRect(mask.frame, self.bounds)) {
    PeachDisableActionsScope noActions;
    mask.frame = self.bounds;
  }
  if (!_mounting && !CGSizeEqualToSize(_lastSafeAreaLayoutSize, self.bounds.size)) {
    _lastSafeAreaLayoutSize = self.bounds.size;
    [self updateSafeAreaPadding];
  }
}

- (CGPoint)takeContentShift:(const std::vector<double>&)values {
  const CGPoint shift = values.empty() ? CGPointZero
    : CGPointMake(values[kScrollContentShiftX], values[kScrollContentShiftY]);
  // record the shift before changing contentOffset, which can call scrollViewDidScroll synchronously.
  const CGPoint previous = std::exchange(_appliedContentShift, shift);
  return CGPointMake(shift.x - previous.x, shift.y - previous.y);
}

- (BOOL)mount:(CGRect)frame values:(const std::vector<double>&)values offset:(CGPoint)offset
      options:(NSDictionary*)options {
  _mounting = YES;
  // uikit positions its edge effect above the content when applying the first offset.
  const BOOL deferInitialPosition = !_mounted && options[@"edgeEffects"] != nil;
  const auto flags = uint32_t(values[kScrollFlags]);
  _horizontal = flags & kScrollHorizontal;
  const UIEdgeInsets authored = UIEdgeInsetsMake(values[kScrollContentInset], values[kScrollContentInset + 1],
    values[kScrollContentInset + 2], values[kScrollContentInset + 3]);
  const UIEdgeInsets previous = _authoredInset;
  // uikit can clamp the offset as soon as the frame grows.
  const CGPoint nativeOffset = self.contentOffset;
  const UIEdgeInsets priorAdjusted = self.adjustedContentInset;
  if (!CGRectEqualToRect(self.frame, frame)) self.frame = frame;
  if (options != _options) {
    const auto insetAdjustment =
      static_cast<UIScrollViewContentInsetAdjustmentBehavior>([options[@"insetAdjustment"] integerValue]);
    if (self.contentInsetAdjustmentBehavior != insetAdjustment)
      self.contentInsetAdjustmentBehavior = insetAdjustment;
  }
  const CGPoint contentShift = [self takeContentShift:values];
  const double correction = _horizontal ? contentShift.x : contentShift.y;
  const BOOL alwaysBounce = std::isnan(values[kScrollAlwaysBounce]) ? !_horizontal : values[kScrollAlwaysBounce] == 1;
  const CGSize content = CGSizeMake(values[kScrollContentWidth], values[kScrollContentHeight]);
  if (!CGSizeEqualToSize(self.contentSize, content)) self.contentSize = content;
  if (!UIEdgeInsetsEqualToEdgeInsets(authored, previous)) {
    _authoredInset = authored;
    const auto current = self.contentInset;
    self.contentInset = UIEdgeInsetsMake(current.top + (authored.top - previous.top),
      current.left + (authored.left - previous.left), current.bottom + (authored.bottom - previous.bottom),
      current.right + (authored.right - previous.right));
  }
  const UIEdgeInsets adjusted = self.adjustedContentInset;
  _adjustedLeadingInset = _horizontal ? adjusted.left : adjusted.top;
  const BOOL leadingChanged = _horizontal
    ? (authored.left != previous.left || adjusted.left != priorAdjusted.left)
    : (authored.top != previous.top || adjusted.top != priorAdjusted.top);
  BOOL followStart = NO;
  if (!_mounted) {
    followStart = _horizontal ? (offset.x == 0 && adjusted.left != 0) : (offset.y == 0 && adjusted.top != 0);
  } else if (leadingChanged && !_dragging && !_userDecelerating && !_programmaticAnimation) {
    const CGFloat distanceFromStart = _horizontal ? nativeOffset.x + priorAdjusted.left : nativeOffset.y + priorAdjusted.top;
    followStart = std::abs(distanceFromStart) < 1.0 ||
      (!_hasScrolled && !_startedAtEnd && ![options[@"startsAtEnd"] boolValue]);
  }
  // uikit can report another drag position before the core's anchor shift mounts.
  if (_mounted) {
    offset = _horizontal ? CGPointMake(nativeOffset.x + correction, nativeOffset.y)
                         : CGPointMake(nativeOffset.x, nativeOffset.y + correction);
  }
  if (followStart) {
    offset = self.contentOffset;
    if (_horizontal) offset.x = -adjusted.left;
    else offset.y = -adjusted.top;
  }
  if ((!_mounted || correction != 0 || followStart) && !CGPointEqualToPoint(self.contentOffset, offset)) {
    if (correction != 0 && !followStart) {
      if (_horizontal) _last.x += correction;
      else _last.y += correction;
    }
    if (deferInitialPosition) _initialOffset = offset;
    else self.contentOffset = offset;
  }
  if (_mounted && correction != 0 && !followStart) {
    NSNumber* threshold = options[@"maintainVisibleContentPosition"][@"autoscrollToTopThreshold"];
    if (threshold && (_horizontal ? nativeOffset.x : nativeOffset.y) <= threshold.doubleValue) {
      CGPoint start = self.contentOffset;
      if (_horizontal) start.x = 0;
      else start.y = 0;
      _layoutAnimation = !CGPointEqualToPoint(self.contentOffset, start);
      [self setContentOffset:start animated:_layoutAnimation];
    }
  }
  _mounted = YES;
  if (options != _options) {
    id nextEdge = options[@"edgeEffects"];
    id prevEdge = _options[@"edgeEffects"];
    if (nextEdge != prevEdge && ![nextEdge isEqual:prevEdge])
      PeachApplyScrollEdgeEffects(self, nextEdge);
    _options = options;
    const id throttle = options[@"scrollEventThrottle"];
    const double milliseconds = [throttle isKindOfClass:NSNumber.class] ? [throttle doubleValue] : 0;
    _scrollEventInterval = milliseconds > 0 && std::isfinite(milliseconds) ? milliseconds / 1000 : 0;
    if (!self.adjustsKeyboardInsets && _keyboardInset) self.keyboardInset = 0;
    const auto dismissMode = static_cast<UIScrollViewKeyboardDismissMode>([options[@"keyboardDismissMode"] integerValue]);
    if (self.keyboardDismissMode != dismissMode) self.keyboardDismissMode = dismissMode;
    const BOOL scrollsToTop = ![options[@"scrollsToTop"] isEqual:@NO];
    if (self.scrollsToTop != scrollsToTop) self.scrollsToTop = scrollsToTop;
    const BOOL showsHorizontal = ![options[@"showsHorizontalScrollIndicator"] isEqual:@NO];
    if (self.showsHorizontalScrollIndicator != showsHorizontal)
      self.showsHorizontalScrollIndicator = showsHorizontal;
    const BOOL showsVertical = ![options[@"showsVerticalScrollIndicator"] isEqual:@NO];
    if (self.showsVerticalScrollIndicator != showsVertical)
      self.showsVerticalScrollIndicator = showsVertical;
    const BOOL autoIndicatorInsets = ![options[@"automaticallyAdjustsScrollIndicatorInsets"] isEqual:@NO];
    if (self.automaticallyAdjustsScrollIndicatorInsets != autoIndicatorInsets)
      self.automaticallyAdjustsScrollIndicatorInsets = autoIndicatorInsets;
    const auto indicatorStyle = static_cast<UIScrollViewIndicatorStyle>([options[@"indicatorStyle"] integerValue]);
    if (self.indicatorStyle != indicatorStyle) self.indicatorStyle = indicatorStyle;
  }
  [self applyIndicatorInsets:values];
  const BOOL bounces = (flags & kScrollBounces) != 0;
  if (self.bounces != bounces) self.bounces = bounces;
  const BOOL alwaysBounceV = !_horizontal && alwaysBounce;
  if (self.alwaysBounceVertical != alwaysBounceV) self.alwaysBounceVertical = alwaysBounceV;
  const BOOL alwaysBounceH = _horizontal && alwaysBounce;
  if (self.alwaysBounceHorizontal != alwaysBounceH) self.alwaysBounceHorizontal = alwaysBounceH;
  const BOOL paging = (flags & kScrollPagingEnabled) != 0;
  if (self.pagingEnabled != paging) self.pagingEnabled = paging;
  const BOOL directionalLock = (flags & kScrollDirectionalLockEnabled) != 0;
  if (self.directionalLockEnabled != directionalLock) self.directionalLockEnabled = directionalLock;
  const BOOL scrollEnabled = (flags & kScrollEnabled) != 0;
  if (self.scrollEnabled != scrollEnabled) self.scrollEnabled = scrollEnabled;
  const UIScrollViewDecelerationRate decel = values[kScrollDecelerationKind] == PEACH_DECELERATION_FAST
    ? UIScrollViewDecelerationRateFast
    : values[kScrollDecelerationKind] == PEACH_DECELERATION_RATE ? values[kScrollDecelerationRate] : UIScrollViewDecelerationRateNormal;
  if (self.decelerationRate != decel) self.decelerationRate = decel;
  _snapToStart = flags & kScrollSnapToStart;
  _snapToEnd = flags & kScrollSnapToEnd;
  _disableIntervalMomentum = flags & kScrollDisableIntervalMomentum;
  _snapInterval = values[kScrollSnapToInterval];
  _snapAlignment = static_cast<peach_snap_alignment>(values[kScrollSnapToAlignment]);
  _snapOffsets.assign(values.begin() + kScrollValues, values.end());
  [self updateSafeAreaPadding];
  if (!_startedAtEnd && [options[@"startsAtEnd"] boolValue] &&
      (_horizontal ? content.width > 0 && frame.size.width > 0 : content.height > 0 && frame.size.height > 0)) {
    _startedAtEnd = YES;
    if (deferInitialPosition) _initialScrollToEnd = YES;
    else [self scrollToEnd:NO];
  }
  _mounting = NO;
  return _initialOffset.has_value() || _initialScrollToEnd || _reportScheduled;
}

- (void)finishInitialMount {
  _mounting = YES;
  if (const auto offset = std::exchange(_initialOffset, std::nullopt)) self.contentOffset = *offset;
  if (std::exchange(_initialScrollToEnd, NO)) [self scrollToEnd:NO];
  _mounting = NO;
}

- (void)flushPendingScrollReport {
  if (!_reportScheduled) return;
  _reportScheduled = NO;
  _last = self.contentOffset;
  [self report:PEACH_SCROLL_MOVED velocity:CGPointZero source:PEACH_SCROLL_LAYOUT];
  if (self.onScrollBackdrop) self.onScrollBackdrop();
  if (self.onScrollMotion && peach_core_impl::valuesObserveScroll(_core, _node))
    self.onScrollMotion();
}

- (void)mountCSS:(CGRect)frame values:(const std::vector<double>&)values offset:(CGPoint)offset {
  _mounting = YES;
  if (!CGRectEqualToRect(self.frame, frame)) self.frame = frame;
  if (!_css) self.clipsToBounds = NO;
  _css = YES;
  _cssAxes = values.empty() ? 0 : uint32_t(values[kScrollFlags]);
  _cssOffset = offset;
  self.scrollEnabled = (_cssAxes & kScrollEnabled) != 0;
  _peachHit = PEACH_MOUNT_HIT_CHILDREN | (self.scrollEnabled ? PEACH_MOUNT_HIT_SELF : 0);
  const BOOL showsIndicators = !(_cssAxes & kScrollCssHideIndicators);
  self.showsHorizontalScrollIndicator = showsIndicators && (_cssAxes & kScrollCssUserX);
  self.showsVerticalScrollIndicator = showsIndicators && (_cssAxes & kScrollCssUserY);
  [self applyIndicatorInsets:values];
  self.bouncesHorizontally = (_cssAxes & kScrollCssBounceX) != 0;
  self.bouncesVertically = (_cssAxes & kScrollCssBounceY) != 0;
  const CGSize size = values.empty() ? frame.size : CGSizeMake(
    std::max(frame.size.width, values[kScrollContentWidth]),
    std::max(frame.size.height, values[kScrollContentHeight]));
  const CGPoint correction = [self takeContentShift:values];
  if (!CGSizeEqualToSize(self.contentSize, size)) self.contentSize = size;
  // css scrollLeft in rtl ranges from -overflow to zero. shift both ends together.
  const CGFloat overflow = (_cssAxes & kScrollRtl) ? size.width - frame.size.width : 0;
  UIEdgeInsets inset = self.contentInset;
  if (inset.left != overflow || inset.right != -overflow) {
    inset.left = overflow;
    inset.right = -overflow;
    self.contentInset = inset;
  }
  if (!CGPointEqualToPoint(self.contentOffset, offset)) {
    _last.x += correction.x;
    _last.y += correction.y;
    _cssDragStart.x += correction.x;
    _cssDragStart.y += correction.y;
    _programmaticAnimation = NO;
    self.contentOffset = offset;
  }
  _mounting = NO;
}

- (void)flushScrollMove {
  [_scrollEventTimer invalidate];
  _scrollEventTimer = nil;
  if (!_pendingScrollMove.node) return;
  const peach_event move = std::exchange(_pendingScrollMove, {});
  _lastScrollEventTime = CACurrentMediaTime();
  peach_core_impl::publishHostScrollMove(_core, move);
}

- (void)report:(peach_scroll_phase)phase velocity:(CGPoint)velocity source:(peach_scroll_source)source {
  if (phase != PEACH_SCROLL_MOVED) {
    [self flushScrollMove];
    _lastScrollEventTime = 0;
    PeachDiagnosticScroll(_core, _node, phase);
  }
  const CGPoint offset = self.contentOffset;
  const CFTimeInterval now = CACurrentMediaTime();
  const CGPoint previous = std::exchange(_reportedContentOffset, offset);
  if (_css && phase == PEACH_SCROLL_MOVED && source == PEACH_SCROLL_USER) {
    const double dx = offset.x - previous.x;
    const double dy = offset.y - previous.y;
    PeachDiagnosticScrollStep(self, std::abs(dx) > std::abs(dy) ? dx : dy);
  }
  const peach_core_impl::HostScrollProjection projection{
    {_appliedContentShift.x, _appliedContentShift.y}, !CGPointEqualToPoint(previous, offset)
  };
  const auto* activeProjection = _css || !_mounted ? nullptr : &projection;
  if (phase != PEACH_SCROLL_MOVED || _css || _scrollEventInterval == 0) {
    if (_pendingScrollMove.node) [self flushScrollMove];
    peach_core_impl::reportHostScroll(_core, _surface, _node, phase, offset.x, offset.y,
                                    velocity.x, velocity.y, now * 1000, source, nullptr, activeProjection);
    return;
  }

  // keep native list windows and scroll-bound values current on every report
  peach_event move{};
  peach_core_impl::reportHostScroll(_core, _surface, _node, phase, offset.x, offset.y,
                                  velocity.x, velocity.y, now * 1000, source, &move, activeProjection);
  if (move.node) _pendingScrollMove = move;
  const CFTimeInterval remaining = _scrollEventInterval - (now - _lastScrollEventTime);
  if (remaining <= 0 || source == PEACH_SCROLL_LAYOUT) {
    [self flushScrollMove];
  } else if (move.node && !_scrollEventTimer) {
    __weak PeachScrollView* weakSelf = self;
    _scrollEventTimer = [NSTimer timerWithTimeInterval:remaining repeats:NO block:^(NSTimer*) {
      [weakSelf flushScrollMove];
    }];
    [NSRunLoop.mainRunLoop addTimer:_scrollEventTimer forMode:NSRunLoopCommonModes];
  }
}

- (void)scrollViewDidScroll:(UIScrollView*)scrollView {
  // the core takes no writes while the mount reads it
  if (_mounting) {
    if (_reportScheduled) return;
    _reportScheduled = YES;
    __weak PeachScrollView* weakSelf = self;
    dispatch_async(dispatch_get_main_queue(), ^{
      PeachScrollView* owner = weakSelf;
      if (!owner || !owner->_reportScheduled) return;
      owner->_reportScheduled = NO;
      owner->_last = owner.contentOffset;
      [owner report:PEACH_SCROLL_MOVED velocity:CGPointZero source:PEACH_SCROLL_LAYOUT];
      if (owner.onScrollBackdrop) owner.onScrollBackdrop();
      if (owner.onScrollMotion && peach_core_impl::valuesObserveScroll(owner->_core, owner->_node))
        owner.onScrollMotion();
    });
    return;
  }
  const PeachStallPhaseScope scrollPhase(PeachStallPhase::Scroll);
  _reportScheduled = NO;
  const auto source = _settingInset || _adjustingSafeArea || _layoutAnimation ? PEACH_SCROLL_LAYOUT :
    !_settingOffset && !_programmaticAnimation && (self.isDragging || self.isTracking || _userDecelerating)
      ? PEACH_SCROLL_USER : PEACH_SCROLL_PROGRAMMATIC;
  if (_css) {
    CGPoint offset = self.contentOffset;
    if (!_programmaticAnimation && !(_cssAxes & kScrollCssUserX)) offset.x = _cssOffset.x;
    if (!_programmaticAnimation && !(_cssAxes & kScrollCssUserY)) offset.y = _cssOffset.y;
    if (!CGPointEqualToPoint(self.contentOffset, offset)) {
      _mounting = YES;
      self.contentOffset = offset;
      _mounting = NO;
      _reportScheduled = NO;
    }
    [self report:PEACH_SCROLL_MOVED velocity:CGPointZero source:source];
    if (self.onScrollBackdrop) self.onScrollBackdrop();
    if (self.onScrollMotion && peach_core_impl::valuesObserveScroll(_core, _node)) self.onScrollMotion();
    return;
  }
  const CFTimeInterval now = CACurrentMediaTime();
  const CGPoint offset = self.contentOffset;
  const double travel = _horizontal ? offset.x - _last.x : offset.y - _last.y;
  const double viewport = _horizontal ? self.bounds.size.width : self.bounds.size.height;
  if (travel != 0 && _lastTime > 0 && (now - _lastTime) < 0.05 &&
      (_lastTravel == 0 || (travel > 0) == (_lastTravel > 0))) {
    if (_continuousScrollTicks < 8) ++_continuousScrollTicks;
  } else if (travel != 0) {
    _continuousScrollTicks = 1;
  }
  if (travel != 0) {
    _lastTravel = travel;
    if (source != PEACH_SCROLL_LAYOUT && (_dragging || _userDecelerating || _continuousScrollTicks >= 2))
      PeachImageNoteScrollActivity();
  }
  PeachDiagnosticScrollStep(self, travel);
  CGPoint velocity = CGPointZero;
  if (_dragging) {
    const CGPoint pan = [self.panGestureRecognizer velocityInView:self];
    velocity = CGPointMake(-pan.x, -pan.y);
  } else if (_lastTime > 0 && now > _lastTime) {
    const NSInteger refreshRate = self.window.windowScene.screen.maximumFramesPerSecond;
    // a delayed display update can deliver consecutive offsets in one refresh.
    const double elapsed = std::max(now - _lastTime, refreshRate > 0 ? 1.0 / refreshRate : 0.0);
    velocity = CGPointMake((offset.x - _last.x) / elapsed, (offset.y - _last.y) / elapsed);
  }
  _last = offset;
  _lastTime = now;
  _velocity = velocity;
  [self report:PEACH_SCROLL_MOVED velocity:velocity source:source];
  if (self.onScrollBackdrop) self.onScrollBackdrop();
  if (self.onScrollMotion && peach_core_impl::valuesObserveScroll(_core, _node)) self.onScrollMotion();
  if (self.onScrollJump && viewport > 0 && std::abs(travel) >= viewport &&
      peach_list_scroll_needs_refill(_core, _node)) self.onScrollJump();
}

- (void)scrollViewWillBeginDragging:(UIScrollView*)scrollView {
  [self endSeek];
  [self endUserDeceleration];
  _programmaticAnimation = _layoutAnimation = NO;
  if (_css) _cssDragStart = self.contentOffset;
  _dragStart = _horizontal ? self.contentOffset.x : self.contentOffset.y;
  _dragEndVelocity = CGPointZero;
  _dragging = YES;
  _hasScrolled = YES;
  PeachImageNoteScrollActivity();
  [self report:PEACH_SCROLL_DRAG_BEGAN velocity:CGPointZero source:PEACH_SCROLL_USER];
}

- (void)setGestureHoldX:(BOOL)holdX x:(CGFloat)x holdY:(BOOL)holdY y:(CGFloat)y {
  _gestureHoldX = holdX;
  _gestureHoldTargetX = x;
  _gestureHoldY = holdY;
  _gestureHoldTargetY = y;
}
- (void)clearGestureHold {
  _gestureHoldX = NO;
  _gestureHoldY = NO;
}
- (void)scrollViewWillEndDragging:(UIScrollView*)scrollView withVelocity:(CGPoint)velocity
              targetContentOffset:(inout CGPoint*)target {
  if (_gestureHoldX || _gestureHoldY) {
    const UIEdgeInsets inset = PeachGestureScrollInsets(self);
    if (_gestureHoldX) target->x = _gestureHoldTargetX - inset.left;
    if (_gestureHoldY) target->y = _gestureHoldTargetY - inset.top;
    _dragEndVelocity = CGPointZero;
    return;
  }
  [self snap:velocity target:target];
  const CGFloat along = _horizontal ? velocity.x : velocity.y;
  _dragTravel = along != 0 ? along : (_horizontal ? self.contentOffset.x : self.contentOffset.y) - _dragStart;
  if (!_css && _snapOffsets.empty() && _snapInterval <= 0 && !self.pagingEnabled &&
      peach_list_scroll_joins_end(_core, _node, _horizontal ? target->x : target->y, _dragTravel)) {
    if (_horizontal) target->x = [self endOffset];
    else target->y = [self endOffset];
  }
  // UIKit's velocity is points per millisecond
  _dragEndVelocity = CGPointMake(velocity.x * 1000, velocity.y * 1000);
}

- (void)scrollViewDidEndDragging:(UIScrollView*)scrollView willDecelerate:(BOOL)decelerate {
  _dragging = NO;
  _userDecelerating = decelerate;
  [self report:PEACH_SCROLL_DRAG_ENDED velocity:_dragEndVelocity source:PEACH_SCROLL_USER];
  if (decelerate)
    [self report:PEACH_SCROLL_MOMENTUM_BEGAN velocity:CGPointZero source:PEACH_SCROLL_USER];
  else
    [self joinEnd];
}

- (void)endUserDeceleration {
  if (!_userDecelerating) return;
  _userDecelerating = NO;
  _lastTime = 0;
  [self report:PEACH_SCROLL_MOMENTUM_ENDED velocity:CGPointZero source:PEACH_SCROLL_USER];
}

- (void)scrollViewDidEndDecelerating:(UIScrollView*)scrollView {
  const BOOL coasted = _userDecelerating;
  [self endUserDeceleration];
  if (coasted) [self joinEnd];
}

// the end moved while the reader coasted onto it
- (void)joinEnd {
  if (!_css && peach_list_scroll_joins_end(_core, _node,
        _horizontal ? self.contentOffset.x : self.contentOffset.y, _dragTravel))
    [self seekEnd];
}

- (void)scrollViewDidEndScrollingAnimation:(UIScrollView*)scrollView {
  _lastTime = 0;
  const auto source = _layoutAnimation ? PEACH_SCROLL_LAYOUT : PEACH_SCROLL_PROGRAMMATIC;
  _layoutAnimation = _programmaticAnimation = NO;
  [self report:PEACH_SCROLL_MOMENTUM_ENDED velocity:CGPointZero source:source];
}

// uikit scrolls to the top only for the reader's status bar tap
- (BOOL)scrollViewShouldScrollToTop:(UIScrollView*)scrollView {
  if (_css) [self report:PEACH_SCROLL_MOMENTUM_BEGAN velocity:CGPointZero source:PEACH_SCROLL_USER];
  return YES;
}

- (void)scrollViewDidScrollToTop:(UIScrollView*)scrollView {
  [self report:(_css ? PEACH_SCROLL_MOMENTUM_ENDED : PEACH_SCROLL_TO_TOP)
       velocity:CGPointZero source:PEACH_SCROLL_USER];
}

// RCTEnhancedScrollView's snapToOffsets and snapToInterval
- (void)snap:(CGPoint)velocity target:(inout CGPoint*)target {
  if (_css) {
    if (!(_cssAxes & kScrollCssUserX)) target->x = _cssOffset.x;
    if (!(_cssAxes & kScrollCssUserY)) target->y = _cssOffset.y;
    const uint8_t snap = (_cssAxes & kScrollCssSnapX ? 1 : 0) | (_cssAxes & kScrollCssSnapY ? 2 : 0);
    if (snap) peach_core_impl::cssScrollTarget(_core, _node, snap, target->x, target->y,
      _cssDragStart.x, _cssDragStart.y);
    return;
  }
  const CGFloat along = _horizontal ? velocity.x : velocity.y;
  const CGFloat current = _horizontal ? self.contentOffset.x : self.contentOffset.y;
  CGFloat goal = _horizontal ? target->x : target->y;
  if (!_snapOffsets.empty()) {
    const CGFloat maximum = _horizontal ? MAX(0, self.contentSize.width - self.bounds.size.width)
                                        : MAX(0, self.contentSize.height - self.bounds.size.height);
    CGFloat smaller = 0, larger = maximum;
    for (double offset : _snapOffsets) {
      if (offset <= goal && goal - offset < goal - smaller) smaller = offset;
      if (offset >= goal && offset - goal < larger - goal) larger = offset;
    }
    const CGFloat nearest = goal - smaller < larger - goal ? smaller : larger;
    const CGFloat first = _snapOffsets.front(), last = _snapOffsets.back();
    if (!_snapToEnd && goal >= last) {
      if (current < last) goal = last;
    } else if (!_snapToStart && goal <= first) {
      if (current > first) goal = first;
    } else
      goal = along > 0 ? larger : along < 0 ? smaller : nearest;
    goal = MIN(MAX(0, goal), maximum);
  } else if (_snapInterval > 0) {
    const CGFloat from = _disableIntervalMomentum ? current : goal;
    const CGFloat length = _horizontal ? self.frame.size.width : self.frame.size.height;
    const CGFloat alignment = _snapAlignment == PEACH_SNAP_CENTER ? length * 0.5 + _snapInterval * 0.5
      : _snapAlignment == PEACH_SNAP_END ? length : 0;
    const CGFloat index = (from + alignment) / _snapInterval;
    goal = (along > 0 ? std::ceil(index) : along < 0 ? std::floor(index) : std::round(index)) * _snapInterval - alignment;
  } else
    return;
  if (_horizontal) target->x = goal;
  else target->y = goal;
}

- (void)scrollTo:(CGPoint)offset animated:(BOOL)animated {
  if (_css) {
    double x = offset.x, y = offset.y;
    peach_core_impl::cssScrollTarget(_core, _node, 3, x, y, NAN, NAN);
    offset = CGPointMake(std::clamp(x, 0.0, std::max(0.0, self.contentSize.width - self.bounds.size.width)),
      std::clamp(y, 0.0, std::max(0.0, self.contentSize.height - self.bounds.size.height)));
  }
  [self scrollToOffset:offset animated:animated];
}

- (void)scrollToOffset:(CGPoint)offset animated:(BOOL)animated {
  [self endSeek];
  if (CGPointEqualToPoint(offset, self.contentOffset)) return;
  [self endUserDeceleration];
  _programmaticAnimation = animated;
  _layoutAnimation = NO;
  if (animated && _css)
    [self report:PEACH_SCROLL_MOMENTUM_BEGAN velocity:CGPointZero source:PEACH_SCROLL_PROGRAMMATIC];
  _settingOffset = YES;
  _hasScrolled = YES;
  [self setContentOffset:offset animated:animated];
  _settingOffset = NO;
}

- (CGFloat)endOffset {
  const UIEdgeInsets inset = self.adjustedContentInset;
  return _horizontal ? MAX(-inset.left, self.contentSize.width - self.bounds.size.width + inset.right)
                     : MAX(-inset.top, self.contentSize.height - self.bounds.size.height + inset.bottom);
}

- (void)scrollToItem:(peach_rect)item position:(double)position offset:(double)offset
             animated:(BOOL)animated clampToContent:(BOOL)clampToContent {
  const CGSize viewport = self.bounds.size;
  const double start = _horizontal ? item.x : item.y;
  const double available = _horizontal ? viewport.width - item.width : viewport.height - item.height;
  double target = start - position * available - offset;
  if (!std::isfinite(target)) return;
  if (clampToContent) {
    const UIEdgeInsets inset = self.adjustedContentInset;
    target = std::clamp(target, _horizontal ? -inset.left : -inset.top, [self endOffset]);
  } else {
    target = std::max(0.0, target);
  }
  [self scrollTo:_horizontal ? CGPointMake(target, 0) : CGPointMake(0, target) animated:animated];
}

- (void)scrollToEnd:(BOOL)animated {
  const CGPoint end = _horizontal ? CGPointMake([self endOffset], self.contentOffset.y)
                                  : CGPointMake(self.contentOffset.x, [self endOffset]);
  [self scrollToOffset:end animated:animated];
}

- (void)seekEnd {
  if (_seeking) return;
  if (_css || !self.window) {
    [self scrollToEnd:!!_css];
    return;
  }
  // the reader's own speed carries into the spring, so a tap mid coast turns instead of halting
  const double velocity = _userDecelerating ? (_horizontal ? _velocity.x : _velocity.y) : 0;
  [self endUserDeceleration];
  // writing the offset it already has ends uikit's deceleration or bounce in place
  _settingOffset = YES;
  [self setContentOffset:self.contentOffset animated:NO];
  _settingOffset = NO;
  _layoutAnimation = NO;
  _programmaticAnimation = YES;
  _seekPosition = _seekShown = _horizontal ? self.contentOffset.x : self.contentOffset.y;
  peach_list_scroll_seek(_core, _node, velocity);
  _seeking = YES;
  if (self.onSeekStarted) self.onSeekStarted(self);
}

- (BOOL)advanceSeek {
  if (!_seeking) return NO;
  if (!self.window || self.isTracking) {
    [self endSeek];
    return NO;
  }
  // an anchor correction or inset change since the last frame carried the reader with it
  _seekPosition += (_horizontal ? self.contentOffset.x : self.contentOffset.y) - _seekShown;
  const int state = peach_list_scroll_seek_frame(_core, _node, [self endOffset], &_seekPosition);
  if (state) {
    const CGFloat scale = self.window.screen.scale ?: 1;
    CGPoint offset = self.contentOffset;
    (_horizontal ? offset.x : offset.y) = state == 1 ? std::round(_seekPosition * scale) / scale : _seekPosition;
    _settingOffset = YES;
    self.contentOffset = offset;
    _settingOffset = NO;
    _seekShown = _horizontal ? self.contentOffset.x : self.contentOffset.y;
  }
  if (state != 1) [self endSeek];
  return _seeking;
}

- (void)endSeek {
  if (!_seeking) return;
  _seeking = NO;
  peach_list_scroll_seek_stop(_core, _node);
  _programmaticAnimation = NO;
  _lastTime = 0;
  [self report:PEACH_SCROLL_MOMENTUM_ENDED velocity:CGPointZero source:PEACH_SCROLL_PROGRAMMATIC];
}

- (void)willMoveToWindow:(UIWindow*)window {
  if (!window) {
    if (_userDecelerating) [self endUserDeceleration];
    [self endSeek];
  }
  [super willMoveToWindow:window];
}

- (void)dealloc {
  [_scrollEventTimer invalidate];
}
@end

@implementation PeachRefreshControl {
  UIRefreshControl* _control;
  __weak UIScrollView* _scroll;
  PeachContainerEmit _emit;
  BOOL _refreshing;
  UIColor* _tintColor;
  NSAttributedString* _title;
  CGFloat _offset;
}

- (instancetype)init {
  if ((self = [super init])) {
    _control = [UIRefreshControl new];
    [_control addTarget:self action:@selector(didRefresh) forControlEvents:UIControlEventValueChanged];
  }
  return self;
}

- (void)configureRecord:(NSData*)record emit:(PeachContainerEmit)emit {
  auto spec = peach_container::readRefreshControl({static_cast<const uint8_t*>(record.bytes), record.length});
  if (!spec) [NSException raise:NSInvalidArgumentException format:@"invalid refresh control record"];
  _emit = [emit copy];
  _refreshing = spec->refreshing;
  UIColor* tintColor = PeachRecordColor(spec->tintColor);
  if (tintColor != _tintColor && ![tintColor isEqual:_tintColor]) {
    _tintColor = tintColor;
    _control.tintColor = tintColor;
  }
  UIColor* titleColor = PeachRecordColor(spec->titleColor);
  NSString* title = PeachRecordString(spec->title);
  // touching _control.attributedTitle eagerly builds _UIRefreshControlModernContentView + UILabel during commit
  NSAttributedString* nextTitle = title.length ? [[NSAttributedString alloc] initWithString:title
    attributes:titleColor ? @{NSForegroundColorAttributeName: titleColor} : nil] : nil;
  if (nextTitle != _title && ![nextTitle isEqualToAttributedString:_title]) {
    _title = nextTitle;
    _control.attributedTitle = nextTitle;
  }
  const CGFloat originY = -spec->progressViewOffset;
  if (_offset != originY) {
    _offset = originY;
    CGRect bounds = _control.bounds;
    bounds.origin.y = originY;
    _control.bounds = bounds;
  }
}

- (void)child:(peach_node)node {}
- (BOOL)ownsView:(UIView*)view { return NO; }

- (void)mountIn:(UIView*)container views:(id<PeachViewLookup>)views {
  UIView* ancestor = container.superview;
  while (ancestor && ![ancestor isKindOfClass:PeachScrollView.class]) ancestor = ancestor.superview;
  UIScrollView* scroll = static_cast<UIScrollView*>(ancestor);
  if (scroll != _scroll) {
    [self detach];
    _scroll = scroll;
    scroll.refreshControl = _control;
  }
  if (!scroll || _refreshing == _control.isRefreshing) return;
  dispatch_async(dispatch_get_main_queue(), ^{
    UIScrollView* owner = self->_scroll;
    if (!owner || owner.refreshControl != self->_control || self->_refreshing == self->_control.isRefreshing) return;
    if (self->_refreshing) {
      CGPoint offset = owner.contentOffset;
      offset.y -= self->_control.frame.size.height;
      owner.contentOffset = offset;
      [self->_control beginRefreshing];
    } else [self->_control endRefreshing];
  });
}

- (void)didRefresh { if (_emit) _emit(@"refresh", @{}); }

- (void)detach {
  [_control endRefreshing];
  if (_scroll.refreshControl == _control) _scroll.refreshControl = nil;
  _scroll = nil;
}
@end

@interface PeachScrollScopeView : UIView
@property(nonatomic, copy) void (^attached)(void);
@end
@implementation PeachScrollScopeView
- (void)didMoveToWindow { [super didMoveToWindow]; if (self.window && self.attached) self.attached(); }
@end

@interface UIView (OneNativeContentScrollView)
- (void)oneNativeSyncContentScrollView;
@end

void PeachNotifyContentScrollView(UIView* view) {
  if ([view respondsToSelector:@selector(oneNativeSyncContentScrollView)])
    [view oneNativeSyncContentScrollView];
}

void PeachNotifyContentScrollViewOnDetach(UIView* view, UIView* newSuperview) {
  // during -[UIView dealloc], UIKit removes subviews while the superview is detached
  // and deallocating; forming a __weak reference to it triggers _objc_fatal
  if (newSuperview || !view.window) return;
  UIView* parent = view.superview;
  if (!parent || !parent.window) return;
  __weak UIView* oldParent = parent;
  dispatch_async(dispatch_get_main_queue(), ^{
    if (oldParent) PeachNotifyContentScrollView(oldParent);
  });
}

void PeachApplyScrollEdgeEffects(UIScrollView* scroll, NSDictionary* values) {
  if (@available(iOS 26.0, *)) {
    NSArray<UIScrollEdgeEffect*>* effects = @[scroll.topEdgeEffect, scroll.rightEdgeEffect,
      scroll.bottomEdgeEffect, scroll.leftEdgeEffect];
    NSArray<NSString*>* edges = @[@"top", @"right", @"bottom", @"left"];
    [edges enumerateObjectsUsingBlock:^(NSString* edge, NSUInteger index, BOOL*) {
      NSString* style = values[edge];
      effects[index].hidden = [style isEqualToString:@"hidden"];
      effects[index].style = [style isEqualToString:@"hard"] ? UIScrollEdgeEffectStyle.hardStyle
        : [style isEqualToString:@"soft"] ? UIScrollEdgeEffectStyle.softStyle : UIScrollEdgeEffectStyle.automaticStyle;
    }];
  }
}

static constexpr NSDirectionalRectEdge kContentScrollEdges[] = {
  NSDirectionalRectEdgeTop, NSDirectionalRectEdgeBottom,
};

@implementation PeachScrollScope {
  PeachScrollScopeView* _view;
  NSMutableArray<NSNumber*>* _children;
  NSDictionary* _effects;
  __weak UIScrollView* _scroll;
  __weak UIViewController* _controller;
}
- (instancetype)init {
  if ((self = [super init])) {
    _view = [PeachScrollScopeView new];
    _children = [NSMutableArray new];
    __weak PeachScrollScope* weakSelf = self;
    _view.attached = ^{ [weakSelf registerScroll]; };
  }
  return self;
}
- (void)configureRecord:(NSData*)record emit:(PeachContainerEmit)emit {
  auto spec = peach_container::readScrollScope({static_cast<const uint8_t*>(record.bytes), record.length});
  if (!spec) [NSException raise:NSInvalidArgumentException format:@"invalid scroll scope record"];
  static NSArray<NSString*>* const names = @[@"automatic", @"hard", @"soft", @"hidden"];
  static NSArray<NSString*>* const edges = @[@"top", @"right", @"bottom", @"left"];
  NSMutableDictionary<NSString*, NSString*>* effects = [NSMutableDictionary dictionaryWithCapacity:4];
  for (NSUInteger edge = 0; edge < 4; ++edge) {
    const auto effect = size_t(spec->edges[edge]);
    effects[edges[edge]] = effect < names.count ? names[effect] : names[0];
  }
  _effects = effects;
}
- (void)child:(peach_node)node { [_children addObject:@(node)]; }
- (void)registerScroll {
  if (!_scroll || !_view.window) return;
  UIResponder* responder = _view;
  while (responder && ![responder conformsToProtocol:@protocol(PeachScrollScreen)]) responder = responder.nextResponder;
  UIViewController* controller = static_cast<UIViewController*>(responder);
  if (_controller != controller) {
    [self unregisterScroll];
    _controller = controller;
  }
  for (NSDirectionalRectEdge edge : kContentScrollEdges)
    [controller setContentScrollView:_scroll forEdge:edge];
}
- (void)unregisterScroll {
  for (NSDirectionalRectEdge edge : kContentScrollEdges)
    if ([_controller contentScrollViewForEdge:edge] == _scroll)
      [_controller setContentScrollView:nil forEdge:edge];
  _controller = nil;
}
- (void)mountIn:(UIView*)container views:(id<PeachViewLookup>)views {
  if (_children.count > 1)
    [NSException raise:NSInvalidArgumentException format:@"scroll scope requires one scroll child"];
  UIView* child = _children.count ? [views viewForNode:_children.firstObject.unsignedLongLongValue] : nil;
  [_children removeAllObjects];
  if (child && ![child isKindOfClass:UIScrollView.class])
    [NSException raise:NSInvalidArgumentException format:@"scroll scope child is not a core scroll view"];
  UIScrollView* scroll = static_cast<UIScrollView*>(child);
  if (_scroll != scroll) {
    [self unregisterScroll];
    [_scroll removeFromSuperview];
    _scroll = scroll;
  }
  if (_view.superview != container) [container addSubview:_view];
  _view.frame = container.bounds;
  if (!scroll) return;
  if (scroll.superview != _view) [_view addSubview:scroll];
  PeachApplyScrollEdgeEffects(scroll, _effects);
  [self registerScroll];
}
- (BOOL)ownsView:(UIView*)view { return NO; }
- (void)detach {
  [self unregisterScroll];
  _view.attached = nil;
  [_view removeFromSuperview];
  [_children removeAllObjects];
}
- (void)dealloc { [self detach]; }
@end
