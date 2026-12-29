#import "PeachTableList.h"
#import "PeachMenu.h"
#import "PeachDiagnostics.h"
#import "PeachDrawnRow.h"
#import "PeachGestures.h"
#import "PeachImage.h"
#import "PeachJSC.h"
#import "PeachMount.h"
#import "PeachReactViewController.h"
#import "PeachScroll.h"
#import "PeachSwipeActions.h"
#import "PeachText.h"
#import "PeachViewPool.h"
#include "../core/core.h"
#include "../input/host_scroll.h"
#include "../peach_core_value.h"
#include "../../native/animation/motion.h"
#include "../../native/core/list/list.h"
#include "../../native/core/containers/table_list_record.h"
#include <algorithm>
#include <objc/runtime.h>
#include <cmath>
#include <optional>
#include <vector>
#import <UIKit/UIGestureRecognizerSubclass.h>

@interface PeachTablePressObserver : UIGestureRecognizer
@property(nonatomic, copy) BOOL (^beginPress)(UITouch*);
@property(nonatomic, copy) void (^endPress)(BOOL released);
@end

@implementation PeachTablePressObserver {
  UITouch* _touch;
  CGPoint _start;
  BOOL _released;
}
- (instancetype)init {
  if ((self = [super initWithTarget:nil action:nil])) {
    self.cancelsTouchesInView = NO;
    self.delaysTouchesBegan = NO;
    self.delaysTouchesEnded = NO;
  }
  return self;
}
- (BOOL)canPreventGestureRecognizer:(UIGestureRecognizer*)other { return NO; }
- (BOOL)canBePreventedByGestureRecognizer:(UIGestureRecognizer*)other { return NO; }
- (void)touchesBegan:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
  if (_touch || touches.count != 1 || !self.beginPress(touches.anyObject)) {
    self.state = UIGestureRecognizerStateFailed;
    return;
  }
  _touch = touches.anyObject;
  _start = [_touch locationInView:self.view.window];
}
- (void)touchesMoved:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
  if (!_touch) return;
  const CGPoint point = [_touch locationInView:self.view.window];
  if (std::hypot(point.x - _start.x, point.y - _start.y) > 8)
    self.state = UIGestureRecognizerStateFailed;
}
- (void)touchesEnded:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
  _released = _touch && [touches containsObject:_touch];
  self.state = UIGestureRecognizerStateFailed;
}
- (void)touchesCancelled:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
  self.state = UIGestureRecognizerStateFailed;
}
- (void)reset {
  if (_touch) self.endPress(_released);
  _released = NO;
  _touch = nil;
  [super reset];
}
@end

static peach_value PeachTableParseHandle(id raw) {
  if (!raw || raw == NSNull.null) return PEACH_VALUE_NONE;
  if ([raw isKindOfClass:NSNumber.class]) return [raw unsignedLongLongValue];
  if ([raw isKindOfClass:NSString.class]) {
    unsigned long long parsed = 0;
    if (sscanf([raw UTF8String], "%llu", &parsed) == 1) return parsed;
  }
  return PEACH_VALUE_NONE;
}

static CGFloat PeachTableOffsetForRow(UITableView* table, CGRect row, CGFloat position, CGFloat offset) {
  const CGFloat height = CGRectGetHeight(table.bounds);
  const UIEdgeInsets inset = table.adjustedContentInset;
  const CGFloat minimum = -inset.top;
  const CGFloat maximum = MAX(minimum, table.contentSize.height + inset.bottom - height);
  const CGFloat target = CGRectGetMinY(row) - position * (height - CGRectGetHeight(row)) - offset;
  return std::clamp(target, minimum, maximum);
}

@interface PeachTableView : UITableView
@property(nonatomic, copy) void (^onLayoutBounds)(CGSize size);
@property(nonatomic, copy) void (^onWindowChanged)(BOOL attached);
@end

@implementation PeachTableView {
  CGSize _lastReportedSize;
  BOOL _resizingContent;
}
- (void)setContentSize:(CGSize)size {
  const BOOL resizing = std::exchange(_resizingContent, PeachScrollKeepsOffsetOnResize(self));
  [super setContentSize:size];
  _resizingContent = resizing;
}
- (void)setContentOffset:(CGPoint)offset {
  if (!_resizingContent) [super setContentOffset:offset];
}
- (void)didMoveToWindow {
  [super didMoveToWindow];
  if (self.window) PeachNotifyContentScrollView(self);
  if (self.onWindowChanged) self.onWindowChanged(self.window != nil);
}
- (void)willMoveToSuperview:(UIView*)newSuperview {
  [super willMoveToSuperview:newSuperview];
  PeachNotifyContentScrollViewOnDetach(self, newSuperview);
}
- (void)layoutSubviews {
  const PeachStallPhaseScope tablePhase(PeachStallPhase::Table);
  [super layoutSubviews];
  const CGSize size = self.bounds.size;
  if (!CGSizeEqualToSize(size, _lastReportedSize)) {
    _lastReportedSize = size;
    if (self.onLayoutBounds) self.onLayoutBounds(size);
  }
}
@end

@interface PeachRetainedTableRows : UIView
@property(nonatomic, copy) dispatch_block_t rowParked;
- (void)releaseParkedRows;
@end

@implementation PeachRetainedTableRows
- (UIEdgeInsets)safeAreaInsets { return UIEdgeInsetsZero; }
- (void)didAddSubview:(UIView*)subview {
  [super didAddSubview:subview];
  if (_rowParked) _rowParked();
}
- (void)releaseParkedRows {
  for (UIView* row in self.subviews) [row removeFromSuperview];
}
@end

@interface PeachTableCell () <PeachInputRoot, PeachInputProjection>
@property(nonatomic) NSInteger rowIndex;
@property(nonatomic, weak) PeachJSC* runtime;
@property(nonatomic) BOOL isolatesSafeArea;
@property(nonatomic) uint64_t safeAreaRevision;
@property(nonatomic) BOOL hasListMotion;
@property(nonatomic, weak) UIView* retainedRowsHost;
- (UIView*)hostForRow:(UIView*)row;
- (void)clearHostedRowInto:(UIView*)host;
- (void)clearHostedRow;
@end

static NSString* const kPeachTableShift = @"peach.table.shift";
static NSString* const kPeachTableFade = @"peach.table.fade";
static NSString* const kPeachTableClip = @"peach.table.clip";

static void PeachRestoreTableMask(CALayer* layer, CALayer* clip) {
  CALayer* mask = clip.mask;
  clip.mask = nil;
  layer.mask = mask;
}

static void PeachStopTableMotion(PeachTableCell* cell) {
  if (!cell.hasListMotion) return;
  cell.hasListMotion = NO;
  CALayer* layer = cell.contentView.layer;
  [layer removeAnimationForKey:kPeachTableShift];
  [layer removeAnimationForKey:kPeachTableFade];
  CALayer* clip = layer.mask;
  if ([clip animationForKey:kPeachTableClip]) PeachRestoreTableMask(layer, clip);
}

enum { TableReflow = 1 };
struct PeachTableMotion {
  uint32_t flags;
  double mass, stiffness, damping, duration_ms;
};

static void PeachAnimateTableValue(CALayer* layer, NSString* key, NSString* property,
                                  double delta, const PeachTableMotion& motion, BOOL additive) {
  const double time = [layer convertTime:CACurrentMediaTime() fromLayer:nil];
  double speed = 0;
  CASpringAnimation* prior = (CASpringAnimation*)[layer animationForKey:key];
  if (prior && time < prior.beginTime + prior.duration) {
    const double from = [prior.fromValue doubleValue], to = [prior.toValue doubleValue];
    const peach_motion::RNSpringCurve curve(from, prior.stiffness, prior.damping, prior.mass,
      prior.initialVelocity * (to - from), to, true);
    const double current = curve.sample(std::max(0.0, time - prior.beginTime), &speed);
    delta += current - to;
  }
  if (std::abs(delta) < 0.001) return;
  const double target = additive ? 0 : layer.opacity;
  CASpringAnimation* animation = [CASpringAnimation animationWithKeyPath:property];
  animation.mass = motion.mass;
  animation.stiffness = motion.stiffness;
  animation.damping = motion.damping;
  animation.allowsOverdamping = YES;
  animation.initialVelocity = -speed / delta;
  animation.duration = motion.duration_ms / 1000;
  animation.beginTime = time;
  animation.fromValue = @(target + delta);
  animation.toValue = @(target);
  animation.additive = additive;
  [layer addAnimation:animation forKey:key];
}

// shows only the part of a row inside clip, from delta before its resting edge.
static void PeachClipTableRow(PeachTableCell* cell, CGRect clip, NSString* property,
                              double delta, const PeachTableMotion& motion) {
  cell.hasListMotion = YES;
  CALayer* layer = cell.contentView.layer;
  CALayer* priorMask = layer.mask;
  const BOOL hasMotionMask = [priorMask animationForKey:kPeachTableClip] != nil;
  CALayer* mask = hasMotionMask ? priorMask : [CALayer layer];
  [CATransaction begin];
  [CATransaction setDisableActions:YES];
  [CATransaction setCompletionBlock:^{
    if (layer.mask == mask && ![mask animationForKey:kPeachTableClip]) PeachRestoreTableMask(layer, mask);
  }];
  if (!hasMotionMask) {
    layer.mask = nil;
    mask.mask = priorMask;
  }
  mask.anchorPoint = CGPointZero;
  mask.backgroundColor = UIColor.whiteColor.CGColor;
  mask.bounds = CGRectMake(0, 0, CGRectGetWidth(clip), CGRectGetHeight(clip));
  mask.position = clip.origin;
  layer.mask = mask;
  PeachAnimateTableValue(mask, kPeachTableClip, property, delta, motion, YES);
  [CATransaction commit];
}

static double PeachTableRowShift(UITableViewCell* cell) {
  CABasicAnimation* shift = (CABasicAnimation*)[cell.contentView.layer animationForKey:kPeachTableShift];
  return [shift.fromValue doubleValue];
}

// a picture of a row that was on screen before its list changed.
struct PeachDepartingRow {
  UIView* picture;
  NSInteger row;
  CGRect frame;
};

@implementation PeachTableCell {
  PeachDrawnRowView* _drawn;
}
@synthesize drawnRow = _drawn;
- (instancetype)initWithStyle:(UITableViewCellStyle)style reuseIdentifier:(NSString*)reuseIdentifier {
  if ((self = [super initWithStyle:style reuseIdentifier:reuseIdentifier])) {
    self.backgroundColor = UIColor.clearColor;
    self.insetsLayoutMarginsFromSafeArea = NO;
    self.preservesSuperviewLayoutMargins = NO;
    UIView* content = self.contentView;
    content.backgroundColor = UIColor.clearColor;
    content.insetsLayoutMarginsFromSafeArea = NO;
    content.preservesSuperviewLayoutMargins = NO;
    content.clipsToBounds = YES;
    self.automaticallyUpdatesContentConfiguration = NO;
    _drawn = [[PeachDrawnRowView alloc] initWithFrame:content.bounds];
    _drawn.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    [content addSubview:_drawn];
    _rowIndex = NSNotFound;
    _isolatesSafeArea = YES;
  }
  return self;
}
- (UIView*)inputCoordinateView { return self.contentView; }
- (UIView*)hostForRow:(UIView*)row { return [_drawn hostFor:row]; }
- (void)setHostedView:(UIView*)view {
  _hostedView = view;
  [_drawn hostRow:view];
}
- (peach_node)inputOriginNode { return _hostedNode; }
- (UIEdgeInsets)safeAreaInsets {
  return _isolatesSafeArea ? UIEdgeInsetsZero : [super safeAreaInsets];
}
- (void)touchesBegan:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
  PeachDeliverViewTouches(self, PEACH_TOUCH_BEGAN, touches, event);
  [super touchesBegan:touches withEvent:event];
}
- (void)touchesMoved:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
  PeachDeliverViewTouches(self, PEACH_TOUCH_MOVED, touches, event);
  [super touchesMoved:touches withEvent:event];
}
- (void)touchesEnded:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
  PeachDeliverViewTouches(self, PEACH_TOUCH_ENDED, touches, event);
  [super touchesEnded:touches withEvent:event];
}
- (void)touchesCancelled:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
  PeachDeliverViewTouches(self, PEACH_TOUCH_CANCELLED, touches, event);
  [super touchesCancelled:touches withEvent:event];
}
- (void)clearHostedRowInto:(UIView*)host {
  UIView* hosted = _hostedView;
  const BOOL placed = hosted && hosted.superview == [self hostForRow:hosted];
  _hostedView = nil;
  _hostedNode = 0;
  // a drawn row waits off screen with its drawing for the next cell that shows it
  if ([_drawn hostRow:nil] || !placed) return;
  UIWindow* window = host.window;
  if (_isolatesSafeArea && window && self.window == window && !PeachViewContainsFirstResponder(hosted)) {
    [host addSubview:hosted];
  } else {
    [hosted removeFromSuperview];
  }
}
- (void)clearHostedRow { [self clearHostedRowInto:nil]; }
- (void)prepareForReuse {
  _rowIndex = NSNotFound;
  PeachStopTableMotion(self);
  // keep row animations out of cell reuse without leaving the window.
  [self clearHostedRowInto:_retainedRowsHost];
  [super prepareForReuse];
}
- (void)layoutSubviews {
  [super layoutSubviews];
  UIView* content = self.contentView;
  UIView* row = self.hostedView;
  if (row.superview == [self hostForRow:row] && !CGRectEqualToRect(row.frame, content.bounds)) row.frame = content.bounds;
}
@end

static PeachTableCell* PeachCellHostingRow(UIView* row) {
  UIView* content = row.superview;
  if (PeachDrawnRowView* drawn = PeachDrawnRowForShelf(content)) content = drawn.superview;
  for (UIView* ancestor = content.superview; ancestor; ancestor = ancestor.superview) {
    if (![ancestor isKindOfClass:PeachTableCell.class]) continue;
    PeachTableCell* cell = static_cast<PeachTableCell*>(ancestor);
    return cell.contentView == content && cell.hostedView == row ? cell : nil;
  }
  return nil;
}

static BOOL PeachRowInCell(UIView* row) {
  for (UIView* ancestor = row.superview; ancestor; ancestor = ancestor.superview)
    if ([ancestor isKindOfClass:PeachTableCell.class]) return YES;
  return NO;
}

