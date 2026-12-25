#import "PeachSwipeActions.h"
#import "PeachDrawnRow.h"
#import "PeachImage.h"
#import "PeachTableList.h"
#import <UIKit/UIGestureRecognizerSubclass.h>
#include "../../native/core/containers/swipe_actions_record.h"

@class PeachSwipeActions;

@interface PeachSwipeActions ()
- (void)ensureTableMounted;
- (void)closeEditing;
@end

// a uikit scroll view keeps a content touch from the responders above it, so the
// row's touches go on to its PeachInputView as PeachScroll's do
@interface PeachSwipeTable : UITableView
@property(nonatomic, weak) PeachSwipeActions* owner;
@end
@implementation PeachSwipeTable
- (void)didMoveToWindow {
  [super didMoveToWindow];
  if (!self.window) [self.owner closeEditing];
}
- (void)touchesBegan:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
  [super touchesBegan:touches withEvent:event];
  [self.nextResponder touchesBegan:touches withEvent:event];
}
- (void)touchesMoved:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
  [super touchesMoved:touches withEvent:event];
  [self.nextResponder touchesMoved:touches withEvent:event];
}
- (void)touchesEnded:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
  [super touchesEnded:touches withEvent:event];
  [self.nextResponder touchesEnded:touches withEvent:event];
}
- (void)touchesCancelled:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
  [super touchesCancelled:touches withEvent:event];
  [self.nextResponder touchesCancelled:touches withEvent:event];
}
@end

// as in a table, while a row is open a tap elsewhere in its list only closes it; a drag
// there still scrolls, and the list's pan closes the row
@interface PeachSwipeDismiss : UIGestureRecognizer
@property(nonatomic, weak) UIView* row;
@end
@implementation PeachSwipeDismiss
- (void)touchesBegan:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
  UIView* row = self.row;
  if (!row || !row.window || [row pointInside:[touches.anyObject locationInView:row] withEvent:event])
    self.state = UIGestureRecognizerStateFailed;
}
- (void)touchesEnded:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
  if (self.state == UIGestureRecognizerStatePossible) self.state = UIGestureRecognizerStateRecognized;
}
- (void)touchesCancelled:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
  self.state = UIGestureRecognizerStateFailed;
}
@end

// hosts the row directly until a real touch hits it, deferring UITableView setup off mount/scroll
@implementation PeachSwipeView
- (UIView*)hitTest:(CGPoint)point withEvent:(UIEvent*)event {
  if (self.ancestorClip && ![self.ancestorClip containsPoint:point]) return nil;
  if (![self pointInside:point withEvent:event]) {
    return PeachHitTest(self, self.peachHit & ~PEACH_MOUNT_HIT_CHILDREN, point, event,
        self.hitLifetime ? self.hitCore : nullptr, self.peachNode);
  }
  if ((self.peachHit & PEACH_MOUNT_HIT_CHILDREN) && self.userInteractionEnabled &&
      !self.hidden && self.alpha >= 0.01 && event && event.type == UIEventTypeTouches)
    [self.owner ensureTableMounted];
  return [super hitTest:point withEvent:event];
}
@end

@implementation PeachSwipeActions {
  __weak PeachSwipeView* _host;
  PeachSwipeTable* _table;
  UITableViewCell* _cell;
  UIView* _row;
  __weak UIScrollView* _outer;
  peach_node _child;
  peach_container::SwipeActions _spec;
  BOOL _open;
  PeachSwipeDismiss* _dismiss;
  PeachContainerEmit _emit;
}

+ (PeachSwipeActions*)forRowView:(UIView*)row {
  if ([row isKindOfClass:PeachSwipeView.class]) return static_cast<PeachSwipeView*>(row).owner;
  if ([row isKindOfClass:PeachTableCell.class]) return nil;
  for (UIView* child in row.subviews.reverseObjectEnumerator) {
    if (PeachSwipeActions* owner = [self forRowView:child]) return owner;
  }
  return nil;
}

// a list has one open row, as in a table: opening another row closes it
+ (NSHashTable<PeachSwipeActions*>*)rows {
  static NSHashTable* rows = [NSHashTable weakObjectsHashTable];
  return rows;
}

- (void)configureRecord:(NSData*)record emit:(PeachContainerEmit)emit {
  auto spec = peach_container::readSwipeActions({static_cast<const uint8_t*>(record.bytes), record.length});
  if (!spec) [NSException raise:NSInvalidArgumentException format:@"invalid swipe actions record"];
  _spec = std::move(*spec);
  _emit = emit;
}

