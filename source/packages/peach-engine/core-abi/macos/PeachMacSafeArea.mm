#import "PeachMacSafeArea.h"
#include <cmath>

@implementation PeachMacSafeAreaView {
  BOOL _scheduled, _sent;
  NSEdgeInsets _insets;
  NSRect _frame;
}
- (void)layout { [super layout]; [self scheduleInsets]; }
- (void)viewDidMoveToWindow {
  [super viewDidMoveToWindow];
  [self.scope setAttached:self.window != nil];
  _sent = NO;
  [self scheduleInsets];
}
- (void)setFrame:(NSRect)frame { [super setFrame:frame]; [self scheduleInsets]; }
- (void)scheduleInsets {
  if (_scheduled) return;
  _scheduled = YES;
  __weak PeachMacSafeAreaView* weak = self;
  dispatch_async(dispatch_get_main_queue(), ^{
    PeachMacSafeAreaView* owner = weak;
    if (!owner) return;
    owner->_scheduled = NO;
    [owner publishInsets];
  });
}
- (void)publishInsets {
  if (!self.window || !self.scope || NSIsEmptyRect(self.bounds)) return;
  NSResponder* responder = self;
  while (responder && ![responder isKindOfClass:NSViewController.class]) responder = responder.nextResponder;
  NSView* parent = static_cast<NSViewController*>(responder).view ?: self.window.contentView;
  const NSRect frame = [self convertRect:self.bounds toView:parent];
  const NSEdgeInsets insets = self.safeAreaInsets;
  const CGFloat threshold = 1 / self.window.backingScaleFactor;
  if (_sent && fabs(insets.top - _insets.top) < threshold && fabs(insets.right - _insets.right) < threshold &&
      fabs(insets.bottom - _insets.bottom) < threshold && fabs(insets.left - _insets.left) < threshold &&
      NSEqualRects(frame, _frame)) return;
  _sent = YES; _insets = insets; _frame = frame;
  [self.scope update:PeachSafeAreaMetrics{insets.top, insets.right, insets.bottom, insets.left,
    {frame.origin.x, frame.origin.y, frame.size.width, frame.size.height}}];
}
@end