namespace {
struct PeachMountedRow {
  NSInteger index;
  peach_node node;
  __weak UIView* view;
};

struct PeachMountedRange {
  size_t first = 0;
  size_t count = 0;
};

PeachMountedRange PeachDenseMountedRange(const std::vector<PeachMountedRow>& rows) {
  if (rows.empty()) return {};
  if (size_t(rows.back().index - rows.front().index) + 1 == rows.size()) return {0, rows.size()};
  PeachMountedRange longest;
  size_t start = 0;
  for (size_t i = 1; i < rows.size(); ++i) {
    if (rows[i].index - rows[i - 1].index == 1) continue;
    if (i - start > longest.count) longest = {start, i - start};
    start = i;
  }
  if (rows.size() - start > longest.count) longest = {start, rows.size() - start};
  return longest;
}

const PeachMountedRow* PeachFindMountedRow(const std::vector<PeachMountedRow>& rows,
                                         PeachMountedRange dense, NSInteger index) {
  if (rows.empty() || index < rows.front().index || index > rows.back().index) return nullptr;
  const auto offset = size_t(index - rows[dense.first].index);
  if (offset < dense.count) return &rows[dense.first + offset];
  const auto found = std::lower_bound(rows.begin(), rows.end(), index,
    [](const PeachMountedRow& row, NSInteger value) { return row.index < value; });
  return found != rows.end() && found->index == index ? &*found : nullptr;
}
}

static NSString* const kPeachTableCellIdentifier = @"PeachTableCell";

// a dequeued cell carries its row's selection, so restyle it deselected.
static void PeachSetSelectionStyle(UITableViewCell* cell, BOOL selectable) {
  const UITableViewCellSelectionStyle style =
    selectable ? UITableViewCellSelectionStyleDefault : UITableViewCellSelectionStyleNone;
  if (cell.selectionStyle == style) return;
  const BOOL selected = cell.selected;
  if (selected) [cell setSelected:NO animated:NO];
  cell.selectionStyle = style;
  if (selected) [cell setSelected:YES animated:NO];
}

// previous indices of the rows an update reordered, leaving out the most rows that kept their order
static NSIndexSet* PeachMovedTableRows(NSArray<NSString*>* previous, NSArray<NSString*>* next) {
  const NSUInteger shared = MIN(previous.count, next.count);
  NSUInteger start = 0, end = 0;
  while (start < shared && [previous[start] isEqualToString:next[start]]) ++start;
  while (end < shared - start &&
         [previous[previous.count - 1 - end] isEqualToString:next[next.count - 1 - end]]) ++end;
  NSMutableIndexSet* moved = [NSMutableIndexSet indexSet];
  if (start + end >= shared) return moved;
  NSMutableDictionary<NSString*, NSNumber*>* places = [NSMutableDictionary dictionary];
  for (NSUInteger index = start; index < next.count - end; ++index) places[next[index]] = @(index);
  std::vector<NSUInteger> tails;
  std::vector<std::pair<NSUInteger, size_t>> rows;
  for (NSUInteger row = start; row < previous.count - end; ++row) {
    NSNumber* place = places[previous[row]];
    if (!place) continue;
    const auto tail = std::lower_bound(tails.begin(), tails.end(), place.unsignedIntegerValue);
    rows.emplace_back(row, tail - tails.begin());
    if (tail == tails.end()) tails.push_back(place.unsignedIntegerValue);
    else *tail = place.unsignedIntegerValue;
  }
  size_t length = tails.size();
  NSUInteger bound = NSNotFound;
  for (size_t index = rows.size(); index--;) {
    const NSUInteger place = places[previous[rows[index].first]].unsignedIntegerValue;
    if (length && rows[index].second == length - 1 && place < bound) {
      bound = place;
      --length;
    } else [moved addIndex:rows[index].first];
  }
  return moved;
}

@implementation PeachTableList {
  peach_core* _core;
  peach_surface _surface;
  peach_node _node;
  __weak PeachMount* _mount;
  void (^_requestFrame)(void);

  PeachTableView* _table;
  UIRefreshControl* _refreshControl;
  BOOL _refreshing;
  double _refreshOffset;

  PeachRetainedTableRows* _retainedRowsHost;
  NSMutableArray<UIView*>* _departingViews;
  PeachProjectedInputView* _headerHost;
  PeachProjectedInputView* _footerHost;
  PeachProjectedInputView* _emptyHost;
  __weak UIView* _headerView;
  __weak UIView* _footerView;
  __weak UIView* _emptyView;
  peach_node _headerNode;
  peach_node _footerNode;
  peach_node _emptyNode;

  NSHashTable<UIView*>* _ownedViews;
  std::vector<peach_node> _pendingChildren;
  std::vector<PeachMountedRow> _mountedRows;
  std::vector<PeachMountedRow> _spareMountedRows;
  PeachMountedRange _denseMountedRange;

  NSArray<NSString*>* _keys;
  NSArray<NSString*>* _mountedKeys;
  NSMutableDictionary<NSString*, NSNumber*>* _keyToIndex;
  BOOL _hasCompleteKeyIndex;
  NSArray<NSNumber*>* _selectable;
  BOOL _allowsSelection;
  BOOL _selectedControlled;
  NSString* _selectedKey;
  NSString* _navigationSelectionKey;
  PeachTablePressObserver* _pressObserver;
  BOOL _navigationSelectionPending;
  BOOL _navigationViewportPrepared;
  BOOL _restoreNavigationPrefetching;
  BOOL _windowAttachPending;
  __weak id<UIViewControllerTransitionCoordinator> _coveringCoordinator;

  CGFloat _estimatedRowHeight;
  double _lead;
  BOOL _hasHeader;
  BOOL _hasFooter;
  BOOL _hasEmpty;
  CGFloat _paddingTop;
  CGFloat _paddingBottom;

  BOOL _observeScroll;
  BOOL _observeRange;
  BOOL _reportRange;
  BOOL _observeRowFrame;
  BOOL _observeViewportLayout, _observeContentLayout;
  double _scrollEventThrottleMs;
  CFTimeInterval _lastScrollEmitTime;
  UIUpdateLink* _afterCommitLink;
  CGPoint _scrollVelocity;
  BOOL _scrollWorkPending, _scrollUserInitiated, _scrollFromDrag;
  CGPoint _lastOffset;
  CFTimeInterval _lastOffsetTime;
  NSUInteger _continuousScrollTicks;
  CGFloat _lastScrollDeltaY;
  BOOL _dragging, _userDecelerating, _mounting, _commandScrolling;
  std::optional<double> _coastTargetY;
  peach::list::WindowPolicy _window;
  peach::list::RowRetention _rowRetention;
  uint32_t _planRevision;
  std::vector<uint32_t> _pinnedRows;
  peach::list::RowRange _initialRows;
  uint32_t _prefetchLookahead;
  BOOL _windowed, _initialPrefetch, _pinsChanged, _rowTrimPending;
  CGSize _lastContentSize;
  CGSize _lastViewportSize;

  peach_value _scrollOffsetY;
  std::optional<peach_container::TableList> _spec;
  NSDictionary* _edgeEffects;
  UIEdgeInsets _contentInset;
  UIEdgeInsets _appliedContentInset;
  CGFloat _adjustedTopInset;
  BOOL _hasMountedTable;
  BOOL _hasScrolled;
  BOOL _keysDirty;
  BOOL _selectionDirty;
  BOOL _rowHeightsDirty;
  NSUInteger _deferredRowHeightMin;
  BOOL _optionsDirty;
  BOOL _inTableUpdate;
  PeachTableMotion _motion;

  NSMutableDictionary<NSString*, NSNumber*>* _heightsByKey;
  __weak id<UIViewControllerTransitionCoordinator> _clearingCoordinator;
  PeachContainerEmit _emit;
}

+ (NSHashTable<PeachTableList*>*)activeTables {
  static NSHashTable<PeachTableList*>* tables = nil;
  static dispatch_once_t onceToken;
  dispatch_once(&onceToken, ^{ tables = [NSHashTable weakObjectsHashTable]; });
  return tables;
}

- (instancetype)initWithCore:(peach_core*)core
                     surface:(peach_surface)surface
                        node:(peach_node)node
                       mount:(PeachMount*)mount
                requestFrame:(void (^)(void))requestFrame {
  if ((self = [super init])) {
    _core = core;
    _surface = surface;
    _node = node;
    _mount = mount;
    _requestFrame = [requestFrame copy];
    _ownedViews = [NSHashTable weakObjectsHashTable];
    _keyToIndex = [NSMutableDictionary dictionary];
    _heightsByKey = [NSMutableDictionary dictionary];
    _estimatedRowHeight = 56.0;
    _lead = 2.0;
    _deferredRowHeightMin = NSUIntegerMax;
    _scrollOffsetY = PEACH_VALUE_NONE;
    [PeachTableList.activeTables addObject:self];
  }
  return self;
}

- (void)ensureTable {
  if (_table) return;
  _table = [[PeachTableView alloc] initWithFrame:CGRectZero style:UITableViewStylePlain];
  _table.dataSource = self;
  _table.delegate = self;
  _table.separatorStyle = UITableViewCellSeparatorStyleNone;
  _table.backgroundColor = UIColor.clearColor;
  _table.cellLayoutMarginsFollowReadableWidth = NO;
  _table.sectionHeaderTopPadding = 0;
  // an estimating table saves its position in each height update and restores it after the next scroll step
  _table.estimatedRowHeight = 0;
  _table.estimatedSectionHeaderHeight = 0;
  _table.estimatedSectionFooterHeight = 0;
  _table.delaysContentTouches = YES;
  _table.canCancelContentTouches = YES;
  [_table registerClass:PeachTableCell.class forCellReuseIdentifier:kPeachTableCellIdentifier];
  [self observePresses];
  __weak PeachTableList* weakSelf = self;
  _table.onWindowChanged = ^(BOOL attached) {
    PeachTableList* owner = weakSelf;
    if (!owner) return;
    if (!attached) {
      owner->_windowAttachPending = NO;
      [owner endInterruptedScroll];
      [owner prepareDetachedReturnKeepingRasters:NO];
    } else if (!owner->_mounting && !owner->_navigationViewportPrepared) {
      owner->_windowAttachPending = YES;
      // defer off UIKit's didMoveToWindow walk so navigation transitions never flush
      // row heights or re-enter JS on frame 1; an active coordinator flushes after landing.
      dispatch_async(dispatch_get_main_queue(), ^{
        PeachTableList* live = weakSelf;
        if (!live || !live->_windowAttachPending || !live->_table.window ||
            live->_navigationViewportPrepared || live->_clearingCoordinator ||
            live->_coveringCoordinator) return;
        live->_windowAttachPending = NO;
        [live flushRowHeightsForVisibleChange:NO];
        [live updateRange];
      });
    }
  };
  _table.onLayoutBounds = ^(CGSize size) {
    PeachTableList* owner = weakSelf;
    if (!owner) return;
    if (!CGSizeEqualToSize(size, owner->_lastViewportSize)) {
      owner->_window.invalidateGeometry();
      owner->_lastViewportSize = size;
      if (owner->_emit && owner->_observeViewportLayout) {
        owner->_emit(@"viewportLayout", @{@"width": @(size.width), @"height": @(size.height)});
      }
      [owner updateRange];
    }
    const CGSize content = owner->_table.contentSize;
    if (!CGSizeEqualToSize(content, owner->_lastContentSize)) {
      owner->_lastContentSize = content;
      if (owner->_emit && owner->_observeContentLayout) {
        owner->_emit(@"contentLayout", @{@"width": @(content.width), @"height": @(content.height)});
      }
    }
  };
}

- (BOOL)flushRowHeightsForVisibleChange:(BOOL)visibleHeightChanged {
  if (!_rowHeightsDirty || _keysDirty || _inTableUpdate || !_table.window) return NO;
  if (!visibleHeightChanged && (_dragging || _userDecelerating || _commandScrolling || _clearingCoordinator))
    return NO;
  _window.invalidateGeometry();
  _rowHeightsDirty = NO;
  _deferredRowHeightMin = NSUIntegerMax;
  _inTableUpdate = YES;
  [UIView performWithoutAnimation:^{
    if (self->_motion.flags) [self->_table performBatchUpdates:nil completion:nil];
    else {
      [self->_table beginUpdates];
      [self->_table endUpdates];
    }
    [self->_table layoutIfNeeded];
  }];
  _inTableUpdate = NO;
  return YES;
}

- (BOOL)isRestingAtTopWithInset:(CGFloat)topInset {
  return !_commandScrolling && !_dragging && !_userDecelerating &&
    !_table.isTracking && (!_hasScrolled || std::abs(_table.contentOffset.y + topInset) < 1.0);
}

- (PeachJSC*)runtime {
  UIView* root = _mount.rootView;
  if ([root isKindOfClass:PeachInputView.class]) return static_cast<PeachInputView*>(root).runtime;
  return nil;
}

- (void)prepareProjectedHost:(PeachProjectedInputView*)host forNode:(peach_node)node {
  host.inputOriginNode = node;
  PeachJSC* runtime = [self runtime];
  if (runtime && host.runtime != runtime) host.runtime = runtime;
  if (_mount.gestures) [_mount.gestures attachInput:host];
}

- (BOOL)isRowSelectable:(NSInteger)row {
  if (!_allowsSelection || row < 0 || row >= (NSInteger)_keys.count) return NO;
  if (!_selectable || row >= (NSInteger)_selectable.count) return YES;
  return [_selectable[row] boolValue];
}

- (void)observePresses {
  if (!_table) return;
  if (!_pressObserver && _allowsSelection) {
    _pressObserver = [PeachTablePressObserver new];
    __weak PeachTableList* weakSelf = self;
    __block NSString* pressedKey;
    _pressObserver.beginPress = ^BOOL(UITouch* touch) {
      PeachTableList* owner = weakSelf;
      if (!owner || !owner->_emit || owner->_table.dragging || owner->_table.decelerating) return NO;
      NSIndexPath* path = [owner->_table indexPathForRowAtPoint:[touch locationInView:owner->_table]];
      if (!path || ![owner isRowSelectable:path.row]) return NO;
      pressedKey = owner->_keys[path.row];
      owner->_emit(@"highlight", @{@"index": @(path.row), @"key": pressedKey, @"active": @YES, @"pressIntent": @YES});
      return YES;
    };
    _pressObserver.endPress = ^(BOOL released) {
      PeachTableList* owner = weakSelf;
      if (owner && owner->_emit && pressedKey) {
        NSNumber* index = [owner indexForKey:pressedKey];
        owner->_emit(@"highlight", @{@"index": index ?: @(-1), @"key": pressedKey,
          @"active": @NO, @"pressIntent": @YES, @"released": @(released)});
      }
      pressedKey = nil;
    };
    [_table addGestureRecognizer:_pressObserver];
  }
  if (_pressObserver.enabled != _allowsSelection) _pressObserver.enabled = _allowsSelection;
}

- (CGFloat)heightForRow:(NSInteger)row {
  if (row >= 0 && row < (NSInteger)_keys.count) {
    NSNumber* cached = _heightsByKey[_keys[row]];
    if (cached) return MAX(1.0, [cached doubleValue]);
  }
  return _estimatedRowHeight;
}

