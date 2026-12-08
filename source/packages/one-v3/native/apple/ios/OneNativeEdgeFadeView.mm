// vendored from react-native-edge-fade (MIT, Copyright (c) 2026 Giulio Amato),
// trimmed to the mask mode for OneNativeEdgeFade, with an overlay mode added.
// see VENDORING.md.
#import "OneNativeEdgeFadeView.h"
#import "OneNativeEdgeFadeLayer.h"

// above any child a react native zIndex raises
static const CGFloat kOverlayZPosition = 1e6;

static void *OneNativeEdgeFadeScrollContext = &OneNativeEdgeFadeScrollContext;
static NSArray<NSString *> *OneNativeEdgeFadeScrollKeys() {
  // a scroll view moves its bounds as it scrolls
  return @[ @"bounds", @"contentSize", @"contentInset" ];
}

// over a scroll view each edge fades only as deep as the content hidden past
// it, up to its size: the view observes the scroll view's offset and size and
// redraws just the edges whose depth changed, with no script per frame. one
// layer draws the edges: the host's mask, or in overlay mode a sublayer above
// its children painting each edge's color
@implementation OneNativeEdgeFadeView {
  __weak UIView *_hostView;
  UIScrollView *_scrollView;
  OneNativeEdgeFadeLayer *_edgeLayer;
  CGFloat   _fadeTop, _fadeBottom, _fadeLeft, _fadeRight;
  NSString *_curveTop, *_curveBottom, *_curveLeft, *_curveRight;
  CGFloat   _fadeRadius;
  BOOL      _overlay;
  uint32_t  _colorTop, _colorBottom, _colorLeft, _colorRight;
}

- (instancetype)initWithFrame:(CGRect)frame {
  if (self = [super initWithFrame:frame]) [self attachToView:self];
  return self;
}

- (void)attachToView:(UIView *)view {
  _hostView = view;
  _hostView.layer.cornerCurve = kCACornerCurveContinuous;
}

- (void)reset {
  [self _observeScrollView:nil];
  if (_hostView.layer.mask == _edgeLayer) _hostView.layer.mask = nil;
  [_edgeLayer removeFromSuperlayer];
  _edgeLayer = nil;
}

- (void)dealloc {
  [self _observeScrollView:nil];
}

// the content's scroll view: the host's first child, or that child's own
// scroll view when it wraps one (as a react native scroll view does)
- (UIScrollView *)_contentScrollView {
  for (UIView *child in _hostView.subviews) {
    if (child == self) continue;
    if ([child isKindOfClass:UIScrollView.class]) return (UIScrollView *)child;
    for (UIView *inner in child.subviews)
      if ([inner isKindOfClass:UIScrollView.class]) return (UIScrollView *)inner;
    return nil;
  }
  return nil;
}

- (void)_observeScrollView:(UIScrollView *)scrollView {
  if (scrollView == _scrollView) return;
  for (NSString *key in OneNativeEdgeFadeScrollKeys())
    [_scrollView removeObserver:self forKeyPath:key context:OneNativeEdgeFadeScrollContext];
  _scrollView = scrollView;
  for (NSString *key in OneNativeEdgeFadeScrollKeys())
    [_scrollView addObserver:self forKeyPath:key options:0 context:OneNativeEdgeFadeScrollContext];
}

- (void)observeValueForKeyPath:(NSString *)keyPath
                      ofObject:(id)object
                        change:(NSDictionary<NSKeyValueChangeKey, id> *)change
                       context:(void *)context {
  if (context != OneNativeEdgeFadeScrollContext) {
    [super observeValueForKeyPath:keyPath ofObject:object change:change context:context];
    return;
  }
  [self _syncEdgeLayer];
}

// how far content reaches past each edge; without a scroll view, every edge
// fades its full size
- (UIEdgeInsets)_hiddenContent {
  if (!_scrollView) return UIEdgeInsetsMake(CGFLOAT_MAX, CGFLOAT_MAX, CGFLOAT_MAX, CGFLOAT_MAX);
  const UIEdgeInsets inset = _scrollView.adjustedContentInset;
  const CGPoint offset = _scrollView.contentOffset;
  const CGSize content = _scrollView.contentSize;
  const CGSize visible = _scrollView.bounds.size;
  return UIEdgeInsetsMake(offset.y + inset.top, offset.x + inset.left,
                          content.height + inset.bottom - visible.height - offset.y,
                          content.width + inset.right - visible.width - offset.x);
}

