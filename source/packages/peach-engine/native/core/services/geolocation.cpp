#include "geolocation.h"
namespace peach::services {
Reply Geolocation::set(Value fix) {
  custom_ = std::move(fix);
  const auto resolved = custom_;
  uint64_t last = 0;
  for (;;) {
    const Notify* next = nullptr;
    uint64_t id = 0;
    for (const auto& [key, notify] : watchers_) { const auto candidate = std::stoull(key); if (candidate > last) { next = &notify; id = candidate; break; } }
    if (!next) break;
    auto notify = *next;
    const auto error = notify(resolved);
    if (error) return {{}, error};
    last = id;
  }
  for (const auto& [key, pending] : pending_) { host_.cancel(pending.timer); pending.future.settle({resolved, {}}); }
  pending_.clear();
  return {status(), {}};
}
Future Geolocation::current() {
  if (custom_.truthy()) return Future::resolved(host_.scheduler, custom_);
  Future result(host_.scheduler);
  const auto id = std::to_string(nextRequest_++);
  auto self = shared_from_this();
  const auto timer = host_.arm(10000, [self, id, result] {
    self->pending_.erase(id);
    result.settle({{}, "location unavailable: no simulated fix set, matching a cleared iOS simulator location after requestLocation’s own timeout"});
  });
  pending_.set(id, {result, timer});
  return result;
}
std::pair<uint64_t, std::optional<std::string>> Geolocation::watch(Notify notify) {
  const auto id = nextWatch_++;
  watchers_.set(std::to_string(id), notify);
  return {id, custom_.truthy() ? notify(custom_) : std::nullopt};
}
}