- (NSNumber*)indexForKey:(NSString*)key {
  if (!key) return nil;
  NSNumber* cached = _keyToIndex[key];
  if (cached || _hasCompleteKeyIndex) return cached.unsignedIntegerValue == NSNotFound ? nil : cached;
  // keep the common single-anchor lookup cheap without rescanning for other keys.
  if (_keyToIndex.count) {
    [_keyToIndex removeAllObjects];
    [_keys enumerateObjectsUsingBlock:^(NSString* value, NSUInteger index, BOOL*) {
      self->_keyToIndex[value] = @(index);
    }];
    _hasCompleteKeyIndex = YES;
    return _keyToIndex[key];
  }
  const NSUInteger index = [_keys indexOfObjectWithOptions:NSEnumerationReverse
    passingTest:^BOOL(NSString* value, NSUInteger, BOOL*) { return value == key || [value isEqual:key]; }];
  NSNumber* resolved = @(index);
  _keyToIndex[key] = resolved;
  return index == NSNotFound ? nil : resolved;
}

- (void)configureRecord:(NSData*)record emit:(PeachContainerEmit)emit {
  auto read = peach_container::readTableList({static_cast<const uint8_t*>(record.bytes), record.length});
  if (!read) [NSException raise:NSInvalidArgumentException format:@"invalid table list record"];
  _emit = [emit copy];
  _spec = std::move(read);
  const auto& spec = *_spec;
  _optionsDirty = YES;
  const auto& motion = spec.motion;
  _motion = motion ? decltype(_motion){motion->flags, motion->mass, motion->stiffness, motion->damping,
    motion->durationMs} : decltype(_motion){};
  if (_motion.mass <= 0 || _motion.stiffness <= 0 || _motion.damping <= 0 ||
      _motion.duration_ms <= 0 || _motion.duration_ms > 30000)
    _motion = {};

  // option updates can omit an unchanged key set and its selectable flags.
  NSMutableArray<NSString*>* nextKeys = nil;
  if (spec.keys) {
    nextKeys = [NSMutableArray arrayWithCapacity:spec.keys->size()];
    for (const auto& key : *spec.keys) [nextKeys addObject:PeachRecordString(key)];
    NSMutableArray<NSNumber*>* selectable = nil;
    if (spec.selectable) {
      selectable = [NSMutableArray arrayWithCapacity:spec.selectable->size()];
      for (const bool flag : *spec.selectable) [selectable addObject:@(flag)];
    }
    _selectable = selectable;
  }
  if (nextKeys && ![_keys isEqualToArray:nextKeys]) {
    if (PeachDiagnosticsEnabled)
      PeachDiagnosticEvent(PeachDiagnosticKind::TableKeysChange, peach_core_impl::slotOf(_core, _node));
    NSArray<NSString*>* previous = _keys;
    _keys = [nextKeys copy];
    [_keyToIndex removeAllObjects];
    _hasCompleteKeyIndex = NO;
    _rowRetention.remap([&](uint32_t index) -> std::optional<uint32_t> {
      if (index >= previous.count) return {};
      NSNumber* next = [self indexForKey:previous[index]];
      return next ? std::optional<uint32_t>(next.unsignedIntValue) : std::nullopt;
    });
    _initialPrefetch = YES;
    if (_heightsByKey.count > 4096) {
      NSMutableDictionary<NSString*, NSNumber*>* pruned = [NSMutableDictionary dictionaryWithCapacity:_keys.count];
      for (NSString* key in _keys) {
        NSNumber* h = _heightsByKey[key];
        if (h) pruned[key] = h;
      }
      _heightsByKey = pruned;
    }
    _keysDirty = YES;
    // the outstanding range refers to the previous row order.
    _window.keysChanged();
  }

  _allowsSelection = spec.allowsSelection;
  [self observePresses];

  const BOOL nextControlled = spec.selectedControlled;
  NSString* nextSelectedKey = PeachRecordString(spec.selectedKey);
  if (nextControlled != _selectedControlled ||
      (nextSelectedKey != _selectedKey && ![nextSelectedKey isEqualToString:_selectedKey])) {
    _selectedControlled = nextControlled;
    _selectedKey = [nextSelectedKey copy];
    _selectionDirty = YES;
  }
  NSString* nextNavigationKey = !nextControlled ? PeachRecordString(spec.navigationSelectionKey) : nil;
  if (nextNavigationKey != _navigationSelectionKey &&
      ![nextNavigationKey isEqualToString:_navigationSelectionKey]) {
    _navigationSelectionKey = [nextNavigationKey copy];
    _navigationSelectionPending = nextNavigationKey.length > 0;
    _navigationViewportPrepared = NO;
  }

  _estimatedRowHeight = spec.estimatedRowHeight ? MAX(0.0, *spec.estimatedRowHeight) : 56.0;
  _lead = spec.lead ? MAX(0.5, *spec.lead) : 2.0;
  _hasHeader = spec.hasHeader;
  _hasFooter = spec.hasFooter;
  _paddingTop = MAX(0.0, spec.paddingTop);
  _paddingBottom = MAX(0.0, spec.paddingBottom);

  _observeScroll = spec.observeScroll;
  _observeRange = spec.observeRange;
  _reportRange = spec.reportRange;
  _observeRowFrame = spec.observeRowFrame;
  if (spec.observeViewportLayout && !_observeViewportLayout) _lastViewportSize = CGSizeZero;
  if (spec.observeContentLayout && !_observeContentLayout) _lastContentSize = CGSizeZero;
  _observeViewportLayout = spec.observeViewportLayout;
  _observeContentLayout = spec.observeContentLayout;
  _windowed = spec.windowed;
  _planRevision = spec.revision;
  const uint32_t count = uint32_t(_keys.count);
  const uint32_t initial = std::min(count, spec.initialIndex);
  const peach::list::RowRange initialRows{initial, initial + std::min(count - initial, spec.initialRowCount)};
  if (_prefetchLookahead != spec.prefetchLookahead || _initialRows != initialRows) _initialPrefetch = YES;
  _initialRows = initialRows;
  _prefetchLookahead = spec.prefetchLookahead;
  std::vector<uint32_t> pinnedRows;
  for (const uint32_t index : spec.pinnedIndices)
    if (index < count) pinnedRows.push_back(index);
  std::sort(pinnedRows.begin(), pinnedRows.end());
  if (pinnedRows != _pinnedRows) {
    _pinnedRows.swap(pinnedRows);
    _pinsChanged |= _windowed && _rowRetention.hasRows();
  }
  _scrollEventThrottleMs = spec.scrollEventThrottle.value_or(16.0);
  _scrollOffsetY = PeachTableParseHandle(PeachRecordString(spec.scrollOffsetY));

  const auto& inset = spec.contentInset;  // top, right, bottom, left
  _contentInset = UIEdgeInsetsMake(inset[0], inset[3], inset[2], inset[1]);
}

- (void)child:(peach_node)node {
  _pendingChildren.push_back(node);
}

- (void)applyTableOptions {
  if (!_table || !_spec) return;
  const auto& spec = *_spec;
  if (_table.allowsSelection != _allowsSelection) _table.allowsSelection = _allowsSelection;
  const BOOL showsIndicator = spec.showsVerticalScrollIndicator.value_or(true);
  if (_table.showsVerticalScrollIndicator != showsIndicator) _table.showsVerticalScrollIndicator = showsIndicator;
  if (_table.showsHorizontalScrollIndicator) _table.showsHorizontalScrollIndicator = NO;
  const BOOL bounces = spec.bounces.value_or(true);
  if (_table.bounces != bounces) _table.bounces = bounces;
  if (_table.alwaysBounceVertical != bounces) _table.alwaysBounceVertical = bounces;
  const BOOL directionalLock = spec.directionalLockEnabled.value_or(false);
  if (_table.directionalLockEnabled != directionalLock) _table.directionalLockEnabled = directionalLock;
  const BOOL scrollEnabled = spec.scrollEnabled.value_or(true);
  if (_table.scrollEnabled != scrollEnabled) _table.scrollEnabled = scrollEnabled;
  const BOOL scrollsToTop = spec.scrollsToTop.value_or(true);
  if (_table.scrollsToTop != scrollsToTop) _table.scrollsToTop = scrollsToTop;
  const auto dismissMode = static_cast<UIScrollViewKeyboardDismissMode>(NSInteger(spec.keyboardDismissMode));
  if (_table.keyboardDismissMode != dismissMode) _table.keyboardDismissMode = dismissMode;
  const auto insetAdj = static_cast<UIScrollViewContentInsetAdjustmentBehavior>(NSInteger(spec.insetAdjustment));
  if (_table.contentInsetAdjustmentBehavior != insetAdj) _table.contentInsetAdjustmentBehavior = insetAdj;
  NSString* testID = PeachRecordString(spec.testID);
  if (_table.accessibilityIdentifier != testID && ![_table.accessibilityIdentifier isEqualToString:testID])
    _table.accessibilityIdentifier = testID;

  if (!UIEdgeInsetsEqualToEdgeInsets(_appliedContentInset, _contentInset)) {
    const UIEdgeInsets current = _table.contentInset;
    const UIEdgeInsets previous = _appliedContentInset;
    _appliedContentInset = _contentInset;
    _table.contentInset = UIEdgeInsetsMake(current.top + (_contentInset.top - previous.top),
      current.left + (_contentInset.left - previous.left), current.bottom + (_contentInset.bottom - previous.bottom),
      current.right + (_contentInset.right - previous.right));
  }

  NSMutableDictionary<NSString*, NSString*>* nextEffects = nil;
  if (spec.edgeEffects) {
    static NSArray<NSString*>* const edges = @[@"top", @"right", @"bottom", @"left"];
    nextEffects = [NSMutableDictionary dictionaryWithCapacity:4];
    for (NSUInteger edge = 0; edge < 4; ++edge) nextEffects[edges[edge]] = PeachRecordString((*spec.edgeEffects)[edge]);
  }
  if (nextEffects != _edgeEffects && ![nextEffects isEqualToDictionary:_edgeEffects]) {
    _edgeEffects = [nextEffects copy];
    PeachApplyScrollEdgeEffects(_table, _edgeEffects);
  }

  if (spec.hasRefresh) {
    if (!_refreshControl) {
      _refreshControl = [UIRefreshControl new];
      [_refreshControl addTarget:self action:@selector(didRefresh) forControlEvents:UIControlEventValueChanged];
    }
    if (_table.refreshControl != _refreshControl) _table.refreshControl = _refreshControl;
    const double offset = spec.refreshOffset.value_or(0);
    if (offset != _refreshOffset) {
      _refreshOffset = offset;
      CGRect bounds = _refreshControl.bounds;
      bounds.origin.y = -offset;
      _refreshControl.bounds = bounds;
    }
    const BOOL nextRefreshing = spec.refreshing;
    if (nextRefreshing != _refreshing) {
      _refreshing = nextRefreshing;
      if (_refreshing != _refreshControl.isRefreshing) {
        __weak PeachTableList* weakSelf = self;
        dispatch_async(dispatch_get_main_queue(), ^{
          PeachTableList* owner = weakSelf;
          if (!owner || !owner->_refreshControl || owner->_refreshing == owner->_refreshControl.isRefreshing) return;
          if (owner->_refreshing) [owner->_refreshControl beginRefreshing];
          else [owner->_refreshControl endRefreshing];
        });
      }
    }
  } else if (_refreshControl) {
    [_refreshControl endRefreshing];
    if (_table.refreshControl == _refreshControl) _table.refreshControl = nil;
    _refreshControl = nil;
    _refreshing = NO;
  }
}

- (void)didRefresh {
  if (_emit) _emit(@"refresh", @{});
}

- (void)syncControlledSelectionAnimated:(BOOL)animated {
  if (!_table) return;
  NSIndexPath* current = _table.indexPathForSelectedRow;
  if (!_selectedKey.length) {
    if (current) [_table deselectRowAtIndexPath:current animated:animated];
    return;
  }
  NSNumber* idx = [self indexForKey:_selectedKey];
  if (!idx) {
    if (current) [_table deselectRowAtIndexPath:current animated:animated];
    return;
  }
  NSIndexPath* target = [NSIndexPath indexPathForRow:idx.integerValue inSection:0];
  if (![current isEqual:target]) {
    [_table selectRowAtIndexPath:target animated:NO scrollPosition:UITableViewScrollPositionNone];
  }
}

- (BOOL)prepareNavigationSelection {
  if (!_navigationSelectionPending || _coveringCoordinator || _table.window ||
      CGRectIsEmpty(_table.bounds)) return NO;
  NSNumber* index = [self indexForKey:_navigationSelectionKey];
  if (!index || ![self isRowSelectable:index.integerValue]) return NO;
  _navigationSelectionPending = NO;
  NSIndexPath* path = [NSIndexPath indexPathForRow:index.integerValue inSection:0];
  const CGRect viewport = UIEdgeInsetsInsetRect(_table.bounds, _table.adjustedContentInset);
  const CGRect row = [_table rectForRowAtIndexPath:path];
  const BOOL visible = CGRectGetMinY(row) >= CGRectGetMinY(viewport) &&
                       CGRectGetMaxY(row) <= CGRectGetMaxY(viewport);
  if (visible && [_table.indexPathForSelectedRow isEqual:path]) return NO;
  const CGPoint previousOffset = _table.contentOffset;
  const BOOL mounting = std::exchange(_mounting, YES);
  if (!visible) {
    _navigationViewportPrepared = YES;
    // uikit otherwise keeps the old viewport's prefetched cells attached through the pop.
    if (_table.prefetchingEnabled) {
      _restoreNavigationPrefetching = YES;
      _table.prefetchingEnabled = NO;
    }
    const CGFloat y = PeachTableOffsetForRow(_table, row, 0.5, 0);
    _table.contentOffset = CGPointMake(previousOffset.x, y);
  }
  [_table selectRowAtIndexPath:path animated:NO scrollPosition:UITableViewScrollPositionNone];
  _mounting = mounting;
  const CGPoint offset = _table.contentOffset;
  if (!mounting && !CGPointEqualToPoint(offset, previousOffset))
    [self recordProgrammaticOffset:offset notify:NO];
  return !visible;
}

- (void)discardDetachedRowsFrom:(size_t)first deferRemaining:(int)deferRemaining {
  if (!_table || _table.window) return;
  const PeachInteractionState interaction = PeachDiagnosticsInteraction(CACurrentMediaTime());
  if ((interaction.touching || interaction.scrolling) && deferRemaining > 0) {
    __weak PeachTableList* weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 150 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
      [weakSelf discardDetachedRowsFrom:first deferRemaining:deferRemaining - 1];
    });
    return;
  }
  if (!first) [_retainedRowsHost releaseParkedRows];
  PeachDisableActionsScope noActions;
  // a few milliseconds a turn, so a touch that lands meanwhile is not held up
  const CFTimeInterval deadline = CACurrentMediaTime() + 0.003;
  for (size_t i = first; i < _mountedRows.size(); ++i) {
    UIView* view = _mountedRows[i].view;
    if (view && !view.superview) PeachDiscardTextRasters(view.layer);
    if (CACurrentMediaTime() < deadline || i + 1 >= _mountedRows.size()) continue;
    __weak PeachTableList* weakSelf = self;
    dispatch_async(dispatch_get_main_queue(), ^{
      [weakSelf discardDetachedRowsFrom:i + 1 deferRemaining:deferRemaining];
    });
    return;
  }
}

