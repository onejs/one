#pragma once

#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>
#import <objc/message.h>
#import <objc/runtime.h>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <webgpu/webgpu_cpp.h>

namespace peach::apple {

// renders the layers behind a shader with core animation's own gpu renderer. it draws a
// detached copy: a CARenderer given a live layer takes it off screen for good, and handing it
// back corrupts uikit's layer tree. the copy shares contents (images, iosurfaces, backing
// stores) by reference and re-adds animations, so glass, blur and running motion draw exactly
// as on screen without a cpu raster.
class LayerCopy {
 public:
  // a detached copy of what `root` draws inside `rect` (in root's coordinates), without the
  // layers in `excluded`, placed so the rect's origin sits at (0, 0). `revealed` is copied as
  // visible while the app hides it, as an effect does with the content it draws.
  CALayer* copy(CALayer* root, CGRect rect, const std::unordered_set<void*>& excluded,
               CALayer* revealed = nil, const std::unordered_set<void*>& omitFills = {}) {
    fixups_.clear();
    copies_.clear();
    revealed_ = revealed;
    CALayer* copy = copyTree(root, rect, excluded);
    for (auto& [source, layer] : fixups_) linkSources(source, layer);
    for (void* source : omitFills) {
      const auto found = copies_.find(source);
      if (found == copies_.end()) continue;
      found->second.backgroundColor = nil;
      found->second.contents = nil;
    }
    fixups_.clear();
    copies_.clear();
    revealed_ = nil;
    if (!copy) return nil;
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    copy.anchorPoint = CGPointZero;
    copy.position = CGPointMake(root.bounds.origin.x - rect.origin.x, root.bounds.origin.y - rect.origin.y);
    copy.transform = CATransform3DIdentity;
    [CATransaction commit];
    return copy;
  }

  // renders a copy over `size` points into `destination`, upright. the texture is ready once
  // the shared event reaches the returned value.
  uint64_t draw(CALayer* copy, CGSize size, CGFloat scale, id<MTLTexture> destination) {
    ensureDrawing();
    const auto drawing = drawing_;
    const auto value = ++drawing->value;
    const double time = CACurrentMediaTime();
    // flushing core animation can display live UIKit layers as well as the detached copy.
    dispatch_async(dispatch_get_main_queue(), ^{
      @autoreleasepool {
        drawing->draw(copy, size, scale, destination, time, value);
      }
    });
    return value;
  }

  // renders a copy over `size` points into a new `width` x `height` IOSurface, upright. only the
  // commit of the copy into an idle renderer runs here on main; the surface allocation and core
  // animation's render run on a serial queue, as AVFoundation renders its layer trees. `done`
  // runs on main with the surface (null when it could not be made); a dawn reader waits for the
  // shared event to reach the value.
  void drawToSurface(CALayer* copy, CGSize size, CGFloat scale, uint32_t width, uint32_t height,
                     void (^done)(IOSurfaceRef surface, id<MTLSharedEvent> event, uint64_t value)) {
    std::shared_ptr<Drawing> drawing;
    if (!idle_->empty()) {
      drawing = std::move(idle_->back());
      idle_->pop_back();
    } else {
      drawing = takePrewarmed() ?: std::make_shared<Drawing>(device());
    }
    // the renderer and its frame layer must exist before the copy commits, so no worker commit
    // ever carries layers this thread created.
    if (!drawing->renderer) {
      MTLTextureDescriptor* placeholder = [MTLTextureDescriptor
          texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:1 height:1 mipmapped:NO];
      placeholder.usage = MTLTextureUsageRenderTarget;
      drawing->makeRenderer([device_ newTextureWithDescriptor:placeholder]);
    }
    drawing->attach(copy, size, scale, height);
    [CATransaction flush];
    const auto value = ++drawing->value;
    const double time = CACurrentMediaTime();
    id<MTLDevice> device = device_;
    const auto idle = idle_;
    dispatch_async(renderQueue(), ^{
      @autoreleasepool {
        IOSurfaceRef surface = IOSurfaceCreate((__bridge CFDictionaryRef)@{
          (__bridge NSString*)kIOSurfaceWidth: @(width),
          (__bridge NSString*)kIOSurfaceHeight: @(height),
          (__bridge NSString*)kIOSurfaceBytesPerElement: @4,
          (__bridge NSString*)kIOSurfacePixelFormat: @(static_cast<uint32_t>('BGRA')),
        });
        MTLTextureDescriptor* desc = [MTLTextureDescriptor
            texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:width height:height mipmapped:NO];
        desc.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        id<MTLTexture> destination = surface ? [device newTextureWithDescriptor:desc iosurface:surface plane:0] : nil;
        if (destination) drawing->render(destination, time, value);
        dispatch_async(dispatch_get_main_queue(), ^{
          drawing->detach();
          idle->push_back(drawing);
          done(destination ? surface : nullptr, drawing->event, value);
          if (surface) CFRelease(surface);
        });
      }
    });
  }