- (void)child:(peach_node)node { _child = node; }

- (BOOL)hasActions {
  return !_spec.leading.empty() || !_spec.trailing.empty();
}

- (void)attachOuterScrollView {
  UIScrollView* outer = nil;
  for (UIView* view = _host.superview; view && !outer; view = view.superview)
    if ([view isKindOfClass:UIScrollView.class]) outer = static_cast<UIScrollView*>(view);
  if (outer != _outer) {
    [_outer.panGestureRecognizer removeTarget:self action:@selector(outerPan:)];
    [outer.panGestureRecognizer addTarget:self action:@selector(outerPan:)];
    _outer = outer;
  }
}

- (BOOL)isInListCell {
  for (UIView* view = _host.superview; view;) {
    if ([view isKindOfClass:PeachTableCell.class]) return YES;
    view = view.superview ?: PeachDrawnRowForShelf(view);
  }
  return NO;
}

- (void)removeStandaloneTable {
  [_outer.panGestureRecognizer removeTarget:self action:@selector(outerPan:)];
  [_dismiss.view removeGestureRecognizer:_dismiss];
  [PeachSwipeActions.rows removeObject:self];
  _table.owner = nil;
  [_table removeFromSuperview];
  _table.dataSource = nil;
  _table.delegate = nil;
  _table = nil;
  _cell = nil;
  _outer = nil;
  _open = NO;
}

- (void)ensureTableMounted {
  if ([self isInListCell]) {
    if (_table) [self removeStandaloneTable];
    return;
  }
  if (_table || !_host || ![self hasActions]) return;
  const CGRect bounds = _host.bounds;
  if (bounds.size.width <= 0 || bounds.size.height <= 0) return;
  [UIView performWithoutAnimation:^{
    _table = [[PeachSwipeTable alloc] initWithFrame:bounds style:UITableViewStylePlain];
    _table.owner = self;
    _table.scrollEnabled = NO;
    _table.showsVerticalScrollIndicator = NO;
    _table.showsHorizontalScrollIndicator = NO;
    // the list around the row owns scrolling and, as react native's, starts content touches at
    // once; this table's scroll delay would hold the row's touch down until its release
    _table.delaysContentTouches = NO;
    _table.scrollsToTop = NO;
    _table.allowsSelection = NO;
    _table.separatorStyle = UITableViewCellSeparatorStyleNone;
    _table.backgroundColor = UIColor.clearColor;
    _table.contentInsetAdjustmentBehavior = UIScrollViewContentInsetAdjustmentNever;
    _table.sectionHeaderTopPadding = 0;
    _table.rowHeight = bounds.size.height;
    _table.dataSource = self;
    _table.delegate = self;
    _cell = [[UITableViewCell alloc] initWithStyle:UITableViewCellStyleDefault reuseIdentifier:nil];
    _cell.backgroundColor = UIColor.clearColor;
    _cell.selectionStyle = UITableViewCellSelectionStyleNone;
    [PeachSwipeActions.rows addObject:self];
    if (_row) {
      [_cell.contentView addSubview:_row];
      _row.frame = _cell.contentView.bounds;
    }
    [_host addSubview:_table];
    [_table reloadData];
    [_table layoutIfNeeded];
    const CGRect rowBounds = _cell.contentView.bounds;
    if (_row && !CGRectEqualToRect(_row.frame, rowBounds)) _row.frame = rowBounds;
  }];
  [self attachOuterScrollView];
}

- (void)mountIn:(UIView*)container views:(id<PeachViewLookup>)views {
  if (_host != container) {
    _host.owner = nil;
    _host = static_cast<PeachSwipeView*>(container);
    _host.owner = self;
  }
  const CGRect bounds = container.bounds;
  if (_table && [self isInListCell]) [self removeStandaloneTable];
  UIView* row = [views viewForNode:_child];
  if (row != _row) {
    if (_open) [self closeEditing];
    [_row removeFromSuperview];
  }
  _row = row;
  UIView* host = _host;
  if (_table) {
    if (_table.superview != host) [host addSubview:_table];
    if (!CGRectEqualToRect(_table.frame, bounds)) {
      _table.frame = bounds;
      _table.rowHeight = bounds.size.height;
      if (!_open) [_table reloadData];
    }
    host = _cell.contentView;
    [self attachOuterScrollView];
  }
  if (row && row.superview != host) [host addSubview:row];
  if (row && !CGRectEqualToRect(row.frame, host.bounds)) row.frame = host.bounds;
}