- (void)prepareDetachedReturnKeepingRasters:(BOOL)keep {
  if (_coveringCoordinator || _table.window ||
      (!_navigationSelectionPending && _mountedRows.empty() && !_retainedRowsHost.subviews.count)) return;
  __weak PeachTableList* weakSelf = self;
  dispatch_async(dispatch_get_main_queue(), ^{
    PeachTableList* owner = weakSelf;
    if (!owner || !owner->_table || owner->_table.window) return;
    if ([owner prepareNavigationSelection]) [owner updateRange];
    if (keep) [owner->_retainedRowsHost releaseParkedRows];
    else [owner discardDetachedRowsFrom:0 deferRemaining:40];
  });
}

- (void)discardDetachedRowsInRoute:(UIView*)route {
  if ([_table isDescendantOfView:route]) [self discardDetachedRowsFrom:0 deferRemaining:40];
}

- (void)releaseParkedRowsInRoute:(UIView*)route {
  if (!_retainedRowsHost.subviews.count || ![_table isDescendantOfView:route]) return;
  [_retainedRowsHost releaseParkedRows];
}

- (void)deferReturnPreparationInRoute:(UIView*)route
                         coordinator:(id<UIViewControllerTransitionCoordinator>)coordinator {
  if (_coveringCoordinator == coordinator || ![_table isDescendantOfView:route]) return;
  [_retainedRowsHost releaseParkedRows];
  __weak PeachTableList* weakSelf = self;
  __weak id<UIViewControllerTransitionCoordinator> covering = coordinator;
  if ([coordinator animateAlongsideTransition:nil completion:^(id<UIViewControllerTransitionCoordinatorContext> context) {
    PeachTableList* owner = weakSelf;
    if (!owner || owner->_coveringCoordinator != covering) return;
    owner->_coveringCoordinator = nil;
    // navigation owns raster lifetime for the covered route, including its rows outside the layer tree.
    if (!context.isCancelled) [owner prepareDetachedReturnKeepingRasters:YES];
  }]) _coveringCoordinator = coordinator;
}

- (void)recordProgrammaticOffset:(CGPoint)offset notify:(BOOL)notify {
  _lastOffset = offset;
  _lastOffsetTime = 0;
  [_mount markBackdropDirtyInView:_table];
  [self writeScrollOffsetValue:offset.y];
  if (notify) [self emitScrollPhase:@"scroll" coalesced:NO userInitiated:NO];
}

- (void)applySafeAreaIsolation:(BOOL)isolate revision:(uint64_t)safeRev toCell:(PeachTableCell*)cell {
  cell.safeAreaRevision = safeRev;
  if (cell.isolatesSafeArea == isolate) return;
  cell.isolatesSafeArea = isolate;
  [cell.contentView setNeedsLayout];
  [cell setNeedsLayout];
}

- (void)syncSafeAreaForCell:(PeachTableCell*)cell view:(UIView*)view {
  [self applySafeAreaIsolation:![_mount subtreeUsesSafeArea:view]
                       revision:_mount.safeAreaConsumerRevision toCell:cell];
}

- (void)syncSafeAreaIsolationForMount:(PeachMount*)mount {
  if (!_table || _mount != mount) return;
  const uint64_t safeRev = mount.safeAreaConsumerRevision;
  for (UITableViewCell* raw in _table.visibleCells) {
    if (![raw isKindOfClass:PeachTableCell.class]) continue;
    PeachTableCell* cell = static_cast<PeachTableCell*>(raw);
    if (cell.safeAreaRevision == safeRev) continue;
    if (UIView* view = cell.hostedView)
      [self applySafeAreaIsolation:![mount subtreeUsesSafeArea:view] revision:safeRev toCell:cell];
  }
}

- (void)attachRow:(NSInteger)rowIndex toCell:(PeachTableCell*)cell fitToHost:(BOOL)fitToHost {
  const auto* row = PeachFindMountedRow(_mountedRows, _denseMountedRange, rowIndex);
  UIView* hosted = cell.hostedView;
  if (!row) {
    const BOOL detached = hosted.superview == [cell hostForRow:hosted];
    [cell clearHostedRow];
    if (detached) [_mount markBackdropDirtyInView:cell];
    return;
  }
  const peach_node node = row->node;
  UIView* view = row->view;
  if (!view) return;
  const CGRect bounds = cell.contentView.bounds;
  if (hosted == view && cell.hostedNode == node && view.superview == [cell hostForRow:view]) {
    if (cell.safeAreaRevision != _mount.safeAreaConsumerRevision) [self syncSafeAreaForCell:cell view:view];
    if (fitToHost && !CGRectEqualToRect(view.frame, bounds)) view.frame = bounds;
    return;
  }
  if (PeachTableCell* previous = PeachCellHostingRow(view); previous && previous != cell)
    [previous clearHostedRowInto:_retainedRowsHost];
  if (hosted != view) [cell clearHostedRowInto:_retainedRowsHost];
  if (!cell.runtime) cell.runtime = [self runtime];
  [_mount.gestures attachInput:cell];
  cell.hostedView = view;
  cell.hostedNode = node;
  if (UIView* host = [cell hostForRow:view]; view.superview != host) {
    if (fitToHost && !view.superview && !CGRectEqualToRect(view.frame, bounds)) view.frame = bounds;
    [host addSubview:view];
  }
  [self syncSafeAreaForCell:cell view:view];
  if (fitToHost && !CGRectEqualToRect(view.frame, bounds)) view.frame = bounds;
  [_mount markBackdropDirtyInView:cell];
}

- (void)stopRowMotion {
  for (PeachTableCell* cell in _table.visibleCells) PeachStopTableMotion(cell);
  for (UIView* view in _departingViews) [view removeFromSuperview];
  [_departingViews removeAllObjects];
}

- (UITableViewCell*)visibleCellAtRow:(NSInteger)row {
  if (row < 0 || row >= (NSInteger)_keys.count) return nil;
  return [_table cellForRowAtIndexPath:[NSIndexPath indexPathForRow:row inSection:0]];
}

// new rows are uncovered by the row below them as it moves away.
- (void)unfoldRows:(NSIndexSet*)entering inserted:(NSArray<NSIndexPath*>*)inserted {
  NSMutableIndexSet* added = [NSMutableIndexSet indexSet];
  for (NSIndexPath* path in inserted) [added addIndex:path.row];
  const CGFloat reach = CGRectGetHeight(_table.bounds);
  [entering enumerateRangesUsingBlock:^(NSRange run, BOOL*) {
    NSUInteger first = run.location, next = NSMaxRange(run);
    while (first > 0 && [added containsIndex:first - 1]) --first;
    while ([added containsIndex:next]) ++next;
    const CGFloat top = CGRectGetMinY([self->_table rectForRowAtIndexPath:[NSIndexPath indexPathForRow:first inSection:0]]);
    const CGFloat bottom = CGRectGetMaxY([self->_table rectForRowAtIndexPath:[NSIndexPath indexPathForRow:next - 1 inSection:0]]);
    const double carried = PeachTableRowShift([self visibleCellAtRow:(NSInteger)first - 1]);
    UITableViewCell* below = [self visibleCellAtRow:next];
    const CGFloat edge = below ? bottom : MIN(bottom, top + reach);
    const double travel = below ? PeachTableRowShift(below) - carried : top - edge;
    for (NSUInteger row = run.location; row < NSMaxRange(run); ++row) {
      PeachTableCell* cell = (PeachTableCell*)[self visibleCellAtRow:row];
      if (!cell) continue;
      cell.hasListMotion = YES;
      CALayer* layer = cell.contentView.layer;
      PeachAnimateTableValue(layer, kPeachTableShift, @"position.y", carried, self->_motion, YES);
      PeachAnimateTableValue(layer, kPeachTableFade, @"opacity", -1, self->_motion, NO);
      const CGFloat rowEdge = edge - CGRectGetMinY(cell.frame);
      const CGFloat height = edge - top + reach;
      PeachClipTableRow(cell, CGRectMake(0, rowEdge - height, CGRectGetWidth(layer.bounds), height),
        @"position.y", travel, self->_motion);
    }
  }];
}

// removed rows are covered by the row below them, and kept rows pushed off screen slide out.
- (void)foldRows:(const std::vector<PeachDepartingRow>&)departing
            from:(NSArray<NSString*>*)keys
        viewport:(CGRect)viewport {
  if (departing.empty()) return;
  const CGFloat reach = CGRectGetHeight(_table.bounds), width = CGRectGetWidth(_table.bounds);
  const CGFloat scrolled = CGRectGetMinY(_table.bounds) - CGRectGetMinY(viewport);
  if (!_departingViews) _departingViews = [NSMutableArray array];
  NSMutableArray<UIView*>* views = [NSMutableArray array];
  [CATransaction begin];
  [CATransaction setDisableActions:YES];
  __weak PeachTableList* weakSelf = self;
  [CATransaction setCompletionBlock:^{
    PeachTableList* strong = weakSelf;
    for (UIView* view in views) [view removeFromSuperview];
    if (strong) [strong->_departingViews removeObjectsInArray:views];
  }];
  for (size_t start = 0; start < departing.size();) {
    const auto& row = departing[start];
    NSNumber* index = [self indexForKey:keys[row.row]];
    if (index && [self visibleCellAtRow:index.integerValue]) {
      ++start;
      continue;
    }
    UIView* host = [[UIView alloc] init];
    host.userInteractionEnabled = NO;
    host.accessibilityElementsHidden = YES;
    if (index) {
      ++start;
      NSIndexPath* path = [NSIndexPath indexPathForRow:index.integerValue inSection:0];
      const CGFloat y = CGRectGetMinY(row.frame) + scrolled;
      const CGFloat travel = std::clamp(CGRectGetMinY([_table rectForRowAtIndexPath:path]) - y, -reach, reach);
      host.frame = CGRectMake(0, y + travel, width, CGRectGetHeight(row.frame));
      [host addSubview:row.picture];
      [_table insertSubview:host atIndex:0];
      [views addObject:host];
      PeachAnimateTableValue(host.layer, kPeachTableShift, @"position.y", -travel, _motion, YES);
      continue;
    }
    size_t end = start + 1;
    while (end < departing.size() && departing[end].row == departing[end - 1].row + 1 &&
           ![self indexForKey:keys[departing[end].row]]) ++end;
    NSInteger above = row.row - 1, below = departing[end - 1].row + 1;
    while (above >= 0 && ![self indexForKey:keys[above]]) --above;
    while (below < (NSInteger)keys.count && ![self indexForKey:keys[below]]) ++below;
    UITableViewCell* aboveCell = above >= 0
      ? [self visibleCellAtRow:[self indexForKey:keys[above]].integerValue] : nil;
    UITableViewCell* belowCell = below < (NSInteger)keys.count
      ? [self visibleCellAtRow:[self indexForKey:keys[below]].integerValue] : nil;
    const double carried = PeachTableRowShift(aboveCell);
    const CGFloat oldTop = CGRectGetMinY(row.frame);
    const CGFloat height = CGRectGetMaxY(departing[end - 1].frame) - oldTop;
    const CGFloat y = oldTop + scrolled - carried;
    host.frame = CGRectMake(0, y, width, height);
    for (; start < end; ++start) {
      UIView* picture = departing[start].picture;
      picture.frame = CGRectOffset(picture.bounds, 0, CGRectGetMinY(departing[start].frame) - oldTop);
      [host addSubview:picture];
    }
    const CGFloat edge = belowCell ? CGRectGetMinY(belowCell.frame) - y : 0;
    const double travel = belowCell ? PeachTableRowShift(belowCell) - carried : height;
    CALayer* mask = [CALayer layer];
    mask.anchorPoint = CGPointZero;
    mask.backgroundColor = UIColor.whiteColor.CGColor;
    mask.bounds = CGRectMake(0, 0, width, height + reach);
    mask.position = CGPointMake(0, edge - height - reach);
    host.layer.mask = mask;
    host.layer.opacity = 0;
    [_table insertSubview:host atIndex:0];
    [views addObject:host];
    PeachAnimateTableValue(mask, kPeachTableClip, @"position.y", travel, _motion, YES);
    PeachAnimateTableValue(host.layer, kPeachTableShift, @"position.y", carried, _motion, YES);
    PeachAnimateTableValue(host.layer, kPeachTableFade, @"opacity", 1, _motion, NO);
  }
  [_departingViews addObjectsFromArray:views];
  [CATransaction commit];
}

