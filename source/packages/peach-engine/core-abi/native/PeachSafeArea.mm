#import "PeachSafeArea.h"
#include "../core/core.h"
#include "../peach_core_layers.h"
#include "../../native/core/style/style_entries.h"
#include <array>

namespace {
void check(peach_status status) {
  if (status != PEACH_OK)
    [NSException raise:NSInternalInconsistencyException format:@"safe area value failed: %u", status];
}
}

@implementation PeachSafeAreaScope {
  peach_core* _core;
  peach_node _node;
  BOOL _sizeBound;
  BOOL _hasMetrics;
  BOOL _hasSentAttached;
  BOOL _sentAttached;
  BOOL _pendingAttached;
  BOOL _attachmentScheduled;
  std::array<peach_value, 8> _slots;
}
- (instancetype)initWithCore:(peach_core*)core node:(peach_node)node {
  if ((self = [super init])) {
    const int slot = peach_core_impl::slotOf(core, node);
    if (slot < 0 || !peach_core_impl::live(core, slot)) return nil;
    _core = core; _node = node;
    NSArray<NSString*>* names = @[@"top", @"right", @"bottom", @"left", @"x", @"y", @"width", @"height"];
    NSMutableDictionary* values = [NSMutableDictionary dictionary];
    for (size_t index = 0; index < _slots.size(); ++index) {
      peach_value_data data{};
      check(peach_value_create(core, &data, &_slots[index]));
      values[names[index]] = [NSString stringWithFormat:@"%llu", _slots[index]];
    }
    _values = values;
  }
  return self;
}
- (void)bindSize {
  if (_sizeBound || !_core) return;
  if (!_hasMetrics) {
    peach_mount_node record{};
    const peach_status status = peach_layers_node(_core, peach_layers_id(_node), &record);
    if (status == PEACH_E_STALE_HANDLE || (status == PEACH_OK && record.node != _node)) return;
    check(status);
    const auto& frame = record.frame;
    const double values[] = {frame.x, frame.y, frame.width, frame.height};
    for (size_t index = 0; index < std::size(values); ++index) {
      peach_value_data data{};
      data.number[0] = values[index];
      check(peach_value_set(_core, _slots[index + 4], &data));
    }
  }
  const peach_status width =
      peach_value_bind_style(_core, _node, peach_style_store::field("width"), PEACH_STYLE_POINT, _slots[6]);
  if (width == PEACH_E_STALE_HANDLE) return;
  check(width);
  const peach_status height =
      peach_value_bind_style(_core, _node, peach_style_store::field("height"), PEACH_STYLE_POINT, _slots[7]);
  if (height == PEACH_E_STALE_HANDLE) return;
  check(height);
  _sizeBound = YES;
  check(peach_value_flush(_core));
}
- (void)setChanged:(void (^)(NSDictionary*))changed {
  _changed = [changed copy];
  _hasSentAttached = NO;
}
- (void)setAttached:(BOOL)attached {
  if (!self.changed) return;
  _pendingAttached = attached;
  if (_hasSentAttached && _sentAttached == attached) return;
  if (_attachmentScheduled) return;
  _attachmentScheduled = YES;
  __weak PeachSafeAreaScope* weakSelf = self;
  // defer off UIKit's didMoveToWindow walk so transitions do not re-enter JS/mount mid-commit.
  dispatch_async(dispatch_get_main_queue(), ^{
    PeachSafeAreaScope* scope = weakSelf;
    if (!scope) return;
    scope->_attachmentScheduled = NO;
    void (^changed)(NSDictionary*) = scope.changed;
    if (!changed || !scope->_core) return;
    const BOOL current = scope->_pendingAttached;
    if (scope->_hasSentAttached && scope->_sentAttached == current) return;
    scope->_hasSentAttached = YES;
    scope->_sentAttached = current;
    changed(@{@"attached": @(current)});
  });
}
- (dispatch_block_t)stageUpdate:(PeachSafeAreaMetrics)metrics {
  if (!_core) return nil;
  _hasMetrics = YES;
  const auto& f = metrics.frame;
  const double values[] = {metrics.top, metrics.right, metrics.bottom, metrics.left, f.x, f.y, f.width, f.height};
  for (size_t index = 0; index < _slots.size(); ++index) {
    peach_value_data data{};
    data.number[0] = values[index];
    check(peach_value_set(_core, _slots[index], &data));
  }
  __weak PeachSafeAreaScope* weakSelf = self;
  return [^{
    void (^changed)(NSDictionary*) = weakSelf.changed;
    if (changed) changed(@{@"insetTop": @(metrics.top), @"insetRight": @(metrics.right),
      @"insetBottom": @(metrics.bottom), @"insetLeft": @(metrics.left), @"frameX": @(metrics.frame.x),
      @"frameY": @(metrics.frame.y), @"frameWidth": @(metrics.frame.width), @"frameHeight": @(metrics.frame.height),
      @"cornerRadius": @(metrics.cornerRadius)});
  } copy];
}
- (void)update:(PeachSafeAreaMetrics)metrics {
  dispatch_block_t notify = [self stageUpdate:metrics];
  if (!notify) return;
  check(peach_value_flush(_core));
  notify();
}
- (void)close {
  if (!_core) return;
  for (peach_value value : _slots) check(peach_value_release(_core, value));
  _core = nullptr;
  self.changed = nil;
}
- (void)dealloc { [self close]; }
@end
