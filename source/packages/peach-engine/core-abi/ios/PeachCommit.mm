#include "PeachCommit.h"
#include "../native/BridgeWatch.h"
#include "../native/JscApiLock.h"
#include "../core/bridge-commit.h"
#include <sys/mman.h>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace {
JSValueRef refuse(JSContextRef context, JSValueRef* exception, NSString* message) {
  JSStringRef value = JSStringCreateWithUTF8CString(message.UTF8String);
  *exception = JSValueMakeString(context, value);
  JSStringRelease(value);
  return JSValueMakeUndefined(context);
}
}

class PeachCommitStream {
 public:
  PeachCommitStream(peach_core* core, peach_surface surface) : core_(core), surface_(surface) {
    // reserved once and never moved: staged css text points into it until the commit lands
    void* reserved = mmap(nullptr, kMirrorBytes, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);
    mirror_ = reserved == MAP_FAILED ? nullptr : static_cast<uint8_t*>(reserved);
    worker_ = std::thread([this] { work(); });
  }
  ~PeachCommitStream() {
    settle();
    {
      std::lock_guard lock(mutex_);
      stopping_ = true;
    }
    wake_.notify_one();
    worker_.join();
    if (mirror_) munmap(mirror_, kMirrorBytes);
  }

  // rows [startRow, startRow + count) of the commit javascript is writing, and its payload so far
  void push(const uint32_t* words, size_t count, size_t startRow, const uint8_t* payload, size_t payloadLength) {
    if (!startRow) settle();
    if (startRow != rows_ || !mirror_ || payloadLength > kMirrorBytes ||
        payloadLength < mirrorLength_) {
      settle();
      return;
    }
    if (!commit_) {
      if (gOpen && gOpen != this) gOpen->settle();
      commit_ = std::make_unique<peach::BridgeCommit<peach::commit::ClosureHost>>(core_, surface_, false, &containers_, true);
      gOpen = this;
    }
    std::memcpy(mirror_ + mirrorLength_, payload + mirrorLength_, payloadLength - mirrorLength_);
    mirrorLength_ = payloadLength;
    const auto& piece = pieces_.emplace_back(std::make_unique<std::vector<uint32_t>>(
        words, words + count * peach::commit::stride));
    rows_ += count;
    {
      std::lock_guard lock(mutex_);
      chunks_.push_back({piece->data(), count, payloadLength});
    }
    wake_.notify_one();
  }

  bool open() const { return commit_ != nullptr; }

  // decodes the rest of a commit that streamed in and commits it; false when
  // the buffers are not the ones that streamed, so the caller decodes them itself
  template<class AllocateResult>
  bool finish(const uint32_t* words, size_t length, const uint8_t* payload, size_t byteLength,
              AllocateResult allocateResult, std::vector<peach::NativeContainerCommand>* containers,
              peach_status& status) {
    join();
    bool same = length >= rows_ * peach::commit::stride && byteLength >= mirrorLength_ &&
        byteLength <= kMirrorBytes && std::memcmp(mirror_, payload, mirrorLength_) == 0;
    const uint32_t* at = words;
    for (const auto& piece : pieces_) {
      if (!same) break;
      same = std::equal(piece->begin(), piece->end(), at);
      at += piece->size();
    }
    if (!same) {
      settle();
      return false;
    }
    std::memcpy(mirror_ + mirrorLength_, payload + mirrorLength_, byteLength - mirrorLength_);
    status = commit_->finish(words, length, mirror_, byteLength, allocateResult);
    if (containers) containers->swap(containers_);
    reset();
    return true;
  }

  void settle() {
    if (!commit_) return;
    join();
    commit_->abandon();
    reset();
  }

  static inline PeachCommitStream* gOpen = nullptr;

 private:
  static constexpr size_t kMirrorBytes = size_t(1) << 30;
  struct Chunk {
    const uint32_t* rows;
    size_t count, payloadLength;
  };

  void work() {
    std::unique_lock lock(mutex_);
    for (;;) {
      wake_.wait(lock, [&] { return stopping_ || !chunks_.empty(); });
      if (chunks_.empty()) return;
      const auto chunk = chunks_.front();
      busy_ = true;
      lock.unlock();
      // a commit stops streaming at its first row stage() cannot take; finish decodes the rest
      if (!stopped_) {
        stopped_ = commit_->stage(chunk.rows, chunk.count, mirror_, chunk.payloadLength) < chunk.count;
        commit_->commitStaged();
      }
      lock.lock();
      chunks_.pop_front();
      busy_ = false;
      if (chunks_.empty()) idle_.notify_all();
    }
  }
  void join() {
    std::unique_lock lock(mutex_);
    idle_.wait(lock, [&] { return chunks_.empty() && !busy_; });
  }
  void reset() {
    commit_.reset();
    pieces_.clear();
    containers_.clear();
    rows_ = 0;
    mirrorLength_ = 0;
    stopped_ = false;
    if (gOpen == this) gOpen = nullptr;
  }

