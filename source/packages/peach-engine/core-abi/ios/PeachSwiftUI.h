#import "PeachContainer.h"
#import "PeachSwiftUILink.h"

#if PEACH_DEFER_SWIFTUI
#include <atomic>
extern std::atomic<void*> peachLoadedSwiftUIClass;
struct PeachSwiftUIBindings {
  NSDictionary* (*control)(NSString*);
  void (*complete)(NSString*, NSDictionary*);
};
#endif

// the layout of One's control of this component name: its commands and the props its record
// carries in order (packages/one-runtime/src/ios/swift-ui-record.ts), or nil when the host does not link it
NSDictionary* PeachSwiftUIControl(NSString* name);
void PeachSwiftUICompleteAction(NSString* identifier, NSDictionary* result);

@class OneNativeGlassView;
@interface PeachSwiftUI : NSObject <PeachContainer>
@property(nonatomic, copy) void (^heightChanged)(CGFloat height);
// a leaf measured empty before it was mounted now has a size
@property(nonatomic, copy) void (^leafSized)(void);
@property(nonatomic, copy) void (^slotContentLayout)(peach_node content, CGRect frame);
@property(nonatomic, readonly) NSString* type;
@property(nonatomic, readonly) BOOL intrinsicHeight;
@property(nonatomic, readonly) BOOL measuresHeight;
@property(nonatomic, readonly) BOOL usesCSSColors;
@property(nonatomic, readonly) BOOL safeAreaFree;
@property(nonatomic, readonly) BOOL composed;
@property(nonatomic, readonly) BOOL coreMeasuredLeaf;
@property(nonatomic, readonly) BOOL measuresIntrinsicWidth;
- (void)markIntrinsicDirty;
- (void)updateCSSColors:(peach_node)node core:(peach_core*)core;
- (BOOL)usesSectionRowBoundaryIn:(id<PeachContainer>)parent;
- (UIView*)existingView;
- (BOOL)composeIn:(id<PeachContainer>)parent rowChildren:(NSArray*)children measuredLeaf:(BOOL)measuredLeaf;
- (void)child:(peach_node)node control:(PeachSwiftUI*)control;
- (BOOL)needsInitialHeight;
- (void)layoutInitialHeightInTable:(BOOL)inTable;
- (void)layoutUIKitContentWithViews:(id<PeachViewLookup>)views;
- (CALayer*)contentPaintLayer;
- (OneNativeGlassView*)glassViewAffectedByLayer:(CALayer*)changed;
@end

inline Class PeachSwiftUIClassIfLoaded() {
#if PEACH_DEFER_SWIFTUI
  return (__bridge Class)peachLoadedSwiftUIClass.load(std::memory_order_acquire);
#else
  return PeachSwiftUI.class;
#endif
}
