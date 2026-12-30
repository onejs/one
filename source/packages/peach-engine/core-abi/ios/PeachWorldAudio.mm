#import "PeachWorldAudio.h"

#if PEACH_NATIVE_GAME_AUDIO

#import <AVFAudio/AVFAudio.h>
#import <AudioToolbox/AudioToolbox.h>
#include <simd/simd.h>

#include "../world/jsc.h"
#include "../world/world.h"

#include <algorithm>
#include <atomic>
#include <unordered_map>

using namespace peach::world;

namespace {
using Vec3 = simd_float3;
using Gains = std::array<float, 5>;
constexpr Vec3 origin{0, 0, 0};
constexpr Vec3 forward{0, 0, 1};
constexpr Vec3 up{0, 1, 0};

enum SourceField : uint32_t {
  ClipId, Volume, Pitch, Loop, Playing, Spatial, RefDistance, MaxDistance, Rolloff, Bus,
  SourceFields,
};

struct Clip {
  AVAudioPCMBuffer* samples;
  AVAudioPCMBuffer* mono;
  bool ready = false;
};

AVAudioPCMBuffer* readAudio(NSData* bytes) {
  AudioFileID file = nullptr;
  const auto read = [](void* client, SInt64 offset, UInt32 count, void* output, UInt32* actual) -> OSStatus {
    NSData* data = (__bridge NSData*)client;
    if (offset < 0 || uint64_t(offset) > data.length) return kAudioFilePositionError;
    *actual = static_cast<UInt32>(std::min<size_t>(count, data.length - size_t(offset)));
    std::memcpy(output, static_cast<const uint8_t*>(data.bytes) + offset, *actual);
    return noErr;
  };
  const auto length = [](void* client) -> SInt64 { return ((__bridge NSData*)client).length; };
  if (AudioFileOpenWithCallbacks((__bridge void*)bytes, read, nullptr, length, nullptr, 0, &file)) return nil;
  const std::unique_ptr<std::remove_pointer_t<AudioFileID>, decltype(&AudioFileClose)> input(file, AudioFileClose);
  ExtAudioFileRef extended = nullptr;
  if (ExtAudioFileWrapAudioFileID(file, false, &extended)) return nil;
  const std::unique_ptr<std::remove_pointer_t<ExtAudioFileRef>, decltype(&ExtAudioFileDispose)> stream(extended, ExtAudioFileDispose);
  AudioStreamBasicDescription source{};
  UInt32 size = sizeof(source);
  if (ExtAudioFileGetProperty(extended, kExtAudioFileProperty_FileDataFormat, &size, &source)) return nil;
  SInt64 frames = 0;
  size = sizeof(frames);
  if (ExtAudioFileGetProperty(extended, kExtAudioFileProperty_FileLengthFrames, &size, &frames) ||
      frames <= 0 || frames > UINT32_MAX || source.mSampleRate <= 0 || !source.mChannelsPerFrame) return nil;
  auto* format = [[AVAudioFormat alloc] initStandardFormatWithSampleRate:source.mSampleRate
      channels:std::min(source.mChannelsPerFrame, 2u)];
  if (!format || ExtAudioFileSetProperty(extended, kExtAudioFileProperty_ClientDataFormat,
      sizeof(AudioStreamBasicDescription), format.streamDescription)) return nil;
  auto* buffer = [[AVAudioPCMBuffer alloc] initWithPCMFormat:format frameCapacity:AVAudioFrameCount(frames)];
  if (!buffer) return nil;
  UInt32 count = buffer.frameCapacity;
  // the buffer list exposes frame length as writable byte size
  buffer.frameLength = count;
  if (ExtAudioFileRead(extended, &count, buffer.mutableAudioBufferList) || !count) return nil;
  buffer.frameLength = count;
  return buffer;
}

AVAudioPCMBuffer* monoAudio(AVAudioPCMBuffer* stereo) {
  if (!stereo || stereo.format.channelCount == 1) return stereo;
  auto* format = [[AVAudioFormat alloc] initStandardFormatWithSampleRate:stereo.format.sampleRate channels:1];
  auto* buffer = [[AVAudioPCMBuffer alloc] initWithPCMFormat:format frameCapacity:stereo.frameLength];
  buffer.frameLength = stereo.frameLength;
  const float* left = stereo.floatChannelData[0];
  const float* right = stereo.floatChannelData[1];
  float* output = buffer.floatChannelData[0];
  for (AVAudioFrameCount i = 0; i < stereo.frameLength; i++) output[i] = (left[i] + right[i]) * 0.5f;
  return buffer;
}

float finite(float value, float def) { return std::isfinite(value) ? value : def; }
float gain(float value) { return std::clamp(finite(value, 1), 0.f, 1.f); }

struct Settings {
  Vec3 position = origin;
  float volume = 1;
  float pitch = 1;
  float reference = 1;
  float maximum = 10000;
  float rolloff = 1;
  uint32_t bus = 1;
  bool loop = false;
  bool spatial = false;
};

struct Voice {
  std::shared_ptr<Clip> clip;
  Settings settings;
  AVAudioPlayerNode* player;
  AVAudioUnitVarispeed* speed;
  AVAudioMixerNode* mixer;
  uint64_t seen = 0;
  uint64_t token = 0;
  bool finished = false;
};

struct Columns {
  const uint32_t* ids = nullptr;
  const uint32_t* masks = nullptr;
  size_t maskWords = 0;
  const float* positions = nullptr;
  const float* rotations = nullptr;
  const float* listenerGain = nullptr;
  std::array<const uint8_t*, SourceFields> source{};

