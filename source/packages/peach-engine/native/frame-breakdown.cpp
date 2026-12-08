#include "frame-breakdown.h"

#include "core/host_now.h"

#include <atomic>
#include <vector>

namespace peach_measure {

namespace {
struct SpanRecord {
  int work = 0;
  double start_ms = 0.0;
  double end_ms = 0.0;
  std::string key;
};
std::atomic<bool> g_active{false};
std::atomic<uint32_t> g_submissions{0};
std::vector<SpanRecord> g_spans;
}  // namespace

void submitted() {
  if (!g_active.load(std::memory_order_relaxed)) return;
  g_submissions.fetch_add(1u, std::memory_order_relaxed);
}

double begin() {
  if (!g_active.load(std::memory_order_relaxed)) return -1.0;
  return peach::wallClockNow();
}

void end(int work, double start, const char* key) {
  if (start < 0.0 || !g_active.load(std::memory_order_relaxed)) return;
  g_spans.push_back(SpanRecord{work, start, peach::wallClockNow(), key ? key : ""});
}

}  // namespace peach_measure
