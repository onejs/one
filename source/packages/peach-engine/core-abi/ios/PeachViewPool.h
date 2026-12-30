#import <Accessibility/AXCustomContent.h>
#import <UIKit/UIKit.h>
#import "PeachHitTest.h"

@interface PeachBoxView : UIView <PeachHitView, AXCustomContentProvider, UIAccessibilityContainerDataTable,
    UIAccessibilityContainerDataTableCell>
@property(nonatomic) uint32_t peachHit;
@property(nonatomic) peach_node peachNode;
@property(nonatomic) peach_core* hitCore;
@property(nonatomic, weak) NSObject* hitLifetime;
@property(nonatomic, strong) UIBezierPath* ancestorClip;
@property(nonatomic, copy) UIView* (^hitChildren)(CGPoint, UIEvent*);
@property(nonatomic, copy) BOOL (^performAccessibilityAction)(uint32_t);
// whether UIKit's focus system may focus the view's node
@property(nonatomic, copy) BOOL (^canFocus)(peach_node);
@property(nonatomic, copy) NSString* (^accessibilityName)(void);
@property(nonatomic, copy) NSString* (^accessibilityDescription)(void);
@property(nonatomic, copy) NSArray* (^accessibilityOrder)(void);
@property(nonatomic, copy) NSArray<AXCustomContent*>* accessibilityCustomContent;
@property(nonatomic, copy) AXCustomContentReturnBlock accessibilityCustomContentBlock;
@property(nonatomic, readonly) BOOL peachAccessibilityElementsHidden;
@property(nonatomic) uint32_t peachAccessibilityMask;
@property(nonatomic) BOOL peachAccessibilityApplied;
@property(nonatomic, readonly) NSString* text;
- (void)resetForReuse;
@end

void PeachResetMountedLayer(CALayer* layer);
BOOL PeachViewContainsFirstResponder(UIView* view);

#ifdef __cplusplus
// suppress implicit layer actions without opening an explicit transaction whose commit flushes CA mid-runloop.
struct PeachDisableActionsScope {
  const BOOL previous = [CATransaction disableActions];
  PeachDisableActionsScope() { if (!previous) [CATransaction setDisableActions:YES]; }
  ~PeachDisableActionsScope() { if (!previous) [CATransaction setDisableActions:NO]; }
  PeachDisableActionsScope(const PeachDisableActionsScope&) = delete;
  PeachDisableActionsScope& operator=(const PeachDisableActionsScope&) = delete;
};
#endif

@interface PeachViewPool : NSObject
@property(nonatomic, readonly) NSUInteger count;
@property(nonatomic, readonly) NSUInteger created;
@property(nonatomic, readonly) NSUInteger reused;
@property(nonatomic, readonly) NSUInteger reusedRows;
- (PeachBoxView*)take;
- (void)put:(PeachBoxView*)view;
- (NSArray*)takeRow:(NSData*)shape;
- (BOOL)putRow:(NSArray*)backings shape:(NSData*)shape;
@end
