#pragma once
#include <dispatch/dispatch.h>
#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <mach-o/loader.h>
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <objc/runtime.h>
#include <pthread.h>
#include <ptrauth.h>
#include <cxxabi.h>
#include <deque>
#include <unistd.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// samples the main thread's frame-pointer stack while a run loop turn is busy and
// names each frame on the device: dladdr for exported and unstripped symbols, the
// objective-c method tables for system frameworks whose local symbols are stripped,
// and the offset of the enclosing function start for anything else so atos can
// resolve it against the dSYM.
namespace peach_native_sampler {

constexpr size_t kMaxFrames = 48;

struct Stack {
  uint32_t count = 0;
  uint32_t depth = 0;
  uintptr_t pcs[kMaxFrames]{};
};

using Stacks = std::unordered_map<uint64_t, Stack>;

inline uintptr_t stripReturn(uintptr_t pc) {
  return uintptr_t(ptrauth_strip(reinterpret_cast<void*>(pc), ptrauth_key_return_address));
}

struct FrameRecord {
  uintptr_t next, returnAddress;
};

// mach suspends the owner of these frame records; tsan cannot observe that suspension.
[[clang::no_sanitize("thread")]] inline FrameRecord suspendedFrame(uintptr_t address) {
  const auto* record = reinterpret_cast<const uintptr_t*>(address);
  return {record[0], record[1]};
}

// a deep stack keeps its last frames too: they name the engine pass that led into framework code.
constexpr size_t kRootFrames = 16;

// walks a suspended thread's frame records. nothing here may allocate or lock: the target may hold either.
inline uint32_t walkSuspended(thread_t target, uintptr_t stackTop, uintptr_t* pcs) {
  arm_thread_state64_t state{};
  mach_msg_type_number_t count = ARM_THREAD_STATE64_COUNT;
  if (thread_get_state(target, ARM_THREAD_STATE64, reinterpret_cast<thread_state_t>(&state), &count) !=
      KERN_SUCCESS)
    return 0;
  constexpr size_t head = kMaxFrames - kRootFrames;
  size_t depth = 0;
  // past kMaxFrames the last kRootFrames slots form a ring of the newest frames.
  const auto push = [&](uintptr_t pc) {
    pcs[depth < head ? depth : head + (depth - head) % kRootFrames] = pc;
    ++depth;
  };
  push(stripReturn(arm_thread_state64_get_pc(state)));
  const uintptr_t lr = stripReturn(arm_thread_state64_get_lr(state));
  const uintptr_t sp = arm_thread_state64_get_sp(state);
  uintptr_t fp = arm_thread_state64_get_fp(state);
  bool first = true;
  while (fp >= sp && fp + 16 <= stackTop && !(fp & 15)) {
    const auto [next, returnAddress] = suspendedFrame(fp);
    const uintptr_t ret = stripReturn(returnAddress);
    if (!ret) break;
    // a leaf without a frame record leaves its caller only in lr.
    if (first && lr && lr != ret) push(lr);
    first = false;
    push(ret);
    if (next <= fp) break;
    fp = next;
  }
  if (depth <= kMaxFrames) return uint32_t(depth);
  std::rotate(pcs + head, pcs + head + (depth - head) % kRootFrames, pcs + kMaxFrames);
  return uint32_t(kMaxFrames);
}

inline uint64_t threadCpuUs(thread_t thread) {
  thread_basic_info_data_t info{};
  mach_msg_type_number_t count = THREAD_BASIC_INFO_COUNT;
  if (thread_info(thread, THREAD_BASIC_INFO, thread_info_t(&info), &count) != KERN_SUCCESS) return 0;
  return uint64_t(info.user_time.seconds + info.system_time.seconds) * 1000000ull +
         uint64_t(info.user_time.microseconds + info.system_time.microseconds);
}

// takes one main thread backtrace when a single run loop turn is still busy at the threshold.
// a fast turn costs at most one wakeup of this thread and never suspends the main thread.
class StallWatch {
public:
  // called on the main thread, which it watches
  // attributed, when given, is true while the main thread is inside a named phase; the watch
  // keeps a second backtrace drawn only from the turn's unattributed time.
  void start(double thresholdSec, const std::atomic<bool>* attributed = nullptr) {
    std::lock_guard<std::mutex> guard(lifecycle_);
    if (running_.load()) return;
    attributed_ = attributed;
    busy_.store(false);
    pthread_t main = pthread_self();
    target_ = pthread_mach_thread_np(main);
    stackTop_ = uintptr_t(pthread_get_stackaddr_np(main));
    mach_timebase_info_data_t timebase{};
    mach_timebase_info(&timebase);
    thresholdTicks_ = uint64_t(thresholdSec * 1e9 * timebase.denom / timebase.numer);
    tickSec_ = 1e-9 * timebase.numer / timebase.denom;
    if (!wake_) wake_ = dispatch_semaphore_create(0);
    running_.store(true);
    pthread_attr_t attributes;
    pthread_attr_init(&attributes);
    pthread_attr_set_qos_class_np(&attributes, QOS_CLASS_USER_INTERACTIVE, 0);
    if (pthread_create(&thread_, &attributes, &StallWatch::entry, this) != 0) running_.store(false);
    pthread_attr_destroy(&attributes);
  }

