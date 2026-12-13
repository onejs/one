#include "PeachDispatcher.h"
#import <Foundation/Foundation.h>
#include <time.h>

namespace peach {
namespace {
constexpr uint64_t kAsyncDrainBudgetNs = 4'000'000ULL;
}

MainDispatcher::MainDispatcher(std::function<void(const char*)> report, std::function<void(bool)> wake)
  : report_(std::move(report)), wake_(std::move(wake)) {}
void MainDispatcher::runSync(std::function<void()>&& function) {
  if (NSThread.isMainThread) { function(); wake_(false); return; }
  __block std::exception_ptr error;
  dispatch_sync(dispatch_get_main_queue(), ^{
    try { function(); } catch (...) { error = std::current_exception(); }
    wake_(false);
  });
  if (error) std::rethrow_exception(error);
}
void MainDispatcher::scheduleDrainLocked() {
  if (scheduled_ || !open_) return;
  scheduled_ = true;
  std::weak_ptr<MainDispatcher> weak = shared_from_this();
  dispatch_async(dispatch_get_main_queue(), ^{
    auto owner = weak.lock();
    if (!owner) return;
    size_t ready;
    {
      std::lock_guard lock(owner->mutex_);
      if (!owner->open_ || owner->queue_.empty()) {
        owner->scheduled_ = false;
        return;
      }
      ready = owner->queue_.size();
    }
    // yield back to the main run loop between callbacks once a 4ms frame slice is spent.
    const uint64_t startedAt = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    for (size_t ran = 0; ran < ready; ++ran) {
      if (ran > 0 && clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - startedAt >= kAsyncDrainBudgetNs) break;
      std::function<void()> callback;
      {
        std::lock_guard lock(owner->mutex_);
        if (!owner->open_) return;
        callback = std::move(owner->queue_.front());
        owner->queue_.pop_front();
      }
      try { callback(); }
      catch (const std::exception& error) { owner->report_(error.what()); }
    }
    {
      std::lock_guard lock(owner->mutex_);
      if (!owner->open_) return;
      owner->scheduled_ = false;
      if (!owner->queue_.empty()) owner->scheduleDrainLocked();
    }
    owner->wake_(true);
  });
}
void MainDispatcher::runAsync(std::function<void()>&& function) {
  std::lock_guard lock(mutex_);
  if (!open_) return;
  queue_.push_back(std::move(function));
  scheduleDrainLocked();
}
bool MainDispatcher::drain() {
  std::deque<std::function<void()>> ready;
  {
    std::lock_guard lock(mutex_);
    if (!open_ || queue_.empty()) return false;
    ready.swap(queue_);
  }
  for (auto& callback : ready) {
    try { callback(); }
    catch (const std::exception& error) { report_(error.what()); }
  }
  wake_(true);
  return true;
}
void MainDispatcher::wake() { wake_(true); }
void MainDispatcher::close() {
  std::deque<std::function<void()>> discarded;
  {
    std::lock_guard lock(mutex_);
    open_ = false;
    scheduled_ = false;
    discarded.swap(queue_);
  }
}
}
