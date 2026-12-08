#import <UIKit/UIKit.h>

@interface OneNativeEdgeFadeView : UIView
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
                 colorRight:(uint32_t)colorRight;
- (void)attachToView:(UIView *)view;
- (void)syncLayerScales;
- (void)restoreMask;
- (void)updateLayout;
- (void)reset;
@end
