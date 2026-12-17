#ifndef PEACH_CORE_INPUT_SHARED_INPUT_RING_H_
#define PEACH_CORE_INPUT_SHARED_INPUT_RING_H_

// shared binary input ring between host (AppKit or engine realm) and workers
// (shell, tenant). both C++ desktop writers (packages/peach-desktop/native) and
// the C++ wasm reader (input_ring_wasm.cpp) include this header so there is one
// layout and codec.

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace peach::input_ring {

inline constexpr int kHeaderWrite = 0;
inline constexpr int kHeaderRead = 1;
inline constexpr int kHeaderWake = 2;
inline constexpr int kHeaderAccepted = 3;
inline constexpr int kHeaderMagic = 4;
inline constexpr int kHeaderAckWake = 5;
inline constexpr int kHeaderWriteLock = 6;
inline constexpr int kHeaderCapacityBytes = 7;

inline constexpr int32_t kHeaderBytes = 32;
inline constexpr int32_t kMagic = 0x50494e42;  // 'PINB'
inline constexpr uint32_t kCapacityWords = 1u << 15;  // 32768 doubles = 262144 bytes
inline constexpr uint32_t kCapacityMask = kCapacityWords - 1;
inline constexpr int32_t kCapacityBytes = int32_t(kCapacityWords * 8);
inline constexpr int32_t kDiscreteWakeByteOffset = kHeaderBytes + kCapacityBytes;
inline constexpr int kRecordHeaderWords = 3;  // [length, fence, kind]
inline constexpr double kUnfenced = -1.0;

enum RecordKind : int {
  kKindPointer = 1,
  kKindScroll = 2,
  kKindShellRegion = 3,
  kKindWheel = 4,
  kKindWheelTrack = 5,
  kKindScreenProgress = 6,
  // an image lifecycle event for a node the producer owns (shell/image_lifecycle.h);
  // 6-8 are BrowserInputKind
  kKindImageLifecycle = 9,
  kKindStatusBarTap = 10,  // app surface, generation, original tap x
  // a gesture handler event for the js thread a react native app's ui worker recognized: time,
  // byte count, then the framed value packed eight bytes to a word (gesture_seam_host.cpp)
  kKindGestureSeam = 11,
  kKindMountedScroll = 13,
  kKindMountedTouchCancellation = 12,  // app surface, generation, pointer
};

struct StylusData {
  double tiltX = 0, tiltY = 0, altitudeAngle = 0, azimuthAngle = 0, pressure = 0;
};

struct SourceContact {
  double pointerId = 0, x = 0, y = 0;
};

enum GestureDisposition : uint8_t {
  kCancelResponder = 1, kCancelNativeTouch = 2, kPanDragging = 4,
};

struct PointerSample {
  double x = 0, y = 0, now = 0;
  double deliveryEpochMs = NAN;
  double nativeWindowRoot = NAN;
  uint64_t hitNode = 0;
  int8_t altKey = -1;    // -1 unset, 0 false, 1 true
  int8_t shiftKey = -1;  // -1 unset, 0 false, 1 true
  // uikit's window gate state carried on this event: true while the system may still
  // claim the touch (UIWindow _systemGestureRecognitionIsPossible)
  bool systemGesturesPossible = false;
  uint8_t gesture = 0;
  bool hasPointerType = false;
  std::string pointerType;
  bool hasStylus = false;
  StylusData stylus;
  bool hasSource = false;
  std::string sourceId;
  std::vector<SourceContact> contacts;
};

struct PointerRecord {
  std::string surfaceId;
  int phase = 0;  // 0=down, 1=move, 2=up, 3=cancel
  double pointerId = 0;
  std::vector<PointerSample> samples;
  PointerSample finalSample;
};

struct ShellRegionRecord {
  std::string region;
  int phase = 0;
  double pointerId = 0;
  std::vector<PointerSample> samples;
  PointerSample finalSample;
};

struct WheelRecord {
  std::string surfaceId;
  double x = 0, y = 0, deltaX = 0, deltaY = 0, timestamp = 0, nativeWindowRoot = NAN;
  uint32_t flags = 0;
};

struct WheelTrackRecord {
  std::string surfaceId;
  int phase = 0;  // 0=begin, 1=move, 2=rest, 6=release
  double id = 0;
  double nativeWindowRoot = NAN;
  double a = 0, b = 0, c = 0, d = 0, e = 0;  // begin: x,y,dx,dy,ts; move: ox,oy,ts
};

inline void encodeString(std::vector<double>& out, std::string_view value, bool present = true) {
  if (!present) {
    out.push_back(-1.0);
    return;
  }
  out.push_back(double(value.size()));
  for (unsigned char ch : value) out.push_back(double(ch));
}

inline void encodeSample(std::vector<double>& out, const PointerSample& sample) {
  out.push_back(sample.x);
  out.push_back(sample.y);
  out.push_back(sample.now);
  out.push_back(sample.deliveryEpochMs);
  out.push_back(sample.nativeWindowRoot);
  // tri-state modifiers, system gesture gate, recognizer disposition, then the routed hit
  out.push_back(double((sample.altKey + 1) | (sample.shiftKey + 1) << 2 |
                       int(sample.systemGesturesPossible) << 4 | sample.gesture << 5 |
                       int(sample.hitNode != 0) << 8));
  if (sample.hitNode) {
    out.push_back(double(uint32_t(sample.hitNode)));
    out.push_back(double(uint32_t(sample.hitNode >> 32)));
  }
  encodeString(out, sample.pointerType, sample.hasPointerType);
  out.push_back(sample.hasStylus ? 1.0 : 0.0);
  if (sample.hasStylus) {
    out.push_back(sample.stylus.tiltX);
    out.push_back(sample.stylus.tiltY);
    out.push_back(sample.stylus.altitudeAngle);
    out.push_back(sample.stylus.azimuthAngle);
    out.push_back(sample.stylus.pressure);
  }
  encodeString(out, sample.sourceId, sample.hasSource);
  if (sample.hasSource) {
    out.push_back(double(sample.contacts.size()));
    for (const auto& contact : sample.contacts) {
      out.push_back(contact.pointerId);
      out.push_back(contact.x);
      out.push_back(contact.y);
    }
  }
}

inline void encodePointer(std::vector<double>& out, std::string_view surfaceId, int phase,
                          double pointerId, const PointerSample& sample) {
  out.clear();
  encodeString(out, surfaceId, true);
  out.push_back(double(phase));
  out.push_back(pointerId);
  out.push_back(0.0);  // preceding samples count
  encodeSample(out, sample);
}

inline void encodeShellRegion(std::vector<double>& out, std::string_view region, int phase,
                              double pointerId, const PointerSample& sample) {
  out.clear();
  encodeString(out, region, true);
  out.push_back(double(phase));
  out.push_back(pointerId);
  out.push_back(0.0);
  encodeSample(out, sample);
}

inline void encodeWheel(std::vector<double>& out, std::string_view surfaceId, double x, double y,
                        double deltaX, double deltaY, double timestamp, double nativeWindowRoot,
                        uint32_t flags = 0) {
  out.clear();
  encodeString(out, surfaceId, true);
  out.push_back(x);
  out.push_back(y);
  out.push_back(deltaX);
  out.push_back(deltaY);
  out.push_back(timestamp);
  out.push_back(nativeWindowRoot);
  if (flags != 0) out.push_back(double(flags));
}

inline void encodeWheelTrackBegin(std::vector<double>& out, std::string_view surfaceId, double id,
                                  double nativeWindowRoot, double x, double y, double deltaX,
                                  double deltaY, double timestamp) {
  out.clear();
  encodeString(out, surfaceId, true);
  out.push_back(0.0);
  out.push_back(id);
  out.push_back(nativeWindowRoot);
  out.push_back(x);
  out.push_back(y);
  out.push_back(deltaX);
  out.push_back(deltaY);
  out.push_back(timestamp);
}

inline void encodeWheelTrackMove(std::vector<double>& out, std::string_view surfaceId, double id,
                                 double nativeWindowRoot, double offsetX, double offsetY,
                                 double timestamp) {
  out.clear();
  encodeString(out, surfaceId, true);
  out.push_back(1.0);
  out.push_back(id);
  out.push_back(nativeWindowRoot);
  out.push_back(offsetX);
  out.push_back(offsetY);
  out.push_back(timestamp);
}

inline void encodeWheelTrackEnd(std::vector<double>& out, std::string_view surfaceId, double id,
                                double nativeWindowRoot, int phase) {
  out.clear();
  encodeString(out, surfaceId, true);
  out.push_back(phase);
  out.push_back(id);
  out.push_back(nativeWindowRoot);
}

class Decoder {
 public:
  Decoder(const double* data, size_t size) : data_(data), size_(size) {}

  bool ok() const { return ok_; }

  double number() {
    if (at_ >= size_) {
      ok_ = false;
      return NAN;
    }
    return data_[at_++];
  }

  bool string(std::string& out, bool& present) {
    const double raw = number();
    if (!ok_) return false;
    const int len = int(raw);
    if (len < 0) {
      present = false;
      out.clear();
      return true;
    }
    if (at_ + size_t(len) > size_) {
      ok_ = false;
      return false;
    }
    present = true;
    out.resize(size_t(len));
    for (int i = 0; i < len; ++i) out[size_t(i)] = char(uint8_t(data_[at_++]));
    return true;
  }

  bool sample(PointerSample& out) {
    out.x = number();
    out.y = number();
    out.now = number();
    out.deliveryEpochMs = number();
    out.nativeWindowRoot = number();
    const int keys = int(number());
    out.altKey = int8_t((keys & 3) - 1);
    out.shiftKey = int8_t((keys >> 2 & 3) - 1);
    out.systemGesturesPossible = keys >> 4 & 1;
    out.gesture = (keys >> 5) & 7;
    out.hitNode = 0;
    if (keys & (1 << 8)) {
      const double low = number(), high = number();
      const auto word = [](double value) {
        return value >= 0 && value <= UINT32_MAX && std::trunc(value) == value;
      };
      if (!word(low) || !word(high)) return false;
      out.hitNode = (uint64_t(high) << 32) | uint32_t(low);
    }
    if (!string(out.pointerType, out.hasPointerType)) return false;
    out.hasStylus = number() != 0;
    if (out.hasStylus) {
      out.stylus.tiltX = number();
      out.stylus.tiltY = number();
      out.stylus.altitudeAngle = number();
      out.stylus.azimuthAngle = number();
      out.stylus.pressure = number();
    }
    if (!string(out.sourceId, out.hasSource)) return false;
    out.contacts.clear();
    if (out.hasSource) {
      const int count = int(number());
      if (!ok_ || count < 0 || at_ + size_t(count) * 3 > size_) {
        ok_ = false;
        return false;
      }
      out.contacts.reserve(size_t(count));
      for (int i = 0; i < count; ++i) {
        const double id = number();
        const double cx = number();
        const double cy = number();
        out.contacts.push_back({id, cx, cy});
      }
    }
    return ok_;
  }

  bool pointer(PointerRecord& out) {
    bool present = false;
    if (!string(out.surfaceId, present) || !present) return false;
    out.phase = int(number());
    out.pointerId = number();
    const int count = int(number());
    if (!ok_ || count < 0) return false;
    out.samples.resize(size_t(count));
    for (int i = 0; i < count; ++i) {
      if (!sample(out.samples[size_t(i)])) return false;
    }
    return sample(out.finalSample);
  }

  bool shellRegion(ShellRegionRecord& out) {
    bool present = false;
    if (!string(out.region, present) || !present) return false;
    out.phase = int(number());
    out.pointerId = number();
    const int count = int(number());
    if (!ok_ || count < 0) return false;
    out.samples.resize(size_t(count));
    for (int i = 0; i < count; ++i) {
      if (!sample(out.samples[size_t(i)])) return false;
    }
    return sample(out.finalSample);
  }

  bool wheel(WheelRecord& out) {
    bool present = false;
    if (!string(out.surfaceId, present) || !present) return false;
    out.x = number();
    out.y = number();
    out.deltaX = number();
    out.deltaY = number();
    out.timestamp = number();
    out.nativeWindowRoot = number();
    out.flags = at_ < size_ ? uint32_t(number()) : 0u;
    return ok_;
  }

  bool wheelTrack(WheelTrackRecord& out) {
    bool present = false;
    if (!string(out.surfaceId, present) || !present) return false;
    out.phase = int(number());
    out.id = number();
    out.nativeWindowRoot = number();
    if (out.phase == 0) {
      out.a = number();
      out.b = number();
      out.c = number();
      out.d = number();
      out.e = number();
    } else if (out.phase == 1) {
      out.a = number();
      out.b = number();
      out.c = number();
    }
    return ok_;
  }

 private:
  const double* data_;
  size_t size_;
  size_t at_ = 0;
  bool ok_ = true;
};

// lock-protected native writer for a SharedArrayBuffer / WebAssembly.Memory backing store.
inline bool writeNativeRecord(void* base, size_t byteLength, RecordKind kind, double fence,
                              const double* payload, size_t payloadWords) {
  if (!base || byteLength < size_t(kHeaderBytes) + size_t(kCapacityBytes)) return false;
  auto* header = reinterpret_cast<std::atomic<int32_t>*>(base);
  if (header[kHeaderMagic].load(std::memory_order_acquire) != kMagic) return false;
  if (header[kHeaderAccepted].load(std::memory_order_acquire) == 0) return false;

  const uint32_t length = uint32_t(kRecordHeaderWords + payloadWords);
  if (length >= kCapacityWords) return false;

  int32_t expected = 0;
  while (!header[kHeaderWriteLock].compare_exchange_weak(
      expected, 1, std::memory_order_acquire, std::memory_order_relaxed)) {
    expected = 0;
  }

  bool wrote = false;
  const int32_t writeBytes = header[kHeaderWrite].load(std::memory_order_relaxed);
  const int32_t readBytes = header[kHeaderRead].load(std::memory_order_acquire);
  const uint32_t usedWords = uint32_t(writeBytes - readBytes) / 8u;
  const uint32_t at = (uint32_t(writeBytes) / 8u) & kCapacityMask;
  const uint32_t remaining = kCapacityWords - at;
  const uint32_t skip = remaining < length ? remaining : 0u;
  if (length + skip <= kCapacityWords - usedWords) {
    auto* data = reinterpret_cast<double*>(static_cast<uint8_t*>(base) + kHeaderBytes);
    if (skip) data[at] = 0.0;
    const uint32_t first = skip ? 0u : at;
    data[first] = double(length);
    data[first + 1] = fence;
    data[first + 2] = double(kind);
    if (payloadWords) std::memcpy(data + first + kRecordHeaderWords, payload, payloadWords * 8);
    const int32_t end = int32_t(uint32_t(writeBytes) + (length + skip) * 8u);
    header[kHeaderWrite].store(end, std::memory_order_release);
    header[kHeaderWake].fetch_add(1, std::memory_order_release);
    wrote = true;
  }

  header[kHeaderWriteLock].store(0, std::memory_order_release);
  return wrote;
}

}  // namespace peach::input_ring

#endif
