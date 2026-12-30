#pragma once
#include <NitroModules/Dispatcher.hpp>
#include <deque>
#include <functional>
#include <mutex>

namespace peach {
class MainDispatcher final : public margelo::nitro::Dispatcher,
    public std::enable_shared_from_this<MainDispatcher> {
  std::mutex mutex_;
  std::deque<std::function<void()>> queue_;
  std::function<void(const char*)> report_;
  std::function<void(bool)> wake_;
  bool open_ = true;
  bool scheduled_ = false;
  void scheduleDrainLocked();
public:
  MainDispatcher(std::function<void(const char*)> report, std::function<void(bool)> wake);
  void runSync(std::function<void()>&& function) override;
  void runAsync(std::function<void()>&& function) override;
  bool drain();
  void wake();
  void close();
};
}