  void stop() {
    std::lock_guard<std::mutex> guard(lifecycle_);
    if (!running_.exchange(false)) return;
    dispatch_semaphore_signal(wake_);
    pthread_join(thread_, nullptr);
  }

  // called on the main thread at the start and end of each run loop turn
  void setBusy(bool busy) {
    if (busy) {
      startTicks_.store(mach_absolute_time(), std::memory_order_relaxed);
      turn_.store(turn_.load(std::memory_order_relaxed) + 1, std::memory_order_release);
      busy_.store(true, std::memory_order_seq_cst);
      if (waiting_.load(std::memory_order_seq_cst) && waiting_.exchange(false, std::memory_order_acq_rel))
        dispatch_semaphore_signal(wake_);
    } else {
      busy_.store(false, std::memory_order_release);
    }
  }

  // called on the main thread after a turn ends: the backtrace taken during that turn, if any.
  uint32_t take(uintptr_t* pcs) {
    if (captured_.load(std::memory_order_acquire) != turn_.load(std::memory_order_relaxed)) return 0;
    std::memcpy(pcs, pcs_, depth_ * sizeof(uintptr_t));
    return depth_;
  }

  // called on the main thread after a turn ends: a backtrace from the turn's unattributed time, if any.
  uint32_t takeUnattributed(uintptr_t* pcs) {
    if (otherCaptured_.load(std::memory_order_acquire) != turn_.load(std::memory_order_relaxed)) return 0;
    std::memcpy(pcs, otherPcs_, otherDepth_ * sizeof(uintptr_t));
    return otherDepth_;
  }

  // called on the main thread after a turn ends: the share of the turn past the threshold the
  // main thread spent on a cpu, or -1 when the turn ended before the threshold. a stall the
  // thread spent blocked, preempted or suspended scores near 0 whatever its backtrace shows.
  double cpuShare() {
    if (cpuTurn_.load(std::memory_order_acquire) != turn_.load(std::memory_order_relaxed)) return -1;
    const double wall = double(mach_absolute_time() - cpuTicks_) * tickSec_;
    return wall > 0 ? std::clamp(double(threadCpuUs(target_) - cpuUs_) * 1e-6 / wall, 0.0, 1.0) : -1;
  }

  uint64_t captures() const { return captures_.load(std::memory_order_relaxed); }

private:
  static void* entry(void* self) {
    pthread_setname_np("one.profiler.stall-watch");
    static_cast<StallWatch*>(self)->run();
    return nullptr;
  }

  bool pending(uint64_t handled) const { return busy_.load() && turn_.load() != handled; }

