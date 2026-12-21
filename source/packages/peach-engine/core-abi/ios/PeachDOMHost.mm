#if ONE_GROUP_WEB
#import "PeachDOMHost.h"
#include "One-Swift.h"
#include "../../native/core/containers/dom_host_record.h"
#include "../../native/core/containers/desktop_record.h"
#import "PeachWebView.h"

@implementation PeachDOMHost {
  OneDOMHostView* _view;
  PeachContainerEmit _emit;
}

- (instancetype)init {
  if ((self = [super init])) {
    _view = [OneDOMHostView new];
    _view.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    __weak PeachDOMHost* host = self;
    _view.onDocumentStart = ^(NSString* epoch, double revision) {
      [host emit:@"onDocumentStart" payload:@{@"epoch": epoch, @"revision": @(revision)}];
    };
    _view.onMessage = ^(NSString* message) {
      [host emit:@"onMessage" payload:@{@"message": message}];
    };
    _view.onLoad = ^(NSString* epoch) {
      [host emit:@"onLoad" payload:@{@"epoch": epoch}];
    };
    _view.onError = ^(NSString* epoch, NSString* message, NSString* code) {
      [host emit:@"onError" payload:@{@"epoch": epoch, @"message": message, @"code": code}];
    };
    _view.onProcessTerminated = ^(NSString* epoch) {
      [host emit:@"onProcessTerminated" payload:@{@"epoch": epoch}];
    };
  }
  return self;
}

- (void)emit:(NSString*)event payload:(NSDictionary*)payload {
  if (_emit) _emit(event, payload);
}

- (void)configureRecord:(NSData*)record emit:(PeachContainerEmit)emit {
  const auto spec = peach_container::readDOMHost({static_cast<const uint8_t*>(record.bytes), record.length});
  if (!spec) [NSException raise:NSInvalidArgumentException format:@"invalid DOM host record"];
  _emit = emit;
  [_view configureWithEntryId:PeachRecordString(spec->entryId)
              developmentURL:PeachRecordString(spec->developmentURL)
              bootstrapState:PeachRecordString(spec->bootstrapState)
               scrollEnabled:spec->scrollEnabled];
  [_view mount];
}

- (void)command:(NSString*)name payload:(NSDictionary*)payload {
  NSAssert([name isEqualToString:@"post"], @"unknown One DOM command %@", name);
  [_view post:payload[@"message"]];
}

- (void)child:(peach_node)node { NSAssert(NO, @"a DOM host is a leaf"); }

- (void)mountIn:(UIView*)container views:(id<PeachViewLookup>)views {
  if (_view.superview != container) [container addSubview:_view];
  _view.frame = container.bounds;
}

- (BOOL)ownsView:(UIView*)view { return NO; }

- (void)detach {
  _emit = nil;
  [_view teardown];
  [_view removeFromSuperview];
}

- (void)dealloc { [self detach]; }
@end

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
