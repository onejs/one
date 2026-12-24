#import "PeachPager.h"
#import "OneNativePagerView.h"
#include "../../native/core/containers/pager_record.h"

@implementation PeachPager {
  OneNativePagerView* _view;
  NSMutableArray<NSNumber*>* _nodes;
  NSArray<UIView*>* _pages;
  PeachContainerEmit _emit;
}

- (instancetype)init {
  if ((self = [super init])) {
    _view = [OneNativePagerView new];
    _view.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    _nodes = [NSMutableArray new];
    __weak PeachPager* weakSelf = self;
    _view.onScroll = ^(NSInteger position, CGFloat offset) {
      [weakSelf emit:@"onPageScroll" payload:@{@"position": @(position), @"offset": @(offset)}];
    };
    _view.onSelected = ^(NSInteger position) {
      [weakSelf emit:@"onPageSelected" payload:@{@"position": @(position)}];
    };
    _view.onStateChange = ^(NSString* state) {
      [weakSelf emit:@"onPageScrollStateChanged" payload:@{@"pageScrollState": state}];
    };
  }
  return self;
}

- (UIView*)view { return _view; }
- (void)emit:(NSString*)event payload:(NSDictionary*)payload { if (_emit) _emit(event, payload); }

- (void)configureRecord:(NSData*)record emit:(PeachContainerEmit)emit {
  auto spec = peach_container::readPager({static_cast<const uint8_t*>(record.bytes), record.length});
  if (!spec) [NSException raise:NSInvalidArgumentException format:@"invalid pager record"];
  _emit = emit;
  [_view configureWithInitialPage:NSInteger(spec->initialPage) scrollEnabled:spec->scrollEnabled
    vertical:spec->vertical rtl:spec->rtl pageMargin:spec->pageMargin overdrag:spec->overdrag
    dismissKeyboardOnDrag:spec->dismissKeyboardOnDrag];
}

- (void)command:(NSString*)name payload:(NSDictionary*)payload {
  NSNumber* value = payload[@"value"];
  if ([name isEqualToString:@"setPage"]) [_view setPage:value.integerValue];
  else if ([name isEqualToString:@"setPageWithoutAnimation"]) [_view setPageWithoutAnimation:value.integerValue];
  else if ([name isEqualToString:@"setScrollEnabledImperatively"]) [_view setScrollEnabledImperatively:value.boolValue];
  else if ([name isEqualToString:@"setEdgeSwipeWidth"]) [_view setEdgeSwipeWidth:value.doubleValue];
  else [NSException raise:NSInvalidArgumentException format:@"unknown pager command %@", name];
}

- (void)child:(peach_node)node { [_nodes addObject:@(node)]; }

- (void)mountIn:(UIView*)container views:(id<PeachViewLookup>)views {
  if (_view.superview != container) [container addSubview:_view];
  _view.frame = container.bounds;
  NSMutableArray<UIView*>* pages = [NSMutableArray arrayWithCapacity:_nodes.count];
  for (NSNumber* node in _nodes)
    if (UIView* view = [views viewForNode:node.unsignedLongLongValue]) [pages addObject:view];
  [_nodes removeAllObjects];
  if (![_pages isEqualToArray:pages]) {
    NSUInteger prefix = 0;
    while (prefix < MIN(_pages.count, pages.count) && _pages[prefix] == pages[prefix]) ++prefix;
    for (NSUInteger index = _pages.count; index > prefix; --index) [_view unmountPage:_pages[index - 1]];
    for (NSUInteger index = prefix; index < pages.count; ++index) [_view mountPage:pages[index] atIndex:index];
    _pages = pages;
  }
}

- (BOOL)ownsView:(UIView*)view { return [_pages containsObject:view]; }

- (void)detach {
  _emit = nil;
  [_view reset];
  for (UIView* page in _pages) [_view unmountPage:page];
  _pages = nil;
  [_view removeFromSuperview];
}

- (void)dealloc { [self detach]; }
@end