static CGFloat shownDepth(CGFloat size, CGFloat hidden) {
  return MIN(size, MAX(0, hidden));
}

// the window's screen scale, not UIScreen.mainScreen, which is wrong on iPad
// multi-window and external displays.
- (CGFloat)_effectiveScale {
  UIScreen *screen = _hostView.window.screen ?: UIScreen.mainScreen;
  return screen.scale;
}

- (void)syncLayerScales {
  const CGFloat scale = [self _effectiveScale];
  if (_edgeLayer && _edgeLayer.contentsScale != scale) {
    _edgeLayer.contentsScale = scale;
    [_edgeLayer setNeedsDisplay];
  }
}

- (void)didMoveToWindow {
  [super didMoveToWindow];
  [self syncLayerScales];
}

- (void)traitCollectionDidChange:(UITraitCollection *)previousTraitCollection {
  [super traitCollectionDidChange:previousTraitCollection];
  [self syncLayerScales];
}

- (void)configureWithFadeTop:(CGFloat)fadeTop
                 fadeBottom:(CGFloat)fadeBottom
                   fadeLeft:(CGFloat)fadeLeft
                  fadeRight:(CGFloat)fadeRight
                   curveTop:(NSString *)curveTop
                curveBottom:(NSString *)curveBottom
                  curveLeft:(NSString *)curveLeft
                 curveRight:(NSString *)curveRight
                 fadeRadius:(CGFloat)fadeRadius
                    overlay:(BOOL)overlay
                   colorTop:(uint32_t)colorTop
                colorBottom:(uint32_t)colorBottom
                  colorLeft:(uint32_t)colorLeft
                 colorRight:(uint32_t)colorRight {
  const BOOL changed = fadeTop != _fadeTop || fadeBottom != _fadeBottom ||
      fadeLeft != _fadeLeft || fadeRight != _fadeRight ||
      ![curveTop isEqual:_curveTop] || ![curveBottom isEqual:_curveBottom] ||
      ![curveLeft isEqual:_curveLeft] || ![curveRight isEqual:_curveRight];
  const BOOL painted = overlay != _overlay || colorTop != _colorTop ||
      colorBottom != _colorBottom || colorLeft != _colorLeft || colorRight != _colorRight;
  _fadeTop = fadeTop; _fadeBottom = fadeBottom;
  _fadeLeft = fadeLeft; _fadeRight = fadeRight;
  _curveTop = [curveTop copy]; _curveBottom = [curveBottom copy];
  _curveLeft = [curveLeft copy]; _curveRight = [curveRight copy];
  _overlay = overlay;
  _colorTop = colorTop; _colorBottom = colorBottom;
  _colorLeft = colorLeft; _colorRight = colorRight;

  if (!_edgeLayer) {
    _edgeLayer = [OneNativeEdgeFadeLayer layer];
    _edgeLayer.contentsScale = [self _effectiveScale];
    _edgeLayer.frame = _hostView.bounds;
    [self restoreMask];
    [self _syncEdgeLayer];
  } else if (painted) {
    [self restoreMask];
    [self _syncEdgeLayer];
    [_edgeLayer setNeedsDisplay];
  } else if (changed) {
    [self _syncEdgeLayer];
  }

  if (fadeRadius != _fadeRadius) {
    _fadeRadius = fadeRadius;
    _hostView.layer.cornerRadius  = _fadeRadius;
    _hostView.layer.masksToBounds = (_fadeRadius > 0);
  }
}

- (void)layoutSubviews {
  [super layoutSubviews];
  [self updateLayout];
}

- (void)updateLayout {
  // needsDisplayOnBoundsChange is YES, so a bounds change redraws the layer.
  if (_edgeLayer) _edgeLayer.frame = _hostView.bounds;
  [self restoreMask];
  UIScrollView *scrollView = [self _contentScrollView];
  if (scrollView != _scrollView) {
    [self _observeScrollView:scrollView];
    [self _syncEdgeLayer];
  }
}

