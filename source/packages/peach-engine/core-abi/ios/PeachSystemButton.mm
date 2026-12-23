#import "PeachSystemButton.h"

@implementation PeachSystemButton {
  UIButton* _view;
  __weak UIView* _host;
  uint32_t _state;
  NSMutableArray<NSNumber*>* _nodes;
}
- (instancetype)init {
  if ((self = [super init])) _nodes = [NSMutableArray new];
  return self;
}
- (void)place {
  UIView* host = _host;
  if (!_state || !host) { [_view removeFromSuperview]; return; }
  if (!_view) {
    // the page takes the tap and is what accessibility reads
    _view = [UIButton buttonWithConfiguration:UIButtonConfiguration.borderedButtonConfiguration primaryAction:nil];
    _view.userInteractionEnabled = NO;
    _view.accessibilityElementsHidden = YES;
  }
  const BOOL pressed = (_state & PEACH_SYSTEM_BUTTON_PRESSED) != 0;
  const BOOL enabled = !(_state & PEACH_SYSTEM_BUTTON_DISABLED);
  if (_view.highlighted != pressed) _view.highlighted = pressed;
  if (_view.enabled != enabled) _view.enabled = enabled;
  if (_view.superview != host) [host insertSubview:_view atIndex:0];
  if (!CGRectEqualToRect(_view.frame, host.bounds)) _view.frame = host.bounds;
}
- (void)configureRecord:(NSData*)record emit:(PeachContainerEmit)emit {}
- (BOOL)usesCSSColors { return YES; }
- (void)updateCSSColors:(peach_node)node core:(peach_core*)core {
  const uint32_t state = peach_node_system_button(core, node);
  if (state == _state) return;
  _state = state;
  [self place];
}
- (void)child:(peach_node)node { [_nodes addObject:@(node)]; }
- (void)mountIn:(UIView*)container views:(id<PeachViewLookup>)views {
  _host = container;
  [self place];
  for (NSNumber* node in _nodes) {
    UIView* child = [views viewForNode:node.unsignedLongLongValue];
    if (child) [container addSubview:child];
  }
  [_nodes removeAllObjects];
}
- (BOOL)ownsView:(UIView*)view { return NO; }
// a hidden button keeps its registration, so it draws again when the page shows it
- (void)unmount { [_view removeFromSuperview]; _host = nil; [_nodes removeAllObjects]; }
- (void)detach { [self unmount]; }
- (void)dealloc { [self detach]; }
@end
