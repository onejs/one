// dawn compiles async pipelines on its platform's worker pool; chrome lends it its own pool, whose
// threads run at user-blocking priority. metal's compiler service takes each compile request's
// priority from the thread that sends it, so dawn's default pool (plain threads at default priority)
// left a cold launch's boot pipelines compiling at default priority, decaying under load, about three
// times slower than chrome's. posting each task to the user-initiated global queue matches chrome,
// and libdispatch sizes the pool to the mac. built with -fno-rtti, as dawn is.
#include <dawn/platform/DawnPlatform.h>
#include <dispatch/dispatch.h>

namespace {
struct DispatchEvent : dawn::platform::WaitableEvent {
  dispatch_group_t group = dispatch_group_create();
#if !defined(__has_feature) || !__has_feature(objc_arc)
  ~DispatchEvent() override { dispatch_release(group); }
#endif
  void Wait() override { dispatch_group_wait(group, DISPATCH_TIME_FOREVER); }
  bool IsComplete() override { return dispatch_group_wait(group, DISPATCH_TIME_NOW) == 0; }
};

struct DispatchPool : dawn::platform::WorkerTaskPool {
  std::unique_ptr<dawn::platform::WaitableEvent> PostWorkerTask(dawn::platform::PostWorkerTaskCallback cb, void* userdata) override {
    auto event = std::make_unique<DispatchEvent>();
    dispatch_group_async_f(event->group, dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), userdata, cb);
    return event;
  }
};

struct HostPlatform : dawn::platform::Platform {
  std::unique_ptr<dawn::platform::WorkerTaskPool> CreateWorkerTaskPool() override { return std::make_unique<DispatchPool>(); }
};
}  // namespace

dawn::platform::Platform* PeachDawnPlatform() {
  static HostPlatform* platform = new HostPlatform();
  return platform;
}
