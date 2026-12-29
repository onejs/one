#import "PeachContainer.h"

@interface PeachZoomContainer : NSObject <PeachContainer>
- (instancetype)initWithAlignment:(BOOL)alignment;
@property(nonatomic, readonly) BOOL isSource;
@end

id<PeachContainer> PeachCreateContainer(NSString* kind, peach_core* core, peach_node node);
BOOL PeachContainerIsSafeAreaFree(id<PeachContainer> container);