  // warm the snapshot renderer and every core animation layer class's copy plan after launch on
  // a utility queue.
  static void prewarm() {
    @autoreleasepool {
      unsigned count = 0;
      const char** names = objc_copyClassNamesForImage(class_getImageName(CALayer.class), &count);
      [CATransaction begin];
      for (unsigned i = 0; i < count; ++i)
        if (Class type = objc_getClass(names[i]); [type isSubclassOfClass:CALayer.class]) plan(type);
      [CATransaction commit];
      free(names);
      id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
      if (!dev) return;
      auto ready = std::make_shared<Drawing>(dev);
      if (!ready->queue || !ready->event) return;
      MTLTextureDescriptor* desc = [MTLTextureDescriptor
          texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                       width:8 height:8 mipmapped:NO];
      desc.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
      id<MTLTexture> tex = [dev newTextureWithDescriptor:desc];
      if (!tex) return;
      // creating a renderer loads the archive, but Metal compiles the pipeline on first draw.
      [CATransaction begin];
      CALayer* tile = [CALayer layer];
      tile.frame = CGRectMake(0, 0, tex.width, tex.height);
      tile.cornerRadius = 2;
      tile.backgroundColor = CGColorGetConstantColor(kCGColorWhite);
      [CATransaction commit];
      ready->draw(tile, tile.bounds.size, 1, tex, CACurrentMediaTime(), 0);
      if (!ready->renderer) return;
      auto& slot = prewarmedSlot();
      std::lock_guard lock(slot.mu);
      if (!slot.drawing) {
        slot.device = dev;
        slot.drawing = std::move(ready);
      }
    }
  }

  wgpu::SharedFence fence(const wgpu::Device& device) {
    if (fenceDevice_.Get() != device.Get()) {
      wgpu::SharedFenceMTLSharedEventDescriptor shared;
      shared.sharedEvent = (__bridge void*)drawing_->event;
      wgpu::SharedFenceDescriptor descriptor;
      descriptor.nextInChain = &shared;
      fence_ = device.ImportSharedFence(&descriptor);
      fenceDevice_ = device;
    }
    return fence_;
  }

  id<MTLDevice> device() {
    if (!device_) device_ = MTLCreateSystemDefaultDevice();
    return device_;
  }

 private:
  struct Drawing {
    explicit Drawing(id<MTLDevice> device)
        : queue([device newCommandQueue]), event([device newSharedEvent]) {}

    id<MTLCommandQueue> queue;
    id<MTLSharedEvent> event;
    CARenderer* renderer = nil;
    CALayer* frame = nil;
    uint64_t value = 0;

    void makeRenderer(id<MTLTexture> texture) {
      CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
      renderer = [CARenderer rendererWithMTLTexture:texture options:@{
          kCARendererMetalCommandQueue: queue, kCARendererColorSpace: (__bridge id)space}];
      CGColorSpaceRelease(space);
      [CATransaction begin];
      [CATransaction setDisableActions:YES];
      frame = [CALayer layer];
      frame.anchorPoint = CGPointZero;
      frame.position = CGPointZero;
      frame.geometryFlipped = YES;
      renderer.layer = frame;
      [CATransaction commit];
    }

