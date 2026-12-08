#pragma once
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>

// times javascript to native crossings and the string bytes they convert while a profiler
// installs a sink. the outermost crossing on a thread reports once, carrying the bytes of
// every conversion nested inside it, and only when it passes the size or time threshold.
namespace peach::bridge_watch {

constexpr uint64_t kSlowBytes = 256 * 1024;
constexpr double kSlowSeconds = 0.004;

using Sink = void (*)(const char* op, size_t opLength, const char* detail, size_t detailLength,
                      uint64_t bytes, double seconds);

inline std::atomic<Sink> sink{nullptr};

struct ThreadState {
  uint32_t depth = 0;
  uint64_t bytes = 0;
};
inline thread_local ThreadState current;

inline bool listening() { return sink.load(std::memory_order_relaxed) != nullptr; }

// adds converted string bytes to the crossing in progress, or reports a lone conversion.
inline void count(const char* op, uint64_t bytes, double seconds = 0) {
  if (current.depth) {
    current.bytes += bytes;
    return;
  }
  if (bytes <= kSlowBytes && seconds <= kSlowSeconds) return;
  if (Sink target = sink.load(std::memory_order_relaxed))
    target(op, std::strlen(op), nullptr, 0, bytes, seconds);
}

class Scope {
 public:
  explicit Scope(const char* op, const char* detail = nullptr, size_t detailLength = 0)
      : sink_(sink.load(std::memory_order_relaxed)) {
    if (!sink_) return;
    op_ = op;
    detail_ = detail;
    detailLength_ = detailLength;
    outer_ = current.depth++ > 0;
    if (!outer_) {
      current.bytes = 0;
      start_ = std::chrono::steady_clock::now();
    }
  }
  Scope(const Scope&) = delete;
  Scope& operator=(const Scope&) = delete;
  // the crossing's name is often decoded from its own arguments after entry.
  void name(const char* detail, size_t detailLength) {
    detail_ = detail;
    detailLength_ = detailLength;
  }
  ~Scope() {
    if (!sink_) return;
    --current.depth;
    if (outer_) return;
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start_).count();
    const uint64_t bytes = current.bytes;
    current.bytes = 0;
    if (bytes > kSlowBytes || seconds > kSlowSeconds)
      sink_(op_, std::strlen(op_), detail_, detailLength_, bytes, seconds);
  }

 private:
  Sink sink_;
  const char* op_ = nullptr;
  const char* detail_ = nullptr;
  size_t detailLength_ = 0;
  bool outer_ = false;
  std::chrono::steady_clock::time_point start_{};
};

// times one string conversion that may run outside any crossing, reporting when it leaves scope.
class Conversion {
 public:
  explicit Conversion(const char* op, uint64_t bytes = 0)
      : op_(op),
        bytes_(bytes),
        listening_(listening()),
        nested_(listening_ && current.depth > 0) {
    if (listening_ && !nested_) start_ = std::chrono::steady_clock::now();
  }
  Conversion(const Conversion&) = delete;
  Conversion& operator=(const Conversion&) = delete;
  void setBytes(uint64_t bytes) { bytes_ = bytes; }
  ~Conversion() {
    if (!listening_) return;
    if (nested_) {
      current.bytes += bytes_;
      return;
    }
    count(op_, bytes_, std::chrono::duration<double>(std::chrono::steady_clock::now() - start_).count());
  }

 private:
  const char* op_;
  uint64_t bytes_;
  bool listening_;
  bool nested_;
  std::chrono::steady_clock::time_point start_{};
};

}  // namespace peach::bridge_watch
