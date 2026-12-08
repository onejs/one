#import "PeachContainer.h"
#import "PeachReactViewController.h"

@interface PeachKeyboardViews : NSObject <PeachContainer>
- (instancetype)initWithKind:(NSString*)kind;
@property(nonatomic, readonly) PeachInputView* inputView;
@end
