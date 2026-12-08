#import "PeachVideo.h"
#import <AVFoundation/AVFoundation.h>
#import <AVKit/AVKit.h>
#import <QuartzCore/QuartzCore.h>
#include "../core/calls.h"
#include <algorithm>
#include <cmath>
#include <dlfcn.h>
#include <optional>
#include "../../native/core/containers/media_record.h"

#if TARGET_OS_OSX
typedef void (^PeachContainerEmit)(NSString* event, NSDictionary* payload);
typedef AVPlayerView PeachVideoView;

static NSString* PeachRecordString(const std::optional<std::string>& value) {
  return value ? [[NSString alloc] initWithBytes:value->data() length:value->size() encoding:NSUTF8StringEncoding] : nil;
}
#else
@interface PeachVideoView : UIView
@end

@implementation PeachVideoView
+ (Class)layerClass { return AVPlayerLayer.class; }
@end

@interface PeachVideo () <AVPlayerViewControllerDelegate>
@end
#endif

// AVKit loads ten libraries, so it loads with the first view that needs it and not at every launch
static Class PeachAVKitClass(NSString* name) {
  static dispatch_once_t once;
  dispatch_once(&once, ^{
    dlopen("/System/Library/Frameworks/AVKit.framework/AVKit", RTLD_NOW);
  });
  return NSClassFromString(name);
}

static dispatch_queue_t peachVideoTeardownQueue() {
  static dispatch_queue_t queue;
  static dispatch_once_t once;
  dispatch_once(&once, ^{
    queue = dispatch_queue_create("one.ios.peach-video.teardown", DISPATCH_QUEUE_SERIAL);
  });
  return queue;
}

@implementation PeachVideo {
  peach_core* _core;
  peach_node _node;
  PeachVideoView* _view;
  AVPlayer* _player;
  AVPlayerItem* _item;
#if !TARGET_OS_OSX
  __weak AVPlayerViewController* _fullscreen;
#endif
  NSString* _src;
  PeachContainerEmit _emit;
  id _timeObserver, _endObserver, _jumpObserver;
  std::optional<double> _seekTarget;
  NSUInteger _seekGeneration;
  double _lastTimeUpdate, _sampleTime, _sampleRate;
  CFTimeInterval _sampledAt;
  BOOL _ready, _canPlayThrough, _wantsPlayback, _playing, _loop, _inlinePlayback, _ended;
}

- (instancetype)initWithCore:(peach_core*)core node:(peach_node)node {
  if ((self = [super init])) {
    _core = core;
    _node = node;
    _player = [AVPlayer new];
    // reachedEnd decides between looping and pausing
    _player.actionAtItemEnd = AVPlayerActionAtItemEndNone;
#if TARGET_OS_OSX
    _view = [PeachAVKitClass(@"AVPlayerView") new];
    _view.allowsVideoFrameAnalysis = NO;
    _view.controlsStyle = AVPlayerViewControlsStyleNone;
    _view.player = _player;
#else
    _view = [PeachVideoView new];
    _view.userInteractionEnabled = NO;
    static_cast<AVPlayerLayer*>(_view.layer).player = _player;
#endif
    [_player addObserver:self forKeyPath:@"timeControlStatus" options:0 context:nullptr];
    __weak PeachVideo* weakSelf = self;
    _timeObserver = [_player addPeriodicTimeObserverForInterval:CMTimeMake(1, 4)
      queue:dispatch_get_main_queue() usingBlock:^(CMTime time) {
        PeachVideo* owner = weakSelf;
        if (!owner || !owner->_playing || owner->_seekTarget) return;
        const double current = CMTimeGetSeconds(time);
        const double duration = owner.duration;
        if ((std::isnan(duration) || current < duration) && current >= owner->_lastTimeUpdate + 0.2) {
          owner->_lastTimeUpdate = current;
          [owner emit:@"timeupdate"];
        }
      }];
  }
  return self;
}

#if TARGET_OS_OSX
- (NSView*)view { return _view; }
#endif

- (double)duration {
  return _ready ? CMTimeGetSeconds(_item.duration) : NAN;
}