- (void)outerPan:(UIPanGestureRecognizer*)pan {
  if (pan.state == UIGestureRecognizerStateBegan && _open) [_table setEditing:NO animated:YES];
}

- (void)dismiss:(PeachSwipeDismiss*)dismiss { [_table setEditing:NO animated:YES]; }

- (void)closeEditing {
  _open = NO;
  [_dismiss.view removeGestureRecognizer:_dismiss];
  if (_table.editing) [_table setEditing:NO animated:NO];
}

- (BOOL)ownsView:(UIView*)view { return view == _row; }

- (void)detach {
  if (_table) [self removeStandaloneTable];
  _host.owner = nil;
  [_row removeFromSuperview];
  _host = nil;
  _row = nil;
  _emit = nil;
}

- (NSInteger)tableView:(UITableView*)table numberOfRowsInSection:(NSInteger)section { return 1; }

- (UITableViewCell*)tableView:(UITableView*)table cellForRowAtIndexPath:(NSIndexPath*)path { return _cell; }

- (void)tableView:(UITableView*)table willBeginEditingRowAtIndexPath:(NSIndexPath*)path {
  _open = YES;
  for (PeachSwipeActions* row in PeachSwipeActions.rows)
    if (row != self && row->_open) [row->_table setEditing:NO animated:YES];
  if (!_dismiss) {
    _dismiss = [[PeachSwipeDismiss alloc] initWithTarget:self action:@selector(dismiss:)];
    _dismiss.delaysTouchesBegan = YES;
    _dismiss.row = _table;
  }
  [_outer addGestureRecognizer:_dismiss];
}

- (void)tableView:(UITableView*)table didEndEditingRowAtIndexPath:(NSIndexPath*)path {
  _open = NO;
  [_dismiss.view removeGestureRecognizer:_dismiss];
}

- (UISwipeActionsConfiguration*)actions:(NSString*)edge {
  const BOOL leading = [edge isEqualToString:@"leading"];
  const auto& items = leading ? _spec.leading : _spec.trailing;
  if (items.empty()) return nil;
  NSMutableArray<UIContextualAction*>* actions = [NSMutableArray arrayWithCapacity:items.size()];
  __weak PeachSwipeActions* weakSelf = self;
  for (NSUInteger index = 0; index < items.size(); ++index) {
    const auto& item = items[index];
    const UIContextualActionStyle style =
      item.destructive ? UIContextualActionStyleDestructive : UIContextualActionStyleNormal;
    UIContextualAction* action = [UIContextualAction contextualActionWithStyle:style
      title:PeachRecordString(item.title) handler:^(UIContextualAction*, UIView*, void (^done)(BOOL)) {
        PeachSwipeActions* owner = weakSelf;
        if (owner && owner->_emit) owner->_emit(@"action", @{@"edge": edge, @"index": @(index)});
        done(YES);
      }];
    if (UIColor* color = PeachRecordColor(item.color)) action.backgroundColor = color;
    // the symbol is the shared cached image, so the label goes on this action's own copy
    if (UIImage* icon = [PeachCachedSystemSymbol(PeachRecordString(item.icon)) imageWithRenderingMode:UIImageRenderingModeAlwaysTemplate]) {
      icon.accessibilityLabel = action.title;
      action.image = icon;
      action.title = nil;
    }
    [actions addObject:action];
  }
  UISwipeActionsConfiguration* configuration = [UISwipeActionsConfiguration configurationWithActions:actions];
  configuration.performsFirstActionWithFullSwipe = leading ? _spec.fullSwipeLeading : _spec.fullSwipeTrailing;
  return configuration;
}

- (UISwipeActionsConfiguration*)actionsForEdge:(NSString*)edge {
  return [self actions:edge];
}

- (UISwipeActionsConfiguration*)tableView:(UITableView*)table
    leadingSwipeActionsConfigurationForRowAtIndexPath:(NSIndexPath*)path {
  return [self actions:@"leading"];
}

- (UISwipeActionsConfiguration*)tableView:(UITableView*)table
    trailingSwipeActionsConfigurationForRowAtIndexPath:(NSIndexPath*)path {
  return [self actions:@"trailing"];
}
@end