    void attach(CALayer* copy, CGSize size, CGFloat scale, uint32_t height) {
      [CATransaction begin];
      [CATransaction setDisableActions:YES];
      // mirror the flipped render tree so copied contents are upright in the texture.
      frame.bounds = CGRectMake(0, 0, size.width, size.height);
      frame.transform = CATransform3DConcat(CATransform3DMakeScale(scale, -scale, 1),
          CATransform3DMakeTranslation(0, height, 0));
      frame.sublayers = copy ? @[copy] : nil;
      [CATransaction commit];
    }

    // draws what the renderer's context last committed; value zero is the private warm-up.
    void render(id<MTLTexture> destination, double time, uint64_t signal) {
      [renderer setDestination:destination];
      renderer.bounds = CGRectMake(0, 0, destination.width, destination.height);
      [renderer beginFrameAtTime:time timeStamp:nullptr];
      [renderer addUpdateRect:renderer.bounds];
      [renderer render];
      [renderer endFrame];
      if (!signal) return;
      id<MTLCommandBuffer> buffer = [queue commandBuffer];
      [buffer encodeSignalEvent:event value:signal];
      [buffer commit];
    }

    void detach() {
      [CATransaction begin];
      [CATransaction setDisableActions:YES];
      frame.sublayers = nil;
      [CATransaction commit];
    }

    void draw(CALayer* copy, CGSize size, CGFloat scale, id<MTLTexture> destination,
              double time, uint64_t signal) {
      if (!renderer) makeRenderer(destination);
      attach(copy, size, scale, uint32_t(destination.height));
      // the private warm-up transaction must never flush pending UIKit work on its worker.
      if (signal) [CATransaction flush];
      render(destination, time, signal);
      detach();
    }
  };

  struct Prewarmed {
    std::mutex mu;
    id<MTLDevice> device = nil;
    std::shared_ptr<Drawing> drawing;
  };

  static Prewarmed& prewarmedSlot() {
    static Prewarmed* slot = new Prewarmed();
    return *slot;
  }

  std::shared_ptr<Drawing> takePrewarmed() {
    auto& slot = prewarmedSlot();
    std::lock_guard lock(slot.mu);
    if (!slot.drawing || (device_ && slot.device != device_)) return nullptr;
    if (!device_) device_ = slot.device;
    slot.device = nil;
    return std::move(slot.drawing);
  }

  void ensureDrawing() {
    if (!drawing_) drawing_ = takePrewarmed() ?: std::make_shared<Drawing>(device());
  }

  static dispatch_queue_t renderQueue() {
    static dispatch_queue_t queue = dispatch_queue_create("dev.peach.layer-copy",
        dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INITIATED, 0));
    return queue;
  }

  struct Property {
    SEL get, set;
    void (*copy)(CALayer*, CALayer*, const Property&);
    NSString* key;
    id fallbackObject;
    alignas(16) unsigned char fallback[sizeof(CATransform3D)];
  };
  struct Plan {
    Class base;
    std::vector<Property> properties;
  };

  id<MTLDevice> device_;
  std::shared_ptr<Drawing> drawing_;
  CALayer* revealed_;
  // renderers for drawToSurface between draws, touched only on main
  std::shared_ptr<std::vector<std::shared_ptr<Drawing>>> idle_ =
      std::make_shared<std::vector<std::shared_ptr<Drawing>>>();
  wgpu::Device fenceDevice_;
  wgpu::SharedFence fence_;
  std::unordered_map<void*, CALayer*> copies_;
  std::vector<std::pair<CALayer*, CALayer*>> fixups_;

  template <class T> static T read(id object, SEL get) { return ((T(*)(id, SEL))objc_msgSend)(object, get); }
  template <class T> static void write(id object, SEL set, T value) { ((void (*)(id, SEL, T))objc_msgSend)(object, set, value); }

