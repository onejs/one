#include "jobs.h"

#include <algorithm>

#if defined(__APPLE__)
#include <dispatch/dispatch.h>
#elif !defined(__wasm__) || defined(__EMSCRIPTEN_PTHREADS__) || defined(PEACH_GUEST)
#define PEACH_JOB_POOL 1
#include <atomic>
#include <condition_variable>
#include <mutex>
#if defined(PEACH_GUEST)
extern "C" int peach_dispatch_start(void* context, void (*invoke)(void*));
#else
#include <deque>
#include <thread>
#if defined(__EMSCRIPTEN_PTHREADS__)
#include <cmath>
#include <cstdint>
#include <emscripten/emscripten.h>
#include <emscripten/threading.h>
#endif
#if !defined(_WIN32)
#include <pthread.h>
#endif
#endif
#endif

namespace peach_jobs {
namespace {

#if defined(__APPLE__) || defined(PEACH_JOB_POOL)
thread_local bool insideJob = false;
#else
bool insideJob = false;
#endif

struct JobScope {
  const bool previous = insideJob;
  JobScope() { insideJob = true; }
  ~JobScope() { insideJob = previous; }
};

using Job = void (*)(const void*);

#if defined(__APPLE__)
dispatch_queue_t frameQueue() {
  return dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0);
}
#endif

}  // namespace

namespace detail {

struct Group {
#if defined(__APPLE__)
  dispatch_group_t handle = dispatch_group_create();
  ~Group() { dispatch_release(handle); }
#elif defined(PEACH_JOB_POOL) && !defined(__EMSCRIPTEN_PTHREADS__)
#if defined(PEACH_GUEST)
  std::mutex mutex;
#endif
  size_t pending = 0;
  std::condition_variable done;
#endif
};

}  // namespace detail

namespace {

#if defined(PEACH_JOB_POOL)
struct Work {
  detail::Group* group;
  const void* input;
  Job job;
};

#if defined(__EMSCRIPTEN_PTHREADS__)
// the low bit belongs to host teardown. publication always advances by two.
constexpr uint32_t kStopping = 1;
std::atomic<uint32_t> poolWake{0};

class Pool {
  static constexpr unsigned kMaxWorkers = 2;
  enum : int32_t { kIdle, kQueued, kRunning };

  struct Slot {
    Work work{};
    std::atomic<int32_t> state{kIdle};

    bool claim() {
      int32_t expected = kQueued;
      return state.compare_exchange_strong(expected, kRunning, std::memory_order_acquire);
    }

    void execute() {
      const JobScope scope;
      work.job(work.input);
      state.store(kIdle, std::memory_order_release);
      emscripten_futex_wake(&state, 1);
    }

    void drain() {
      for (auto wake = poolWake.load(std::memory_order_acquire); !(wake & kStopping);
           wake = poolWake.load(std::memory_order_acquire)) {
        if (claim()) execute();
        else emscripten_futex_wait(&poolWake, wake, INFINITY);
      }
    }
  };

 public:
  void start(unsigned workers) {
    const auto limit = std::min(workers, kMaxWorkers);
    for (; size_ < limit; ++size_) {
      pthread_t thread;
      if (pthread_create(&thread, nullptr, [](void* slot) -> void* {
            static_cast<Slot*>(slot)->drain();
            return nullptr;
          }, &slots_[size_]) != 0) break;
      pthread_detach(thread);
    }
  }

  size_t size() const { return poolWake.load(std::memory_order_relaxed) & kStopping ? 0 : size_; }

  void submit(detail::Group& group, const void* input, Job job, size_t copies = 1) {
    const auto requested = copies;
    for (size_t i = 0; i < size_ && copies; ++i) {
      auto& slot = slots_[i];
      if (slot.state.load(std::memory_order_acquire) != kIdle) continue;
      slot.work = {&group, input, job};
      slot.state.store(kQueued, std::memory_order_release);
      --copies;
    }
    if (copies != requested) {
      poolWake.fetch_add(2, std::memory_order_release);
      emscripten_futex_wake(&poolWake, kMaxWorkers);
    }
    const JobScope scope;
    for (size_t i = 0; i < copies; ++i) job(input);
  }

