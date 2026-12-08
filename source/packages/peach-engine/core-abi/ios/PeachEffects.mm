#import "PeachEffects.h"
#import "OneNativeEdgeFadeView.h"
#include "One-Swift.h"
#include "../../native/core/containers/effect_record.h"

@implementation PeachMask {
  NSMutableArray<NSNumber*>* _nodes;
  UIView* _mask;
  __weak UIView* _host;
}
- (instancetype)init {
  if ((self = [super init])) _nodes = [NSMutableArray new];
  return self;
}
- (void)configureRecord:(NSData*)record emit:(PeachContainerEmit)emit {}
- (void)child:(peach_node)node { [_nodes addObject:@(node)]; }
- (void)mountIn:(UIView*)container views:(id<PeachViewLookup>)views {
  UIView* mask = _nodes.count ? [views viewForNode:_nodes.firstObject.unsignedLongLongValue] : nil;
  if (_host != container && _host.layer.mask == _mask.layer) _host.layer.mask = nil;
  _host = container;
  _mask = mask;
  [mask removeFromSuperview];
  // retain the view separately: a live layer mask has no UIView superview.
  container.layer.mask = mask.layer;
  for (NSUInteger at = 1; at < _nodes.count; ++at) {
    UIView* child = [views viewForNode:_nodes[at].unsignedLongLongValue];
    if (child) [container addSubview:child];
  }
  [_nodes removeAllObjects];
}
- (BOOL)ownsView:(UIView*)view { return NO; }
- (void)detach {
  if (_host.layer.mask == _mask.layer) _host.layer.mask = nil;
  _mask = nil; _host = nil;
  [_nodes removeAllObjects];
}
- (void)dealloc { [self detach]; }
@end

@implementation PeachBlur {
  OneNativeBlurEffectView* _view;
  NSMutableArray<NSNumber*>* _nodes;
  NSString* _tint;
  double _intensity;
}
- (instancetype)init {
  if ((self = [super init])) {
    _nodes = [NSMutableArray new];
    _view = [OneNativeBlurEffectView new];
  }
  return self;
}
- (void)configureRecord:(NSData*)record emit:(PeachContainerEmit)emit {
  const auto spec = peach_container::readBlur({static_cast<const uint8_t*>(record.bytes), record.length});
  if (!spec) [NSException raise:NSInvalidArgumentException format:@"invalid blur record"];
  NSString* tint = PeachRecordString(spec->tint);
  const double intensity = MIN(1, MAX(0, spec->intensity));
  if ([_tint isEqualToString:tint] && _intensity == intensity) return;
  _tint = [tint copy]; _intensity = intensity;
  NSNumber* style = PeachBlurStyle(tint);
  [_view updateBlurWithStyle:style ? static_cast<UIBlurEffectStyle>(style.integerValue) : UIBlurEffectStyleRegular
                  intensity:intensity];
}
- (void)child:(peach_node)node { [_nodes addObject:@(node)]; }
- (void)mountIn:(UIView*)container views:(id<PeachViewLookup>)views {
  if (_view.superview != container) [container insertSubview:_view atIndex:0];
  if (!CGRectEqualToRect(_view.frame, container.bounds)) _view.frame = container.bounds;
  for (NSNumber* node in _nodes) {
    UIView* child = [views viewForNode:node.unsignedLongLongValue];
    if (child) [container addSubview:child];
  }
  [_nodes removeAllObjects];
}
- (BOOL)ownsView:(UIView*)view { return NO; }
- (void)detach { [_view removeFromSuperview]; [_nodes removeAllObjects]; }
- (void)dealloc { [self detach]; }
@end

@implementation PeachEdgeFade {
  OneNativeEdgeFadeView* _view;
  NSMutableArray<NSNumber*>* _nodes;
  __weak UIView* _host;
  std::optional<peach_container::EdgeFade> _spec;
}
- (instancetype)init {
  if ((self = [super init])) {
    _nodes = [NSMutableArray new];
    _view = [OneNativeEdgeFadeView new];
  }
  return self;
}
- (void)applySpec {
  if (!_spec || !_host) return;
  const auto& spec = *_spec;
  [_view configureWithFadeTop:spec.fades[0] fadeBottom:spec.fades[1] fadeLeft:spec.fades[2] fadeRight:spec.fades[3]
                     curveTop:PeachRecordString(spec.curves[0]) curveBottom:PeachRecordString(spec.curves[1])
                    curveLeft:PeachRecordString(spec.curves[2]) curveRight:PeachRecordString(spec.curves[3])
                   fadeRadius:spec.fadeRadius
                      overlay:spec.overlay
                     colorTop:spec.colors[0] colorBottom:spec.colors[1]
                    colorLeft:spec.colors[2] colorRight:spec.colors[3]];
}
- (void)configureRecord:(NSData*)record emit:(PeachContainerEmit)emit {
  _spec = peach_container::readEdgeFade({static_cast<const uint8_t*>(record.bytes), record.length});
  if (!_spec) [NSException raise:NSInvalidArgumentException format:@"invalid edge fade record"];
  [self applySpec];
}
- (void)child:(peach_node)node { [_nodes addObject:@(node)]; }
- (void)mountIn:(UIView*)container views:(id<PeachViewLookup>)views {
  if (_host != container) {
    if (_host) [_view reset];
    _host = container;
    [_view attachToView:container];
    [self applySpec];
  }
  for (NSNumber* node in _nodes) {
    UIView* child = [views viewForNode:node.unsignedLongLongValue];
    if (child) [container addSubview:child];
  }
  [_nodes removeAllObjects];
  [_view syncLayerScales];
  [_view updateLayout];
}
- (BOOL)ownsView:(UIView*)view { return NO; }
- (void)detach {
  [_view reset];
  _host = nil;
  [_nodes removeAllObjects];
}
- (void)dealloc { [self detach]; }
@end
