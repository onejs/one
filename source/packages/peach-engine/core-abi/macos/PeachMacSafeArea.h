#pragma once
#import "PeachMac.h"
#import "../native/PeachSafeArea.h"

@interface PeachMacSafeAreaView : PeachMacView
@property(nonatomic) PeachSafeAreaScope* scope;
- (void)scheduleInsets;
@end
