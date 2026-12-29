#import <UIKit/UIKit.h>
#import "PeachHitTest.h"
#import "PeachContainer.h"
#include "../../native/core/peach_core_scroll.h"
#include "../../native/core/containers/scroll_record.h"
#include <vector>

// uikit clamps the offset into resized content even mid-drag or mid-bounce, cutting the rubber
// band short at either edge; while the reader moves the content, a resize keeps their offset and
// the bounce settles against the new edge.
static inline BOOL PeachScrollKeepsOffsetOnResize(UIScrollView* scroll) {
  return scroll.isTracking || scroll.isDecelerating;
}

// a core scroll node on a device: UIKit owns drag, momentum, bounce and
// paging, and every offset and phase goes back to the core, which mirrors it
// in its scroll lanes for layout, hit testing, motion and list windowing
@interface PeachScrollView : UIScrollView <UIScrollViewDelegate, PeachHitView>
@property(nonatomic) uint32_t peachHit;
@property(nonatomic) peach_node peachNode;
@property(nonatomic) CGFloat keyboardInset;
@property(nonatomic, readonly) BOOL adjustsKeyboardInsets;
@property(nonatomic, readonly) BOOL clipsProgrammaticScroll;
@property(nonatomic, readonly) BOOL peachAccessibilityElementsHidden;
@property(nonatomic, readonly) BOOL cssScroll;
@property(nonatomic, readonly) BOOL isActivelyScrolling;
@property(nonatomic, copy) void (^onInsetsChanged)(peach_node, UIEdgeInsets);
@property(nonatomic, copy) void (^onScrollJump)(void);
@property(nonatomic, copy) void (^onScrollMotion)(void);
@property(nonatomic, copy) void (^onScrollBackdrop)(void);
@property(nonatomic, copy) void (^onSeekStarted)(PeachScrollView*);
- (instancetype)initWithCore:(peach_core*)core surface:(peach_surface)surface node:(peach_node)node;
// returns whether the initial scroll position needs to be applied after child placement
- (BOOL)mount:(CGRect)frame values:(const std::vector<double>&)values offset:(CGPoint)offset
      options:(NSDictionary*)options;
- (void)finishInitialMount;
- (void)flushPendingScrollReport;
- (void)mountCSS:(CGRect)frame values:(const std::vector<double>&)values offset:(CGPoint)offset;
// react native's scroll view commands
- (void)scrollTo:(CGPoint)offset animated:(BOOL)animated;
- (void)scrollToEnd:(BOOL)animated;
- (void)scrollToItem:(peach_rect)item position:(double)position offset:(double)offset
             animated:(BOOL)animated clampToContent:(BOOL)clampToContent;
// one's animated scroll to the end: a spring that follows the end while it moves
- (void)seekEnd;
- (BOOL)advanceSeek;
// gesture-scoped offset hold (normalized to adjustedContentInset)
- (void)setGestureHoldX:(BOOL)holdX x:(CGFloat)x holdY:(BOOL)holdY y:(CGFloat)y;
- (void)clearGestureHold;
@end

// the inset that lets uikit scroll to negative x isn't part of a css gesture's origin.
static inline UIEdgeInsets PeachGestureScrollInsets(UIScrollView* scroll) {
  UIEdgeInsets inset = scroll.adjustedContentInset;
  if ([scroll isKindOfClass:PeachScrollView.class] && ((PeachScrollView*)scroll).cssScroll)
    inset.left -= scroll.contentInset.left;
  return inset;
}

@interface PeachScrollScope : NSObject <PeachContainer>
@end

@interface PeachRefreshControl : NSObject <PeachContainer>
@end

void PeachApplyScrollEdgeEffects(UIScrollView* scroll, NSDictionary* effects);
void PeachNotifyContentScrollView(UIView* view);
void PeachNotifyContentScrollViewOnDetach(UIView* view, UIView* newSuperview);
