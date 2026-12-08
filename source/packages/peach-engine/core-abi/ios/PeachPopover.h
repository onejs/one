#import "PeachContainer.h"

@interface PeachPopover : NSObject <PeachContainer>
- (instancetype)initWithDismissRequest:(BOOL (^)(NSInteger revision))request;
@end
