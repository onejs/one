#import <UIKit/UIKit.h>
#import <JavaScriptCore/JSObjectRef.h>
#import <IOSurface/IOSurfaceRef.h>
@protocol MTLSharedEvent;
#include "../../native/core/peach_core.h"
#include <unordered_map>
#include <unordered_set>

class SkImage;
struct peach_world;
struct PeachShapeBatch;
struct PeachImageBatch;
template <typename T> class sk_sp;

namespace peach_paint {
struct CssForegroundSource;
}

enum class PeachCssForegroundRequest { Queued, Busy, Unavailable };

// backdrop order answers for one unchanged layer tree; a layer outside every
// backdrop shader's ancestry shares its superlayer's answer
struct PeachBackdropOrder {
  bool ready = false;
  std::unordered_set<const void*> shaderAncestry;
  std::unordered_map<const void*, bool> behind;
};

@interface PeachGPU : NSObject
@property(nonatomic, readonly) BOOL needsFrames;
@property(nonatomic, readonly) BOOL hasPendingDraw;
@property(nonatomic, readonly) BOOL cssForegroundIdle;
// the mounted view of a node, which an effect draws once the mount gives its content one
@property(nonatomic, copy) UIView* (^viewForNode)(peach_node node);
// what an effect's content draws, which changes whenever it does, or -1 while its images decode
@property(nonatomic, copy) double (^contentRevision)(peach_node node);
@property(nonatomic, readonly) BOOL hasBackdropShaders;
+ (void)prewarmLayerCopy;
- (instancetype)initWithCssForegroundReady:(void (^)(void))ready requestFrame:(void (^)(void))requestFrame;
- (void)beginFrame;
- (void)refreshShaderVisibilityInView:(UIView*)ancestor;
- (void)prepareCssForeground;
- (PeachCssForegroundRequest)queueCssForeground:(peach_paint::CssForegroundSource&)source
                                      complete:(void (^)(sk_sp<SkImage>))complete;
- (void)flushCssForeground;
- (UIView*)viewForNode:(peach_node)node;
- (BOOL)holdsNode:(peach_node)node;
- (BOOL)hasShaderForNode:(peach_node)node;
- (BOOL)layerMayAppearBehindBackdrop:(CALayer*)layer order:(PeachBackdropOrder*)order;
- (void)invalidateBackdropShadersIntersectingRect:(CGRect)rect fromLayer:(CALayer*)sourceLayer;
- (BOOL)attach:(peach_core*)core surface:(peach_surface)surface node:(peach_node)node scale:(double)scale;
- (BOOL)shader:(peach_core*)core surface:(peach_surface)surface node:(peach_node)node
         scale:(double)scale source:(NSString*)source backdrop:(BOOL)backdrop live:(BOOL)live
          content:(BOOL)content size:(double)size;
- (void)prewarmShader:(NSString*)source backdrop:(BOOL)backdrop content:(BOOL)content size:(double)size;
- (BOOL)shaderUniforms:(peach_node)node bytes:(const void*)bytes size:(size_t)size target:(const char**)target;
- (BOOL)shaderEffect:(peach_node)node content:(peach_node)content prepare:(BOOL)prepare active:(BOOL)active
         activeValue:(uint64_t)activeValue automatic:(BOOL)automatic;
- (BOOL)shaderBind:(peach_node)node offset:(uint32_t)offset value:(uint64_t)value components:(uint32_t)components;
- (void)shaderAnimation:(peach_node)node active:(BOOL)active;
- (void)skinRipple:(UIView*)root source:(NSString*)source duration:(double)duration;
// copies `target`'s own subtree, never what is behind it, and draws it off main. once started,
// `done` runs on main with the pixels and their window bounds, or a null surface.
- (BOOL)captureLayer:(CALayer*)target
           localRect:(CGRect)localRect
              window:(UIWindow*)window
        maxDimension:(double)maxDimension
                done:(void (^)(IOSurfaceRef surface, id<MTLSharedEvent> event, uint64_t value, CGRect bounds))done;
- (JSObjectRef)gpuAPI:(JSGlobalContextRef)context post:(void (^)(void (^task)(void)))post;
- (JSValueRef)worldRenderer:(JSContextRef)context core:(peach_core*)core node:(peach_node)node
    scale:(double)scale world:(peach_world*)world
    shader:(JSValueRef)shader schema:(JSValueRef)schema resources:(JSValueRef)resources
    exception:(JSValueRef*)exception invoke:(void (^)(JSObjectRef))invoke;
- (BOOL)advanceWorldsAt:(CFTimeInterval)time;
- (void)stopWorlds;
- (JSObjectRef)canvas:(JSGlobalContextRef)context core:(peach_core*)core surface:(peach_surface)surface
                node:(peach_node)node scale:(double)scale post:(void (^)(void (^task)(void)))post
        requestFrame:(void (^)(void))requestFrame;
- (BOOL)drawCssViewport:(peach_core*)core slot:(int)slot inLayer:(CALayer*)parent scale:(CGFloat)scale
                shapes:(PeachShapeBatch*)shapes images:(PeachImageBatch*)images;
- (void)orderCssViewportAbove:(CALayer*)anchor;
- (BOOL)isBatchedCssViewport:(CALayer*)layer;
- (peach_status)draw:(peach_core*)core;
- (peach_status)draw:(peach_core*)core backdropDirtyRect:(CGRect)dirtyRect;
- (void)flushShaderDraws;
- (void)unmountNode:(peach_node)node;
- (void)removeNode:(peach_node)node;
@end