- (peach::core_calls::VideoSnapshot)publishSnapshot {
  const double duration = self.duration;
  const double nativeTime = CMTimeGetSeconds(_player.currentTime);
  const double elapsed = std::isfinite(nativeTime) ? std::max(nativeTime, 0.0) : 0;
  const double time = _seekTarget.value_or(std::isfinite(duration) ? std::min(elapsed, duration) : elapsed);
  const CGSize size = _ready ? _item.presentationSize : CGSizeZero;
  const double rate = !_seekTarget && !_ended && _player.timeControlStatus == AVPlayerTimeControlStatusPlaying
      ? _player.rate : 0;
  const peach::core_calls::VideoSnapshot snapshot{
      time, duration, size.width, size.height, rate, !_wantsPlayback, _playing != NO, _player.muted != NO,
      _loop != NO, _inlinePlayback != NO, _seekTarget.has_value(), _ended != NO,
  };
  peach::core_calls::publishVideoState(_core, _node, snapshot);
  _sampleTime = time;
  _sampleRate = rate;
  _sampledAt = CACurrentMediaTime();
  return snapshot;
}

- (void)emit:(NSString*)event {
  const auto snapshot = [self publishSnapshot];
  if (!_emit) return;
  NSDictionary* state = @{
    @"currentTime": @(snapshot.currentTime),
    @"duration": std::isfinite(snapshot.duration) ? (id)@(snapshot.duration) : NSNull.null,
    @"videoWidth": @(snapshot.width),
    @"videoHeight": @(snapshot.height),
    @"paused": @(snapshot.paused),
    @"playing": @(snapshot.playing),
    @"muted": @(snapshot.muted),
    @"loop": @(snapshot.loop),
    @"playsInline": @(snapshot.playsInline),
    @"seeking": @(snapshot.seeking),
    @"ended": @(snapshot.ended),
  };
  __weak PeachVideo* weakSelf = self;
  AVPlayerItem* item = _item;
  dispatch_async(dispatch_get_main_queue(), ^{
    PeachVideo* owner = weakSelf;
    if (owner && owner->_emit && owner->_item == item) owner->_emit(event, state);
  });
}

- (void)configureRecord:(NSData*)record emit:(PeachContainerEmit)emit {
  const auto spec = peach_container::readVideo({static_cast<const uint8_t*>(record.bytes), record.length});
  if (!spec) [NSException raise:NSInvalidArgumentException format:@"invalid video record"];
  _emit = emit;
  _loop = spec->loop;
  _inlinePlayback = spec->playsInline;
#if TARGET_OS_OSX
  _view.controlsStyle = spec->controls ? AVPlayerViewControlsStyleInline : AVPlayerViewControlsStyleNone;
#endif
  const BOOL muted = spec->muted;
  const BOOL volumeChanged = _player.muted != muted;
  _player.muted = muted;
  NSString* src = PeachRecordString(spec->src);
  if (![_src isEqualToString:src] && (_src.length || src.length)) {
    [self removeItem];
    _src = [src copy];
    NSURL* url = _src.length ? [NSURL URLWithString:_src] : nil;
    if (url) {
      _item = [AVPlayerItem playerItemWithURL:url];
      [_item addObserver:self forKeyPath:@"status" options:0 context:nullptr];
      [_item addObserver:self forKeyPath:@"duration" options:0 context:nullptr];
      [_item addObserver:self forKeyPath:@"presentationSize" options:0 context:nullptr];
      [_item addObserver:self forKeyPath:@"playbackLikelyToKeepUp" options:0 context:nullptr];
      [_player replaceCurrentItemWithPlayerItem:_item];
      __weak PeachVideo* weakSelf = self;
      _endObserver = [NSNotificationCenter.defaultCenter addObserverForName:AVPlayerItemDidPlayToEndTimeNotification
        object:_item queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification* note) {
          PeachVideo* owner = weakSelf;
          if (owner && owner->_item == note.object) [owner reachedEnd];
        }];
      _jumpObserver = [NSNotificationCenter.defaultCenter addObserverForName:AVPlayerItemTimeJumpedNotification
        object:_item queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification* note) {
          PeachVideo* owner = weakSelf;
          if (owner && owner->_item == note.object) [owner timeJumped];
        }];
      [self emit:@"loadstart"];
    }
  }
  if (volumeChanged) [self emit:@"volumechange"];
  else [self publishSnapshot];
}

- (void)removeObservers {
  if (_endObserver) [NSNotificationCenter.defaultCenter removeObserver:_endObserver];
  if (_jumpObserver) [NSNotificationCenter.defaultCenter removeObserver:_jumpObserver];
  _endObserver = _jumpObserver = nil;
}

- (void)removeItem {
#if !TARGET_OS_OSX
  [_fullscreen dismissViewControllerAnimated:NO completion:nil];
  _fullscreen = nil;
#endif
  [self removeObservers];
  if (_item || _wantsPlayback) [_player pause];
  if (_item) {
    [_item removeObserver:self forKeyPath:@"status"];
    [_item removeObserver:self forKeyPath:@"duration"];
    [_item removeObserver:self forKeyPath:@"presentationSize"];
    [_item removeObserver:self forKeyPath:@"playbackLikelyToKeepUp"];
    [_player replaceCurrentItemWithPlayerItem:nil];
    _item = nil;
  }
  _seekTarget.reset();
  ++_seekGeneration;
  _ready = _canPlayThrough = _ended = _wantsPlayback = _playing = NO;
  _lastTimeUpdate = 0;
}

