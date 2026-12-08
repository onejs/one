#pragma once
#import "PeachReactViewController.h"
#import "../native/PeachSafeArea.h"
#import "PeachHitTest.h"
@class PeachMount;

CGFloat PeachConcentricCornerRadius(UIView* container);

@interface PeachSafeAreaView : PeachInputView <PeachHitView>
@property(nonatomic) uint32_t peachHit;
@property(nonatomic) peach_node peachNode;
@property(nonatomic) PeachSafeAreaScope* scope;
@property(nonatomic, readonly) CGFloat unpublishedTopInset;
@property(nonatomic, readonly) BOOL hasSentInsets;
@property(nonatomic, weak) PeachMount* mount;
- (void)invalidateSent;
- (dispatch_block_t)stageInsets;
@end
