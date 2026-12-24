#pragma once

#include <condition_variable>
#include <functional>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

namespace peach::android {

// what the host thread hands the shader worker. a window draw takes the newest frame queued, so a vsync's
// frames are queued once its window has drawn: sooner, one could replace the frame that draw was to take
template <typename Node, typename Frame, typename Device>
class ShaderMailbox {
 public:
  // the host thread's, in a frame callback
  void submit(Node node, Frame frame) { submitted_.insert_or_assign(node, std::move(frame)); }

  bool hasSubmitted() const { return !submitted_.empty(); }

  // the host thread's, before the window draws, spent after the vsync. past half the refresh the next draw
  // can follow too soon for a frame drawn after this one, so the worker draws them while the window does
  void start(double spent, double refresh) {
    if (spent > refresh / 2) handOver(false);
  }

  // the host thread's, once the window has drawn
  void present() { handOver(true); }

  void remove(Node node) {
    submitted_.erase(node);
    post([&] { work_.frames.insert_or_assign(node, std::nullopt); });
  }

  void prepare(std::function<void(Device)> ready) {
    post([&] { work_.preparations.push_back(std::move(ready)); });
  }

  // runs release once no frame handed over before it is in use
  void retire(std::function<void()> release) {
    post([&] { work_.releases.push_back(std::move(release)); });
  }

  void stop() {
    post([this] { work_.stopping = true; });
  }

  // the worker's: waits for work and does it, false once the host has stopped it
  bool turn(auto& worker) {
    Work work;
    {
      std::unique_lock lock(mutex_);
      posted_.wait(lock, [this] { return hasWork_; });
      hasWork_ = false;
      work = std::exchange(work_, {});
    }
    if (work.stopping) {
      drawn_.clear();
      worker.discard();
    } else {
      serve(work, worker);
    }
    work.frames.clear();
    for (const auto& release : work.releases) release();
    return !work.stopping;
  }

 private:
  struct Work {
    // the newest frame of each node, none where its window went
    std::unordered_map<Node, std::optional<Frame>> frames;
    // the window is yet to draw for these frames, and has drawn for those handed over before
    bool windowDraws = false, windowDrew = false;
    std::vector<std::function<void(Device)>> preparations;
    std::vector<std::function<void()>> releases;
    bool stopping = false;
  };

  void handOver(bool windowDrew) {
    post([&] {
      for (auto& [node, frame] : submitted_) work_.frames.insert_or_assign(node, std::move(frame));
      work_.windowDraws = !windowDrew;
      work_.windowDrew |= windowDrew;
    });
    submitted_.clear();
  }

  void serve(Work& work, auto& worker) {
    if (work.windowDrew)
      for (const auto& [node, frame] : std::exchange(drawn_, {})) worker.queue(node, frame);
    if (!work.preparations.empty()) {
      const Device device = worker.device();
      for (const auto& ready : work.preparations) ready(device);
    }
    for (auto& [node, frame] : work.frames) {
      drawn_.erase(node);
      if (!frame) worker.remove(node);
      else if (!worker.draw(node, *frame)) continue;
      else if (work.windowDraws) drawn_.emplace(node, std::move(*frame));
      else worker.queue(node, *frame);
    }
  }

  void post(const auto& change) {
    {
      const std::lock_guard lock(mutex_);
      change();
      hasWork_ = true;
    }
    posted_.notify_one();
  }

  // the host thread's, until they are handed over
  std::unordered_map<Node, Frame> submitted_;
  // the worker's, until their window has drawn
  std::unordered_map<Node, Frame> drawn_;

  std::mutex mutex_;
  std::condition_variable posted_;
  Work work_;
  bool hasWork_ = false;
};
}
