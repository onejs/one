#ifndef PEACH_FRAME_THREAD_H
#define PEACH_FRAME_THREAD_H

#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

namespace peach_core_gpu {

// hands recorded frames to the gpu while the thread that recorded them goes on, in order
class FrameThread {
 public:
  explicit FrameThread(std::function<void()> started) : thread_([this, started = std::move(started)] {
    started();
    for (std::vector<std::function<void()>> work;;) {
      {
        std::unique_lock lock(mutex_);
        busy_ = false;
        if (work_.empty()) idle_.notify_all();
        posted_.wait(lock, [this] { return stopping_ || !work_.empty(); });
        if (work_.empty()) return;
        busy_ = true;
        work.swap(work_);
      }
      for (const auto& step : work) step();
      work.clear();
    }
  }) {}

  ~FrameThread() {
    {
      const std::lock_guard lock(mutex_);
      stopping_ = true;
    }
    posted_.notify_one();
    thread_.join();
  }

  void run(std::function<void()> step) {
    {
      const std::lock_guard lock(mutex_);
      work_.push_back(std::move(step));
    }
    posted_.notify_one();
  }

  // returns once everything handed over is done
  void finish() {
    std::unique_lock lock(mutex_);
    idle_.wait(lock, [this] { return !busy_ && work_.empty(); });
  }

 private:
  std::mutex mutex_;
  std::condition_variable posted_, idle_;
  std::vector<std::function<void()>> work_;
  bool busy_ = false, stopping_ = false;
  std::thread thread_;
};

}  // namespace peach_core_gpu

#endif
