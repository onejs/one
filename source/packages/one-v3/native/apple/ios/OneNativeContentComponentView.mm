#include <cmath>
#import "OneNativeContentComponentView.h"
#import "One-Swift.h"
#import "OneNativeContentShadowNode.h"
#import <React/RCTSurfaceTouchHandler.h>

using namespace facebook::react;

// Swift.UIKitContent. the component view sits where React rendered it and shows nothing
// there; its children mount into a OneNativeContentView, which a cell or any UIKit view
// shows. the content view is this mount's for life, so a recycled component view takes
// a new one.
@implementation OneNativeContentComponentView {
  OneNativeContentShadowNode::ConcreteState::Shared _state;
  NSMutableArray<UIView *> *_children;
  OneNativeContentMount *_mount;
  RCTSurfaceTouchHandler *_touchHandler;
}

+ (ComponentDescriptorProvider)componentDescriptorProvider {
  return concreteComponentDescriptorProvider<OneNativeContentComponentDescriptor>();
}

- (instancetype)initWithFrame:(CGRect)frame {
  if (self = [super initWithFrame:frame]) {
    _props = std::make_shared<const OneNativeContentProps>();
    _children = [NSMutableArray new];
    _mount = [OneNativeContentMount new];
    _touchHandler = [RCTSurfaceTouchHandler new];
  }
  return self;
}

- (void)updateProps:(Props::Shared const &)props oldProps:(Props::Shared const &)oldProps {
  const auto &next = *std::static_pointer_cast<const OneNativeContentProps>(props);
  OneNativeContentView *previous = _mount.content;
  if (previous && (NSInteger)next.contentId != _mount.contentId) [self releaseContentChildren];
  [_mount configureWithContentId:(NSInteger)next.contentId sourceId:(NSInteger)next.sourceId
    item:(NSInteger)next.item height:next.height estimatedHeight:next.estimatedHeight];
  if (_mount.content && _mount.content != previous) [self adoptContent:_mount.content];
  [super updateProps:props oldProps:oldProps];
}

- (void)adoptContent:(OneNativeContentView *)content {
  for (UIView *child in _children) [content addSubview:child];
  __weak OneNativeContentComponentView *weakSelf = self;
  content.onWidth = ^(CGFloat width) { [weakSelf updateNativeWidth:width]; };
  content.onWindow = ^{ [weakSelf updateTouchHandler]; };
  [self reportMeasuredHeight];
  [self updateTouchHandler];
}

- (void)releaseContentChildren {
  for (UIView *child in _children) [child removeFromSuperview];
  if (_touchHandler.view) [_touchHandler detachFromView:_touchHandler.view];
}

- (void)mountChildComponentView:(UIView<RCTComponentViewProtocol> *)child index:(NSInteger)index {
  [_children insertObject:child atIndex:MIN((NSUInteger)index, _children.count)];
  [_mount.content insertSubview:child atIndex:index];
}

- (void)unmountChildComponentView:(UIView<RCTComponentViewProtocol> *)child index:(NSInteger)index {
  [_children removeObject:child];
  [child removeFromSuperview];
}

- (void)updateState:(State::Shared const &)state oldState:(State::Shared const &)oldState {
  _state = std::static_pointer_cast<const OneNativeContentShadowNode::ConcreteState>(state);
  // uikit can lay out the content before fabric supplies its state.
  [self updateNativeWidth:_mount.content.bounds.size.width];
  [self reportMeasuredHeight];
}

- (void)updateLayoutMetrics:(LayoutMetrics const &)layoutMetrics oldLayoutMetrics:(LayoutMetrics const &)oldLayoutMetrics {
  [super updateLayoutMetrics:layoutMetrics oldLayoutMetrics:oldLayoutMetrics];
  [self reportMeasuredHeight];
}

// the width UIKit gave the content view. the height stays undefined, so yoga sizes the
// node to its children
- (void)updateNativeWidth:(CGFloat)width {
  if (!_state || !std::isfinite(width) || width <= 0) return;
  const auto &old = _state->getData();
  if (old.measured && old.size.width == (Float)width) return;
  OneNativeSlotState state = old;
  state.size = facebook::react::Size{(Float)width, (Float)NAN};
  state.measured = true;
  _state->updateState(std::move(state));
}

// fabric reports the slot's yoga extent even when its authored root is flattened.
- (void)reportMeasuredHeight {
  if (!_state) return;
  const auto height = _layoutMetrics.frame.size.height;
  if (std::isfinite(height) && height >= 0) [_mount.content setMeasuredHeight:height];
}

// inside the React Native surface its touch handler sees the content; anywhere else, such
// as a pushed or presented controller, the content needs its own
- (void)updateTouchHandler {
  OneNativeContentView *content = _mount.content;
  BOOL inSurface = NO;
  for (UIView *view = content.superview; view && !inSurface; view = view.superview)
    for (UIGestureRecognizer *recognizer in view.gestureRecognizers)
      if ([recognizer isKindOfClass:RCTSurfaceTouchHandler.class]) {
        inSurface = YES;
        break;
      }
  UIView *target = content.window && !inSurface ? content : nil;
  if (_touchHandler.view == target) return;
  if (_touchHandler.view) [_touchHandler detachFromView:_touchHandler.view];
  if (target) [_touchHandler attachToView:target];
}

- (UIView *)hitTest:(CGPoint)point withEvent:(UIEvent *)event {
  return nil;
}

// the registry recycles a view or, when its pool is full, invalidates it instead, so both
// end the mount here
- (void)retire {
  [self releaseContentChildren];
  [_mount retire];
  [_children removeAllObjects];
  _state.reset();
}

- (void)prepareForRecycle {
  [super prepareForRecycle];
  [self retire];
}

- (void)invalidate {
  [super invalidate];
  [self retire];
}

@end
