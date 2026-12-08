#import "PeachContainer.h"

BOOL PeachToolbarVisible(UIViewController* controller);

// One's navigation-controller bottom toolbar (ToolbarHostView): the host reads its item and
// menu action children in sibling order and sets them on the screen's controller
@interface PeachToolbar : NSObject <PeachContainer>
@end

// One's ToolbarItemView and MenuActionView: a bar item, or a menu row that nests submenus
@interface PeachToolbarEntry : NSObject <PeachContainer>
- (instancetype)initWithKind:(NSString*)kind;
@end