- (void)mountIn:(UIView*)container views:(id<PeachViewLookup>)views {
  _mounting = YES;
  [self ensureTable];
  const peach_core_impl::SurfaceScope scope(_core, _surface);
  const int slot = peach_core_impl::slotOf(_core, _node);
  const CGSize size = container.bounds.size;
  const auto padding = peach_core_impl::cssScrollPadding(_core, slot, size.width, size.height);
  const UIEdgeInsets indicator = UIEdgeInsetsMake(padding[0], padding[3], padding[2], padding[1]);
  if (!UIEdgeInsetsEqualToEdgeInsets(_table.verticalScrollIndicatorInsets, indicator)) {
    _table.verticalScrollIndicatorInsets = indicator;
    _table.horizontalScrollIndicatorInsets = indicator;
  }
  NSString* anchorKey = nil;
  CGFloat anchorPosition = 0;
  const CGFloat headerHeight = CGRectGetHeight(_table.tableHeaderView.frame);
  const CGRect previousViewport = _table.bounds;
  const CGFloat previousTopInset = _table.adjustedContentInset.top;
  const BOOL followTop = !_hasMountedTable || [self isRestingAtTopWithInset:previousTopInset];
  const BOOL animate = _motion.flags && _hasMountedTable && _table.window &&
    !_dragging && !_userDecelerating && !_commandScrolling &&
    !_table.isTracking && !_table.isDecelerating && CGRectGetHeight(previousViewport) > 0;
  const BOOL reflow = animate && !UIAccessibilityIsReduceMotionEnabled() && (_motion.flags & TableReflow);
  NSMutableDictionary<NSString*, NSValue*>* oldFrames = reflow ? [NSMutableDictionary dictionary] : nil;
  const CGRect nearViewport = CGRectInset(previousViewport, 0, -CGRectGetHeight(previousViewport));
  for (NSIndexPath* path in reflow ? [_table indexPathsForRowsInRect:nearViewport] : nil) {
    if (path.row < (NSInteger)_mountedKeys.count)
      oldFrames[_mountedKeys[path.row]] = [NSValue valueWithCGRect:[_table rectForRowAtIndexPath:path]];
  }
  const BOOL anchors = peach_core_impl::cssStyleScrollPresentation(_core, slot).overflowAnchor;
  const BOOL preserveOffset = !_commandScrolling && !anchors && _hasMountedTable;
  if (!followTop && !_commandScrolling && anchors && previousViewport.origin.y > -previousTopInset) {
    const CGRect region = UIEdgeInsetsInsetRect(previousViewport, indicator);
    NSIndexSet* moved = _keysDirty ? PeachMovedTableRows(_mountedKeys, _keys) : nil;
    for (NSIndexPath* path in [_table indexPathsForRowsInRect:region]) {
      if (path.row >= (NSInteger)_mountedKeys.count) break;
      // the first row that stayed holds the view. one that moved away would drag it along.
      if (_keysDirty && ([moved containsIndex:path.row] || ![self indexForKey:_mountedKeys[path.row]])) continue;
      anchorKey = _mountedKeys[path.row];
      anchorPosition = CGRectGetMinY([_table rectForRowAtIndexPath:path]) - previousViewport.origin.y;
      break;
    }
  }
  if (!_retainedRowsHost) {
    _retainedRowsHost = [[PeachRetainedTableRows alloc] initWithFrame:CGRectZero];
    _retainedRowsHost.hidden = YES;
    _retainedRowsHost.userInteractionEnabled = NO;
    _retainedRowsHost.accessibilityElementsHidden = YES;
    // stop UIKit's _UITintColorVisitor from walking parked offscreen rows when sheets present.
    _retainedRowsHost.tintAdjustmentMode = UIViewTintAdjustmentModeNormal;
    __weak PeachTableList* weakSelf = self;
    _retainedRowsHost.rowParked = ^{ [weakSelf scheduleRowTrim]; };
  }
  if (_retainedRowsHost.superview != container) [container addSubview:_retainedRowsHost];
  if (!CGRectEqualToRect(_table.frame, container.bounds)) _table.frame = container.bounds;
  if (_optionsDirty) {
    _optionsDirty = NO;
    [self applyTableOptions];
  }
  if (_table.superview != container) [container addSubview:_table];

  std::vector<peach_node> children;
  children.swap(_pendingChildren);

  size_t cursor = 0;
  peach_node nextHeaderNode = 0;
  peach_node nextFooterNode = 0;
  peach_node nextEmptyNode = 0;
  if (_hasHeader && cursor < children.size()) nextHeaderNode = children[cursor++];
  if (_hasFooter && cursor < children.size()) nextFooterNode = children[cursor++];
  if (_hasEmpty && cursor < children.size()) nextEmptyNode = children[cursor++];

  [_ownedViews removeAllObjects];

  // Header (also carries contentStyle.paddingTop so y=0 rests below floating chrome)
  UIView* nextHeaderView = nextHeaderNode ? [views viewForNode:nextHeaderNode] : nil;
  const CGSize headerSize = nextHeaderNode ? [views layoutSizeForNode:nextHeaderNode] : CGSizeZero;
  const CGFloat headerContentH = nextHeaderView ? MAX(0.0, headerSize.height) : 0.0;
  const CGFloat headerTotalH = _paddingTop + headerContentH;
  if (nextHeaderView || headerTotalH > 0.5) {
    if (nextHeaderView) [_ownedViews addObject:nextHeaderView];
    const CGFloat w = MAX(_table.bounds.size.width, headerSize.width);
    if (!_headerHost) {
      _headerHost = [[PeachProjectedInputView alloc] initWithFrame:CGRectMake(0, 0, w, headerTotalH)];
      _headerHost.backgroundColor = UIColor.clearColor;
    }
    if (nextHeaderNode) [self prepareProjectedHost:_headerHost forNode:nextHeaderNode];
    else _headerHost.inputOriginNode = 0;
    if (_headerView && _headerView != nextHeaderView && _headerView.superview == _headerHost)
      [_headerView removeFromSuperview];
    if (nextHeaderView && nextHeaderView.superview != _headerHost) [_headerHost addSubview:nextHeaderView];
    // projected input reads points in host coordinates, so the padding sits above the header origin.
    CGRect bounds = _headerHost.bounds;
    if (bounds.origin.y != -_paddingTop) {
      bounds.origin.y = -_paddingTop;
      _headerHost.bounds = bounds;
    }
    const CGRect childFrame = CGRectMake(0, 0, w, headerContentH);
    const BOOL sizeChanged = std::abs(_headerHost.frame.size.height - headerTotalH) > 0.5 ||
                             std::abs(_headerHost.frame.size.width - w) > 0.5;
    if (sizeChanged || _table.tableHeaderView != _headerHost) {
      _headerHost.frame = CGRectMake(0, 0, w, headerTotalH);
      if (nextHeaderView) nextHeaderView.frame = childFrame;
      _table.tableHeaderView = _headerHost;
    } else if (nextHeaderView && !CGRectEqualToRect(nextHeaderView.frame, childFrame)) {
      nextHeaderView.frame = childFrame;
    }
    _headerView = nextHeaderView;
    _headerNode = nextHeaderNode;
  } else {
    if (_table.tableHeaderView) _table.tableHeaderView = nil;
    if (_headerView.superview == _headerHost) [_headerView removeFromSuperview];
    _headerView = nil;
    _headerNode = 0;
  }

  // Footer (also carries contentStyle.paddingBottom so bottom rows clear floating bars)
  UIView* nextFooterView = nextFooterNode ? [views viewForNode:nextFooterNode] : nil;
  const CGSize footerSize = nextFooterNode ? [views layoutSizeForNode:nextFooterNode] : CGSizeZero;
  const CGFloat footerContentH = nextFooterView ? MAX(0.0, footerSize.height) : 0.0;
  const CGFloat footerTotalH = footerContentH + _paddingBottom;
  if (nextFooterView || footerTotalH > 0.5) {
    if (nextFooterView) [_ownedViews addObject:nextFooterView];
    const CGFloat w = MAX(_table.bounds.size.width, footerSize.width);
    if (!_footerHost) {
      _footerHost = [[PeachProjectedInputView alloc] initWithFrame:CGRectMake(0, 0, w, footerTotalH)];
      _footerHost.backgroundColor = UIColor.clearColor;
    }
    if (nextFooterNode) [self prepareProjectedHost:_footerHost forNode:nextFooterNode];
    else _footerHost.inputOriginNode = 0;
    if (_footerView && _footerView != nextFooterView && _footerView.superview == _footerHost)
      [_footerView removeFromSuperview];
    if (nextFooterView && nextFooterView.superview != _footerHost) [_footerHost addSubview:nextFooterView];
    const CGRect childFrame = CGRectMake(0, 0, w, footerContentH);
    const CGFloat halfPixel = 0.5 / (_table.traitCollection.displayScale > 0
        ? _table.traitCollection.displayScale
        : (_table.window.screen.scale > 0 ? _table.window.screen.scale : 3.0));
    const BOOL sizeChanged = std::abs(_footerHost.frame.size.height - footerTotalH) > halfPixel ||
                             std::abs(_footerHost.frame.size.width - w) > halfPixel;
    if (sizeChanged || _table.tableFooterView != _footerHost) {
      _footerHost.frame = CGRectMake(0, 0, w, footerTotalH);
      if (nextFooterView) nextFooterView.frame = childFrame;
      _table.tableFooterView = _footerHost;
    } else if (nextFooterView && !CGRectEqualToRect(nextFooterView.frame, childFrame)) {
      nextFooterView.frame = childFrame;
    }
    _footerView = nextFooterView;
    _footerNode = nextFooterNode;
  } else {
    if (_table.tableFooterView) _table.tableFooterView = nil;
    if (_footerView.superview == _footerHost) [_footerView removeFromSuperview];
    _footerView = nil;
    _footerNode = 0;
  }

  // Empty state (shown only when keys.count == 0)
  UIView* nextEmptyView = (nextEmptyNode && _keys.count == 0) ? [views viewForNode:nextEmptyNode] : nil;
  if (nextEmptyView) {
    [_ownedViews addObject:nextEmptyView];
    if (!_emptyHost) {
      _emptyHost = [[PeachProjectedInputView alloc] initWithFrame:_table.bounds];
      _emptyHost.backgroundColor = UIColor.clearColor;
      _emptyHost.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    }
    [self prepareProjectedHost:_emptyHost forNode:nextEmptyNode];
    if (_emptyView && _emptyView != nextEmptyView && _emptyView.superview == _emptyHost)
      [_emptyView removeFromSuperview];
    if (nextEmptyView.superview != _emptyHost) [_emptyHost addSubview:nextEmptyView];
    if (_table.backgroundView != _emptyHost) _table.backgroundView = _emptyHost;
    nextEmptyView.frame = _emptyHost.bounds;
    _emptyView = nextEmptyView;
    _emptyNode = nextEmptyNode;
  } else {
    if (_table.backgroundView) _table.backgroundView = nil;
    if (_emptyView.superview == _emptyHost) [_emptyView removeFromSuperview];
    _emptyView = nil;
    _emptyNode = 0;
  }

  // Map mounted row children to item indices and measure their heights from C++ Yoga layout.
  std::vector<PeachMountedRow> nextRows;
  nextRows.swap(_spareMountedRows);
  nextRows.reserve(children.size() - cursor);
  bool unorderedRows = false;
  NSInteger firstHeightChange = NSNotFound;
  std::vector<NSInteger> changedHeights;
  NSMutableIndexSet* resized = reflow ? [NSMutableIndexSet indexSet] : nil;
  const CGFloat fallbackHeight = _estimatedRowHeight;
  while (cursor < children.size()) {
    const peach_node rowNode = children[cursor++];
    const uint32_t itemIndex = peach::list::boundIndex(*_core->active->lists,
      peach_core_impl::slotOf(_core, rowNode));
    if (itemIndex >= _keys.count) continue;
    UIView* rowView = [_mount viewForTableRow:rowNode];
    if (!rowView) continue;
    if (!nextRows.empty() && nextRows.back().index >= itemIndex) unorderedRows = true;
    nextRows.push_back({itemIndex, rowNode, rowView});
    [_ownedViews addObject:rowView];
    // the mount places a row it did not know the table owns in the container at its css
    // frame; until a cell shows it, it waits hidden like a row its cell gave back.
    if (rowView.superview && rowView.superview != _retainedRowsHost && !PeachRowInCell(rowView)) {
      if (_table.window && rowView.window == _table.window) [_retainedRowsHost addSubview:rowView];
      else [rowView removeFromSuperview];
    }

    const CGSize measured = [views layoutSizeForNode:rowNode];
    if (measured.height > 0.5) {
      NSString* key = _keys[itemIndex];
      NSNumber* prev = _heightsByKey[key];
      const CGFloat prior = prev ? MAX(1.0, [prev doubleValue]) : fallbackHeight;
      const CGFloat clamped = MAX(1.0, measured.height);
      if (!prev || std::abs([prev doubleValue] - measured.height) > 0.5) {
        _heightsByKey[key] = @(measured.height);
        if (std::abs(prior - clamped) > 0.5) {
          firstHeightChange = MIN(firstHeightChange, itemIndex);
          changedHeights.push_back(itemIndex);
        }
        if (prev && oldFrames[key] && CGRectIntersectsRect(oldFrames[key].CGRectValue, previousViewport) &&
            std::abs(prior - clamped) > 0.5)
          [resized addIndex:itemIndex];
      }
    }
  }
  if (unorderedRows) {
    std::stable_sort(nextRows.begin(), nextRows.end(),
      [](const PeachMountedRow& a, const PeachMountedRow& b) { return a.index < b.index; });
    // repeated indices use the last view in their authored order.
    const auto distinct = std::unique(nextRows.rbegin(), nextRows.rend(),
      [](const PeachMountedRow& a, const PeachMountedRow& b) { return a.index == b.index; });
    nextRows.erase(nextRows.begin(), distinct.base());
  }
  children.clear();
  if (_pendingChildren.empty() && _pendingChildren.capacity() < children.capacity())
    _pendingChildren.swap(children);

  const BOOL anyHeightChanged = firstHeightChange != NSNotFound;
  BOOL visibleHeightChanged = NO;
  if (anyHeightChanged) {
    NSArray<NSIndexPath*>* visible = _table.indexPathsForVisibleRows;
    visibleHeightChanged = !visible.count;
    for (NSIndexPath* path in visible) {
      if (std::find(changedHeights.begin(), changedHeights.end(), path.row) == changedHeights.end())
        continue;
      visibleHeightChanged = YES;
      break;
    }
  }

  NSArray<NSString*>* departingKeys = _mountedKeys;
  std::vector<PeachDepartingRow> departing;
  if (reflow && _keysDirty) {
    const BOOL grows = _keys.count > _mountedKeys.count;
    // snapshotting crosses into the render server. rows that still fit below
    // the scroll anchor after measurement animate on their own cells.
    NSNumber* anchor = [self indexForKey:anchorKey];
    NSRange staying = NSMakeRange(anchor.unsignedIntegerValue, 0);
    const UIEdgeInsets inset = _table.adjustedContentInset;
    if (grows && (followTop || anchor) && inset.top >= 0 && inset.bottom >= 0) {
      CGFloat y = followTop ? CGRectGetHeight(_table.tableHeaderView.frame) + inset.top : anchorPosition;
      while (NSMaxRange(staying) < _keys.count) {
        const CGFloat height = [self heightForRow:NSMaxRange(staying)];
        if (height <= 0 || y + height > CGRectGetHeight(_table.bounds)) break;
        if (y < 0) ++staying.location;
        else ++staying.length;
        y += height;
      }
    }
    for (NSIndexPath* path in _table.indexPathsForVisibleRows) {
      if (path.row >= (NSInteger)_mountedKeys.count) continue;
      NSNumber* index = [self indexForKey:_mountedKeys[path.row]];
      if (index && (!grows || NSLocationInRange(index.unsignedIntegerValue, staying))) continue;
      UIView* picture = [[_table cellForRowAtIndexPath:path].contentView snapshotViewAfterScreenUpdates:NO];
      if (picture) departing.push_back({picture, path.row, [_table rectForRowAtIndexPath:path]});
    }
  }

  // Detach any row views that left the window.
  auto next = nextRows.begin();
  for (const auto& oldRow : _mountedRows) {
    while (next != nextRows.end() && next->index < oldRow.index) ++next;
    if (next == nextRows.end() || next->index != oldRow.index || next->node != oldRow.node) {
      UIView* view = oldRow.view;
      if (PeachTableCell* cell = PeachCellHostingRow(view)) [cell clearHostedRow];
      else if (view.superview == _retainedRowsHost || [view.superview isKindOfClass:PeachProjectedInputView.class])
        [view removeFromSuperview];
    }
  }
  if (PeachDiagnosticsEnabled && _hasMountedTable &&
      !std::ranges::equal(_mountedRows, nextRows, {}, &PeachMountedRow::index, &PeachMountedRow::index))
    PeachDiagnosticEvent(PeachDiagnosticKind::TableWindowChange, slot);
  _mountedRows.swap(nextRows);
  _window.mountedChanged();
  _denseMountedRange = PeachDenseMountedRange(_mountedRows);
  nextRows.clear();
  if (_spareMountedRows.capacity() < nextRows.capacity()) _spareMountedRows.swap(nextRows);
  if (anyHeightChanged) {
    _rowHeightsDirty = YES;
    _deferredRowHeightMin = MIN(_deferredRowHeightMin, NSUInteger(firstHeightChange));
  }

  for (const auto& row : _mountedRows) {
    if (row.view && [_mount subtreeChangedForNode:row.node]) PeachDrawnRowChanged(row.view);
  }

  const BOOL keysChanged = _keysDirty;
  BOOL flushedRowHeights = NO;
  // a list off screen behind a push diffs its rows too, so the cells it keeps are
  // not all rebuilt as it returns at the start of the pop.
  // uikit counts rows lazily, so a table that never laid out its mounted keys counts
  // the next ones and has nothing to diff from.
  const BOOL diffKeys = _hasMountedTable && keysChanged && (_motion.flags || !_table.window) &&
    [_table numberOfRowsInSection:0] == (NSInteger)_mountedKeys.count;
  NSMutableArray<NSIndexPath*>* inserted = diffKeys ? [NSMutableArray array] : nil;
  BOOL removedVisible = NO;
  if (!_hasMountedTable || keysChanged) {
    NSString* priorSelectedKey = nil;
    if (_selectedControlled) {
      priorSelectedKey = _selectedKey;
    } else if (_selectionDirty) {
      [self syncControlledSelectionAnimated:NO];
    } else if (_hasMountedTable && _table.indexPathForSelectedRow) {
      const NSInteger prevRow = _table.indexPathForSelectedRow.row;
      if (prevRow >= 0 && prevRow < (NSInteger)_mountedKeys.count) priorSelectedKey = _mountedKeys[prevRow];
    }
    NSArray<NSString*>* priorKeys = _mountedKeys;
    _hasMountedTable = YES;
    _mountedKeys = _keys;
    _keysDirty = NO;
    _selectionDirty = NO;
    _rowHeightsDirty = NO;
    _deferredRowHeightMin = NSUIntegerMax;
    _inTableUpdate = YES;
    if (diffKeys) {
      NSOrderedCollectionDifference<NSString*>* difference =
        [_keys differenceFromArray:priorKeys withOptions:NSOrderedCollectionDifferenceCalculationInferMoves];
      NSMutableArray<NSIndexPath*>* deleted = [NSMutableArray array];
      for (NSOrderedCollectionChange<NSString*>* removal in difference.removals) {
        if (removal.associatedIndex != NSNotFound) continue;
        [deleted addObject:[NSIndexPath indexPathForRow:removal.index inSection:0]];
        if (oldFrames[removal.object] &&
            CGRectIntersectsRect(oldFrames[removal.object].CGRectValue, previousViewport))
          removedVisible = YES;
      }
      for (NSOrderedCollectionChange<NSString*>* insertion in difference.insertions)
        if (insertion.associatedIndex == NSNotFound)
          [inserted addObject:[NSIndexPath indexPathForRow:insertion.index inSection:0]];
      [UIView performWithoutAnimation:^{
        [self->_table performBatchUpdates:^{
          [self->_table deleteRowsAtIndexPaths:deleted withRowAnimation:UITableViewRowAnimationNone];
          [self->_table insertRowsAtIndexPaths:inserted withRowAnimation:UITableViewRowAnimationNone];
          for (NSOrderedCollectionChange<NSString*>* removal in difference.removals)
            if (removal.associatedIndex != NSNotFound)
              [self->_table moveRowAtIndexPath:[NSIndexPath indexPathForRow:removal.index inSection:0]
                 toIndexPath:[NSIndexPath indexPathForRow:removal.associatedIndex inSection:0]];
        } completion:nil];
      }];
      // off screen nothing re-attaches the kept cells before the list returns.
      if (!_table.window) {
        for (NSIndexPath* path in _table.indexPathsForVisibleRows) {
          PeachTableCell* cell = static_cast<PeachTableCell*>([_table cellForRowAtIndexPath:path]);
          if (![cell isKindOfClass:PeachTableCell.class] || path.row >= (NSInteger)_keys.count) continue;
          cell.rowIndex = path.row;
          [self attachRow:path.row toCell:cell fitToHost:YES];
        }
      }
    }
    [UIView performWithoutAnimation:^{
      if (!diffKeys) [self->_table reloadData];
      if (priorSelectedKey.length) {
        NSNumber* idx = [self indexForKey:priorSelectedKey];
        if (idx && [self isRowSelectable:idx.integerValue]) {
          [self->_table selectRowAtIndexPath:[NSIndexPath indexPathForRow:idx.integerValue inSection:0]
                                    animated:NO
                              scrollPosition:UITableViewScrollPositionNone];
        }
      }
    }];
    _inTableUpdate = NO;
  } else {
    // Fast path: attach newly mounted views straight into visible cells without per-row rect lookups.
    for (UITableViewCell* raw in _table.visibleCells) {
      if (![raw isKindOfClass:PeachTableCell.class]) continue;
      PeachTableCell* cell = static_cast<PeachTableCell*>(raw);
      NSInteger row = cell.rowIndex;
      if (row == NSNotFound) {
        NSIndexPath* path = [_table indexPathForCell:cell];
        if (!path) continue;
        row = path.row;
        cell.rowIndex = row;
      }
      PeachSetSelectionStyle(cell, [self isRowSelectable:row]);
      [self attachRow:row toCell:cell fitToHost:YES];
    }
    flushedRowHeights = [self flushRowHeightsForVisibleChange:visibleHeightChanged];
    if (_selectionDirty) {
      _selectionDirty = NO;
      [self syncControlledSelectionAnimated:YES];
    }
  }
  if (UIWindow* window = _table.window) {
    const CGFloat scale = window.screen.scale ?: UIScreen.mainScreen.scale;
    for (const auto& row : _mountedRows) {
      UIView* view = row.view;
      if (view && view.superview == _retainedRowsHost) PeachDrawnRowPrepare(view, scale);
    }
  }

  const BOOL geometryChanged = keysChanged || flushedRowHeights ||
    headerHeight != CGRectGetHeight(_table.tableHeaderView.frame);
  const NSNumber* anchorIndex = geometryChanged ? [self indexForKey:anchorKey] : nil;
  const BOOL needsOffsetSync = followTop || ((anchorIndex || preserveOffset) && geometryChanged);
  if (geometryChanged && needsOffsetSync) [_table layoutIfNeeded];
  if (needsOffsetSync) {
    const UIEdgeInsets inset = _table.adjustedContentInset;
    const CGFloat minimum = -inset.top;
    const CGFloat maximum = MAX(minimum, _table.contentSize.height + inset.bottom - _table.bounds.size.height);
    CGFloat y = followTop ? minimum : previousViewport.origin.y;
    if (anchorIndex) {
      NSIndexPath* path = [NSIndexPath indexPathForRow:anchorIndex.integerValue inSection:0];
      y = CGRectGetMinY([_table rectForRowAtIndexPath:path]) - anchorPosition;
    }
    const BOOL bouncing = PeachScrollKeepsOffsetOnResize(_table);
    y = std::clamp(y, bouncing ? MIN(minimum, previousViewport.origin.y) : minimum,
                   bouncing ? MAX(maximum, previousViewport.origin.y) : maximum);
    const CGFloat halfPixel = 0.5 / (_table.traitCollection.displayScale > 0
        ? _table.traitCollection.displayScale
        : (_table.window.screen.scale > 0 ? _table.window.screen.scale : 3.0));
    if (std::abs(_table.contentOffset.y - y) > halfPixel)
      _table.contentOffset = CGPointMake(_table.contentOffset.x, y);
  }

  if (animate && (keysChanged || resized.count) &&
      std::abs(_table.contentOffset.y - previousViewport.origin.y) <= CGRectGetHeight(_table.bounds)) {
    [_table layoutIfNeeded];
    NSMutableIndexSet* entering = [NSMutableIndexSet indexSet];
    NSMutableIndexSet* resizing = [NSMutableIndexSet indexSet];
    for (NSIndexPath* path in _table.indexPathsForVisibleRows) {
      if (reflow && [inserted containsObject:path])
        [entering addIndex:path.row];
      if (reflow && [resized containsIndex:path.row])
        [resizing addIndex:path.row];
    }
    const BOOL shifts = reflow && (removedVisible || entering.count || resizing.count);
    for (NSIndexPath* path in _table.indexPathsForVisibleRows) {
      PeachTableCell* cell = (PeachTableCell*)[_table cellForRowAtIndexPath:path];
      if (!cell || path.row >= (NSInteger)_keys.count) continue;
      cell.rowIndex = path.row;
      [self attachRow:path.row toCell:cell fitToHost:YES];
      CALayer* layer = cell.contentView.layer;
      NSValue* prior = shifts ? oldFrames[_keys[path.row]] : nil;
      if (!prior) continue;
      const CGRect before = prior.CGRectValue;
      const CGRect after = [_table rectForRowAtIndexPath:path];
      const CGFloat reach = CGRectGetHeight(_table.bounds);
      const CGFloat delta = std::clamp(CGRectGetMinY(before) - CGRectGetMinY(previousViewport) -
        (CGRectGetMinY(after) - CGRectGetMinY(_table.bounds)), -reach, reach);
      if (std::abs(delta) > 0.01) {
        cell.hasListMotion = YES;
        PeachAnimateTableValue(layer, kPeachTableShift, @"position.y", delta, _motion, YES);
      }
      if ([resizing containsIndex:path.row]) {
        PeachClipTableRow(cell, layer.bounds, @"bounds.size.height",
          CGRectGetHeight(before) - CGRectGetHeight(after), _motion);
      }
    }
    if (shifts) {
      [self unfoldRows:entering inserted:inserted];
      [self foldRows:departing from:departingKeys viewport:previousViewport];
    }
  }

  const BOOL preparedNavigationViewport = [self prepareNavigationSelection];
  const CGSize content = _table.contentSize;
  if (!CGSizeEqualToSize(content, _lastContentSize)) {
    _lastContentSize = content;
    if (_emit && _observeContentLayout)
      _emit(@"contentLayout", @{@"width": @(content.width), @"height": @(content.height)});
  }
  const CGSize viewport = _table.bounds.size;
  const BOOL viewportChanged = !CGSizeEqualToSize(viewport, _lastViewportSize);
  if (viewportChanged) {
    _lastViewportSize = viewport;
    if (_emit && _observeViewportLayout)
      _emit(@"viewportLayout", @{@"width": @(viewport.width), @"height": @(viewport.height)});
  }
  const CGPoint offset = _table.contentOffset;
  if (!CGPointEqualToPoint(previousViewport.origin, offset)) {
    [self recordProgrammaticOffset:offset notify:!preparedNavigationViewport];
  } else if (keysChanged || visibleHeightChanged || viewportChanged ||
             headerHeight != CGRectGetHeight(_table.tableHeaderView.frame)) {
    [_mount markBackdropDirtyInView:_table];
  }
  _mounting = NO;
  [self updateRange];
}