- (void)observeValueForKeyPath:(NSString*)key ofObject:(id)object change:(NSDictionary*)change context:(void*)context {
  __weak PeachVideo* weakSelf = self;
  dispatch_async(dispatch_get_main_queue(), ^{
    PeachVideo* owner = weakSelf;
    if (!owner) return;
    if (object == owner->_item && [key isEqualToString:@"playbackLikelyToKeepUp"]) {
      [owner updatePlayThrough];
    } else if (object == owner->_item && ![key isEqualToString:@"status"]) {
      [owner publishSnapshot];
    } else if (object == owner->_item) {
      if (owner->_item.status == AVPlayerItemStatusFailed) {
        owner->_wantsPlayback = owner->_playing = NO;
        [owner emit:@"error"];
      } else if (owner->_item.status == AVPlayerItemStatusReadyToPlay && !owner->_ready) {
        owner->_ready = YES;
        if (!std::isnan(owner.duration)) [owner emit:@"durationchange"];
        if (!CGSizeEqualToSize(owner->_item.presentationSize, CGSizeZero)) [owner emit:@"resize"];
        [owner emit:@"loadedmetadata"];
        [owner emit:@"loadeddata"];
        [owner emit:@"canplay"];
        [owner updatePlayThrough];
        if (owner->_seekTarget) [owner seek:*owner->_seekTarget resume:NO];
      }
    } else if (object == owner->_player) {
      [owner playbackChanged];
    }
  });
}

// the native controls play and pause the player directly; the element follows them
- (void)playbackChanged {
  const AVPlayerTimeControlStatus status = _player.timeControlStatus;
  const BOOL settled = _item.status == AVPlayerItemStatusReadyToPlay && !_seekTarget &&
      CMTimeCompare(_item.currentTime, _item.duration) < 0;
  if (!_wantsPlayback && status != AVPlayerTimeControlStatusPaused && settled) {
    _wantsPlayback = YES;
    _ended = NO;
    [self emit:@"play"];
  } else if (_wantsPlayback && status == AVPlayerTimeControlStatusPaused && settled) {
    [self pause];
    return;
  }
  if (_wantsPlayback && !_playing && status == AVPlayerTimeControlStatusPlaying) {
    _playing = YES;
    [self emit:@"playing"];
#if !TARGET_OS_OSX
    [self presentFullscreen];
#endif
  } else [self publishSnapshot];
}

// a seek the element did not ask for, from the native scrubber
- (void)timeJumped {
  if (!_ready || _seekTarget) return;
  const double current = CMTimeGetSeconds(_player.currentTime);
  const double expected = _sampleTime + _sampleRate * (CACurrentMediaTime() - _sampledAt);
  if (!std::isfinite(current) || std::abs(current - expected) < 0.25) return;
  _ended = NO;
  _lastTimeUpdate = current;
  [self emit:@"seeking"];
  [self emit:@"timeupdate"];
  [self emit:@"seeked"];
}

#if !TARGET_OS_OSX
- (void)presentFullscreen {
  if (_inlinePlayback || _fullscreen || !_view.window) return;
  UIViewController* presenter = _view.window.rootViewController;
  while (presenter.presentedViewController) presenter = presenter.presentedViewController;
  if (!presenter) return;
  AVPlayerViewController* controller = [PeachAVKitClass(@"AVPlayerViewController") new];
  controller.allowsVideoFrameAnalysis = NO;
  controller.player = _player;
  controller.delegate = self;
  controller.modalPresentationStyle = UIModalPresentationFullScreen;
  _fullscreen = controller;
  [presenter presentViewController:controller animated:YES completion:nil];
}

- (void)playerViewController:(AVPlayerViewController*)controller
     willEndFullScreenPresentationWithAnimationCoordinator:(id<UIViewControllerTransitionCoordinator>)coordinator {
  __weak PeachVideo* weakSelf = self;
  [coordinator animateAlongsideTransition:nil completion:^(id<UIViewControllerTransitionCoordinatorContext> context) {
    PeachVideo* owner = weakSelf;
    if (!owner || context.isCancelled || owner->_fullscreen != controller) return;
    owner->_fullscreen = nil;
    [owner pause];
  }];
}
#endif