  Columns(const Tick& tick, const std::array<uint32_t, 3>& layout) {
    const auto [sourceId, listenerId, transformId] = layout;
    for (const auto& column : tick.columns) {
      const auto [component, field, stride, flags] = column.layout;
      const auto* bytes = column.bytes.data();
      if (component == PEACH_WORLD_ENTITIES && field == PEACH_WORLD_ENTITY_ID && stride == 4)
        ids = reinterpret_cast<const uint32_t*>(bytes);
      else if (component == PEACH_WORLD_ENTITIES && field == PEACH_WORLD_ENTITY_MASK) {
        masks = reinterpret_cast<const uint32_t*>(bytes);
        maskWords = stride / sizeof(uint32_t);
      } else if (component == sourceId && field < source.size() && stride == 4)
        source[field] = bytes;
      else if (component == listenerId && field == 0 && stride == 4)
        listenerGain = reinterpret_cast<const float*>(bytes);
      else if (component == transformId && field == 0 && stride == 12)
        positions = reinterpret_cast<const float*>(bytes);
      else if (component == transformId && field == 1 && stride == 16)
        rotations = reinterpret_cast<const float*>(bytes);
    }
  }

  bool has(uint32_t slot, uint32_t component) const {
    const size_t word = component / 32;
    return ids && ids[slot] && masks && word < maskWords &&
        (masks[slot * maskWords + word] & (uint32_t(1) << (component % 32)));
  }

  template<typename T> T get(SourceField field, uint32_t slot) const {
    return reinterpret_cast<const T*>(source[field])[slot];
  }

  Vec3 position(uint32_t slot, uint32_t transform) const {
    if (!positions || !has(slot, transform)) return origin;
    const float* value = positions + slot * 3;
    return {value[0], value[1], value[2]};
  }
};

AVAudio3DPoint point(Vec3 value) { return AVAudioMake3DPoint(value.x, value.y, value.z); }
}  // namespace

@interface PeachWorldAudio : NSObject
- (instancetype)initWithWorld:(peach_world*)world layout:(std::array<uint32_t, 3>)layout;
- (void)setClip:(uint32_t)id bytes:(NSData*)bytes;
- (void)setGains:(Gains)gains;
- (void)play:(uint32_t)id settings:(Settings)settings;
- (void)close;
@end

@implementation PeachWorldAudio {
  peach_world* _world;
  std::array<uint32_t, 3> _layout;
  dispatch_queue_t _queue;
  dispatch_source_t _ticks;
  std::atomic<bool> _closed;
  AVAudioEngine* _engine;
  AVAudioEnvironmentNode* _environment;
  std::unordered_map<uint32_t, std::shared_ptr<Clip>> _clips;
  std::unordered_map<uint32_t, Voice> _sources;
  std::unordered_map<uint64_t, Voice> _cues;
  Gains _gains;
  float _listenerGain;
  Vec3 _listenerPosition;
  Vec3 _listenerForward;
  Vec3 _listenerUp;
  uint64_t _stamp;
  uint64_t _token;
}

