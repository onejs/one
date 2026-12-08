#if ONE_GROUP_MEDIA
#import "PeachCamera.h"
#include "One-Swift.h"
#include "../apple/LayerFrame.h"
#include "../../native/core/containers/media_record.h"
#include "../peach_core_value.h"
#include "../native/PeachFrames.h"
#import <CoreImage/CoreImage.h>
#include <atomic>
#include <charconv>
#include <cmath>

@implementation PeachLayerFrameSource
- (PeachLayerFrame)frame {
  std::lock_guard lock(mutex);
  return latest;
}

- (void)listen:(id)listener wake:(void (^)(void))wake {
  if (wake) {
    if (!listeners) listeners = NSMapTable.weakToStrongObjectsMapTable;
    [listeners setObject:[wake copy] forKey:listener];
  } else {
    [listeners removeObjectForKey:listener];
  }
  std::lock_guard lock(mutex);
  watched = listeners.count > 0;
  if (!watched) latest.reset();
}

- (void)publish:(CVPixelBufferRef)buffer {
  {
    std::lock_guard lock(mutex);
    if (!watched) return;
    latest = buffer ? PeachLayerFrame(CVPixelBufferRetain(buffer), CVPixelBufferRelease) : nullptr;
    if (wakePending) return;
    wakePending = true;
  }
  __weak PeachLayerFrameSource* weakSelf = self;
  dispatch_async(dispatch_get_main_queue(), ^{
    PeachLayerFrameSource* source = weakSelf;
    if (!source) return;
    {
      std::lock_guard lock(source->mutex);
      source->wakePending = false;
    }
    for (void (^wake)(void) in source->listeners.objectEnumerator) wake();
  });
}
@end

// scales each frame its channel's worker waits for to RGBA on the GPU, off the camera's queue
@interface PeachCameraFrames : NSObject
@property(nonatomic) uint32_t channel;
- (void)offer:(CVPixelBufferRef)frame timestamp:(double)timestampUs;
@end

@implementation PeachCameraFrames {
  std::atomic<uint32_t> _channel;
  dispatch_queue_t _queue;
}

+ (CIContext*)context {
  static CIContext* context = [CIContext contextWithOptions:@{kCIContextCacheIntermediates: @NO}];
  return context;
}

- (instancetype)init {
  if ((self = [super init]))
    _queue = dispatch_queue_create("dev.one.camera.processor", DISPATCH_QUEUE_SERIAL);
  return self;
}

- (uint32_t)channel { return _channel.load(); }

- (void)setChannel:(uint32_t)channel {
  const uint32_t previous = _channel.exchange(channel);
  if (previous && previous != channel) peach::frames::close(previous);
}

- (void)offer:(CVPixelBufferRef)frame timestamp:(double)timestampUs {
  const uint32_t channel = _channel.load();
  if (!channel) return;
  const size_t sourceWidth = CVPixelBufferGetWidth(frame), sourceHeight = CVPixelBufferGetHeight(frame);
  uint32_t width = 0, height = 0;
  uint8_t* bytes = peach::frames::begin(channel, uint32_t(sourceWidth), uint32_t(sourceHeight), &width, &height);
  if (!bytes) return;
  CVPixelBufferRetain(frame);
  dispatch_async(_queue, ^{
    // core image's origin is the bottom left and the bitmap's first row is the frame's top
    const double sx = double(width) / sourceWidth, sy = double(height) / sourceHeight;
    CIImage* image = [[CIImage imageWithCVPixelBuffer:frame]
      imageByApplyingTransform:CGAffineTransformMake(sx, 0, 0, -sy, 0, height)];
    static CGColorSpaceRef sRGB = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    [PeachCameraFrames.context render:image toBitmap:bytes rowBytes:width * 4
      bounds:CGRectMake(0, 0, width, height) format:kCIFormatRGBA8 colorSpace:sRGB];
    CVPixelBufferRelease(frame);
    peach::frames::commit(channel, timestampUs);
  });
}

- (void)dealloc { self.channel = 0; }
@end

@implementation PeachCamera {
  OneNativeCameraView* _view;
  PeachCameraFrames* _frames;
  PeachContainerEmit _emit;
  peach_value _zoomValue;
  NSString* _flash;
  BOOL _torch;
}