- (BOOL)ownsView:(UIView*)view {
  return view && [_ownedViews containsObject:view];
}

- (id)nativeHandleObject { return _table; }

- (UITableView*)tableForContextMenuInRow:(UIView*)view {
  return view && view != _headerView && view != _footerView && view != _emptyView && [_ownedViews containsObject:view]
    ? _table : nil;
}

- (void)scrollToOffset:(CGFloat)y animated:(BOOL)animated {
  if (_table.contentOffset.y == y) return;
  _hasScrolled = YES;
  _commandScrolling = YES;
  _userDecelerating = NO;
  _continuousScrollTicks = 0;
  _lastScrollDeltaY = 0;
  [_table setContentOffset:CGPointMake(_table.contentOffset.x, y) animated:animated];
  if (!animated) _commandScrolling = NO;
}

- (void)command:(NSString*)name payload:(NSDictionary*)payload {
  if (!_table) return;
  if ([name isEqualToString:@"scrollTo"]) {
    const CGFloat y = [payload[@"y"] doubleValue];
    const BOOL animated = [payload[@"animated"] boolValue];
    [self scrollToOffset:y animated:animated];
  } else if ([name isEqualToString:@"scrollToEnd"]) {
    const BOOL animated = [payload[@"animated"] boolValue];
    const CGFloat maxOffset = MAX(-_table.adjustedContentInset.top,
                                  _table.contentSize.height + _table.adjustedContentInset.bottom - _table.bounds.size.height);
    [self scrollToOffset:maxOffset animated:animated];
  } else if ([name isEqualToString:@"scrollToIndex"]) {
    const NSInteger index = [payload[@"index"] integerValue];
    if (index < 0 || index >= (NSInteger)_keys.count) return;
    const BOOL animated = [payload[@"animated"] boolValue];
    const CGFloat viewPosition = [payload[@"viewPosition"] doubleValue];
    const CGFloat viewOffset = [payload[@"viewOffset"] doubleValue];
    NSIndexPath* path = [NSIndexPath indexPathForRow:index inSection:0];
    const CGRect rect = [_table rectForRowAtIndexPath:path];
    [self scrollToOffset:PeachTableOffsetForRow(_table, rect, viewPosition, viewOffset) animated:animated];
  } else if ([name isEqualToString:@"restoreSelection"]) {
    [self syncControlledSelectionAnimated:NO];
  }
}

- (void)updateRange {
  [self updateRangeOnFrame:NO];
}

- (void)refillRangeForFrameAllowingSpeculation:(BOOL)allowSpeculation {
  if (_table.window && !_navigationViewportPrepared && !_clearingCoordinator)
    [self updateRangeOnFrame:allowSpeculation];
}

- (BOOL)isActivelyScrolling {
  return _dragging || _userDecelerating ||
      (!_commandScrolling && _continuousScrollTicks >= 2 &&
       _lastOffsetTime > 0 && (CACurrentMediaTime() - _lastOffsetTime) < 0.05);
}

