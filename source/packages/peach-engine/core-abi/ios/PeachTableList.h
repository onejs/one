#import "PeachContainer.h"
#import "PeachGestures.h"
#include "../native/core/peach_core.h"

#include "../../native/core/list/window.h"

struct PeachTableWindowReport {
  uint32_t revision = 0;
  std::optional<peach::list::RowRange> range;
  peach::list::RowRetention::Plan plan;
  std::vector<uint32_t> prefetch;
};

@class PeachMount;
@class PeachDrawnRowView;

@interface PeachTableCell : UITableViewCell
@property(nonatomic, weak) UIView* hostedView;
@property(nonatomic) peach_node hostedNode;
@property(nonatomic, readonly) PeachDrawnRowView* drawnRow;
@end

// native UITableView host for selectable virtualized and regular lists.
// owns genuine UIKit touch tracking, cell highlight/selection, swipe actions
// delegation, and UINavigationController swipe-back deselection.
@interface PeachTableList : NSObject <PeachContainer, UITableViewDataSource, UITableViewDelegate>
- (instancetype)initWithCore:(peach_core*)core
                     surface:(peach_surface)surface
                        node:(peach_node)node
                       mount:(PeachMount*)mount
                requestFrame:(void (^)(void))requestFrame;
- (UITableView*)tableForContextMenuInRow:(UIView*)view;
- (void)refillRangeForFrameAllowingSpeculation:(BOOL)allowSpeculation;
- (BOOL)canPrepareRowOffscreen:(peach_node)row;
- (NSRange)visibleRowsForTrim;
@end

#ifdef __cplusplus
extern "C" {
#endif
void PeachClearTableSelectionsInView(UIView* route,
                                     id<UIViewControllerTransitionCoordinator> coordinator,
                                     BOOL animated);
void PeachDeferTableReturnPreparationInView(UIView* route,
                                             id<UIViewControllerTransitionCoordinator> coordinator);
void PeachReleaseParkedTableRowsInView(UIView* route);
void PeachDiscardDetachedTableRowsInView(UIView* route);
void PeachTableListDisableSafeAreaIsolationForView(UIView* view);
void PeachTableListSyncSafeAreaIsolation(PeachMount* mount);
#ifdef __cplusplus
}
#endif
