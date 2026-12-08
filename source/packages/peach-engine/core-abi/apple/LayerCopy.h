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
    const auto value = ++value_;
    const double time = CACurrentMediaTime();
    // flushing core animation can display live UIKit layers as well as the detached copy.
    dispatch_async(dispatch_get_main_queue(), ^{
      @autoreleasepool {
        drawing->draw(copy, size, scale, destination, time, value);
      }
    });
    return value;
  }

  // renders a copy synchronously on the main thread (without waiting on the gpu) and reports the
  // shared event + signaled value for a dawn reader.
  uint64_t drawNow(CALayer* copy, CGSize size, CGFloat scale, id<MTLTexture> destination,
                   id<MTLSharedEvent> __autoreleasing* outEvent = nullptr) {
    ensureDrawing();
    const auto value = ++value_;
    drawing_->draw(copy, size, scale, destination, CACurrentMediaTime(), value);
    if (outEvent) *outEvent = drawing_->event;
    return value;
  }

  // initialize CARenderer and its Metal binary archive off the main thread so the first
  // captureElement or backdrop draw never stalls loading and verifying shader archives.
  static void prewarm() {
    @autoreleasepool {
      id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
      if (!dev) return;
      auto ready = std::make_shared<Drawing>(dev);
      if (!ready->queue || !ready->event) return;
      MTLTextureDescriptor* desc = [MTLTextureDescriptor
          texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                       width:1 height:1 mipmapped:NO];
      desc.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
      id<MTLTexture> tex = [dev newTextureWithDescriptor:desc];
      if (!tex) return;
      CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
      ready->renderer = [CARenderer rendererWithMTLTexture:tex options:@{
          kCARendererMetalCommandQueue: ready->queue, kCARendererColorSpace: (__bridge id)space}];
      CGColorSpaceRelease(space);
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

    void draw(CALayer* copy, CGSize size, CGFloat scale, id<MTLTexture> destination,
              double time, uint64_t value) {
      if (!renderer) {
        CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        renderer = [CARenderer rendererWithMTLTexture:destination options:@{
            kCARendererMetalCommandQueue: queue, kCARendererColorSpace: (__bridge id)space}];
        CGColorSpaceRelease(space);
      }
      if (!frame) {
        frame = [CALayer layer];
        frame.anchorPoint = CGPointZero;
        frame.position = CGPointZero;
        frame.geometryFlipped = YES;
        renderer.layer = frame;
      }
      [CATransaction begin];
      [CATransaction setDisableActions:YES];
      // mirror the flipped render tree so copied contents are upright in the texture.
      frame.bounds = CGRectMake(0, 0, size.width, size.height);
      frame.transform = CATransform3DConcat(CATransform3DMakeScale(scale, -scale, 1),
          CATransform3DMakeTranslation(0, destination.height, 0));
      frame.sublayers = copy ? @[copy] : nil;
      [CATransaction commit];
      [CATransaction flush];
      [renderer setDestination:destination];
      renderer.bounds = CGRectMake(0, 0, destination.width, destination.height);
      [renderer beginFrameAtTime:time timeStamp:nullptr];
      [renderer addUpdateRect:renderer.bounds];
      [renderer render];
      [renderer endFrame];
      [CATransaction begin];
      [CATransaction setDisableActions:YES];
      frame.sublayers = nil;
      [CATransaction commit];
      id<MTLCommandBuffer> signal = [queue commandBuffer];
      [signal encodeSignalEvent:event value:value];
      [signal commit];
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

  void ensureDrawing() {
    if (drawing_) return;
    {
      auto& slot = prewarmedSlot();
      std::lock_guard lock(slot.mu);
      if (slot.drawing && (!device_ || slot.device == device_)) {
        if (!device_) device_ = slot.device;
        drawing_ = std::move(slot.drawing);
        slot.device = nil;
        return;
      }
    }
    drawing_ = std::make_shared<Drawing>(device());
  }

  enum class Kind : char { Object, Pointer, Bool, Int32, UInt32, Int64, UInt64, Float, Double, Point, Size, Rect, Transform3D, Affine, Other };
  struct Property {
    SEL get, set;
    Kind kind;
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
  uint64_t value_ = 0;
  wgpu::Device fenceDevice_;
  wgpu::SharedFence fence_;
  std::unordered_map<void*, Plan> plans_;
  std::unordered_map<void*, CALayer*> copies_;
  std::vector<std::pair<CALayer*, CALayer*>> fixups_;

  template <class T> static T read(id object, SEL get) { return ((T(*)(id, SEL))objc_msgSend)(object, get); }
  template <class T> static void write(id object, SEL set, T value) { ((void (*)(id, SEL, T))objc_msgSend)(object, set, value); }

  static Kind kindOf(const std::string& type) {
    switch (type[0]) {
      case '@': return Kind::Object;
      case '^': return Kind::Pointer;
      case 'B': case 'c': return Kind::Bool;
      case 'i': return Kind::Int32;
      case 'I': return Kind::UInt32;
      case 'q': case 'l': return Kind::Int64;
      case 'Q': case 'L': return Kind::UInt64;
      case 'f': return Kind::Float;
      case 'd': return Kind::Double;
    }
    if (type.rfind("{CGPoint=", 0) == 0) return Kind::Point;
    if (type.rfind("{CGSize=", 0) == 0) return Kind::Size;
    if (type.rfind("{CGRect=", 0) == 0) return Kind::Rect;
    if (type.rfind("{CATransform3D=", 0) == 0) return Kind::Transform3D;
    if (type.rfind("{CGAffineTransform=", 0) == 0) return Kind::Affine;
    return Kind::Other;
  }

  // reads a property into `out`; Other is copied by key-value coding instead.
  static void load(id layer, const Property& property, void* out) {
    switch (property.kind) {
      case Kind::Object: case Kind::Pointer: *(const void**)out = read<const void*>(layer, property.get); break;
      case Kind::Bool: *(signed char*)out = read<signed char>(layer, property.get); break;
      case Kind::Int32: case Kind::UInt32: *(int32_t*)out = read<int32_t>(layer, property.get); break;
      case Kind::Int64: case Kind::UInt64: *(int64_t*)out = read<int64_t>(layer, property.get); break;
      case Kind::Float: *(float*)out = read<float>(layer, property.get); break;
      case Kind::Double: *(double*)out = read<double>(layer, property.get); break;
      case Kind::Point: *(CGPoint*)out = read<CGPoint>(layer, property.get); break;
      case Kind::Size: *(CGSize*)out = read<CGSize>(layer, property.get); break;
      case Kind::Rect: *(CGRect*)out = read<CGRect>(layer, property.get); break;
      case Kind::Transform3D: *(CATransform3D*)out = read<CATransform3D>(layer, property.get); break;
      case Kind::Affine: *(CGAffineTransform*)out = read<CGAffineTransform>(layer, property.get); break;
      case Kind::Other: break;
    }
  }

  static size_t sizeOf(Kind kind) {
    switch (kind) {
      case Kind::Object: case Kind::Pointer: return sizeof(void*);
      case Kind::Bool: return 1;
      case Kind::Int32: case Kind::UInt32: case Kind::Float: return 4;
      case Kind::Int64: case Kind::UInt64: case Kind::Double: return 8;
      case Kind::Point: return sizeof(CGPoint);
      case Kind::Size: return sizeof(CGSize);
      case Kind::Rect: return sizeof(CGRect);
      case Kind::Transform3D: return sizeof(CATransform3D);
      case Kind::Affine: return sizeof(CGAffineTransform);
      case Kind::Other: return 0;
    }
  }

  static void store(id layer, const Property& property, const void* value) {
    switch (property.kind) {
      case Kind::Object: case Kind::Pointer: write(layer, property.set, *(const void* const*)value); break;
      case Kind::Bool: write(layer, property.set, *(const signed char*)value); break;
      case Kind::Int32: case Kind::UInt32: write(layer, property.set, *(const int32_t*)value); break;
      case Kind::Int64: case Kind::UInt64: write(layer, property.set, *(const int64_t*)value); break;
      case Kind::Float: write(layer, property.set, *(const float*)value); break;
      case Kind::Double: write(layer, property.set, *(const double*)value); break;
      case Kind::Point: write(layer, property.set, *(const CGPoint*)value); break;
      case Kind::Size: write(layer, property.set, *(const CGSize*)value); break;
      case Kind::Rect: write(layer, property.set, *(const CGRect*)value); break;
      case Kind::Transform3D: write(layer, property.set, *(const CATransform3D*)value); break;
      case Kind::Affine: write(layer, property.set, *(const CGAffineTransform*)value); break;
      case Kind::Other: break;
    }
  }

  // every writable property core animation declares for the layer's nearest core animation
  // class (uikit, avfoundation and mapkit subclasses copy as that class), with its default.
  const Plan& plan(Class type) {
    auto found = plans_.find((__bridge void*)type);
    if (found != plans_.end()) return found->second;
    static NSBundle* core = [NSBundle bundleForClass:CALayer.class];
    Class base = type;
    while ([NSBundle bundleForClass:base] != core) base = class_getSuperclass(base);
    auto known = plans_.find((__bridge void*)base);
    if (known != plans_.end()) return plans_.emplace((__bridge void*)type, known->second).first->second;
    static NSSet* skipped = [NSSet setWithArray:@[@"sublayers", @"superlayer", @"mask", @"delegate",
      @"unsafeUnretainedDelegate", @"layoutManager", @"frame", @"constraints", @"actions", @"style",
      @"states", @"stateTransitions", @"sourceLayer", @"hash", @"superclass",
      @"description", @"debugDescription"]];
    Plan result{base, {}};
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
        Property property{sel_registerName(getter.c_str()), sel_registerName(setter.c_str()), kindOf(type), key, nil, {}};
        if (![defaults respondsToSelector:property.get] || ![defaults respondsToSelector:property.set]) continue;
        if (property.kind == Kind::Other) property.fallbackObject = [defaults valueForKey:property.key];
        else load(defaults, property, property.fallback);
        result.properties.push_back(property);
      }
      free(list);
    }
    plans_.emplace((__bridge void*)base, result);
    return plans_.emplace((__bridge void*)type, std::move(result)).first->second;
  }

  CALayer* copyLayer(CALayer* source) {
    const Plan& layout = plan(object_getClass(source));
    CALayer* copy = [layout.base layer];
    alignas(16) unsigned char value[sizeof(CATransform3D)];
    for (const Property& property : layout.properties) {
      if (property.kind == Kind::Other) {
        id current = [source valueForKey:property.key];
        if (current != property.fallbackObject && ![current isEqual:property.fallbackObject]) {
          [copy setValue:current forKey:property.key];
        }
        continue;
      }
      load(source, property, value);
      if (std::memcmp(value, property.fallback, sizeOf(property.kind))) store(copy, property, value);
    }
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
