#import "PeachContainer.h"

@interface PeachSheet : NSObject <PeachContainer, PeachPlacesContent>
@end

#ifdef __cplusplus
#include "../../native/core/containers/stack_record.h"

@interface PeachStackSheetConfiguration : NSObject
@property(nonatomic, readonly) BOOL needsContentMeasurement;
- (void)configure:(const std::optional<peach_container::StackSheet>&)options
  sheet:(UISheetPresentationController*)sheet presented:(UIViewController*)presented
  from:(UIViewController*)presenter nativeDefaults:(BOOL)nativeDefaults defaultSize:(CGSize)defaultSize;
@end
#endif