  void run() {
    uint64_t handled = 0;
    while (running_.load()) {
      if (!pending(handled)) {
        waiting_.store(true, std::memory_order_seq_cst);
        if (!pending(handled)) dispatch_semaphore_wait(wake_, DISPATCH_TIME_FOREVER);
        waiting_.store(false, std::memory_order_relaxed);
        continue;
      }
      const uint64_t turn = turn_.load(std::memory_order_acquire);
      handled = turn;
      // reservoir sampling keeps one time-weighted stack across the whole stall.
      uint64_t deadline = startTicks_.load(std::memory_order_relaxed);
      uint32_t unattributedTicks = 0;
      for (uint32_t n = 1;; ++n) {
        deadline += thresholdTicks_;
        mach_wait_until(deadline);
        if (!running_.load() || turn_.load(std::memory_order_acquire) != turn || !busy_.load(std::memory_order_acquire))
          break;
        if (n == 1) {
          cpuTicks_ = deadline;
          cpuUs_ = threadCpuUs(target_);
          cpuTurn_.store(turn, std::memory_order_release);
        }
        const bool unattributed = attributed_ && !attributed_->load(std::memory_order_relaxed);
        // drawn before suspending: arc4random takes a process lock the suspended main thread may hold.
        const bool pickAny = arc4random_uniform(n) == 0;
        const bool pickOther = unattributed && arc4random_uniform(++unattributedTicks) == 0;
        if (!pickAny && !pickOther) continue;
        if (thread_suspend(target_) != KERN_SUCCESS) break;
        // the main thread cannot end its turn while suspended, so the check and the copy agree.
        const bool stalled = turn_.load(std::memory_order_relaxed) == turn && busy_.load(std::memory_order_relaxed);
        if (stalled) {
          uintptr_t pcs[kMaxFrames];
          const uint32_t depth = walkSuspended(target_, stackTop_, pcs);
          if (pickAny) {
            std::memcpy(pcs_, pcs, depth * sizeof(uintptr_t));
            depth_ = depth;
            captured_.store(turn, std::memory_order_release);
          }
          if (pickOther && !attributed_->load(std::memory_order_relaxed)) {
            std::memcpy(otherPcs_, pcs, depth * sizeof(uintptr_t));
            otherDepth_ = depth;
            otherCaptured_.store(turn, std::memory_order_release);
          }
        }
        thread_resume(target_);
        if (!stalled) break;
        if (n == 1) captures_.fetch_add(1, std::memory_order_relaxed);
      }
    }
  }

  std::mutex lifecycle_;
  std::atomic<bool> running_{false};
  std::atomic<bool> busy_{false};
  std::atomic<bool> waiting_{false};
  std::atomic<uint64_t> turn_{0};
  std::atomic<uint64_t> startTicks_{0};
  std::atomic<uint64_t> captured_{0};
  std::atomic<uint64_t> otherCaptured_{0};
  std::atomic<uint64_t> captures_{0};
  std::atomic<uint64_t> cpuTurn_{0};
  uint64_t cpuTicks_ = 0;
  uint64_t cpuUs_ = 0;
  double tickSec_ = 0;
  uint64_t thresholdTicks_ = 0;
  dispatch_semaphore_t wake_ = nullptr;
  pthread_t thread_{};
  thread_t target_ = MACH_PORT_NULL;
  uintptr_t stackTop_ = 0;
  uint32_t depth_ = 0;
  uintptr_t pcs_[kMaxFrames]{};
  const std::atomic<bool>* attributed_ = nullptr;
  uint32_t otherDepth_ = 0;
  uintptr_t otherPcs_[kMaxFrames]{};
};

class Sampler {
public:
  // called on the main thread, which it samples
  void start(uint32_t intervalUs) {
    std::lock_guard<std::mutex> guard(lifecycle_);
    if (running_.load()) return;
    pthread_t main = pthread_self();
    target_ = pthread_mach_thread_np(main);
    stackTop_ = uintptr_t(pthread_get_stackaddr_np(main));
    mach_timebase_info_data_t timebase{};
    mach_timebase_info(&timebase);
    intervalTicks_ = std::max<uint64_t>(1, uint64_t(intervalUs) * 1000ull * timebase.denom / timebase.numer);
    if (!wake_) wake_ = dispatch_semaphore_create(0);
    running_.store(true);
    pthread_attr_t attributes;
    pthread_attr_init(&attributes);
    pthread_attr_set_qos_class_np(&attributes, QOS_CLASS_USER_INTERACTIVE, 0);
    if (pthread_create(&thread_, &attributes, &Sampler::entry, this) != 0) running_.store(false);
    pthread_attr_destroy(&attributes);
  }

