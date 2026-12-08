#import "PeachContainer.h"
#import "PeachViewPool.h"

@class PeachSwipeActions;
@interface PeachSwipeView : PeachBoxView
@property(nonatomic, weak) PeachSwipeActions* owner;
@end

// a row with uikit's own swipe actions: the row's view sits in the one cell of a table that
// cannot scroll, so the reveal, full swipe, haptics and dismissal are the system's.
@interface PeachSwipeActions : NSObject <PeachContainer, UITableViewDataSource, UITableViewDelegate>
+ (nullable PeachSwipeActions*)forRowView:(nullable UIView*)row;
- (UISwipeActionsConfiguration*)actionsForEdge:(NSString*)edge;
@end
