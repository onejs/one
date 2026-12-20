#import "PeachPopover.h"
#import "One-Swift.h"
#import "PeachSwiftUILink.h"
#include "../../native/core/containers/popover_record.h"

@implementation PeachPopover {
  BOOL (^_request)(NSInteger revision);
  PeachContainerEmit _emit;
  UIView* _content;
  PeachPopoverPresentation* _presentation;
  peach_node _child;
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
  if (!_presentation && spec->isPresented) {
    _presentation = [PEACH_SWIFTUI_CLASS(PeachPopoverPresentation, @"PeachOneControls.PeachPopoverPresentation") new];
    _presentation.onDismissRequest = _request;
    __weak PeachPopover* weakSelf = self;
    _presentation.onDismiss = ^(NSInteger eventCount, NSInteger revision) {
      PeachPopover* owner = weakSelf;
      if (!owner || !owner->_emit) return;
      owner->_emit(@"presentedChange", @{
        @"isPresented": @NO, @"eventCount": @(eventCount), @"revision": @(revision),
      });
    };
  }
  [_presentation configure:spec->isPresented acknowledgedEvent:NSInteger(spec->acknowledgedEvent)
    revision:NSInteger(spec->revision) size:CGSizeMake(spec->width, spec->height)];
}

- (void)child:(peach_node)node { _child = node; }

- (void)mountIn:(UIView*)anchor views:(id<PeachViewLookup>)views {
  _content = [views viewForNode:_child];
  NSAssert(_content, @"a popover requires one content container");
  [_presentation mountFrom:anchor content:_content];
}

- (BOOL)ownsView:(UIView*)view { return view == _content; }

- (void)detach {
  _emit = nil;
  [_presentation reset];
  [_content removeFromSuperview];
  _content = nil;
}

- (void)dealloc { [self detach]; }
@end
