#import "PeachPopover.h"
#import "One-Swift.h"
#import "PeachSwiftUILink.h"
#include "../../native/core/containers/popover_record.h"

@implementation PeachPopover {
  BOOL (^_request)(NSInteger revision);
  PeachContainerEmit _emit;
  __weak UIView* _anchor;
  UIView* _content;
  PeachPopoverController* _controller;
  UIView* _outsideView;
  peach_node _child;
  NSInteger _revision;
  NSInteger _eventCount;
  CGSize _size;
  BOOL _open;
  BOOL _transitioning;
}

- (instancetype)initWithDismissRequest:(BOOL (^)(NSInteger))request {
  self = [super init];
  if (self) _request = [request copy];
  return self;
}

- (void)configureRecord:(NSData*)record emit:(PeachContainerEmit)emit {
  const auto spec = peach_container::readPopover({static_cast<const uint8_t*>(record.bytes), record.length});
  if (!spec) [NSException raise:NSInvalidArgumentException format:@"invalid popover record"];
  _emit = emit;
  const NSInteger revision = NSInteger(spec->revision);
  if (revision != _revision) {
    _revision = revision;
    _eventCount = 0;
  }
  if (NSInteger(spec->acknowledgedEvent) >= _eventCount) _open = spec->isPresented;
  _size = CGSizeMake(spec->width, spec->height);
}

- (void)child:(peach_node)node { _child = node; }

- (void)mountIn:(UIView*)anchor views:(id<PeachViewLookup>)views {
  _anchor = anchor;
  _content = [views viewForNode:_child];
  NSAssert(_content, @"a popover requires one content container");
  [self updatePresentation];
}

- (void)updatePresentation {
  if (_transitioning) return;
  __weak PeachPopover* weakSelf = self;
  if (!_open) {
    if (_controller) [self dismiss:YES notify:NO];
    return;
  }
  UIView* anchor = _anchor;
  if (!anchor.window || CGRectIsEmpty(anchor.bounds) || _size.width <= 0 || _size.height <= 0) return;
  if (_controller) {
    if (!CGSizeEqualToSize(_controller.preferredContentSize, _size))
      _controller.preferredContentSize = _size;
    return;
  }
  UIViewController* presenter = PeachContainingController(anchor);
  while (presenter.presentedViewController) presenter = presenter.presentedViewController;
  if (!presenter || presenter.isBeingDismissed) return;
  _controller = [PEACH_SWIFTUI_CLASS(PeachPopoverController, @"PeachOneControls.PeachPopoverController") new];
  _controller.outsidePress = ^{ return [weakSelf requestDismissal]; };
  _controller.modalPresentationStyle = UIModalPresentationPopover;
  _controller.preferredContentSize = _size;
  _controller.view.bounds = (CGRect){CGPointZero, _size};
  _controller.content = _content;
  _content.frame = _controller.view.bounds;
  _content.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
  UIPopoverPresentationController* popover = _controller.popoverPresentationController;
  popover.delegate = _controller;
  _outsideView = [[UIView alloc] initWithFrame:presenter.view.bounds];
  _outsideView.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
  [_outsideView addGestureRecognizer:[[UITapGestureRecognizer alloc]
    initWithTarget:self action:@selector(outsideTap)]];
  [presenter.view addSubview:_outsideView];
  [PEACH_SWIFTUI_CLASS(PeachPopoverController, @"PeachOneControls.PeachPopoverController") configurePopover:popover sourceView:anchor sourceItem:nil
    sourceRect:popover.sourceRect arrows:popover.permittedArrowDirections passthroughViews:@[_outsideView]];
  _transitioning = YES;
  [presenter presentViewController:_controller animated:YES completion:^{
    PeachPopover* owner = weakSelf;
    if (!owner) return;
    owner->_transitioning = NO;
    [owner updatePresentation];
  }];
}

- (void)outsideTap { [self requestDismissal]; }

- (BOOL)requestDismissal {
  if (!_open || _transitioning) return NO;
  const NSInteger revision = _revision;
  if (!_request(revision) || !_open || revision != _revision) return NO;
  [self dismiss:YES notify:YES];
  return YES;
}

- (void)dismiss:(BOOL)animated notify:(BOOL)notify {
  const NSInteger revision = _revision;
  _transitioning = YES;
  __weak PeachPopover* weakSelf = self;
  [_controller dismissViewControllerAnimated:animated completion:^{
    PeachPopover* owner = weakSelf;
    if (!owner) return;
    owner->_controller = nil;
    [owner->_outsideView removeFromSuperview];
    owner->_outsideView = nil;
    owner->_transitioning = NO;
    if (notify && owner->_open && owner->_revision == revision) {
      owner->_open = NO;
      owner->_emit(@"presentedChange", @{
        @"isPresented": @NO, @"eventCount": @(++owner->_eventCount), @"revision": @(revision),
      });
    }
    [owner updatePresentation];
  }];
}

- (BOOL)ownsView:(UIView*)view { return view == _content; }

- (void)detach {
  _open = NO;
  _emit = nil;
  _controller.popoverPresentationController.delegate = nil;
  [_controller dismissViewControllerAnimated:NO completion:nil];
  _controller = nil;
  [_outsideView removeFromSuperview];
  _outsideView = nil;
  [_content removeFromSuperview];
  _content = nil;
  _anchor = nil;
}

- (void)dealloc { [self detach]; }
@end
