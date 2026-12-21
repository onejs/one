#import "PeachContainer.h"

NSNumber* PeachRouteWindowTrait(UIViewController* owner, NSString* name);
void PeachUpdateRouteWindowTraits(UIViewController* owner, BOOL animated);
// the document element's dir, which the stack and tabs chrome follow: the scene's layout
// direction flips tab order, sheets and animations, and uikit's back swipe reads each
// controller view's semantic content attribute
UISemanticContentAttribute PeachDocumentDirection(void);
extern NSNotificationName const PeachDocumentDirectionChanged;
void PeachSetDocumentDirection(UIWindowScene* scene, NSString* dir);

@interface PeachNavigation : NSObject <PeachContainer>
@property(nonatomic, readonly) BOOL hasUnappliedPush;
@property(nonatomic, readonly) BOOL hasPendingStackTransition;
- (void)applyPendingStack;
- (void)applyPendingStackAnimated:(BOOL)animate;
- (BOOL)popToRootFromTab;
- (BOOL)blocksTabReselect;
@end
