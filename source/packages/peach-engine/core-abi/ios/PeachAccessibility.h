#import <Accessibility/AXCustomContent.h>
#import <UIKit/UIKit.h>
#include "../peach_core_accessibility.h"

@class PeachBoxView;

NSString* PeachAccessibilityLabel(peach_core* core, peach_node node);
NSString* PeachAccessibilityText(peach_core* core, peach_node node);
NSString* PeachAccessibilityDefaultIdentifier(peach_node node);
NSArray* PeachAccessibilityFlattenContents(NSArray* children);
NSArray* PeachAccessibilityChildren(UIView* view);
BOOL PeachViewAccessibilityHidden(UIView* view);
// uikit answers accessibilityContainer for every view, but its SDK declares it only on UIAccessibilityElement
@interface UIView (PeachAccessibilityContainer)
- (id)accessibilityContainer;
@end
id PeachAccessibilityContainer(UIView* view, id recorded);

@interface PeachWorldAccessibility : NSObject
- (instancetype)initWithView:(UIView*)view core:(peach_core*)core node:(peach_node)node;
- (NSArray*)elements;
@end
AXCustomContentReturnBlock PeachAccessibilityRowContent(peach_core* core, peach_node node, id lifetime);
void PeachResetBoxAccessibility(PeachBoxView* box);
void PeachApplyAccessibility(UIView* view, peach_core* core, peach_node node,
    const peach_accessibility_record& record, id lifetime);