- (BOOL)canPrepareRowOffscreen:(peach_node)row {
  if (!_hasMountedTable || _keysDirty || _commandScrolling ||
      UIAccessibilityIsVoiceOverRunning() || UIAccessibilityIsSwitchControlRunning()) return NO;
  if (!_table.window) return _navigationViewportPrepared;
  if (![self isActivelyScrolling]) return NO;
  const peach_core_impl::SurfaceScope scope(_core, _surface);
  if (!scope) return NO;
  const int slot = peach_core_impl::slotOf(_core, row);
  const uint32_t index = peach::list::boundIndex(*_core->active->lists, slot);
  if (index >= _keys.count || (_rowHeightsDirty && index >= _deferredRowHeightMin)) return NO;
  const CGRect viewport = _table.bounds;
  const CGRect rowFrame = [_table rectForRowAtIndexPath:[NSIndexPath indexPathForRow:index inSection:0]];
  if (CGRectIsEmpty(rowFrame)) return NO;
  return peach::list::WindowPolicy::canPrepare(CGRectGetMinY(viewport), CGRectGetHeight(viewport),
      {CGRectGetMinY(rowFrame), CGRectGetMaxY(rowFrame)},
      [&] { return _core->table->doubles(slot)[peach_scene::kHeight]; });
}

- (NSRange)visibleRowsForTrim {
  if (!_table.window || !_hasMountedTable || _keysDirty || _mounting || _rowHeightsDirty || !_keys.count)
    return NSMakeRange(NSNotFound, 0);
  NSArray<NSIndexPath*>* visible = _table.indexPathsForVisibleRows;
  if (!visible.count) return NSMakeRange(NSNotFound, 0);
  const NSUInteger keyCount = _keys.count;
  NSUInteger first = NSUIntegerMax;
  NSUInteger end = 0;
  for (NSIndexPath* path in visible) {
    if (path.row < 0 || NSUInteger(path.row) >= keyCount) continue;
    first = MIN(first, NSUInteger(path.row));
    end = MAX(end, NSUInteger(path.row) + 1);
  }
  return first < end ? NSMakeRange(first, end - first) : NSMakeRange(NSNotFound, 0);
}

- (NSArray<NSNumber*>*)indicesForRows:(const std::vector<uint32_t>&)rows {
  NSMutableArray<NSNumber*>* indices = [NSMutableArray arrayWithCapacity:rows.size()];
  for (uint32_t index : rows) [indices addObject:@(index)];
  return indices;
}

- (void)emitWindow:(PeachTableWindowReport&&)report {
  if (!report.range && !report.plan.rows && report.plan.urgent.empty() && report.prefetch.empty()) return;
  report.revision = _planRevision;
  if ([[self runtime] enqueueTableWindow:_node report:std::move(report)]) return;
  NSMutableDictionary* payload = [NSMutableDictionary dictionaryWithObject:@(report.revision) forKey:@"revision"];
  if (report.range) payload[@"range"] = @{@"first": @(report.range->first), @"end": @(report.range->end)};
  if (report.plan.rows) payload[@"rows"] = [self indicesForRows:*report.plan.rows];
  if (!report.plan.urgent.empty()) payload[@"urgentRows"] = [self indicesForRows:report.plan.urgent];
  if (!report.prefetch.empty()) payload[@"prefetch"] = [self indicesForRows:report.prefetch];
  _emit(@"listWindow", payload);
}

- (void)scheduleRowTrim {
  if (_rowTrimPending || (!_rowRetention.needsTrim() && !_retainedRowsHost.subviews.count)) return;
  _rowTrimPending = YES;
  __weak PeachTableList* weakSelf = self;
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 150 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
    PeachTableList* owner = weakSelf;
    if (!owner) return;
    owner->_rowTrimPending = NO;
    if (!owner->_table) return;
    if (!PeachDiagnosticsInteraction(CACurrentMediaTime()).idle) {
      [owner scheduleRowTrim];
      return;
    }
    // keep row views available for reuse, outside the hierarchy uikit snapshots.
    [owner->_retainedRowsHost releaseParkedRows];
    if (!owner->_emit || !owner->_rowRetention.needsTrim()) return;
    const NSRange visible = [owner visibleRowsForTrim];
    if (visible.location == NSNotFound || !owner->_rowRetention.trim({
          uint32_t(visible.location), uint32_t(NSMaxRange(visible))})) return;
    PeachTableWindowReport report;
    report.plan.rows = owner->_rowRetention.publish(owner->_pinnedRows);
    [owner emitWindow:std::move(report)];
    [owner scheduleRowTrim];
  });
}

- (void)updateRangeOnFrame:(BOOL)frame {
  if (!_table || !_observeRange || !_emit) return;
  const bool attached = _table.window != nil;
  const bool preparingReturn = _navigationViewportPrepared && !attached;
  peach::list::RowRange dense;
  if (_denseMountedRange.count) {
    dense.first = uint32_t(_mountedRows[_denseMountedRange.first].index);
    dense.end = uint32_t(_mountedRows[_denseMountedRange.first + _denseMountedRange.count - 1].index) + 1;
  }
  const CGSize viewport = _table.bounds.size;
  const CGSize content = _table.contentSize;
  const auto visibleRows = [&]() -> std::optional<peach::list::RowRange> {
    const NSUInteger keyCount = _keys.count;
    NSArray<NSIndexPath*>* visible = preparingReturn
        ? [_table indexPathsForRowsInRect:_table.bounds] : _table.indexPathsForVisibleRows;
    if (!visible.count || !keyCount) return {};
    uint32_t first = UINT32_MAX;
    uint32_t end = 0;
    for (NSIndexPath* path in visible) {
      if (path.row < 0 || NSUInteger(path.row) >= keyCount) continue;
      const uint32_t row = uint32_t(path.row);
      first = std::min(first, row);
      end = std::max(end, row + 1);
    }
    if (first >= end) return {};
    return peach::list::RowRange{first, end};
  };
  const auto mounted = [&](uint32_t index) {
    return PeachFindMountedRow(_mountedRows, _denseMountedRange, index) != nullptr;
  };
  const auto rowGeometry = [&](uint32_t index) -> peach::list::RowGeometry {
    const CGRect rect = [_table rectForRowAtIndexPath:[NSIndexPath indexPathForRow:index inSection:0]];
    return {CGRectGetMinY(rect), CGRectGetMaxY(rect)};
  };
  const auto result = _window.update({
    {_table.contentOffset.y, _table.adjustedContentInset.top, viewport.width, viewport.height,
      content.width, content.height},
    uint32_t(_keys.count), dense, _estimatedRowHeight, _lead, _coastTargetY,
    bool(_dragging), bool(_userDecelerating), bool(_commandScrolling), attached,
    (!_rowHeightsDirty || dense.empty() || dense.end <= _deferredRowHeightMin) && !_inTableUpdate, !_keysDirty, preparingReturn,
    attached && !_navigationViewportPrepared && !_clearingCoordinator, bool(frame),
  }, visibleRows, mounted, rowGeometry);
  if (result.refill) [_mount requestTableRangeRefill:self];
  if (!result.change && !_initialPrefetch && !_pinsChanged) return;

  PeachTableWindowReport report;
  const auto prefetch = [&](peach::list::RowRange range) {
    if (!_prefetchLookahead) return;
    auto rows = _rowRetention.prefetch(range, uint32_t(_keys.count), _prefetchLookahead);
    if (report.prefetch.empty()) report.prefetch = std::move(rows);
    else report.prefetch.insert(report.prefetch.end(), rows.begin(), rows.end());
  };
  if (std::exchange(_initialPrefetch, NO)) prefetch(_initialRows);
  const bool pinsChanged = std::exchange(_pinsChanged, NO);
  if (result.change) {
    const auto& [rows, visible] = result.change->window;
    if (PeachDiagnosticsEnabled)
      PeachDiagnosticEvent(PeachDiagnosticKind::TableRangeRequest, peach_core_impl::slotOf(_core, _node));
    if (!preparingReturn) {
      if (_reportRange) report.range = rows;
      prefetch(visible);
    }
    if (_windowed) {
      std::vector<uint32_t> mounted;
      mounted.reserve(_mountedRows.size());
      for (const auto& row : _mountedRows)
        if (row.index < (NSInteger)_keys.count) mounted.push_back(uint32_t(row.index));
      report.plan = _rowRetention.apply(result.change->window, result.change->urgent, true, mounted, _pinnedRows);
      [self scheduleRowTrim];
    }
  } else if (pinsChanged) {
    report.plan.rows = _rowRetention.publish(_pinnedRows);
  }
  [self emitWindow:std::move(report)];
}

- (void)writeScrollOffsetValue:(CGFloat)y {
  if (!_core || _scrollOffsetY == PEACH_VALUE_NONE) return;
  peach_value_data data{};
  data.kind = PEACH_VALUE_NUMBER;
  data.number[0] = y;
  peach_value_batch_begin(_core);
  peach_value_set(_core, _scrollOffsetY, &data);
  peach_value_batch_end(_core);
  if (_requestFrame) _requestFrame();
}

- (void)emitScrollPhase:(NSString*)phase coalesced:(BOOL)coalesced userInitiated:(BOOL)userInitiated {
  // a phase change reaches javascript after the scroll that preceded it.
  if (!coalesced && _scrollWorkPending) [self runScrollWorkAfterCommit];
  if (!_observeScroll || !_emit) return;
  const CFTimeInterval now = CACurrentMediaTime();
  if (coalesced && _scrollEventThrottleMs > 0 && (now - _lastScrollEmitTime) * 1000.0 < _scrollEventThrottleMs)
    return;
  _lastScrollEmitTime = now;
  CGPoint velocity = coalesced ? _scrollVelocity : CGPointZero;
  if (coalesced && _scrollFromDrag) {
    const CGPoint pan = [_table.panGestureRecognizer velocityInView:_table];
    velocity = CGPointMake(-pan.x, -pan.y);
  }
  const CGPoint offset = _table.contentOffset;
  const CGSize viewport = _table.bounds.size;
  const CGSize content = _table.contentSize;
  _emit(@"scroll", @{
    @"phase": phase,
    @"userInitiated": @(userInitiated),
    @"offset": @{@"x": @(offset.x), @"y": @(offset.y)},
    @"velocity": @{@"x": @(velocity.x), @"y": @(velocity.y)},
    @"viewport": @{@"width": @(viewport.width), @"height": @(viewport.height)},
    @"content": @{@"width": @(content.width), @"height": @(content.height)},
  });
}

#pragma mark - UITableViewDataSource

- (NSInteger)tableView:(UITableView*)tableView numberOfRowsInSection:(NSInteger)section {
  return (NSInteger)_keys.count;
}

- (UITableViewCell*)tableView:(UITableView*)tableView cellForRowAtIndexPath:(NSIndexPath*)indexPath {
  const PeachStallPhaseScope tablePhase(PeachStallPhase::Table);
  PeachTableCell* cell = [tableView dequeueReusableCellWithIdentifier:kPeachTableCellIdentifier forIndexPath:indexPath];
  cell.rowIndex = indexPath.row;
  cell.retainedRowsHost = _retainedRowsHost;
  PeachSetSelectionStyle(cell, [self isRowSelectable:indexPath.row]);
  // a dequeued cell can still have its default size or the last row's height
  [self attachRow:indexPath.row toCell:cell fitToHost:NO];
  [cell setNeedsLayout];
  return cell;
}

#pragma mark - UITableViewDelegate

- (CGFloat)tableView:(UITableView*)tableView heightForRowAtIndexPath:(NSIndexPath*)indexPath {
  return [self heightForRow:indexPath.row];
}

- (BOOL)tableView:(UITableView*)tableView shouldHighlightRowAtIndexPath:(NSIndexPath*)indexPath {
  return [self isRowSelectable:indexPath.row];
}

- (NSIndexPath*)tableView:(UITableView*)tableView willSelectRowAtIndexPath:(NSIndexPath*)indexPath {
  return [self isRowSelectable:indexPath.row] ? indexPath : nil;
}

- (void)tableView:(UITableView*)tableView didSelectRowAtIndexPath:(NSIndexPath*)indexPath {
  if (indexPath.row < 0 || indexPath.row >= (NSInteger)_keys.count) return;
  NSString* key = _keys[indexPath.row];
  if (_emit) _emit(@"select", @{@"index": @(indexPath.row), @"key": key});
}

- (void)tableView:(UITableView*)tableView willDisplayCell:(UITableViewCell*)rawCell forRowAtIndexPath:(NSIndexPath*)indexPath {
  PeachTableCell* cell = static_cast<PeachTableCell*>(rawCell);
  [self attachRow:indexPath.row toCell:cell fitToHost:NO];
  if (_observeRowFrame && _emit) {
    const CGRect rect = [tableView rectForRowAtIndexPath:indexPath];
    _emit(@"rowFrame", @{
      @"index": @(indexPath.row),
      @"frame": @{
        @"x": @(rect.origin.x),
        @"y": @(rect.origin.y),
        @"width": @(rect.size.width),
        @"height": @(rect.size.height),
      },
    });
  }
}

- (PeachSwipeActions*)swipeActionsForRow:(NSIndexPath*)indexPath {
  UITableViewCell* cell = [_table cellForRowAtIndexPath:indexPath];
  return [cell isKindOfClass:PeachTableCell.class]
    ? [PeachSwipeActions forRowView:static_cast<PeachTableCell*>(cell).hostedView]
    : nil;
}

- (UISwipeActionsConfiguration*)tableView:(UITableView*)tableView
    leadingSwipeActionsConfigurationForRowAtIndexPath:(NSIndexPath*)indexPath {
  return [[self swipeActionsForRow:indexPath] actionsForEdge:@"leading"];
}

- (UISwipeActionsConfiguration*)tableView:(UITableView*)tableView
    trailingSwipeActionsConfigurationForRowAtIndexPath:(NSIndexPath*)indexPath {
  return [[self swipeActionsForRow:indexPath] actionsForEdge:@"trailing"];
}

- (UIContextMenuConfiguration*)tableView:(UITableView*)tableView
    contextMenuConfigurationForRowAtIndexPath:(NSIndexPath*)indexPath point:(CGPoint)point {
  UITableViewCell* cell = [tableView cellForRowAtIndexPath:indexPath];
  UIView* hit = [tableView hitTest:point withEvent:nil];
  if (!cell || ![hit isDescendantOfView:cell]) return nil;
  // a touch on a drawn row lands on its drawing; hit-test the shelved subtree so nested triggers are found
  for (UIView* view = PeachDrawnRowHitTarget(hit, tableView, point); view && view != cell; view = view.superview) {
    if (PeachDrawnRowView* owner = PeachDrawnRowForShelf(view)) view = owner;
    if (PeachContextMenu* menu = [PeachContextMenu menuForView:view inTable:tableView]) {
      return [menu tableConfigurationFrom:hit at:point];
    }
  }
  return nil;
}

- (UITargetedPreview*)tableView:(UITableView*)tableView
    previewForHighlightingContextMenuWithConfiguration:(UIContextMenuConfiguration*)configuration {
  return [[PeachContextMenu menuForConfiguration:configuration] preview];
}

- (UITargetedPreview*)tableView:(UITableView*)tableView
    previewForDismissingContextMenuWithConfiguration:(UIContextMenuConfiguration*)configuration {
  return [[PeachContextMenu menuForConfiguration:configuration] preview];
}

