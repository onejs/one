#import "PeachContainer.h"

NSNumber* PeachRouteWindowTrait(UIViewController* owner, NSString* name);
void PeachUpdateRouteWindowTraits(UIViewController* owner, BOOL animated);

@interface PeachNavigation : NSObject <PeachContainer>
@property(nonatomic, readonly) BOOL hasUnappliedPush;
@property(nonatomic, readonly) BOOL hasPendingStackTransition;
- (void)applyPendingStack;
- (void)applyPendingStackAnimated:(BOOL)animate;
- (BOOL)popToRootFromTab;
- (BOOL)blocksTabReselect;
@end