- (instancetype)init {
  if ((self = [super init])) {
    _view = [OneNativeCameraView new];
    _view.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    PeachLayerFrameSource* frames = [PeachLayerFrameSource new];
    peach::apple::setLayerFrameSource(_view.layer, frames);
    // a processor worker starts once its camera is ready, so its frames hook is in place by then
    peach::frames::install();
    PeachCameraFrames* processorFrames = _frames = [PeachCameraFrames new];
    _view.onFrame = ^(CVPixelBufferRef frame, double timestampUs) {
      [frames publish:frame];
      if (frame) [processorFrames offer:frame timestamp:timestampUs];
    };
    __weak PeachCamera* weakSelf = self;
    _view.onStateChange = ^(NSString* state) {
      [weakSelf emit:@"onNativeCameraState" payload:@{@"state": state}];
    };
    _view.onCodeScanned = ^(NSString* type, NSString* data, CGRect bounds) {
      [weakSelf emit:@"onNativeCameraCode" payload:@{@"type": type, @"data": data,
        @"bounds": @{@"x": @(bounds.origin.x), @"y": @(bounds.origin.y),
          @"width": @(bounds.size.width), @"height": @(bounds.size.height)}}];
    };
    _view.onPicture = ^(NSInteger requestId, NSString* uri, NSInteger width, NSInteger height, NSString* base64, NSString* error) {
      [weakSelf emit:@"onNativeCameraPicture" payload:@{@"requestId": @(requestId), @"uri": uri,
        @"width": @(width), @"height": @(height), @"base64": base64, @"error": error}];
    };
    _view.onRecording = ^(NSInteger requestId, NSString* uri, double duration, NSInteger width, NSInteger height, NSString* error) {
      [weakSelf emit:@"onNativeCameraRecording" payload:@{@"requestId": @(requestId), @"uri": uri,
        @"duration": @(duration), @"width": @(width), @"height": @(height), @"error": error}];
    };
  }
  return self;
}

- (void)emit:(NSString*)event payload:(NSDictionary*)payload { if (_emit) _emit(event, payload); }

- (void)configureRecord:(NSData*)record emit:(PeachContainerEmit)emit {
  auto spec = peach_container::readCamera({static_cast<const uint8_t*>(record.bytes), record.length});
  if (!spec) [NSException raise:NSInvalidArgumentException format:@"invalid camera record"];
  const BOOL first = !_emit;
  _emit = emit;
  NSMutableArray<NSString*>* codeTypes = [NSMutableArray arrayWithCapacity:spec->codeTypes.size()];
  for (const auto& type : spec->codeTypes) [codeTypes addObject:PeachRecordString(type)];
  [_view configure:spec->active.value_or(false) facing:PeachRecordString(spec->facing) ?: @""
         codeTypes:codeTypes fps:spec->fps hdr:spec->hdr
     stabilization:PeachRecordString(spec->stabilization) ?: @""];
  _zoomValue = 0;
  if (const auto& value = spec->zoomValue) {
    const auto end = value->data() + value->size();
    if (std::from_chars(value->data(), end, _zoomValue).ptr != end) _zoomValue = 0;
  }
  _flash = PeachRecordString(spec->flash) ?: @"";
  _torch = spec->enableTorch;
  _frames.channel = spec->frameChannel;
  [_view configureCapture:_flash torch:_torch zoom:spec->zoom];
  if (first) [_view replayState];
}

- (BOOL)hasBoundValues { return _zoomValue != 0; }

- (void)applyBoundValues:(peach_core*)core {
  peach_value_data zoom{};
  if (_zoomValue && peach_value_get(core, _zoomValue, &zoom) == PEACH_OK &&
      zoom.kind == PEACH_VALUE_NUMBER && std::isfinite(zoom.number[0])) {
    [_view configureCapture:_flash torch:_torch zoom:std::clamp(zoom.number[0], 0.0, 1.0)];
  }
}

- (void)command:(NSString*)name payload:(NSDictionary*)payload {
  const NSInteger requestId = [payload[@"requestId"] integerValue];
  if ([name isEqualToString:@"takePicture"])
    [_view takePicture:requestId quality:[payload[@"quality"] doubleValue] base64:[payload[@"base64"] boolValue]];
  else if ([name isEqualToString:@"startRecording"])
    [_view startRecording:requestId audio:[payload[@"audio"] boolValue]];
  else if ([name isEqualToString:@"stopRecording"])
    [_view stopRecording:requestId];
  else
    NSAssert(NO, @"unknown camera command %@", name);
}

- (void)child:(peach_node)node { NSAssert(NO, @"a camera is a leaf"); }

- (void)mountIn:(UIView*)container views:(id<PeachViewLookup>)views {
  if (_view.superview != container) [container addSubview:_view];
  _view.frame = container.bounds;
}

- (BOOL)ownsView:(UIView*)view { return NO; }

- (void)detach {
  _emit = nil;
  _zoomValue = 0;
  _frames.channel = 0;
  [_view reset];
  [_view removeFromSuperview];
}

- (void)dealloc { [self detach]; }
@end
#endif