  void stop() {
    std::lock_guard<std::mutex> guard(lifecycle_);
    if (!running_.exchange(false)) return;
    dispatch_semaphore_signal(wake_);
    pthread_join(thread_, nullptr);
  }

  // called on the main thread at the start and end of each run loop turn
  void setBusy(bool busy) {
    busy_.store(busy, std::memory_order_relaxed);
    if (busy && waiting_.exchange(false)) dispatch_semaphore_signal(wake_);
  }

  Stacks drain() {
    std::lock_guard<std::mutex> guard(stacksLock_);
    Stacks result;
    result.swap(stacks_);
    return result;
  }

private:
  static void* entry(void* self) {
    pthread_setname_np("one.profiler.native-sampler");
    static_cast<Sampler*>(self)->run();
    return nullptr;
  }

  void run() {
    uint64_t nextTick = mach_absolute_time() + intervalTicks_;
    while (running_.load()) {
      if (!busy_.load(std::memory_order_relaxed)) {
        waiting_.store(true);
        if (!busy_.load(std::memory_order_relaxed)) dispatch_semaphore_wait(wake_, DISPATCH_TIME_FOREVER);
        waiting_.store(false);
        continue;
      }
      // keep a steady phase grid across wakeups so short run-loop turns are sampled proportionally to duration
      const uint64_t now = mach_absolute_time();
      if (now >= nextTick) nextTick += ((now - nextTick) / intervalTicks_ + 1) * intervalTicks_;
      mach_wait_until(nextTick);
      nextTick += intervalTicks_;
      if (!running_.load() || !busy_.load(std::memory_order_relaxed)) continue;
      sample();
    }
  }

  void sample() {
    uintptr_t pcs[kMaxFrames];
    if (thread_suspend(target_) != KERN_SUCCESS) return;
    const uint32_t depth = walkSuspended(target_, stackTop_, pcs);
    thread_resume(target_);
    if (!depth) return;
    uint64_t hash = 1469598103934665603ull;
    for (uint32_t i = 0; i < depth; ++i) hash = (hash ^ pcs[i]) * 1099511628211ull;
    std::lock_guard<std::mutex> guard(stacksLock_);
    auto& stack = stacks_[hash];
    if (!stack.count) {
      stack.depth = depth;
      std::memcpy(stack.pcs, pcs, depth * sizeof(uintptr_t));
    }
    ++stack.count;
  }

  std::mutex lifecycle_;
  std::mutex stacksLock_;
  std::atomic<bool> running_{false};
  std::atomic<bool> busy_{false};
  std::atomic<bool> waiting_{false};
  dispatch_semaphore_t wake_ = nullptr;
  pthread_t thread_{};
  thread_t target_ = MACH_PORT_NULL;
  uintptr_t stackTop_ = 0;
  uint64_t intervalTicks_ = 1;
  Stacks stacks_;
};

struct Entry {
  std::string name;
  uint64_t samples = 0;
};

struct Summary {
  uint64_t samples = 0;
  std::vector<Entry> self;
  std::vector<Entry> inclusive;
  std::vector<Entry> stacks;
};

// names program counters while keeping only resolved frame strings in memory; per-image
// LC_FUNCTION_STARTS and ObjC method scans are transient so diagnostics reports never retain
// megabytes of framework method tables.
class Symbolizer {
public:
  const std::string& name(uintptr_t pc, bool returnAddress) {
    // a return address points after its call, which can be the next function's first byte.
    const uintptr_t lookup = returnAddress ? pc - 1 : pc;
    auto cached = cache_.find(lookup);
    if (cached != cache_.end()) return names_[cached->second];
    resolveBatch(&lookup, 1);
    return names_[cache_.at(lookup)];
  }

