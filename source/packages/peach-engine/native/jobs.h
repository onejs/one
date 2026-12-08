#pragma once

#include <cstddef>
#include <memory>

namespace peach_jobs {

namespace detail {
struct Group;
using RangeJob = void (*)(const void*, size_t, size_t);
void parallelFor(size_t count, size_t grain, const void* input, RangeJob job);
}

// each invocation owns the output for its half-open range; jobs cannot wait on the caller.
template <typename Job>
void parallel_for(size_t count, size_t grain, const Job& job) {
  detail::parallelFor(count, grain, std::addressof(job),
      [](const void* input, size_t first, size_t last) {
        (*static_cast<const Job*>(input))(first, last);
      });
}

// the submitting thread owns the group, and borrowed inputs live through wait.
class TaskGroup {
 public:
  TaskGroup() = default;
  ~TaskGroup();
  TaskGroup(const TaskGroup&) = delete;
  TaskGroup& operator=(const TaskGroup&) = delete;
  void run(const void* input, void (*job)(const void*));
  void wait();

 private:
  detail::Group* group_ = nullptr;
};

}  // namespace peach_jobs