  // specialize the getter, default comparison and setter together when building the plan.
  template <class T> static void bind(Property& property, CALayer* defaults) {
    static_assert(sizeof(T) <= sizeof(property.fallback));
    const T fallback = read<T>(defaults, property.get);
    std::memcpy(property.fallback, &fallback, sizeof(T));
    property.copy = [](__unsafe_unretained CALayer* source, __unsafe_unretained CALayer* copy, const Property& p) {
      const T value = read<T>(source, p.get);
      if (std::memcmp(&value, p.fallback, sizeof(T))) write(copy, p.set, value);
    };
  }

  static void bindProperty(Property& property, CALayer* defaults, const std::string& type) {
    switch (type[0]) {
      case '@': case '^': return bind<const void*>(property, defaults);
      case 'B': case 'c': return bind<signed char>(property, defaults);
      case 'i': case 'I': return bind<int32_t>(property, defaults);
      case 'q': case 'l': case 'Q': case 'L': return bind<int64_t>(property, defaults);
      case 'f': return bind<float>(property, defaults);
      case 'd': return bind<double>(property, defaults);
    }
    if (type.rfind("{CGPoint=", 0) == 0) return bind<CGPoint>(property, defaults);
    if (type.rfind("{CGSize=", 0) == 0) return bind<CGSize>(property, defaults);
    if (type.rfind("{CGRect=", 0) == 0) return bind<CGRect>(property, defaults);
    if (type.rfind("{CATransform3D=", 0) == 0) return bind<CATransform3D>(property, defaults);
    if (type.rfind("{CGAffineTransform=", 0) == 0) return bind<CGAffineTransform>(property, defaults);
    property.fallbackObject = [defaults valueForKey:property.key];
    property.copy = [](__unsafe_unretained CALayer* source, __unsafe_unretained CALayer* copy, const Property& p) {
      id current = [source valueForKey:p.key];
      if (current != p.fallbackObject && ![current isEqual:p.fallbackObject])
        [copy setValue:current forKey:p.key];
    };
  }

  // every writable property core animation declares for the layer's nearest core animation
  // class (uikit, avfoundation and mapkit subclasses copy as that class), with its default.
  static std::shared_ptr<const Plan> plan(Class type) {
    static std::mutex mu;
    static auto* plans = new std::unordered_map<void*, std::shared_ptr<const Plan>>();
    std::lock_guard lock(mu);
    if (const auto found = plans->find((__bridge void*)type); found != plans->end()) return found->second;
    static const char* core = class_getImageName(CALayer.class);
    Class base = type;
    for (const char* image; (image = class_getImageName(base)) == nullptr || std::strcmp(image, core);)
      base = class_getSuperclass(base);
    auto shared = (*plans)[(__bridge void*)base];
    if (!shared) shared = (*plans)[(__bridge void*)base] = buildPlan(base);
    return (*plans)[(__bridge void*)type] = shared;
  }