  void resolveBatch(const uintptr_t* lookups, size_t count) {
    struct Pending {
      uintptr_t pc = 0;
      uintptr_t symbolStart = 0;
      const char* sname = nullptr;
      uintptr_t start = 0;
      uintptr_t bestMethodStart = 0;
      const char* bestClass = nullptr;
      const char* bestSel = nullptr;
      bool bestMeta = false;
      bool resolved = false;
    };
    struct ImageGroup {
      const char* fname = nullptr;
      std::string image;
      uintptr_t base = 0;
      std::vector<Pending> items;
    };
    std::unordered_map<const void*, ImageGroup> groups;
    std::unordered_set<uintptr_t> queued;
    for (size_t i = 0; i < count; ++i) {
      const uintptr_t pc = lookups[i];
      if (cache_.contains(pc) || !queued.insert(pc).second) continue;
      Dl_info info{};
      // jit code and other anonymous memory have no image; they count as one bucket.
      if (!dladdr(reinterpret_cast<void*>(pc), &info) || !info.dli_fname) {
        intern(pc, "?`no image");
        continue;
      }
      auto& group = groups[info.dli_fbase];
      if (!group.fname) {
        group.fname = info.dli_fname;
        const char* slash = std::strrchr(info.dli_fname, '/');
        group.image = slash ? slash + 1 : info.dli_fname;
        group.base = uintptr_t(info.dli_fbase);
      }
      // the shared cache answers dladdr for its stripped locals with this placeholder.
      const bool named = info.dli_sname && std::strcmp(info.dli_sname, "<redacted>");
      group.items.push_back(Pending{
        pc,
        named ? strip(uintptr_t(info.dli_saddr)) : 0,
        named ? info.dli_sname : nullptr,
      });
    }
    for (auto& [fbase, group] : groups) {
      const ImageLayout layout = readImageLayout(fbase);
      const auto& starts = layout.starts;
      std::unordered_map<uintptr_t, std::string> matchedByStart;
      std::vector<Pending*> fallbackItems;
      size_t unresolvedExact = 0;
      for (auto& item : group.items) {
        // bun aot code lives in __TEXT,__bun past LC_FUNCTION_STARTS; preserve exact pc offset
        // so symbolicate-aot / AppImageSymbols resolves the compiled function instead of snapping
        // to the last template function in __jsc_wasm.
        if (layout.bunStart && item.pc >= layout.bunStart && item.pc < layout.bunEnd) {
          intern(item.pc, formatFrame(group.image, hexOffset(item.pc - group.base)));
          item.resolved = true;
          continue;
        }
        auto next = std::upper_bound(starts.begin(), starts.end(), item.pc);
        item.start = next != starts.begin() ? *std::prev(next) : 0;
        if (next == starts.end() && layout.startsSectionEnd && item.pc >= layout.startsSectionEnd) {
          item.start = 0;
        }
        if (item.start && item.symbolStart && item.start == item.symbolStart) {
          intern(item.pc, formatFrame(group.image, demangle(item.sname)));
          item.resolved = true;
          continue;
        }
        if (item.start) {
          if (matchedByStart.emplace(item.start, std::string{}).second) ++unresolvedExact;
        } else if (starts.empty()) {
          // only fall back to scanning ObjC methods when the image lacks LC_FUNCTION_STARTS;
          // otherwise an address outside __text is a stub, not an ObjC IMP, and a non-empty
          // fallback list would force a full scan of every class in UIKitCore.
          fallbackItems.push_back(&item);
        }
      }
      if ((unresolvedExact || !fallbackItems.empty()) && !noObjCImages_.contains(fbase)) {
        unsigned int classCount = 0;
        if (const char** classes = objc_copyClassNamesForImage(group.fname, &classCount)) {
          if (classCount == 0) noObjCImages_.insert(fbase);
          for (unsigned int i = 0; i < classCount && (unresolvedExact || !fallbackItems.empty()); ++i) {
            Class cls = objc_lookUpClass(classes[i]);
            if (!cls) continue;
            for (int meta = 0; meta < 2 && (unresolvedExact || !fallbackItems.empty()); ++meta) {
              Class owner = meta ? object_getClass(cls) : cls;
              unsigned int methodCount = 0;
              Method* list = class_copyMethodList(owner, &methodCount);
              for (unsigned int m = 0; m < methodCount; ++m) {
                const uintptr_t imp = strip(uintptr_t(method_getImplementation(list[m])));
                if (unresolvedExact) {
                  auto found = matchedByStart.find(imp);
                  if (found != matchedByStart.end() && found->second.empty()) {
                    found->second = std::string(meta ? "+[" : "-[") + classes[i] + " " +
                      sel_getName(method_getName(list[m])) + "]";
                    --unresolvedExact;
                  }
                }
                if (!fallbackItems.empty() && imp >= group.base) {
                  for (Pending* item : fallbackItems) {
                    if (imp <= item->pc && imp > item->bestMethodStart) {
                      item->bestMethodStart = imp;
                      item->bestClass = classes[i];
                      item->bestSel = sel_getName(method_getName(list[m]));
                      item->bestMeta = meta != 0;
                    }
                  }
                }
              }
              std::free(list);
            }
          }
          std::free(classes);
        } else {
          noObjCImages_.insert(fbase);
        }
      }
      for (const auto& item : group.items) {
        if (item.resolved) continue;
        std::string symbol;
        if (item.start) {
          auto found = matchedByStart.find(item.start);
          if (found != matchedByStart.end() && !found->second.empty()) symbol = found->second;
          else symbol = hexOffset(item.start - group.base);
        } else if (item.bestMethodStart && item.bestMethodStart >= item.symbolStart) {
          symbol = std::string(item.bestMeta ? "+[" : "-[") + item.bestClass + " " + item.bestSel + "]";
        } else if (item.symbolStart) {
          symbol = demangle(item.sname);
        } else {
          symbol = hexOffset(item.pc - group.base);
        }
        intern(item.pc, formatFrame(group.image, std::move(symbol)));
      }
    }
  }

private:
  void intern(uintptr_t lookup, std::string text) {
    auto [entry, added] = index_.emplace(text, uint32_t(names_.size()));
    if (added) names_.push_back(std::move(text));
    cache_.emplace(lookup, entry->second);
  }

