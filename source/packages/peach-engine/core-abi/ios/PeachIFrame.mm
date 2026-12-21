#if ONE_GROUP_WEB
#import "PeachIFrame.h"
#include "../../native/core/containers/desktop_record.h"
#import "PeachWebView.h"

@implementation PeachIFrame {
  PeachWebView* _view;
}

- (void)configureRecord:(NSData*)record emit:(PeachContainerEmit)emit {
  auto reader = peach_container::Reader::open({static_cast<const uint8_t*>(record.bytes), record.length});
  const auto spec = reader ? peach_container::readIFrame(*reader) : std::nullopt;
  if (!spec) [NSException raise:NSInvalidArgumentException format:@"invalid iframe record"];
  if (!_view) _view = [[PeachWebView alloc] initWithProps:@{}];
  _view.emit = emit;
  [_view configureIFrame:PeachRecordString(std::string(spec->html)) title:PeachRecordString(std::string(spec->title))];
}

- (void)child:(peach_node)node { NSAssert(NO, @"an iframe is a leaf"); }

- (void)mountIn:(UIView*)container views:(id<PeachViewLookup>)views {
  if (_view.superview != container) [container addSubview:_view];
  _view.frame = container.bounds;
  _view.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
}

- (BOOL)ownsView:(UIView*)view { return NO; }

- (void)detach {
  [_view close];
  [_view removeFromSuperview];
  _view = nil;
}

- (void)dealloc { [self detach]; }
@end
#endif