  static std::shared_ptr<const Plan> buildPlan(Class base) {
    static NSSet* skipped = [NSSet setWithArray:@[@"sublayers", @"superlayer", @"mask", @"delegate",
      @"unsafeUnretainedDelegate", @"layoutManager", @"frame", @"constraints", @"actions", @"style",
      @"states", @"stateTransitions", @"sourceLayer", @"hash", @"superclass",
      @"description", @"debugDescription"]];
    auto result = std::make_shared<Plan>();
    result->base = base;
    CALayer* defaults = [base layer];
    NSMutableSet* seen = [NSMutableSet set];
    for (Class level = base; level && level != NSObject.class; level = class_getSuperclass(level)) {
      unsigned count = 0;
      objc_property_t* list = class_copyPropertyList(level, &count);
      for (unsigned i = 0; i < count; ++i) {
        NSString* key = @(property_getName(list[i]));
        if ([skipped containsObject:key] || [seen containsObject:key]) continue;
        [seen addObject:key];
        std::string type, getter, setter;
        bool readonly = false, managedObject = false;
        for (NSString* part in [@(property_getAttributes(list[i])) componentsSeparatedByString:@","]) {
          if (!part.length) continue;
          const unichar tag = [part characterAtIndex:0];
          NSString* rest = [part substringFromIndex:1];
          if (tag == 'T') type = rest.UTF8String;
          else if (tag == 'R') readonly = true;
          else if (tag == 'C' || tag == '&' || tag == 'W') managedObject = true;
          else if (tag == 'G') getter = rest.UTF8String;
          else if (tag == 'S') setter = rest.UTF8String;
        }
        // assign/unsafe_unretained object pointers dangle once the source view tears down.
        if (readonly || type.empty() || (type[0] == '@' && !managedObject)) continue;
        if (getter.empty()) getter = key.UTF8String;
        if (setter.empty())
          setter = std::string("set") + char(toupper(key.UTF8String[0])) + (key.UTF8String + 1) + ":";
        Property property{sel_registerName(getter.c_str()), sel_registerName(setter.c_str()), nullptr, key, nil, {}};
        if (![defaults respondsToSelector:property.get] || ![defaults respondsToSelector:property.set]) continue;
        bindProperty(property, defaults, type);
        result->properties.push_back(property);
      }
      free(list);
    }
    return result;
  }

  CALayer* copyLayer(CALayer* source) {
    const auto layout = plan(object_getClass(source));
    CALayer* copy = [layout->base layer];
    for (const Property& property : layout->properties) property.copy(source, copy, property);
    // uikit backing stores sit the other way up from CGImage and IOSurface contents.
    if (id contents = source.contents; contents && !source.sublayers.count) {
      const CFTypeID type = CFGetTypeID((__bridge CFTypeRef)contents);
      if (type != CGImageGetTypeID() && type != IOSurfaceGetTypeID()) copy.geometryFlipped = !source.geometryFlipped;
    }
    copies_[(__bridge void*)source] = copy;
    static SEL sourceLayer = NSSelectorFromString(@"sourceLayer");
    if (source.animationKeys.count || [copy respondsToSelector:sourceLayer]) fixups_.emplace_back(source, copy);
    if (source.mask) copy.mask = copyTree(source.mask, source.mask.bounds, {});
    return copy;
  }