- (void)tableView:(UITableView*)tableView
    willDisplayContextMenuWithConfiguration:(UIContextMenuConfiguration*)configuration
    animator:(id<UIContextMenuInteractionAnimating>)animator {
  [[PeachContextMenu menuForConfiguration:configuration] contextMenuInteraction:tableView.contextMenuInteraction
    willDisplayMenuForConfiguration:configuration animator:animator];
}

- (void)tableView:(UITableView*)tableView
    willEndContextMenuInteractionWithConfiguration:(UIContextMenuConfiguration*)configuration
    animator:(id<UIContextMenuInteractionAnimating>)animator {
  [[PeachContextMenu menuForConfiguration:configuration] contextMenuInteraction:tableView.contextMenuInteraction
    willEndForConfiguration:configuration animator:animator];
}

#pragma mark - UIScrollViewDelegate

- (void)scrollViewDidChangeAdjustedContentInset:(UIScrollView*)scrollView {
  _window.invalidateGeometry();
  const CGFloat previous = _adjustedTopInset;
  _adjustedTopInset = scrollView.adjustedContentInset.top;
  if (!_mounting && previous != _adjustedTopInset && [self isRestingAtTopWithInset:previous]) {
    scrollView.contentOffset = CGPointMake(scrollView.contentOffset.x, -_adjustedTopInset);
  }
}

- (void)scrollViewDidScroll:(UIScrollView*)scrollView {
  if (_mounting) return;
  const PeachStallPhaseScope scrollPhase(PeachStallPhase::Scroll);
  const CGPoint offset = scrollView.contentOffset;
  if (std::abs(offset.y - _lastOffset.y) > CGRectGetHeight(scrollView.bounds))
    [self stopRowMotion];
  const CFTimeInterval now = CACurrentMediaTime();
  _scrollFromDrag = _dragging;
  _scrollVelocity = CGPointZero;
  if (!_dragging && _lastOffsetTime > 0 && now > _lastOffsetTime) {
    const double dt = MAX(now - _lastOffsetTime, 1.0 / 120.0);
    _scrollVelocity = CGPointMake((offset.x - _lastOffset.x) / dt, (offset.y - _lastOffset.y) / dt);
  }
  const BOOL moved = offset.y != _lastOffset.y || offset.x != _lastOffset.x;
  const CGFloat deltaY = offset.y - _lastOffset.y;
  if (deltaY != 0 && _lastOffsetTime > 0 && (now - _lastOffsetTime) < 0.05 &&
      (_lastScrollDeltaY == 0 || (deltaY > 0) == (_lastScrollDeltaY > 0))) {
    if (_continuousScrollTicks < 8) ++_continuousScrollTicks;
  } else if (deltaY != 0) {
    _continuousScrollTicks = 1;
  }
  if (deltaY != 0) _lastScrollDeltaY = deltaY;
  _window.direction(deltaY);
  PeachDiagnosticScrollStep(scrollView, deltaY);
  _lastOffset = offset;
  _lastOffsetTime = now;
  if (moved) {
    if (!_commandScrolling && (_dragging || _userDecelerating || _continuousScrollTicks >= 2))
      PeachImageNoteScrollActivity();
    [_mount markBackdropDirtyInView:_table];
  }
  [self writeScrollOffsetValue:offset.y];
  _scrollUserInitiated = !_commandScrolling && (scrollView.isTracking || _dragging || _userDecelerating);
  [self scheduleScrollWorkAfterCommit];
}

// the scroll event, range bookkeeping and row materialization change no pixels in this frame, so they run once
// the frame has committed and the commit lands as early as a stock list's.
- (void)scheduleScrollWorkAfterCommit {
  _scrollWorkPending = YES;
  if (!_afterCommitLink) {
    __weak PeachTableList* weakSelf = self;
    _afterCommitLink = [UIUpdateLink updateLinkForView:_table];
    [_afterCommitLink addActionToPhase:UIUpdateActionPhase.afterCATransactionCommit
                               handler:^(UIUpdateLink* link, UIUpdateInfo*) {
      PeachTableList* owner = weakSelf;
      if (!owner || !owner->_scrollWorkPending) {
        link.enabled = NO;
        return;
      }
      [owner runScrollWorkAfterCommit];
    }];
  }
  _afterCommitLink.enabled = YES;
}

- (void)runScrollWorkAfterCommit {
  _scrollWorkPending = NO;
  if (!_table) return;
  [self emitScrollPhase:@"scroll" coalesced:YES userInitiated:_scrollUserInitiated];
  // publish approaching rows before deciding which indices still need a request.
  [_mount materializeApproachingRowsInTable:self];
  [self updateRange];
}

- (void)scrollViewWillBeginDragging:(UIScrollView*)scrollView {
  _hasScrolled = YES;
  _navigationViewportPrepared = NO;
  _coastTargetY.reset();
  _window.invalidateGeometry();
  [self stopRowMotion];
  if (!scrollView.window) return;
  if (_userDecelerating) [self endMomentum];
  _dragging = YES;
  _commandScrolling = NO;
  PeachImageNoteScrollActivity();
  PeachDiagnosticScroll(_core, _node, PEACH_SCROLL_DRAG_BEGAN);
  [self emitScrollPhase:@"drag-start" coalesced:NO userInitiated:YES];
}

- (void)endInterruptedScroll {
  // uikit can remove the table during a drag or deceleration without a final delegate call.
  if (_dragging) {
    _dragging = NO;
    PeachDiagnosticScroll(_core, _node, PEACH_SCROLL_DRAG_ENDED);
    [self emitScrollPhase:@"drag-end" coalesced:NO userInitiated:YES];
  }
  if (_userDecelerating) [self endMomentum];
  _commandScrolling = NO;
}

- (void)scrollViewWillEndDragging:(UIScrollView*)scrollView withVelocity:(CGPoint)velocity
              targetContentOffset:(inout CGPoint*)target {
  _coastTargetY = target->y;
}

- (void)scrollViewDidEndDragging:(UIScrollView*)scrollView willDecelerate:(BOOL)decelerate {
  if (!_dragging) return;
  _dragging = NO;
  PeachDiagnosticScroll(_core, _node, PEACH_SCROLL_DRAG_ENDED);
  [self emitScrollPhase:@"drag-end" coalesced:NO userInitiated:YES];
  if (!decelerate) {
    [self flushRowHeightsForVisibleChange:NO];
    [self updateRange];
  }
}

- (void)scrollViewWillBeginDecelerating:(UIScrollView*)scrollView {
  if (!scrollView.window) return;
  _userDecelerating = YES;
  PeachDiagnosticScroll(_core, _node, PEACH_SCROLL_MOMENTUM_BEGAN);
  [self emitScrollPhase:@"momentum-start" coalesced:NO userInitiated:YES];
}

- (void)endMomentum {
  _userDecelerating = NO;
  _window.invalidateGeometry();
  PeachDiagnosticScroll(_core, _node, PEACH_SCROLL_MOMENTUM_ENDED);
  [self emitScrollPhase:@"momentum-end" coalesced:NO userInitiated:YES];
}

- (void)scrollViewDidEndDecelerating:(UIScrollView*)scrollView {
  if (!_userDecelerating) return;
  [self endMomentum];
  [self flushRowHeightsForVisibleChange:NO];
  [self updateRange];
}

- (void)scrollViewDidEndScrollingAnimation:(UIScrollView*)scrollView {
  _commandScrolling = NO;
  [self flushRowHeightsForVisibleChange:NO];
  [self updateRange];
}

- (void)scrollViewDidScrollToTop:(UIScrollView*)scrollView {
  PeachDiagnosticScroll(_core, _node, PEACH_SCROLL_TO_TOP);
  [self emitScrollPhase:@"scroll-to-top" coalesced:NO userInitiated:YES];
}

#pragma mark - Navigation Selection Clearing

- (void)finishNavigationViewport {
  const BOOL hadAttach = std::exchange(_windowAttachPending, NO);
  if (!std::exchange(_navigationViewportPrepared, NO) && !_restoreNavigationPrefetching &&
      !hadAttach && !_rowHeightsDirty) return;
  __weak PeachTableList* weakSelf = self;
  dispatch_async(dispatch_get_main_queue(), ^{
    PeachTableList* owner = weakSelf;
    if (!owner || !owner->_table.window || owner->_navigationViewportPrepared ||
        owner->_clearingCoordinator || owner->_coveringCoordinator) return;
    if (std::exchange(owner->_restoreNavigationPrefetching, NO)) owner->_table.prefetchingEnabled = YES;
    [owner flushRowHeightsForVisibleChange:NO];
    [owner->_mount requestTableRangeRefill:owner];
  });
}

- (void)clearSelectionInRoute:(UIView*)route
                  coordinator:(id<UIViewControllerTransitionCoordinator>)coordinator
                     animated:(BOOL)animated {
  if (!route || ![_table isDescendantOfView:route]) return;
  if (coordinator && coordinator == _clearingCoordinator) return;
  NSIndexPath* selected = _selectedControlled ? nil : _table.indexPathForSelectedRow;
  if (!selected && !(animated && coordinator) && !_navigationViewportPrepared &&
      !_restoreNavigationPrefetching && !_windowAttachPending && !_rowHeightsDirty) return;
  UITableView* table = _table;
  if (animated && coordinator) {
    const NSInteger row = selected ? selected.row : NSNotFound;
    NSString* key = row >= 0 && row < (NSInteger)_mountedKeys.count ? _mountedKeys[row] : nil;
    __weak PeachTableList* weakSelf = self;
    if ([coordinator animateAlongsideTransition:^(id<UIViewControllerTransitionCoordinatorContext>) {
      if (selected) [table deselectRowAtIndexPath:selected animated:YES];
    } completion:^(id<UIViewControllerTransitionCoordinatorContext> context) {
      PeachTableList* owner = weakSelf;
      if (!owner || owner->_table != table) return;
      owner->_clearingCoordinator = nil;
      if (!context.isCancelled) {
        [owner finishNavigationViewport];
        return;
      }
      if (owner->_selectedControlled || table.indexPathForSelectedRow || !key) return;
      NSNumber* index = [owner indexForKey:key];
      if (!index || ![owner isRowSelectable:index.integerValue]) return;
      NSIndexPath* path = [NSIndexPath indexPathForRow:index.integerValue inSection:0];
      [table selectRowAtIndexPath:path animated:NO scrollPosition:UITableViewScrollPositionNone];
    }]) {
      _clearingCoordinator = coordinator;
      return;
    }
  }
  if (selected) [table deselectRowAtIndexPath:selected animated:animated];
  [self finishNavigationViewport];
}

// a hidden live subtree drops its views; the next mount rebuilds the table from the kept configuration.
- (void)unmount {
  [self stopRowMotion];
  const NSIndexPath* selected = _table.indexPathForSelectedRow;
  if (selected && selected.row >= 0 && selected.row < (NSInteger)_mountedKeys.count &&
      [_navigationSelectionKey isEqualToString:_mountedKeys[selected.row]]) _navigationSelectionPending = YES;
  _navigationViewportPrepared = NO;
  _restoreNavigationPrefetching = NO;
  _windowAttachPending = NO;
  _clearingCoordinator = nil;
  _coveringCoordinator = nil;
  _afterCommitLink.enabled = NO;
  _afterCommitLink = nil;
  _scrollWorkPending = NO;
  _window.invalidateGeometry();
  [self endInterruptedScroll];
  [_refreshControl endRefreshing];
  _refreshControl = nil;
  _refreshing = NO;
  _refreshOffset = 0;
  _table.refreshControl = nil;
  _table.dataSource = nil;
  _table.delegate = nil;
  _table.onLayoutBounds = nil;
  _table.onWindowChanged = nil;
  _table.tableHeaderView = nil;
  _table.tableFooterView = nil;
  _table.backgroundView = nil;
  if (_pressObserver) [_table removeGestureRecognizer:_pressObserver];
  _pressObserver = nil;
  [_table removeFromSuperview];
  _table = nil;
  [_retainedRowsHost removeFromSuperview];
  _retainedRowsHost = nil;
  [_headerView removeFromSuperview];
  [_footerView removeFromSuperview];
  [_emptyView removeFromSuperview];
  _headerView = nil;
  _footerView = nil;
  _emptyView = nil;
  _headerNode = 0;
  _footerNode = 0;
  _emptyNode = 0;
  _headerHost = nil;
  _footerHost = nil;
  _emptyHost = nil;
  _mountedRows.clear();
  _denseMountedRange = {};
  [_ownedViews removeAllObjects];
  _pendingChildren.clear();
  _hasMountedTable = NO;
  _hasScrolled = NO;
  _mountedKeys = nil;
  _optionsDirty = YES;
  _appliedContentInset = UIEdgeInsetsZero;
  _edgeEffects = nil;
  _lastContentSize = CGSizeZero;
  _lastViewportSize = CGSizeZero;
  _window.mountedChanged();
  _window.keysChanged();
}

- (void)detach {
  [self unmount];
  [PeachTableList.activeTables removeObject:self];
  _emit = nil;
}

- (void)dealloc { [self detach]; }
@end

void PeachClearTableSelectionsInView(UIView* route,
                                     id<UIViewControllerTransitionCoordinator> coordinator,
                                     BOOL animated) {
  for (PeachTableList* list in PeachTableList.activeTables.allObjects) {
    [list clearSelectionInRoute:route coordinator:coordinator animated:animated];
  }
}

void PeachDeferTableReturnPreparationInView(UIView* route,
                                             id<UIViewControllerTransitionCoordinator> coordinator) {
  if (!route || !coordinator) return;
  for (PeachTableList* list in PeachTableList.activeTables.allObjects) {
    [list deferReturnPreparationInRoute:route coordinator:coordinator];
  }
}

void PeachReleaseParkedTableRowsInView(UIView* route) {
  if (!route) return;
  for (PeachTableList* list in PeachTableList.activeTables.allObjects) {
    [list releaseParkedRowsInRoute:route];
  }
}

void PeachDiscardDetachedTableRowsInView(UIView* route) {
  for (PeachTableList* list in PeachTableList.activeTables.allObjects) {
    [list discardDetachedRowsInRoute:route];
  }
}

void PeachTableListDisableSafeAreaIsolationForView(UIView* view) {
  for (UIView* current = view.superview; current; current = current.superview) {
    if (![current isKindOfClass:PeachTableCell.class]) continue;
    PeachTableCell* cell = static_cast<PeachTableCell*>(current);
    if (cell.isolatesSafeArea) {
      cell.isolatesSafeArea = NO;
      cell.safeAreaRevision = 0;
      [cell.contentView setNeedsLayout];
      [cell setNeedsLayout];
    }
    break;
  }
}

void PeachTableListSyncSafeAreaIsolation(PeachMount* mount) {
  if (!mount) return;
  for (PeachTableList* list in PeachTableList.activeTables.allObjects) {
    [list syncSafeAreaIsolationForMount:mount];
  }
}