  peach_core* core_;
  peach_surface surface_;
  std::unique_ptr<peach::BridgeCommit<peach::commit::ClosureHost>> commit_;
  std::vector<peach::NativeContainerCommand> containers_;
  // the rows that streamed, in the order they came; the worker reads each piece in place
  std::vector<std::unique_ptr<std::vector<uint32_t>>> pieces_;
  size_t rows_ = 0;
  uint8_t* mirror_ = nullptr;
  size_t mirrorLength_ = 0;
  bool stopped_ = false;
  std::mutex mutex_;
  std::condition_variable wake_, idle_;
  std::deque<Chunk> chunks_;
  bool busy_ = false, stopping_ = false;
  std::thread worker_;
};

PeachCommitStream* peachCommitStreamCreate(peach_core* core, peach_surface surface) {
  return new PeachCommitStream(core, surface);
}
void peachCommitStreamDestroy(PeachCommitStream* stream) { delete stream; }
void peachCommitStreamSettle() {
  if (PeachCommitStream::gOpen) PeachCommitStream::gOpen->settle();
}

JSValueRef peachApplyCommit(JSContextRef context, peach_core* core, peach_surface surface,
                            size_t count, const JSValueRef* args, JSValueRef* exception,
                            JSObjectRef bufferGuard,
                            PeachCommitContainer configure, PeachCommitObservation* observation,
                            PeachCommitStream* stream) {
  peach::JscApiLock lock(context);
  if (PeachCommitStream::gOpen && PeachCommitStream::gOpen != stream) peachCommitStreamSettle();
  const bool staging = count == 3 && JSValueToNumber(context, args[2], exception) == 0;
  if (*exception) return JSValueMakeUndefined(context);
  peach::jsc::CommitInput input;
  if ((count != 2 && count != 3) || !input.read(context, args, bufferGuard, exception)) {
    if (*exception) return JSValueMakeUndefined(context);
    return refuse(context, exception, @"a commit requires command and payload buffers");
  }
  const auto* words = input.words;
  const auto* bytes = input.bytes;
  const auto length = input.length, byteLength = input.byteLength;
  if (length % peach::commit::stride) return refuse(context, exception, @"invalid commit stride");
  peach::bridge_watch::count("__peachCommit", byteLength + length * sizeof(uint32_t));
  // zero result words hands down finished rows of a commit still being written,
  // as a view at their place in it
  if (staging) {
    if (stream && length)
      stream->push(words, length / peach::commit::stride,
                   input.commandOffset / (sizeof(uint32_t) * peach::commit::stride), bytes, byteLength);
    return JSValueMakeUndefined(context);
  }
  peach::jsc::CommitResult result;
  std::vector<peach::NativeContainerCommand> containers;
  const auto allocate = [&](size_t count) { return result.allocate(count); };
  peach_status status = PEACH_OK;
  if (!(stream && stream->open() &&
        stream->finish(words, length, bytes, byteLength, allocate, configure ? &containers : nullptr, status)))
    status = peach::applyBridgeCommit(core, surface, words, length, bytes, byteLength, allocate, false,
                                      configure ? &containers : nullptr, true);
  if (status != PEACH_OK) {
    char message[256]{};
    peach_core_last_error(core, message, sizeof message);
    return refuse(context, exception, [NSString stringWithFormat:@"commit: %s (%u)", message, status]);
  }
  if (observation && !observation->node && length >= peach::commit::stride && words[2]) {
    const char* property = nullptr;
    if (words[0] == peach::commit::text) property = "text";
    else if (words[0] == peach::commit::style) property = "style";
    else if (words[0] == peach::commit::cssElement) property = "css";
    else if (words[0] == peach::commit::accessibility) property = "accessibility";
    if (property) {
      observation->node = uint64_t(words[1]) | uint64_t(words[2]) << 32;
      observation->property = property;
    }
  }
  for (const auto& container : containers)
    configure(container.node, container.payload.data(), container.payload.size(), container.kindLength);
  return result.release(context, exception);
}
