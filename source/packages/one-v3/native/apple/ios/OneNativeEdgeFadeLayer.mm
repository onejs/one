// vendored from react-native-edge-fade (MIT, Copyright (c) 2026 Giulio Amato),
// trimmed to the mask path for OneNativeEdgeFade, with an overlay path added.
// see VENDORING.md.
#import "OneNativeEdgeFadeLayer.h"
#import "OneNativeEdgeFadeCurves.h"

#import <UIKit/UIKit.h>

// ─── Gradient construction ────────────────────────────────────────────────────

// Builds a DeviceGray mask gradient. Returns a retained CGGradientRef; preset
// gradients live in the static cache below and must NOT be released by the
// caller. Custom-curve gradients are freshly allocated — caller releases.
static CGGradientRef buildMaskGradient(NSString *curve)
{
  const CGFloat *alphas; const CGFloat *stops; size_t count;
  CGFloat *dynAlphas, *dynStops;
  OneNativeEdgeFadeResolveCurve(curve, &alphas, &stops, &count, &dynAlphas, &dynStops);

  // Components are { gray, alpha } pairs. Gradient stops run inner (i=0) →
  // outer (i=count-1), matching the draw direction below, so indexing directly
  // by `i` makes mask alpha(t) = curve alpha(t): fully visible at the inner
  // edge, fully faded at the outer edge.
  CGColorSpaceRef space = CGColorSpaceCreateDeviceGray();
  CGFloat *components   = (CGFloat *)malloc(count * 2 * sizeof(CGFloat));
  for (size_t i = 0; i < count; i++) {
    components[i * 2]     = 1.0;
    components[i * 2 + 1] = alphas[i];
  }
  CGGradientRef g = CGGradientCreateWithColorComponents(space, components, stops, count);
  free(components);
  CGColorSpaceRelease(space);
  if (dynAlphas) { free(dynAlphas); free(dynStops); }
  return g;
}

// the overlay paints what the mask would hide: the color's alpha times one
// minus the curve's visibility, inner (clear) to outer. the caller releases it.
static CGGradientRef buildOverlayGradient(NSString *curve, uint32_t argb)
{
  const CGFloat *alphas; const CGFloat *stops; size_t count;
  CGFloat *dynAlphas, *dynStops;
  OneNativeEdgeFadeResolveCurve(curve, &alphas, &stops, &count, &dynAlphas, &dynStops);
  const CGFloat red = ((argb >> 16) & 0xff) / 255.0;
  const CGFloat green = ((argb >> 8) & 0xff) / 255.0;
  const CGFloat blue = (argb & 0xff) / 255.0;
  const CGFloat ceiling = (argb >> 24) / 255.0;
  CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
  CGFloat *components = (CGFloat *)malloc(count * 4 * sizeof(CGFloat));
  for (size_t i = 0; i < count; i++) {
    components[i * 4]     = red;
    components[i * 4 + 1] = green;
    components[i * 4 + 2] = blue;
    components[i * 4 + 3] = (1 - alphas[i]) * ceiling;
  }
  CGGradientRef g = CGGradientCreateWithColorComponents(space, components, stops, count);
  free(components);
  CGColorSpaceRelease(space);
  if (dynAlphas) { free(dynAlphas); free(dynStops); }
  return g;
}

// Static preset cache — one gradient per preset, built once per process.
static CGGradientRef maskGradientForPreset(NSString *curve)
{
  static CGGradientRef cache[6];
  static dispatch_once_t once;
  dispatch_once(&once, ^{
    cache[0] = buildMaskGradient(@"smooth");
    cache[1] = buildMaskGradient(@"sharp");
    cache[2] = buildMaskGradient(@"gentle");
    cache[3] = buildMaskGradient(@"soft");
    cache[4] = buildMaskGradient(@"linear");
    cache[5] = buildMaskGradient(@"smoother");
  });
  if ([curve isEqualToString:@"sharp"])   return cache[1];
  if ([curve isEqualToString:@"gentle"])  return cache[2];
  if ([curve isEqualToString:@"soft"])    return cache[3];
  if ([curve isEqualToString:@"linear"])  return cache[4];
  if ([curve isEqualToString:@"smoother"]) return cache[5];
  return cache[0];
}

// ─── Layer ────────────────────────────────────────────────────────────────────

@implementation OneNativeEdgeFadeLayer {
  // Per-edge cache for custom-curve gradients. Presets are process-wide static
  // (see maskGradientForPreset); without this, a custom curve would re-parse the
  // string and rebuild its CGGradientRef on every drawInContext: call instead of
  // only when the curve actually changes.
  NSString *_cachedCustomTop, *_cachedCustomBottom, *_cachedCustomLeft, *_cachedCustomRight;
  CGGradientRef _customGradTop, _customGradBottom, _customGradLeft, _customGradRight;
}

