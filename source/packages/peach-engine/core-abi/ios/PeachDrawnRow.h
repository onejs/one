#pragma once
#import <UIKit/UIKit.h>

NS_ASSUME_NONNULL_BEGIN

// shows a table row as one drawn layer. the row's own views stay mounted and updated off screen
// on `shelf`; their static layers are drawn off the main thread into this view's backing, and its
// accessibility elements stand in for theirs. a row whose layers cannot be drawn faithfully stays live.
@interface PeachDrawnRowView : UIView
@property(nonatomic, readonly) UIView* shelf;
// the view the row belongs in: the shelf while drawn, otherwise `live`
- (UIView*)hostFor:(UIView*)row;
// returns whether the row it replaces was drawn, and so left off screen with its drawing
- (BOOL)hostRow:(nullable UIView*)row;
// the row's mounted content changed; it is drawn again after this run loop turn
- (void)invalidate;
// holds the row as real views while UIKit needs them, as for a context menu preview
- (void)setNeedsLive:(BOOL)needsLive;
// the window keeps contacted rows in place until UIKit delivers the final touch
- (void)beginTouch;
- (void)endTouch;
@end

// the drawn row view showing `row`, when `row` sits on its shelf
PeachDrawnRowView* _Nullable PeachDrawnRowForShelf(UIView* _Nullable host);
// whether `view` is in a window, or sits on the shelf of a drawn row that is
bool PeachDrawnRowShows(UIView* _Nullable view);
// the view that carries `view`'s gesture recognizers: a proxy over the drawing while `view` is shelved
UIView* _Nullable PeachDrawnRowGestureView(UIView* _Nullable view);
// the row's mounted content changed, whether or not a cell shows it
void PeachDrawnRowChanged(UIView* row);
// captures and draws an offscreen mounted row ahead of cell attachment so it can enter a cell already drawn
void PeachDrawnRowPrepare(UIView* row, CGFloat scale);
// the mounted view a touch on a drawn row's proxy or drawing stands for, else `view`
UIView* _Nullable PeachDrawnRowTouchTarget(UIView* _Nullable view);
// the deepest shelved view at `point` (in `coordinateView`) when `view` is a drawn row or its proxy, else `view`
UIView* _Nullable PeachDrawnRowHitTarget(UIView* _Nullable view, UIView* coordinateView, CGPoint point);
// an asynchronously supplied backing (a text raster, a decoded image) arrived in `layer`
void PeachDrawnRowContentsChanged(CALayer* layer);
// the window layer showing `layer` while it sits in a drawn row, with `rect` (in `layer`) mapped into it;
// nil when `layer` is live
CALayer* _Nullable PeachDrawnRowShowing(CALayer* layer, CGRect* _Nullable rect);

NS_ASSUME_NONNULL_END