  static std::string hexOffset(uintptr_t offset) {
    char text[32];
    std::snprintf(text, sizeof(text), "0x%lx", static_cast<unsigned long>(offset));
    return text;
  }

  static std::string formatFrame(const std::string& image, std::string symbol) {
    if (symbol.size() > 160) symbol = symbol.substr(0, 157) + "...";
    return image + "`" + symbol;
  }

  static std::string demangle(const char* symbol) {
    if (symbol[0] == '_' && symbol[1] == 'Z') {
      int status = 0;
      char* plain = abi::__cxa_demangle(symbol, nullptr, nullptr, &status);
      if (plain) {
        std::string result = status == 0 ? plain : symbol;
        std::free(plain);
        return result;
      }
    }
    return symbol;
  }

  static uintptr_t strip(uintptr_t pointer) {
    return uintptr_t(ptrauth_strip(reinterpret_cast<void*>(pointer), ptrauth_key_function_pointer));
  }

  struct ImageLayout {
    std::vector<uintptr_t> starts;
    uintptr_t bunStart = 0;
    uintptr_t bunEnd = 0;
    uintptr_t startsSectionEnd = 0;
  };

  // LC_FUNCTION_STARTS survives stripping, so it bounds every function even where no symbol does.
  // also locate __TEXT,__bun and the end of the last section covered by LC_FUNCTION_STARTS so
  // compiled AoT PCs and stubs never snap backward onto the last template function.
  static ImageLayout readImageLayout(const void* base) {
    ImageLayout layout;
    const auto* header = static_cast<const mach_header_64*>(base);
    const auto* command = reinterpret_cast<const load_command*>(header + 1);
    uintptr_t textVm = 0, linkVm = 0, linkSize = 0, linkOffset = 0;
    const segment_command_64* textSegment = nullptr;
    const linkedit_data_command* table = nullptr;
    for (uint32_t i = 0; i < header->ncmds; ++i) {
      if (command->cmd == LC_SEGMENT_64) {
        const auto* segment = reinterpret_cast<const segment_command_64*>(command);
        if (!std::strcmp(segment->segname, SEG_TEXT)) {
          textVm = segment->vmaddr;
          textSegment = segment;
        }
        if (!std::strcmp(segment->segname, SEG_LINKEDIT)) {
          linkVm = segment->vmaddr;
          linkSize = segment->vmsize;
          linkOffset = segment->fileoff;
        }
      } else if (command->cmd == LC_FUNCTION_STARTS) {
        table = reinterpret_cast<const linkedit_data_command*>(command);
      }
      command = reinterpret_cast<const load_command*>(reinterpret_cast<const uint8_t*>(command) + command->cmdsize);
    }
    const uintptr_t slide = textSegment ? uintptr_t(base) - textVm : 0;
    if (table && table->datasize && linkVm && table->dataoff >= linkOffset &&
        table->dataoff - linkOffset + table->datasize <= linkSize) {
      const auto* data = reinterpret_cast<const uint8_t*>(slide + linkVm + table->dataoff - linkOffset);
      const uint8_t* end = data + table->datasize;
      uintptr_t address = uintptr_t(base);
      while (data < end) {
        uintptr_t delta = 0;
        for (unsigned shift = 0; data < end; shift += 7) {
          const uint8_t byte = *data++;
          delta |= uintptr_t(byte & 0x7f) << shift;
          if (!(byte & 0x80)) break;
        }
        if (!delta) break;
        address += delta;
        layout.starts.push_back(address);
      }
    }
    if (textSegment) {
      const auto* sections = reinterpret_cast<const section_64*>(textSegment + 1);
      const uintptr_t lastStart = layout.starts.empty() ? 0 : layout.starts.back();
      for (uint32_t s = 0; s < textSegment->nsects; ++s) {
        const uintptr_t secStart = slide + sections[s].addr;
        const uintptr_t secEnd = secStart + sections[s].size;
        if (std::strncmp(sections[s].sectname, "__bun", 16) == 0) {
          layout.bunStart = secStart;
          layout.bunEnd = secEnd;
        }
        if (lastStart && lastStart >= secStart && lastStart < secEnd) {
          layout.startsSectionEnd = secEnd;
        }
      }
    }
    return layout;
  }

