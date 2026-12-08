#import <Foundation/Foundation.h>
#import <CoreGraphics/CoreGraphics.h>
#import <AppKit/AppKit.h>

@interface PeachMacDecodedImage : NSObject
@property(nonatomic, readonly) NSImage* image;
@property(nonatomic, readonly) CGSize pixelSize;
@end

@interface PeachMacImageStore : NSObject
+ (instancetype)shared;
- (void)fetch:(NSString*)address headers:(NSDictionary<NSString*, NSString*>*)headers done:(void (^)(NSData*, NSError*))done;
- (void)fetchAndDecode:(NSString*)address headers:(NSDictionary<NSString*, NSString*>*)headers
             maxPixels:(double)maxPixels done:(void (^)(NSData*, PeachMacDecodedImage*, NSError*))done;
- (void)decodeData:(NSData*)data address:(NSString*)address done:(void (^)(PeachMacDecodedImage*))done;
- (void)sizeForAddress:(NSString*)address headers:(NSDictionary<NSString*, NSString*>*)headers
                  done:(void (^)(CGSize, NSError*))done;
- (void)prefetch:(NSString*)address maxPixels:(double)maxPixels done:(void (^)(BOOL))done;
- (BOOL)holds:(NSString*)address;
+ (CGSize)size:(NSData*)data;
@end

NSColor* PeachMacColor(id value);
@interface PeachMacSymbol : NSObject
@property(nonatomic, readonly) NSString* cssTintColor;
@property(nonatomic, readonly) CGSize fittingSize;
- (void)configure:(NSDictionary*)props;
- (void)setResolvedTintColor:(NSColor*)color;
- (void)renderIntoLayer:(CALayer*)layer bounds:(CGRect)bounds scale:(CGFloat)scale appearance:(NSAppearance*)appearance;
@end