- (instancetype)init {
  self = [super init];
  self.needsDisplayOnBoundsChange = YES;
  // a depth that follows scrolling redraws at once rather than cross-fading
  self.actions = @{ @"contents" : NSNull.null };
  // contentsScale is updated to traitCollection.displayScale by the owning view
  // in didMoveToWindow:/traitCollectionDidChange:. Seed with the main screen
  // for environments where the view never reaches a window (snapshot tests).
  self.contentsScale = UIScreen.mainScreen.scale;
  return self;
}

- (void)dealloc {
  if (_customGradTop)    CGGradientRelease(_customGradTop);
  if (_customGradBottom) CGGradientRelease(_customGradBottom);
  if (_customGradLeft)   CGGradientRelease(_customGradLeft);
  if (_customGradRight)  CGGradientRelease(_customGradRight);
}

// Returns a gradient ref for the given curve. Presets come from the static
// process-wide cache; custom curves are cached in the given edge slot and only
// rebuilt when that edge's curve string changes.
- (CGGradientRef)gradientForCurve:(NSString *)curve
                       cachedCurve:(NSString * __strong *)cachedCurve
                        cachedGrad:(CGGradientRef *)cachedGrad {
  if (!OneNativeEdgeFadeCurveIsCustom(curve)) return maskGradientForPreset(curve);
  if (![*cachedCurve isEqualToString:curve]) {
    if (*cachedGrad) CGGradientRelease(*cachedGrad);
    *cachedGrad = buildMaskGradient(curve);
    *cachedCurve = curve;
  }
  return *cachedGrad;
}

// one edge's strip, its gradient running from the inner edge to the outer one
- (void)drawEdge:(CGContextRef)ctx
            strip:(CGRect)strip
            inner:(CGPoint)inner
            outer:(CGPoint)outer
            curve:(NSString *)curve
            color:(uint32_t)color
      cachedCurve:(NSString * __strong *)cachedCurve
       cachedGrad:(CGGradientRef *)cachedGrad {
  CGGradientRef grad = self.overlay
      ? buildOverlayGradient(curve, color)
      : [self gradientForCurve:curve cachedCurve:cachedCurve cachedGrad:cachedGrad];
  CGContextSaveGState(ctx);
  CGContextClipToRect(ctx, strip);
  CGContextDrawLinearGradient(ctx, grad, inner, outer,
    kCGGradientDrawsBeforeStartLocation | kCGGradientDrawsAfterEndLocation);
  CGContextRestoreGState(ctx);
  if (self.overlay) CGGradientRelease(grad);
}

- (void)drawInContext:(CGContextRef)ctx {
  const CGFloat w = CGRectGetWidth(self.bounds);
  const CGFloat h = CGRectGetHeight(self.bounds);
  if (w <= 0 || h <= 0) return;

  if (self.overlay) {
    CGContextClearRect(ctx, self.bounds);
  } else {
    CGContextSetFillColorWithColor(ctx, UIColor.whiteColor.CGColor);
    CGContextFillRect(ctx, self.bounds);
    CGContextSetBlendMode(ctx, kCGBlendModeDestinationIn);
  }

  const CGFloat top = self.fadeTop, bottom = self.fadeBottom;
  const CGFloat left = self.fadeLeft, right = self.fadeRight;
  if (top > 0)
    [self drawEdge:ctx strip:CGRectMake(0, 0, w, top)
             inner:CGPointMake(0, top) outer:CGPointMake(0, 0)
             curve:self.curveTop ?: @"smooth" color:self.colorTop
       cachedCurve:&_cachedCustomTop cachedGrad:&_customGradTop];
  if (bottom > 0)
    [self drawEdge:ctx strip:CGRectMake(0, h - bottom, w, bottom)
             inner:CGPointMake(0, h - bottom) outer:CGPointMake(0, h)
             curve:self.curveBottom ?: @"smooth" color:self.colorBottom
       cachedCurve:&_cachedCustomBottom cachedGrad:&_customGradBottom];
  if (left > 0)
    [self drawEdge:ctx strip:CGRectMake(0, 0, left, h)
             inner:CGPointMake(left, 0) outer:CGPointMake(0, 0)
             curve:self.curveLeft ?: @"smooth" color:self.colorLeft
       cachedCurve:&_cachedCustomLeft cachedGrad:&_customGradLeft];
  if (right > 0)
    [self drawEdge:ctx strip:CGRectMake(w - right, 0, right, h)
             inner:CGPointMake(w - right, 0) outer:CGPointMake(w, 0)
             curve:self.curveRight ?: @"smooth" color:self.colorRight
       cachedCurve:&_cachedCustomRight cachedGrad:&_customGradRight];
}

@end