// a mask goes back after fabric's border and clipping pass clears layer.mask;
// an overlay is a sublayer drawn above the children
- (void)restoreMask {
  if (!_edgeLayer) return;
  if (_overlay) {
    if (_hostView.layer.mask == _edgeLayer) _hostView.layer.mask = nil;
    if (_edgeLayer.superlayer != _hostView.layer) [_hostView.layer addSublayer:_edgeLayer];
    _edgeLayer.zPosition = kOverlayZPosition;
  } else if (_hostView.layer.mask != _edgeLayer) {
    [_edgeLayer removeFromSuperlayer];
    _edgeLayer.zPosition = 0;
    _hostView.layer.mask = _edgeLayer;
  }
}

- (void)_syncEdgeLayer {
  if (!_edgeLayer) return;

  const CGFloat oldTop    = _edgeLayer.fadeTop;
  const CGFloat oldBottom = _edgeLayer.fadeBottom;
  const CGFloat oldLeft   = _edgeLayer.fadeLeft;
  const CGFloat oldRight  = _edgeLayer.fadeRight;
  NSString *oldCurveTop    = _edgeLayer.curveTop;
  NSString *oldCurveBottom = _edgeLayer.curveBottom;
  NSString *oldCurveLeft   = _edgeLayer.curveLeft;
  NSString *oldCurveRight  = _edgeLayer.curveRight;

  const UIEdgeInsets hidden = [self _hiddenContent];
  _edgeLayer.fadeTop    = shownDepth(_fadeTop, hidden.top);
  _edgeLayer.fadeBottom = shownDepth(_fadeBottom, hidden.bottom);
  _edgeLayer.fadeLeft   = shownDepth(_fadeLeft, hidden.left);
  _edgeLayer.fadeRight  = shownDepth(_fadeRight, hidden.right);
  _edgeLayer.curveTop   = _curveTop;  _edgeLayer.curveBottom = _curveBottom;
  _edgeLayer.curveLeft  = _curveLeft; _edgeLayer.curveRight  = _curveRight;
  _edgeLayer.overlay    = _overlay;
  _edgeLayer.colorTop   = _colorTop;  _edgeLayer.colorBottom = _colorBottom;
  _edgeLayer.colorLeft  = _colorLeft; _edgeLayer.colorRight  = _colorRight;

  const CGFloat w = CGRectGetWidth(_edgeLayer.bounds);
  const CGFloat h = CGRectGetHeight(_edgeLayer.bounds);
  if (w <= 0 || h <= 0) {
    // No bounds yet — full invalidate; layoutSubviews triggers the first draw.
    [_edgeLayer setNeedsDisplay];
    return;
  }

  const CGFloat top = _edgeLayer.fadeTop, bottom = _edgeLayer.fadeBottom;
  const CGFloat left = _edgeLayer.fadeLeft, right = _edgeLayer.fadeRight;
  const BOOL topChanged    = oldTop    != top    || ![oldCurveTop    isEqualToString:_curveTop];
  const BOOL bottomChanged = oldBottom != bottom || ![oldCurveBottom isEqualToString:_curveBottom];
  const BOOL leftChanged   = oldLeft   != left   || ![oldCurveLeft   isEqualToString:_curveLeft];
  const BOOL rightChanged  = oldRight  != right  || ![oldCurveRight  isEqualToString:_curveRight];

  if (topChanged) {
    CGFloat extent = MAX(oldTop, top);
    [_edgeLayer setNeedsDisplayInRect:CGRectMake(0, 0, w, extent)];
  }
  if (bottomChanged) {
    CGFloat extent = MAX(oldBottom, bottom);
    [_edgeLayer setNeedsDisplayInRect:CGRectMake(0, h - extent, w, extent)];
  }
  if (leftChanged) {
    CGFloat extent = MAX(oldLeft, left);
    [_edgeLayer setNeedsDisplayInRect:CGRectMake(0, 0, extent, h)];
  }
  if (rightChanged) {
    CGFloat extent = MAX(oldRight, right);
    [_edgeLayer setNeedsDisplayInRect:CGRectMake(w - extent, 0, extent, h)];
  }
}

@end
