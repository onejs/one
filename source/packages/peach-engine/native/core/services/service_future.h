#ifndef PEACH_SERVICE_FUTURE_H_
#define PEACH_SERVICE_FUTURE_H_

#include "service_value.h"
#include <functional>
#include <atomic>
#include <memory>
#include <optional>
#include <utility>

namespace peach::services {
struct Reply {
  Value value;
  std::optional<std::string> error;
};

class Future {
  struct State {
    peach_service_scheduler scheduler;
    std::optional<Reply> reply;
    std::vector<std::function<void(const Reply&)>> listeners;
    uint64_t id;
  };
  std::shared_ptr<State> state_;
  static void scheduled(void* context) {
    auto callback = std::unique_ptr<std::function<void()>>(static_cast<std::function<void()>*>(context));
    (*callback)();
  }
  void dispatch(std::function<void(const Reply&)> callback) const {
    auto state = state_;
    auto job = new std::function<void()>([state, callback = std::move(callback)] { callback(*state->reply); });
    state->scheduler.schedule(state->scheduler.user, scheduled, job);
  }
 public:
  explicit Future(peach_service_scheduler scheduler) {
    static std::atomic<uint64_t> sequence{0};
    state_ = std::make_shared<State>(State{scheduler, {}, {}, sequence.fetch_add(1, std::memory_order_relaxed) + 1});
  }
  uint64_t id() const { return state_->id; }
  void settle(Reply reply) const {
    if (state_->reply) return;
    state_->reply = std::move(reply);
    auto listeners = std::move(state_->listeners);
    for (auto& listener : listeners) dispatch(std::move(listener));
  }
  void observe(std::function<void(const Reply&)> callback) const {
    if (state_->reply) dispatch(std::move(callback));
    else state_->listeners.push_back(std::move(callback));
  }
  Future then(std::function<Future(const Reply&)> callback) const {
    Future next(state_->scheduler);
    observe([callback = std::move(callback), next](const Reply& result) {
      callback(result).observe([next](const Reply& value) { next.settle(value); });
    });
    return next;
  }
  Future map(std::function<Reply(const Reply&)> callback) const {
    Future next(state_->scheduler);
    observe([callback = std::move(callback), next](const Reply& value) { next.settle(callback(value)); });
    return next;
  }
  static Future resolved(peach_service_scheduler scheduler, Value value = {}) {
    Future future(scheduler);
    future.settle({std::move(value), {}});
    return future;
  }
  static Future rejected(peach_service_scheduler scheduler, std::optional<std::string> error) {
    Future future(scheduler);
    future.settle({{}, std::move(error)});
    return future;
  }
  static Future all(peach_service_scheduler scheduler, std::vector<Future> futures) {
    Future result(scheduler);
    if (futures.empty()) { result.settle({Value::array(), {}}); return result; }
    struct All {
      Value values = Value::array();
      size_t pending;
    };
    auto all = std::make_shared<All>();
    all->pending = futures.size();
    all->values.items.resize(futures.size());
    for (size_t i = 0; i < futures.size(); ++i)
      futures[i].observe([all, result, i](const Reply& reply) {
        if (reply.error) { result.settle(reply); return; }
        all->values.items[i] = reply.value;
        if (--all->pending == 0) result.settle({std::move(all->values), {}});
      });
    return result;
  }
};
}

#endif