  std::unordered_map<uintptr_t, uint32_t> cache_;
  std::unordered_map<std::string, uint32_t> index_;
  std::deque<std::string> names_;
  std::unordered_set<const void*> noObjCImages_;
};

inline std::vector<Entry> top(const std::unordered_map<std::string, uint64_t>& counts, size_t limit) {
  std::vector<Entry> entries;
  entries.reserve(counts.size());
  for (const auto& [name, samples] : counts) entries.push_back({name, samples});
  std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
    return a.samples != b.samples ? a.samples > b.samples : a.name < b.name;
  });
  if (entries.size() > limit) entries.resize(limit);
  return entries;
}

inline Summary summarize(const Stacks& stacks, Symbolizer& symbolizer, size_t selfLimit,
                         size_t inclusiveLimit, size_t stackLimit, size_t stackFrames) {
  std::vector<uintptr_t> lookups;
  lookups.reserve(stacks.size() * 8);
  for (const auto& [hash, stack] : stacks)
    for (uint32_t i = 0; i < stack.depth; ++i) lookups.push_back(i > 0 ? stack.pcs[i] - 1 : stack.pcs[i]);
  symbolizer.resolveBatch(lookups.data(), lookups.size());
  Summary summary;
  std::unordered_map<std::string, uint64_t> self, inclusive, collapsed;
  std::vector<const std::string*> frames;
  std::unordered_set<const std::string*> seen;
  for (const auto& [hash, stack] : stacks) {
    summary.samples += stack.count;
    frames.clear();
    for (uint32_t i = 0; i < stack.depth; ++i) {
      const std::string* frame = &symbolizer.name(stack.pcs[i], i > 0);
      if (frames.empty() || frames.back() != frame) frames.push_back(frame);
    }
    self[*frames.front()] += stack.count;
    seen.clear();
    for (const auto* frame : frames)
      if (seen.insert(frame).second) inclusive[*frame] += stack.count;
    std::string path;
    for (size_t i = std::min(frames.size(), stackFrames); i-- > 0;) {
      if (!path.empty()) path += " > ";
      path += *frames[i];
    }
    collapsed[path] += stack.count;
  }
  summary.self = top(self, selfLimit);
  // a frame in every sample (start, main, the run loop entry) says nothing about where time went.
  std::erase_if(inclusive, [&](const auto& entry) { return entry.second == summary.samples; });
  summary.inclusive = top(inclusive, inclusiveLimit);
  summary.stacks = top(collapsed, stackLimit);
  return summary;
}

}  // namespace peach_native_sampler
