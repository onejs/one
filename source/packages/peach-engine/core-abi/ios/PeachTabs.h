#import "PeachContainer.h"

@interface PeachTabs : NSObject <PeachContainer>
- (void)prepareStack:(UINavigationController*)navigation controllers:(NSArray<UIViewController*>*)controllers;
- (void)stackDidShow:(UINavigationController*)navigation;
@end
