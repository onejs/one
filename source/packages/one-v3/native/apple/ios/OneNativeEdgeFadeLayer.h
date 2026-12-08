// vendored from react-native-edge-fade (MIT, Copyright (c) 2026 Giulio Amato),
// trimmed to the mask path for OneNativeEdgeFade, with an overlay path added.
// see VENDORING.md.
#import <QuartzCore/QuartzCore.h>

NS_ASSUME_NONNULL_BEGIN

/// CALayer that draws all four edges into a single bitmap, either as the
/// view's alpha mask or as a color overlay above its children.
///
/// As a mask it uses `kCGBlendModeDestinationIn` (R = D · Sa). The destination
/// is initialized to opaque white; each edge gradient (clipped to its own strip)
/// multiplies the existing alpha by the gradient alpha. Sequential passes over an
/// overlapping corner therefore compound: `alpha_top × alpha_left`.
///
/// As an overlay each edge paints its color over its strip, opaque at the outer
/// edge (up to the color's own alpha) and clear at the inner edge, following the
/// curve; strips stack source-over at the corners.
@interface OneNativeEdgeFadeLayer : CALayer

@property CGFloat fadeTop, fadeBottom, fadeLeft, fadeRight;
@property (nonatomic, copy, nullable) NSString *curveTop, *curveBottom, *curveLeft, *curveRight;
@property BOOL overlay;
/// 0xAARRGGBB, read only as an overlay.
@property uint32_t colorTop, colorBottom, colorLeft, colorRight;

@end

NS_ASSUME_NONNULL_END