- (instancetype)initWithWorld:(peach_world*)world layout:(std::array<uint32_t, 3>)layout {
  if (!(self = [super init])) return nil;
  _world = world;
  peach_world_retain(world);
  _layout = layout;
  _gains.fill(1);
  _listenerGain = 1;
  _listenerForward = forward;
  _listenerUp = up;
  _queue = dispatch_queue_create("one.game.audio", DISPATCH_QUEUE_SERIAL);
  _ticks = dispatch_source_create(DISPATCH_SOURCE_TYPE_DATA_ADD, 0, 0, _queue);
  __weak PeachWorldAudio* weak = self;
  dispatch_source_set_event_handler(_ticks, ^{ [weak update]; });
  dispatch_activate(_ticks);
  observeTick(world, [](void* signal) {
    dispatch_source_merge_data((__bridge dispatch_source_t)signal, 1);
  }, (__bridge void*)_ticks);
  return self;
}

- (void)setClip:(uint32_t)id bytes:(NSData*)bytes {
  dispatch_async(_queue, ^{
    if (self->_closed) return;
    if (!bytes) {
      self->_clips.erase(id);
      return;
    }
    auto clip = std::make_shared<Clip>();
    self->_clips.insert_or_assign(id, clip);
    const auto queue = self->_queue;
    __weak PeachWorldAudio* weak = self;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
      AVAudioPCMBuffer* samples = readAudio(bytes);
      AVAudioPCMBuffer* mono = monoAudio(samples);
      dispatch_async(queue, ^{
        clip->samples = samples;
        clip->mono = mono;
        clip->ready = true;
        [weak update];
      });
    });
  });
}

- (void)setGains:(Gains)gains {
  dispatch_async(_queue, ^{
    self->_gains = gains;
    [self update];
  });
}

- (void)play:(uint32_t)id settings:(Settings)settings {
  dispatch_async(_queue, ^{
    if (self->_closed) return;
    auto clip = self->_clips.find(id);
    if (clip == self->_clips.end()) return;
    self->_cues.emplace(++self->_token, Voice{clip->second, settings});
    [self update];
  });
}

- (void)configure:(Voice&)voice {
  if (!voice.player) return;
  const auto& setting = voice.settings;
  const size_t bus = setting.bus < _gains.size() ? setting.bus : 1;
  float volume = gain(setting.volume) * _gains[bus] * _listenerGain;
  if (setting.spatial) {
    const Vec3 relative = setting.position - _listenerPosition;
    const float distance = simd_length(relative);
    const float reference = std::max(0.001f, finite(setting.reference, 1));
    const float maximum = std::max(reference, finite(setting.maximum, 10000));
    volume *= reference / (reference + std::max(0.f, finite(setting.rolloff, 1)) *
        (std::clamp(distance, reference, maximum) - reference));
    // the environment handles direction. per-source gain handles distance.
    voice.mixer.position = point(relative / std::max(1.f, distance));
  }
  if (voice.mixer.outputVolume != volume) voice.mixer.outputVolume = volume;
  const float pitch = std::clamp(finite(setting.pitch, 1), 0.25f, 4.f);
  if (voice.speed.rate != pitch) voice.speed.rate = pitch;
}

- (void)stop:(Voice&)voice {
  if (!voice.player) return;
  [voice.player stop];
  [_engine detachNode:voice.player];
  [_engine detachNode:voice.speed];
  [_engine detachNode:voice.mixer];
  voice.player = nil;
  voice.speed = nil;
  voice.mixer = nil;
}

- (void)start:(Voice&)voice key:(uint64_t)key cue:(bool)cue {
  AVAudioPCMBuffer* buffer = voice.settings.spatial ? voice.clip->mono : voice.clip->samples;
  if (!buffer) {
    voice.finished = voice.clip->ready;
    return;
  }
  if (!_engine) {
    _engine = [AVAudioEngine new];
    _environment = [AVAudioEnvironmentNode new];
    [_engine attachNode:_environment];
    [_engine connect:_environment to:_engine.mainMixerNode format:nil];
    // an environment without an input when the engine starts stays disconnected, and a
    // player added to it later throws. a silent one keeps it in the graph.
    AVAudioMixerNode* silence = [AVAudioMixerNode new];
    [_engine attachNode:silence];
    [_engine connect:silence to:_environment
        format:[[AVAudioFormat alloc] initStandardFormatWithSampleRate:buffer.format.sampleRate channels:1]];
  }
  _environment.listenerVectorOrientation = AVAudioMake3DVectorOrientation(
      point(_listenerForward), point(_listenerUp));
  voice.player = [AVAudioPlayerNode new];
  voice.speed = [AVAudioUnitVarispeed new];
  voice.mixer = [AVAudioMixerNode new];
  [_engine attachNode:voice.player];
  [_engine attachNode:voice.speed];
  [_engine attachNode:voice.mixer];
  [_engine connect:voice.player to:voice.speed format:buffer.format];
  [_engine connect:voice.speed to:voice.mixer format:buffer.format];
  [_engine connect:voice.mixer to:voice.settings.spatial ? _environment : _engine.mainMixerNode
      format:buffer.format];
  if (voice.settings.spatial)
    voice.mixer.renderingAlgorithm = AVAudio3DMixingRenderingAlgorithmEqualPowerPanning;
  [self configure:voice];
  if (!_engine.running && ![_engine startAndReturnError:nil]) {
    [self stop:voice];
    return;
  }
  if (voice.settings.loop) {
    [voice.player scheduleBuffer:buffer atTime:nil options:AVAudioPlayerNodeBufferLoops completionHandler:nil];
  } else {
    auto token = voice.token = ++_token;
    const auto queue = _queue;
    __weak PeachWorldAudio* weak = self;
    [voice.player scheduleBuffer:buffer atTime:nil options:0 completionCallbackType:AVAudioPlayerNodeCompletionDataPlayedBack
        completionHandler:^(AVAudioPlayerNodeCompletionCallbackType) {
      dispatch_async(queue, ^{ [weak finish:key cue:cue token:token]; });
    }];
  }
  [voice.player play];
}

