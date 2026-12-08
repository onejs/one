#if ONE_GROUP_VIDEO
#import "PeachPictureInPicture.h"
#include "One-Swift.h"
#include "../../native/core/containers/media_record.h"

@implementation PeachPictureInPicture {
  UIView* _host;
  OneNativePictureInPicture* _pip;
  NSMutableArray<NSNumber*>* _nodes;
  NSArray<UIView*>* _children;
  peach_container::PictureInPicture _spec;
  PeachContainerEmit _emit;
}

- (instancetype)init {
  if ((self = [super init])) {
    _host = [UIView new];
    _host.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    _pip = [[OneNativePictureInPicture alloc] initWithHost:_host];
    [_host addSubview:_pip.layerView];
    _nodes = [NSMutableArray new];
    __weak PeachPictureInPicture* weakSelf = self;
    _pip.onChange = ^(BOOL active) {
      PeachPictureInPicture* owner = weakSelf;
      if (owner && owner->_emit) owner->_emit(@"onNativePictureInPictureChange", @{@"active": @(active)});
    };
  }
  return self;
}

- (void)configureRecord:(NSData*)record emit:(PeachContainerEmit)emit {
  auto spec = peach_container::readPictureInPicture({static_cast<const uint8_t*>(record.bytes), record.length});
  if (!spec) [NSException raise:NSInvalidArgumentException format:@"invalid picture in picture record"];
  _spec = *spec;
  _emit = emit;
}

- (void)child:(peach_node)node { [_nodes addObject:@(node)]; }

- (void)mountIn:(UIView*)container views:(id<PeachViewLookup>)views {
  if (_host.superview != container) [container addSubview:_host];
  _host.frame = container.bounds;
  NSMutableArray<UIView*>* children = [NSMutableArray arrayWithCapacity:_nodes.count];
  for (NSNumber* node in _nodes)
    if (UIView* view = [views viewForNode:node.unsignedLongLongValue]) [children addObject:view];
  [_nodes removeAllObjects];
  if (![_children isEqualToArray:children]) {
    for (UIView* child in _children) if (child.superview == _host) [child removeFromSuperview];
    for (UIView* child in children) [_host addSubview:child];
    _children = children;
  }
  [_pip configureWithActive:_spec.active autoEnter:_spec.autoEnter];
}

- (BOOL)ownsView:(UIView*)view { return NO; }

- (void)detach {
  _emit = nil;
  [_pip reset];
  [_host removeFromSuperview];
  for (UIView* child in _children) if (child.superview == _host) [child removeFromSuperview];
  _children = nil;
}

- (void)dealloc { [self detach]; }
@end
#endif
