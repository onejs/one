#import "PeachContainer.h"

@interface PeachTabs : NSObject <PeachContainer>
- (void)prepareStack:(UINavigationController*)navigation controllers:(NSArray<UIViewController*>*)controllers;
- (void)prepareStack:(UINavigationController*)navigation popping:(id<UIViewControllerTransitionCoordinator>)transition;
- (void)stackDidShow:(UINavigationController*)navigation;
@end