- (void)updatePlayThrough {
  if (!_ready || _seekTarget) return;
  const BOOL canPlayThrough = _item.playbackLikelyToKeepUp;
  if (canPlayThrough && !_canPlayThrough) [self emit:@"canplaythrough"];
  _canPlayThrough = canPlayThrough;
}

- (void)seek:(double)time resume:(BOOL)resume {
  if (!std::isfinite(time)) return;
  _ended = NO;
  const double duration = self.duration;
  _seekTarget = std::isfinite(duration) ? std::clamp(time, 0.0, duration) : std::max(0.0, time);
  if (!_ready) {
    [self publishSnapshot];
    return;
  }
  _canPlayThrough = NO;
  const NSUInteger generation = ++_seekGeneration;
  [self emit:@"seeking"];
  __weak PeachVideo* weakSelf = self;
  [_player seekToTime:CMTimeMakeWithSeconds(*_seekTarget, 600) toleranceBefore:kCMTimeZero
    toleranceAfter:kCMTimeZero completionHandler:^(BOOL finished) {
      dispatch_async(dispatch_get_main_queue(), ^{
        PeachVideo* owner = weakSelf;
        if (!finished || !owner || owner->_seekGeneration != generation) return;
        owner->_lastTimeUpdate = *owner->_seekTarget;
        owner->_seekTarget.reset();
        [owner emit:@"timeupdate"];
        [owner emit:@"seeked"];
        if (owner->_item.playbackLikelyToKeepUp) [owner emit:@"canplay"];
        [owner updatePlayThrough];
        if (resume && owner->_wantsPlayback) [owner->_player play];
      });
    }];
}

- (void)reachedEnd {
  if (_loop) {
    [self seek:0 resume:YES];
    return;
  }
  _ended = YES;
  [self pause];
  [self emit:@"ended"];
}

- (void)play {
  if (_wantsPlayback) return;
  if (_item.status == AVPlayerItemStatusFailed) return;
  if (_ended) [self seek:0 resume:NO];
  _wantsPlayback = YES;
  [self emit:@"play"];
  [_player play];
}

- (void)pause {
  if (!_wantsPlayback) return;
  _wantsPlayback = _playing = NO;
  [_player pause];
  [self emit:@"timeupdate"];
  [self emit:@"pause"];
}

- (void)command:(NSString*)name payload:(NSDictionary*)payload {
  if ([name isEqualToString:@"play"]) [self play];
  else if ([name isEqualToString:@"pause"]) [self pause];
  else if ([name isEqualToString:@"seek"]) [self seek:[payload[@"time"] doubleValue] resume:NO];
}

#if !TARGET_OS_OSX
- (void)child:(peach_node)node {}
- (BOOL)ownsView:(UIView*)view { return NO; }

- (void)mountIn:(UIView*)container views:(id<PeachViewLookup>)views {
  if (_view.superview != container) [container insertSubview:_view atIndex:0];
  _view.frame = container.bounds;
}
#endif

- (void)detach {
  peach::core_calls::clearVideoState(_core, _node);
  _core = nullptr;
  _emit = nil;
#if !TARGET_OS_OSX
  [_fullscreen dismissViewControllerAnimated:NO completion:nil];
  _fullscreen = nil;
#endif
  [self removeObservers];
  if (_item) {
    [_item removeObserver:self forKeyPath:@"status"];
    [_item removeObserver:self forKeyPath:@"duration"];
    [_item removeObserver:self forKeyPath:@"presentationSize"];
    [_item removeObserver:self forKeyPath:@"playbackLikelyToKeepUp"];
    _item = nil;
  }
  _seekTarget.reset();
  ++_seekGeneration;
  _ready = _canPlayThrough = _ended = _wantsPlayback = _playing = NO;
  _lastTimeUpdate = 0;
  _src = nil;
#if TARGET_OS_OSX
  _view.player = nil;
#else
  static_cast<AVPlayerLayer*>(_view.layer).player = nil;
#endif
  [_view removeFromSuperview];
  if (_player) {
    [_player removeObserver:self forKeyPath:@"timeControlStatus"];
    AVPlayer* player = _player;
    id timeObserver = _timeObserver;
    _player = nil;
    _timeObserver = nil;
    // AVPlayer pause and item teardown block on mediaserverd XPC; run them off the main thread.
    dispatch_async(peachVideoTeardownQueue(), ^{
      if (timeObserver) [player removeTimeObserver:timeObserver];
      [player pause];
      [player replaceCurrentItemWithPlayerItem:nil];
    });
  }
}

- (void)dealloc {
  [self detach];
}
@end