  void wait(detail::Group& group) {
    for (size_t i = 0; i < size_; ++i) {
      auto& slot = slots_[i];
      if (slot.state.load(std::memory_order_acquire) == kIdle || slot.work.group != &group) continue;
      if (slot.claim()) slot.execute();
      while (slot.state.load(std::memory_order_acquire) != kIdle) {
        emscripten_futex_wait(&slot.state, kRunning, INFINITY);
      }
    }
  }

 private:
  Slot slots_[kMaxWorkers];
  size_t size_ = 0;
};
#elif defined(PEACH_GUEST)
// reuse the guest's dispatch workers, including across concurrent raster calls.
constexpr unsigned kGuestRasterWorkers = 7;
std::atomic<unsigned> guestRasterJobs{0};

class Pool {
 public:
  size_t size() const {
    const auto jobs = guestRasterJobs.load(std::memory_order_relaxed);
    return jobs < kGuestRasterWorkers ? kGuestRasterWorkers - jobs : 0;
  }

  void submit(detail::Group& group, const void* input, Job job, size_t copies = 1) {
    {
      std::lock_guard lock(group.mutex);
      group.pending += copies;
    }
    const auto run = [](void* data) {
      const auto work = std::unique_ptr<const Work>(static_cast<Work*>(data));
      const JobScope scope;
      work->job(work->input);
      guestRasterJobs.fetch_sub(1, std::memory_order_relaxed);
      auto& group = *work->group;
      std::lock_guard lock(group.mutex);
      if (--group.pending == 0) group.done.notify_one();
    };
    for (size_t i = 0; i < copies; ++i) {
      auto* work = new Work{&group, input, job};
      const auto jobs = guestRasterJobs.fetch_add(1, std::memory_order_relaxed);
      if (jobs >= kGuestRasterWorkers || peach_dispatch_start(work, run) != 0) run(work);
    }
  }

  void wait(detail::Group& group) {
    std::unique_lock lock(group.mutex);
    group.done.wait(lock, [&] { return group.pending == 0; });
  }
};
#else
class Pool {
  static constexpr unsigned kMaxWorkers = 7;

 public:
  Pool() {
    const unsigned cpus = std::thread::hardware_concurrency();
    const auto limit = std::min(cpus > 1 ? cpus - 1 : 0, kMaxWorkers);
    for (; size_ < limit; ++size_) {
#if defined(_WIN32)
      workers_[size_] = std::thread([this] { worker(); });
#else
      if (pthread_create(&workers_[size_], nullptr, [](void* pool) -> void* {
            static_cast<Pool*>(pool)->worker();
            return nullptr;
          }, this) != 0) break;
#endif
    }
  }

  ~Pool() {
    {
      std::lock_guard lock(mutex_);
      stopping_ = true;
    }
    ready_.notify_all();
    for (size_t i = 0; i < size_; ++i) {
#if defined(_WIN32)
      workers_[i].join();
#else
      pthread_join(workers_[i], nullptr);
#endif
    }
  }

  size_t size() const { return size_; }

  void submit(detail::Group& group, const void* input, Job job, size_t copies = 1) {
    {
      std::lock_guard lock(mutex_);
      group.pending += copies;
      for (size_t i = 0; i < copies; ++i) queue_.push_back({&group, input, job});
    }
    if (copies == 1) ready_.notify_one();
    else ready_.notify_all();
  }

  void wait(detail::Group& group) {
    std::unique_lock lock(mutex_);
    while (group.pending) {
      const auto next = std::find_if(queue_.begin(), queue_.end(),
          [&](const Work& work) { return work.group == &group; });
      if (next == queue_.end()) {
        group.done.wait(lock, [&] { return group.pending == 0; });
        break;
      }
      const Work work = *next;
      queue_.erase(next);
      execute(lock, work);
    }
  }

 private:
  void execute(std::unique_lock<std::mutex>& lock, const Work& work) {
    lock.unlock();
    {
      const JobScope scope;
      work.job(work.input);
    }
    lock.lock();
    if (--work.group->pending == 0) work.group->done.notify_one();
  }

