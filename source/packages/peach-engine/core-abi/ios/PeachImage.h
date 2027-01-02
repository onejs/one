#import <UIKit/UIKit.h>
#include "../peach_core_image.h"
#include "../../native/core/containers/container_record.h"

// a bar item's image: an asset by name, or a remote image at its scale that
// calls loaded once decoded
UIImage* PeachBarItemImage(NSString* asset, NSString* url, CGFloat scale, NSString* renderingMode,
                           id waiter, void (^loaded)(UIImage*));
// a record's bar image: a symbol renders as its mode names (monochrome or
// template, original); an image or asset loads through PeachBarItemImage
UIImage* PeachRecordBarImage(const peach_container::BarImage& image, id waiter, void (^loaded)(UIImage*));
UIImage* PeachCachedSystemSymbol(NSString* name);
void PeachGetImageSize(NSString* uri, NSDictionary<NSString*, NSString*>* headers, void (^done)(CGSize));
void PeachTrimDecodedImageCache();
// blob urls name bytes held by the javascript runtime, which reads them. main thread only
void PeachSetImageBlobReader(void (^reader)(NSString* url, void (^done)(NSData*)));
void PeachImageNoteScrollActivity();
bool PeachImageIsScrolling();

// images on a device: ImageIO reads each resource's size off main for the
// core, then decodes it at the pixel size its view draws, into CALayer
// contents. bytes are fetched once per url and decodes are cached by url and
// pixel size, coalesced, and dropped when no view waits for them.
@interface PeachImage : NSObject
@property(nonatomic) peach_core* core;
@property(nonatomic, copy) void (^onDecoded)(peach_node node, NSString* url, CGSize pixels);
- (instancetype)initWithScale:(CGFloat)scale;
// the core's load_resource service, which reports through user = this object
- (void)fillServices:(peach_host_services*)services;
- (void)flushLocalLoads;
- (BOOL)inLaunchImageWindow;
- (void)prewarmNode:(peach_node)node pixelSize:(CGSize)pixelSize;
- (void)show:(CALayer*)host node:(peach_node)node;
- (void)showPaintImage:(CALayer*)layer resource:(peach_resource)resource luminance:(BOOL)luminance
                  crop:(CGRect)crop;
- (CGImageRef)cssAtlasImage:(peach_node)node;
- (BOOL)prepareCssPaintImage:(peach_node)node;
- (BOOL)preparePaintRasterImages:(int)slot background:(BOOL)background;
- (void)prefetch:(NSArray<NSString*>*)urls width:(double)width height:(double)height;
- (void)forget:(peach_node)node;
// whether an image drawn inside `layer` is still decoding
- (BOOL)decodingUnder:(CALayer*)layer;
// cancels loads and stops reporting to the core before it is destroyed
- (void)close;
@end