  // copies what can draw inside `area`, as the cpu capture culled it before.
  CALayer* copyTree(CALayer* layer, CGRect area, const std::unordered_set<void*>& excluded,
                    bool* outReadsBehind = nullptr) {
    const bool revealed = layer == revealed_;
    if (((layer.hidden || layer.opacity <= 0.001f) && !revealed) || excluded.contains((__bridge void*)layer) ||
        [layer isKindOfClass:CAMetalLayer.class]) return nil;
    if (!std::isfinite(area.origin.x) || !std::isfinite(area.origin.y) || !std::isfinite(area.size.width) ||
        !std::isfinite(area.size.height)) area = CGRectInfinite;
    if (layer.masksToBounds) {
      area = CGRectIntersection(area, layer.bounds);
      if (CGRectIsNull(area)) return nil;
    }
    const bool hasFilters = layer.filters.count > 0;
    const bool hasBackdropFilter = layer.backgroundFilters.count > 0;
    CGRect reach = layer.bounds;
    if (layer.shadowOpacity > 0) {
      const CGRect shadow = CGRectOffset(CGRectInset(reach, -layer.shadowRadius * 3, -layer.shadowRadius * 3),
          layer.shadowOffset.width, layer.shadowOffset.height);
      reach = CGRectUnion(reach, shadow);
    }
    if ([layer isKindOfClass:CAShapeLayer.class]) {
      CAShapeLayer* shape = (id)layer;
      if (shape.path) {
        const CGFloat inset = -shape.lineWidth * shape.miterLimit;
        reach = CGRectUnion(reach, CGRectInset(CGPathGetBoundingBox(shape.path), inset, inset));
      }
    }
    const bool own = hasFilters || CGRectIntersectsRect(reach, area);
    if (own && layer.needsDisplay) [layer displayIfNeeded];
    NSArray<CALayer*>* rawSublayers = layer.sublayers;
    NSMutableArray<CALayer*>* children = nil;
    bool subtreeReadsBehind = hasBackdropFilter;
    if (rawSublayers.count) {
      NSArray<CALayer*>* sublayers = [rawSublayers copy];
      const NSUInteger count = sublayers.count;
      bool uniformZ = !hasFilters && !CGRectIsInfinite(area);
      if (uniformZ && count > 1) {
        const CGFloat z0 = sublayers[0].zPosition;
        for (NSUInteger i = 1; i < count; ++i) {
          if (sublayers[i].zPosition != z0) {
            uniformZ = false;
            break;
          }
        }
      }
      if (uniformZ) {
        // walk front-to-back so an opaque full-area child skips occluded siblings behind it.
        for (NSInteger i = NSInteger(count) - 1; i >= 0; --i) {
          CALayer* child = sublayers[NSUInteger(i)];
          const CGRect childArea = [layer convertRect:area toLayer:child];
          const size_t fixupsBefore = fixups_.size();
          bool childReadsBehind = false;
          CALayer* copy = copyTree(child, childArea, excluded, &childReadsBehind);
          if (!copy) continue;
          if (!children) children = [NSMutableArray array];
          [children addObject:copy];
          subtreeReadsBehind = subtreeReadsBehind || childReadsBehind;
          if (!childReadsBehind && fixups_.size() == fixupsBefore && !child.filters.count &&
              !child.backgroundFilters.count && !child.mask && child.opacity >= 0.999f &&
              child.cornerRadius <= 0.001f && CATransform3DIsIdentity(child.transform) &&
              child.backgroundColor && CGColorGetAlpha(child.backgroundColor) >= 0.999 &&
              CGRectContainsRect(child.bounds, childArea)) {
            break;
          }
        }
        if (children.count > 1) {
          for (NSUInteger lo = 0, hi = children.count - 1; lo < hi; ++lo, --hi) {
            [children exchangeObjectAtIndex:lo withObjectAtIndex:hi];
          }
        }
      } else {
        for (CALayer* child in sublayers) {
          bool childReadsBehind = false;
          CALayer* copy = copyTree(child, hasFilters ? CGRectInfinite : [layer convertRect:area toLayer:child],
              excluded, &childReadsBehind);
          if (!copy) continue;
          if (!children) children = [NSMutableArray array];
          [children addObject:copy];
          subtreeReadsBehind = subtreeReadsBehind || childReadsBehind;
        }
      }
    }
    if (!own && !children) return nil;
    const size_t fixupsBefore = fixups_.size();
    CALayer* copy = copyLayer(layer);
    if (revealed) copy.hidden = NO;
    copy.sublayers = children;
    if (outReadsBehind) *outReadsBehind = subtreeReadsBehind || fixups_.size() != fixupsBefore;
    return copy;
  }

  // portals and glass's match animations name another layer; point them at its copy.
  void linkSources(CALayer* source, CALayer* copy) {
    static SEL sourceLayer = NSSelectorFromString(@"sourceLayer");
    auto copied = [&](CALayer* from) -> CALayer* {
      auto found = copies_.find((__bridge void*)from);
      return found == copies_.end() ? nil : found->second;
    };
    if ([copy respondsToSelector:sourceLayer])
      if (CALayer* from = [source valueForKey:@"sourceLayer"]) [copy setValue:copied(from) forKey:@"sourceLayer"];
    for (NSString* key in source.animationKeys) {
      CAAnimation* animation = [source animationForKey:key];
      if ([animation respondsToSelector:sourceLayer]) {
        animation = [animation copy];
        if (CALayer* from = [animation valueForKey:@"sourceLayer"]) [animation setValue:copied(from) forKey:@"sourceLayer"];
      }
      [copy addAnimation:animation forKey:key];
    }
  }
};

}  // namespace peach::apple