- (void)finish:(uint64_t)key cue:(bool)cue token:(uint64_t)token {
  if (cue) {
    auto found = _cues.find(key);
    if (found == _cues.end() || found->second.token != token) return;
    [self stop:found->second];
    _cues.erase(found);
  } else {
    auto source = _sources.find(static_cast<uint32_t>(key));
    if (source == _sources.end() || source->second.token != token) return;
    [self stop:source->second];
    source->second.finished = true;
  }
}

- (void)update {
  if (_closed) return;
  const auto tick = readTicks(_world).current;
  ++_stamp;
  if (tick) {
    const auto [sourceId, listenerId, transformId] = _layout;
    const Columns columns(*tick, _layout);
    _listenerPosition = origin;
    _listenerForward = forward;
    _listenerUp = up;
    _listenerGain = 1;
    for (uint32_t i = 0; columns.listenerGain && i < tick->extent; ++i) {
      if (!columns.has(i, listenerId)) continue;
      _listenerGain = gain(columns.listenerGain[i]);
      _listenerPosition = columns.position(i, transformId);
      if (columns.rotations && columns.has(i, transformId)) {
        const float* q = columns.rotations + i * 4;
        const auto quaternion = simd_quaternion(q[0], q[1], q[2], q[3]);
        _listenerForward = simd_act(quaternion, forward);
        _listenerUp = simd_act(quaternion, up);
      }
      break;
    }
    _environment.listenerVectorOrientation = AVAudioMake3DVectorOrientation(
        point(_listenerForward), point(_listenerUp));
    const bool complete = std::all_of(columns.source.begin(), columns.source.end(), [](auto* c) { return c; });
    for (uint32_t i = 0; complete && i < tick->extent; ++i) {
      if (!columns.has(i, sourceId) || !columns.get<uint32_t>(Playing, i)) continue;
      const auto clip = _clips.find(columns.get<uint32_t>(ClipId, i));
      if (clip == _clips.end()) continue;
      const auto entity = columns.ids[i];
      const Settings settings{
        columns.position(i, transformId), columns.get<float>(Volume, i), columns.get<float>(Pitch, i),
        columns.get<float>(RefDistance, i), columns.get<float>(MaxDistance, i), columns.get<float>(Rolloff, i),
        columns.get<uint32_t>(Bus, i), bool(columns.get<uint32_t>(Loop, i)), bool(columns.get<uint32_t>(Spatial, i)),
      };
      auto [entry, added] = _sources.try_emplace(entity, Voice{clip->second, settings});
      auto& voice = entry->second;
      if (!added && (clip->second != voice.clip || settings.loop != voice.settings.loop ||
                     settings.spatial != voice.settings.spatial)) {
        [self stop:voice];
        voice = Voice{clip->second, settings};
      }
      voice.settings = settings;
      voice.seen = _stamp;
      if (voice.player) [self configure:voice];
      else if (!voice.finished) [self start:voice key:entity cue:false];
    }
  }
  for (auto iter = _sources.begin(); iter != _sources.end();) {
    if (iter->second.seen == _stamp) ++iter;
    else {
      [self stop:iter->second];
      iter = _sources.erase(iter);
    }
  }
  for (auto iter = _cues.begin(); iter != _cues.end();) {
    auto& voice = iter->second;
    if (voice.player) [self configure:voice];
    else [self start:voice key:iter->first cue:true];
    if (voice.finished) iter = _cues.erase(iter);
    else ++iter;
  }
}

