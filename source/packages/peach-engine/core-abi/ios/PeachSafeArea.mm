#import "PeachSafeArea.h"
#import "PeachMount.h"
#import "PeachTableList.h"
#import <objc/runtime.h>

CGFloat PeachConcentricCornerRadius(UIView* container) {
  if (@available(iOS 26.0, *)) {
    static char probeKey;
    UIView* probe = objc_getAssociatedObject(container, &probeKey);
    if (!probe) {
      probe = [[UIView alloc] initWithFrame:container.bounds];
      probe.hidden = YES;
      probe.userInteractionEnabled = NO;
      probe.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
      probe.cornerConfiguration =
        [UICornerConfiguration configurationWithRadius:[UICornerRadius containerConcentricRadius]];
      [container addSubview:probe];
      objc_setAssociatedObject(container, &probeKey, probe, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    [probe layoutIfNeeded];
    return [probe effectiveRadiusForCorner:UIRectCornerTopLeft];
  }
  return 0;
}

@implementation PeachSafeAreaView {
  CGFloat _cornerRadius;
  BOOL _sent;
  UIEdgeInsets _insets;
  CGRect _frame;
  __weak UIWindow* _lastWindow;
}
- (instancetype)initWithFrame:(CGRect)frame {
  if ((self = [super initWithFrame:frame])) {
    _peachHit = PEACH_MOUNT_HIT_SELF | PEACH_MOUNT_HIT_CHILDREN;
    for (NSString* name in @[UIKeyboardDidShowNotification, UIKeyboardDidHideNotification, UIKeyboardDidChangeFrameNotification])
      [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(scheduleInsets) name:name object:nil];
  }
  return self;
}
- (UIView*)hitTest:(CGPoint)point withEvent:(UIEvent*)event { return PeachHitTest(self, _peachHit, point, event); }
- (void)dealloc { [NSNotificationCenter.defaultCenter removeObserver:self]; }
- (void)didMoveToSuperview {
  [super didMoveToSuperview];
  if (self.superview) PeachTableListDisableSafeAreaIsolationForView(self);
}
- (void)setScope:(PeachSafeAreaScope*)scope {
  if (_scope == scope) return;
  _scope = scope;
  _sent = NO;
  _lastWindow = nil;
  if (self.window) [self scheduleInsets];
}
- (void)invalidateSent {
  _sent = NO;
  _lastWindow = nil;
  if (self.window) [self scheduleInsets];
}
- (void)didMoveToWindow {
  [super didMoveToWindow];
  if (self.window) PeachTableListDisableSafeAreaIsolationForView(self);
  [self.scope setAttached:self.window != nil];
  if (self.window) [self scheduleInsets];
}
- (void)layoutSubviews { [super layoutSubviews]; [self scheduleInsets]; }
- (void)safeAreaInsetsDidChange { [super safeAreaInsetsDidChange]; [self scheduleInsets]; }
- (CGFloat)unpublishedTopInset { return self.safeAreaInsets.top - _insets.top; }
- (BOOL)hasSentInsets { return _sent; }
- (void)scheduleInsets {
  if (!self.window || !self.scope) return;
  [self.mount scheduleSafeAreaInsets:self];
}
- (dispatch_block_t)stageInsets {
  if (!self.window || !self.scope || CGSizeEqualToSize(self.bounds.size, CGSizeZero)) return nil;
  UIResponder* responder = self;
  while (responder && ![responder isKindOfClass:UIViewController.class]) responder = responder.nextResponder;
  UIView* parent = static_cast<UIViewController*>(responder).view ?: self.window;
  // the layout frame, without ancestor transforms: a bar item's appear scale fed
  // back into its layout left the settled view sized by a mid-animation frame.
  CGPoint origin = CGPointZero;
  for (UIView* view = self; view != parent; view = view.superview) {
    const CGPoint anchor = view.layer.anchorPoint;
    origin.x += view.center.x - view.bounds.size.width * anchor.x;
    origin.y += view.center.y - view.bounds.size.height * anchor.y;
    if (view.superview != parent) {
      origin.x -= view.superview.bounds.origin.x;
      origin.y -= view.superview.bounds.origin.y;
    }
  }
  const CGRect frame = {origin, self.bounds.size};
  const UIEdgeInsets insets = self.safeAreaInsets;
  const CGFloat threshold = 1 / self.window.screen.scale;
  if (_sent && self.window == _lastWindow && CGRectEqualToRect(frame, _frame) &&
      fabs(insets.top - _insets.top) < threshold && fabs(insets.right - _insets.right) < threshold &&
      fabs(insets.bottom - _insets.bottom) < threshold && fabs(insets.left - _insets.left) < threshold) return nil;
  const CGFloat cornerRadius = PeachConcentricCornerRadius(self);
  if (_sent && fabs(insets.top - _insets.top) < threshold && fabs(insets.right - _insets.right) < threshold &&
      fabs(insets.bottom - _insets.bottom) < threshold && fabs(insets.left - _insets.left) < threshold &&
      CGRectEqualToRect(frame, _frame) && fabs(cornerRadius - _cornerRadius) < threshold) {
    _lastWindow = self.window;
    return nil;
  }
  _sent = YES; _insets = insets; _frame = frame; _cornerRadius = cornerRadius; _lastWindow = self.window;
  return [self.scope stageUpdate:PeachSafeAreaMetrics{insets.top, insets.right, insets.bottom, insets.left,
    {frame.origin.x, frame.origin.y, frame.size.width, frame.size.height}, cornerRadius}];
}
@end