  void worker() {
    std::unique_lock lock(mutex_);
    for (;;) {
      ready_.wait(lock, [&] { return stopping_ || !queue_.empty(); });
      if (stopping_ && queue_.empty()) return;
      const Work work = queue_.front();
      queue_.pop_front();
      execute(lock, work);
    }
  }

  std::mutex mutex_;
  std::condition_variable ready_;
  std::deque<Work> queue_;
#if defined(_WIN32)
  std::thread workers_[kMaxWorkers];
#else
  pthread_t workers_[kMaxWorkers];
#endif
  size_t size_ = 0;
  bool stopping_ = false;
};
#endif

Pool& pool() {
  static Pool instance;
  return instance;
}

#ifdef __EMSCRIPTEN__
#ifdef __EMSCRIPTEN_PTHREADS__
EM_JS(void, schedulePoolStartup, (const void* wake, uintptr_t start), {
  const workers = Module['peachJobWorkers'];
  if (!workers) return;
  const word = new Int32Array(HEAP32.buffer, wake, 1);
  Promise.all([Module['pthreadPoolReady'], Module['peachRegisterJobPool'](word)])
    .then(() => getWasmTableEntry(start)(workers));
});

__attribute__((constructor)) void warmPool() {
  const auto start = +[](unsigned workers) { pool().start(workers); };
  schedulePoolStartup(&poolWake, reinterpret_cast<uintptr_t>(start));
}
#endif
#endif
#endif

}  // namespace

void detail::parallelFor(size_t count, size_t grain, const void* input, RangeJob job) {
  if (!count) return;
  grain = std::max(grain, size_t{1});
  const bool nested = insideJob;
  const JobScope scope;
#if defined(__APPLE__) || defined(PEACH_JOB_POOL)
  const size_t chunks = 1 + (count - 1) / grain;
  if (!nested && chunks > 1) {
    struct Batch {
      size_t count;
      size_t grain;
      const void* input;
      RangeJob job;
#if defined(PEACH_JOB_POOL)
      mutable std::atomic<size_t> next{0};
#endif
      void run(size_t chunk) const {
        const auto first = chunk * grain;
        job(input, first, first + std::min(grain, count - first));
      }
    } batch{count, grain, input, job};
#if defined(__APPLE__)
    dispatch_apply_f(chunks, frameQueue(), &batch, [](void* data, size_t chunk) {
      const JobScope workerScope;
      static_cast<const Batch*>(data)->run(chunk);
    });
#else
    const size_t workers = std::min(pool().size(), chunks - 1);
    if (!workers) {
      job(input, 0, count);
      return;
    }
    Group group;
    const auto drain = [](const void* data) {
      const auto& batch = *static_cast<const Batch*>(data);
      const auto chunks = 1 + (batch.count - 1) / batch.grain;
      for (size_t i = batch.next.fetch_add(1, std::memory_order_relaxed); i < chunks;
           i = batch.next.fetch_add(1, std::memory_order_relaxed)) batch.run(i);
    };
    pool().submit(group, &batch, drain, workers);
    drain(&batch);
    pool().wait(group);
#endif
    return;
  }
#else
  (void)nested;
#endif
  job(input, 0, count);
}

TaskGroup::~TaskGroup() {
  wait();
  delete group_;
}

void TaskGroup::run(const void* input, Job job) {
#if defined(__APPLE__) || defined(PEACH_JOB_POOL)
  if (!insideJob) {
#if defined(__APPLE__)
    if (!group_) group_ = new detail::Group;
    struct Task { const void* input; Job job; };
    dispatch_group_async_f(group_->handle, frameQueue(), new Task{input, job}, [](void* data) {
      const std::unique_ptr<const Task> task(static_cast<Task*>(data));
      const JobScope scope;
      task->job(task->input);
    });
    return;
#else
    if (pool().size()) {
      if (!group_) group_ = new detail::Group;
      pool().submit(*group_, input, job);
      return;
    }
#endif
  }
#endif
  const JobScope scope;
  job(input);
}

void TaskGroup::wait() {
#if defined(__APPLE__)
  if (group_) dispatch_group_wait(group_->handle, DISPATCH_TIME_FOREVER);
#elif defined(PEACH_JOB_POOL)
  if (group_) pool().wait(*group_);
#endif
}

}  // namespace peach_jobs