- (void)close {
  if (_closed.exchange(true)) return;
  observeTick(_world, nullptr, nullptr);
  dispatch_source_cancel(_ticks);
  dispatch_async(_queue, ^{
    [self->_engine stop];
    self->_engine = nil;
    self->_environment = nil;
    self->_sources.clear();
    self->_cues.clear();
    self->_clips.clear();
  });
}

- (void)dealloc { peach_world_destroy(_world); }
@end

namespace {
JSValueRef audioCall(JSContextRef context, JSObjectRef function, JSObjectRef, size_t count,
    const JSValueRef args[], JSValueRef* exception) {
  auto* audio = (__bridge PeachWorldAudio*)JSObjectGetPrivate(function);
  double op;
  if (!audio || count < 1 || !jsc::integer(context, args[0], 3, op))
    return jsc::failure(context, exception, PEACH_E_INVALID);
  switch (int(op)) {
    case 0: {
      double id;
      if (count != 3 || !jsc::integer(context, args[1], UINT32_MAX, id)) break;
      NSData* data = nil;
      if (!JSValueIsUndefined(context, args[2])) {
        if (JSValueGetTypedArrayType(context, args[2], exception) != kJSTypedArrayTypeArrayBuffer) break;
        auto object = JSValueToObject(context, args[2], exception);
        if (*exception) break;
        const auto length = JSObjectGetArrayBufferByteLength(context, object, exception);
        const auto* bytes = JSObjectGetArrayBufferBytesPtr(context, object, exception);
        if (*exception || (!bytes && length)) break;
        data = [NSData dataWithBytes:bytes length:length];
      }
      [audio setClip:uint32_t(id) bytes:data];
      return JSValueMakeUndefined(context);
    }
    case 1: {
      Gains gains;
      if (count != 2 || !jsc::readArray(context, args[1], kJSTypedArrayTypeFloat32Array, gains, exception)) break;
      [audio setGains:gains];
      return JSValueMakeUndefined(context);
    }
    case 2: {
      std::array<float, 8> data;
      if (count != 2 || !jsc::readArray(context, args[1], kJSTypedArrayTypeFloat32Array, data, exception)) break;
      uint32_t clip;
      std::memcpy(&clip, data.data(), sizeof(clip));
      Settings settings;
      settings.volume = data[1];
      settings.pitch = data[2];
      settings.bus = data[3] >= 0 && data[3] < 5 ? uint32_t(data[3]) : 1;
      settings.spatial = data[4] != 0;
      settings.position = {data[5], data[6], data[7]};
      [audio play:clip settings:settings];
      return JSValueMakeUndefined(context);
    }
    case 3:
      if (count != 1) break;
      [audio close];
      return JSValueMakeUndefined(context);
  }
  return *exception ? JSValueMakeUndefined(context) : jsc::failure(context, exception, PEACH_E_INVALID);
}

JSValueRef createAudio(JSContextRef context, JSObjectRef, JSObjectRef, size_t count,
    const JSValueRef args[], JSValueRef* exception) {
  std::array<uint32_t, 3> layout;
  auto* world = count == 2 ? jsc::unwrap(context, args[0]) : nullptr;
  if (!world || !jsc::readArray(context, args[1], kJSTypedArrayTypeUint32Array, layout, exception))
    return *exception ? JSValueMakeUndefined(context) : jsc::failure(context, exception, PEACH_E_INVALID);
  static const auto klass = [] {
    auto definition = kJSClassDefinitionEmpty;
    definition.callAsFunction = audioCall;
    definition.finalize = [](JSObjectRef object) {
      PeachWorldAudio* audio = (__bridge_transfer PeachWorldAudio*)JSObjectGetPrivate(object);
      [audio close];
    };
    return JSClassCreate(&definition);
  }();
  auto* audio = [[PeachWorldAudio alloc] initWithWorld:world layout:layout];
  return JSObjectMake(context, klass, (__bridge_retained void*)audio);
}
}  // namespace

void PeachInstallWorldAudio(JSContextRef context) {
  const auto key = JSStringCreateWithUTF8CString("__peachWorldAudio");
  JSObjectSetProperty(context, JSContextGetGlobalObject(context), key,
      JSObjectMakeFunctionWithCallback(context, key, createAudio),
      kJSPropertyAttributeReadOnly | kJSPropertyAttributeDontDelete, nullptr);
  JSStringRelease(key);
}

#else

void PeachInstallWorldAudio(JSContextRef) {}

#endif
