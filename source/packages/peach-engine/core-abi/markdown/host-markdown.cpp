#include "../../native/core/markdown/host_markdown.h"
#include "../../native/core/json_value.h"
#include "../../native/core/markdown/appearance.h"
#include "../../native/core/markdown/markdown_style.h"
#include "../../native/core/markdown/service_value_bridge.h"
#include "../core/core.h"
#include "../peach_core_image.h"
#include "../text/text_record.h"

#include <algorithm>
#include <array>
#if defined(__APPLE__)
#include <dispatch/dispatch.h>
#include <TargetConditionals.h>
#endif
#include <condition_variable>
#include <deque>
#include <functional>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>

namespace peach::markdown {
namespace {
uint64_t fnv1a64(std::string_view data, bool streaming) {
  uint64_t hash = 14695981039346656037ull ^ (streaming ? 1ull : 0ull);
  for (unsigned char c : data) {
    hash ^= c;
    hash *= 1099511628211ull;
  }
  return hash;
}

struct ParseKey {
  uint64_t hash;
  size_t length;
  bool streaming;
  bool operator==(const ParseKey& other) const = default;
};

struct ParseKeyHash {
  size_t operator()(const ParseKey& key) const noexcept {
    return static_cast<size_t>(key.hash ^ (key.length * 11400714819323198485ull) ^ (key.streaming ? 0x9e3779b9u : 0u));
  }
};

struct CachedParse {
  ParseKey key;
  std::string source;
  std::shared_ptr<const markdown::ParsedSnapshot> snapshot;
};

struct InFlightParse {
  std::string source;
  std::mutex mutex;
  std::condition_variable cv;
  bool done = false;
  std::shared_ptr<const markdown::ParsedSnapshot> snapshot;
};

class MarkdownParseCache {
 public:
  static MarkdownParseCache& shared() {
#if defined(__APPLE__)
    static auto* instance = new MarkdownParseCache();
    return *instance;
#else
    static MarkdownParseCache instance;
    return instance;
#endif
  }

#if !defined(__APPLE__)
  ~MarkdownParseCache() {
    {
      std::lock_guard lock(queueMutex_);
      stopping_ = true;
    }
    wake_.notify_all();
    for (auto& worker : workers_) if (worker.joinable()) worker.join();
  }
#endif

  void prefetch(std::string_view bytes, bool streaming) {
    if (bytes.empty() || bytes.size() > kMaxSingleBytes) return;
    const ParseKey key{fnv1a64(bytes, streaming), bytes.size(), streaming};
    std::shared_ptr<InFlightParse> job;
    {
      std::lock_guard lock(mutex_);
      if (auto it = index_.find(key); it != index_.end() && it->second->source == bytes) {
        lru_.splice(lru_.begin(), lru_, it->second);
        return;
      }
      if (auto it = inflight_.find(key); it != inflight_.end() && it->second->source == bytes)
        return;
      job = std::make_shared<InFlightParse>();
      job->source.assign(bytes);
      inflight_[key] = job;
    }
    post([this, key, job, streaming] {
      auto parsed = std::make_shared<markdown::ParsedSnapshot>();
      const bool ok = markdown::parseSnapshot(job->source, streaming, *parsed);
      std::shared_ptr<const markdown::ParsedSnapshot> result = ok ? parsed : nullptr;
      {
        std::lock_guard lock(mutex_);
        if (result) insertLocked(key, job->source, result);
        auto it = inflight_.find(key);
        if (it != inflight_.end() && it->second == job) inflight_.erase(it);
      }
      {
        std::lock_guard jobLock(job->mutex);
        job->snapshot = std::move(result);
        job->done = true;
      }
      job->cv.notify_all();
    });
  }

  std::shared_ptr<const markdown::ParsedSnapshot> lookup(std::string_view bytes, bool streaming) {
    if (bytes.empty() || bytes.size() > kMaxSingleBytes) return nullptr;
    const ParseKey key{fnv1a64(bytes, streaming), bytes.size(), streaming};
    std::shared_ptr<InFlightParse> job;
    {
      std::lock_guard lock(mutex_);
      if (auto it = index_.find(key); it != index_.end() && it->second->source == bytes) {
        lru_.splice(lru_.begin(), lru_, it->second);
        return it->second->snapshot;
      }
      if (auto it = inflight_.find(key); it != inflight_.end() && it->second->source == bytes)
        job = it->second;
    }
    if (!job) return nullptr;
    std::unique_lock jobLock(job->mutex);
    job->cv.wait(jobLock, [&] { return job->done; });
    return job->snapshot;
  }

  void store(std::string_view bytes, bool streaming, std::shared_ptr<const markdown::ParsedSnapshot> snapshot) {
    if (!snapshot || bytes.empty() || bytes.size() > kMaxSingleBytes) return;
    const ParseKey key{fnv1a64(bytes, streaming), bytes.size(), streaming};
    std::lock_guard lock(mutex_);
    insertLocked(key, std::string(bytes), std::move(snapshot));
  }

 private:
  static constexpr size_t kMaxEntries = 64;
  static constexpr size_t kMaxTotalBytes = 16u << 20;
  static constexpr size_t kMaxSingleBytes = 4u << 20;

#if defined(__APPLE__)
  MarkdownParseCache()
      : queue_(dispatch_queue_create("peach.markdown.parse",
            dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_CONCURRENT_WITH_AUTORELEASE_POOL,
                QOS_CLASS_USER_INITIATED, 0))),
        concurrency_(dispatch_semaphore_create(2)) {}
#endif

  void post(std::function<void()> work) {
#if defined(__APPLE__)
    struct Job {
      dispatch_semaphore_t concurrency;
      std::function<void()> run;
    };
    dispatch_async_f(queue_, new Job{concurrency_, std::move(work)}, [](void* data) {
      const std::unique_ptr<Job> job(static_cast<Job*>(data));
      dispatch_semaphore_wait(job->concurrency, DISPATCH_TIME_FOREVER);
      job->run();
      dispatch_semaphore_signal(job->concurrency);
    });
#else
    std::call_once(started_, [this] {
      for (auto& worker : workers_)
        worker = std::thread([this] {
          for (;;) {
            std::function<void()> next;
            {
              std::unique_lock lock(queueMutex_);
              wake_.wait(lock, [this] { return stopping_ || !queue_.empty(); });
              if (queue_.empty()) return;
              next = std::move(queue_.front());
              queue_.pop_front();
            }
            next();
          }
        });
    });
    {
      std::lock_guard lock(queueMutex_);
      queue_.push_back(std::move(work));
    }
    wake_.notify_one();
#endif
  }

  void insertLocked(const ParseKey& key, std::string source, std::shared_ptr<const markdown::ParsedSnapshot> snapshot) {
    if (auto it = index_.find(key); it != index_.end()) {
      totalBytes_ -= it->second->source.size();
      lru_.erase(it->second);
      index_.erase(it);
    }
    totalBytes_ += source.size();
    lru_.push_front(CachedParse{key, std::move(source), std::move(snapshot)});
    index_[key] = lru_.begin();
    while (lru_.size() > kMaxEntries || totalBytes_ > kMaxTotalBytes) {
      const auto& back = lru_.back();
      totalBytes_ -= back.source.size();
      index_.erase(back.key);
      lru_.pop_back();
    }
  }

#if defined(__APPLE__)
  dispatch_queue_t queue_;
  dispatch_semaphore_t concurrency_;
#else
  std::once_flag started_;
  std::array<std::thread, 2> workers_;
  std::mutex queueMutex_;
  std::condition_variable wake_;
  std::deque<std::function<void()>> queue_;
  bool stopping_ = false;
#endif
  std::mutex mutex_;
  std::list<CachedParse> lru_;
  std::unordered_map<ParseKey, std::list<CachedParse>::iterator, ParseKeyHash> index_;
  std::unordered_map<ParseKey, std::shared_ptr<InFlightParse>, ParseKeyHash> inflight_;
  size_t totalBytes_ = 0;
};
}

struct HostMarkdown::Configuration {
  Configuration(std::string_view json, Edit edit) {
    auto parsed = peach::json::Reader(json).read();
    if (parsed.get("appearance").kind != PEACH_SERVICE_OBJECT) return;
    ServiceValueMarkdownBridge bridge;
    valid = readStyle(bridge, &parsed, authored);
    if (!valid && edit == Edit::reset) return;
    bytes.assign(json);
#if defined(__APPLE__)
    authored.style.options.block_spacing = 0;
#endif
    appearance = std::make_shared<Appearance>(std::move(parsed.field("appearance")));
  }

  std::string bytes;
  OwnedHostStyle authored;
  bool valid = false;
  std::shared_ptr<Appearance> appearance;
};

HostMarkdown::HostMarkdown(peach_core* core) : core_(core) {}

HostMarkdown::~HostMarkdown() {
  for (auto& [parent, document] : documents_) peach_markdown_destroy(document.value);
}

void HostMarkdown::prefetch(std::string_view bytes, bool streaming) {
  MarkdownParseCache::shared().prefetch(bytes, streaming);
}

peach_status HostMarkdown::release(peach_node parent) {
  const auto found = documents_.find(parent);
  if (found == documents_.end()) return PEACH_OK;
  const peach_core_impl::SurfaceScope scope(core_, peach_markdown_root(found->second.value));
  const bool own = scope && !core_->active->layoutBatch && !core_->active->transaction;
  if (own) core_->active->layoutBatch.emplace();
  const auto status = peach_markdown_destroy(found->second.value);
  if (own) peach_core_impl::finishLayoutBatch(core_);
  if (!status) documents_.erase(found);
  return status;
}
peach_node HostMarkdown::naturalHeightRoot(peach_node parent) const {
  const auto found = documents_.find(parent);
  return found == documents_.end() || !found->second.naturalHeight
      ? 0 : peach_markdown_root(found->second.value);
}

const peach_markdown* HostMarkdown::document(peach_node parent) const {
  const auto found = documents_.find(parent);
  return found == documents_.end() ? nullptr : found->second.value;
}

peach_status HostMarkdown::toggleTask(peach_node parent, uint32_t block, peach_markdown_task& result) {
  const auto found = documents_.find(parent);
  if (found == documents_.end()) return PEACH_E_INVALID;
  return peach_markdown_task_toggle(found->second.value, block, &result);
}

peach_status HostMarkdown::update(peach_node parent, peach_surface surface,
    std::string_view bytes, std::string_view config, Edit edit,
    bool streaming, bool full, bool taskToggle, int64_t firstRow,
    uint32_t endRow, HostUpdate& result) {
  result = {};
  if (!config.empty() && (!configuration_ || configuration_->bytes != config))
    configuration_ = std::make_unique<Configuration>(config, edit);
  const auto* settings = config.empty() ? nullptr : configuration_.get();
  if (edit == Edit::reset) {
    if (!settings || !settings->valid) return PEACH_E_INVALID;
    if (settings->authored.style.html && firstRow >= 0) return PEACH_E_INVALID;
    if (auto status = release(parent)) return status;
  }
  auto found = documents_.find(parent);
  const bool mountWithText = found == documents_.end() && firstRow < 0;
  if (found == documents_.end()) {
    if (edit != Edit::reset) return PEACH_E_STATE;
    const auto* style = &settings->authored.style;
    found = documents_.emplace(parent, Document{}).first;
    auto& document = found->second;
    document.appearance = settings->appearance;
    document.html = style->html;
    auto props = style->options;
    // an html document's elements are written through whichever appearance it has
    if (style->html) {
      props.element = &Appearance::element;
      props.element_context = &document.appearance;
    }
    const auto mounted = [&]() -> peach_status {
      if (mountWithText) {
        if (auto parsed = MarkdownParseCache::shared().lookup(bytes, streaming != 0)) {
          if (auto status = markdown::mountParsed(core_, surface, parent, props, *parsed, &document.value))
            return status;
        } else if (!streaming && bytes.size() >= 128) {
          auto parsed = std::make_shared<markdown::ParsedSnapshot>();
          if (markdown::parseSnapshot(bytes, false, *parsed)) {
            MarkdownParseCache::shared().store(bytes, false, parsed);
            if (auto status = markdown::mountParsed(core_, surface, parent, props, *parsed, &document.value))
              return status;
          } else {
            if (auto status = markdown::mount(core_, surface, parent, props, bytes, streaming, &document.value))
              return status;
          }
        } else {
          if (auto status = markdown::mount(core_, surface, parent, props, bytes, streaming, &document.value))
            return status;
        }
        document.naturalHeight = style->naturalHeight;
      } else {
        if (auto status = peach_markdown_create(core_, surface, &props, &document.value)) return status;
        peach_txn* txn;
        auto status = peach_txn_begin(core_, surface, &txn);
        if (!status) {
          status = peach_txn_insert(txn, parent, peach_markdown_root(document.value), 0);
          if (!status) status = peach_txn_commit(txn);
          if (status) peach_txn_abandon(txn);
        }
        if (!status)
          status = peach_markdown_virtualize(document.value, style->estimate,
              style->lead, style->followEnd);
        if (status) { peach_markdown_destroy(document.value); return status; }
      }
      return PEACH_OK;
    }();
    if (mounted) {
      documents_.erase(found);
      return mounted;
    }
  }
  auto& document = found->second;
  if (settings && settings->appearance) document.appearance = settings->appearance;
  peach_markdown_stats before{}, after;
  const bool fade = streaming && (!bytes.empty() || edit == Edit::replaceOpen);
  size_t previousLength = 0;
  if (!mountWithText) {
    if (auto status = peach_markdown_get_stats(document.value, &before)) return status;
    if (fade) previousLength = markdown::openTextLength(*document.value);
    const bool replaceOpen = edit == Edit::replaceOpen;
    if (before.blocks == 0 && before.source_bytes == 0) {
      if (auto parsed = MarkdownParseCache::shared().lookup(bytes, streaming != 0)) {
        if (auto status = markdown::patchParsed(*document.value, *parsed, replaceOpen)) return status;
      } else {
        if (auto status = markdown::patch(*document.value, bytes, replaceOpen, streaming)) return status;
      }
    } else {
      if (auto status = markdown::patch(*document.value, bytes, replaceOpen, streaming)) return status;
    }
  }
  if (auto status = peach_markdown_get_stats(document.value, &after)) return status;
  uint32_t first = full ? 0 : before.sealed_blocks;
  if (firstRow >= 0) {
    const uint32_t count = peach_markdown_row_count(document.value);
    const uint32_t start = std::min(count, uint32_t(firstRow));
    const uint32_t end = std::clamp(endRow, start, count);
    if (auto status = peach_markdown_window(document.value, start, end)) return status;
    if (document.presented.size() && (start != document.firstRow || end != document.endRow)) first = 0;
    document.firstRow = start;
    document.endRow = end;
  }

  std::vector<std::pair<uint32_t, Presentation>> changes;
  std::vector<Appearance::ImageWatch> images;
  peach_txn* gestures = nullptr;
#if defined(__APPLE__) && TARGET_OS_IOS
  constexpr bool nativeLinks = true;
#else
  constexpr bool nativeLinks = false;
#endif
  const auto beginGestures = [&] {
    return gestures ? PEACH_OK : peach_txn_begin(core_, surface, &gestures);
  };
  const auto present = [&]() -> peach_status {
    for (uint32_t index = first; index < after.blocks; ++index) {
      const auto block = markdown::presentation(*document.value, index);
      const Presentation empty;
      const auto& old = index < document.presented.size() ? document.presented[index] : empty;
      if (!full && old.revision == block.revision) continue;
      Presentation next{.revision = block.revision};
      const auto recognize = [&](peach_node node, peach_recognizer& tap) -> peach_status {
        if (auto prior = old.gestures.find(node); prior != old.gestures.end()) {
          tap = prior->second;
        } else {
          if (auto status = beginGestures()) return status;
          peach_recognizer_desc desc{};
          desc.kind = PEACH_RECOGNIZER_TAP;
          if (auto status = peach_txn_add_recognizer(gestures, node, &desc, &tap)) return status;
        }
        next.gestures.emplace(node, tap);
        return PEACH_OK;
      };
      HostUpdate::Block record{index, block};
      const uint32_t count = peach_markdown_run_count(document.value, index);
      record.runs.reserve(count);
      for (uint32_t at = 0; at < count; ++at) {
        HostUpdate::Run run{};
        if (auto status = peach_markdown_run_read(document.value, index, at, &run.record)) return status;
        if (run.record.image) {
          document.naturalHeight = false;
          peach_image_draw image;
          if (peach_image_read(core_, run.record.node, &image) == PEACH_OK)
            run.imageSize = peach_rect{0, 0, image.image_width, image.image_height};
        }
        if (run.record.node && run.record.target_len) {
          // an html link sits in its own anchor element, where no uikit link view mounts, so it takes a tap
          // recognizer as on every other platform
          if (nativeLinks && !document.html && !run.record.image) next.hasSubscriptions = true;
          else if (auto status = recognize(run.record.node, run.tap)) return status;
        }
        record.runs.push_back(std::move(run));
      }
      if (block.taskMarker && taskToggle) {
        if (auto status = recognize(block.taskMarker, record.taskTap)) return status;
      }
      for (const auto& [node, tap] : old.gestures) {
        if (next.gestures.contains(node)) continue;
        if (auto status = beginGestures()) return status;
        const auto status = peach_txn_remove_recognizer(gestures, tap);
        if (status && status != PEACH_E_STALE_HANDLE) return status;
      }
      if (record.record.node) {
        if (auto status = beginGestures()) return status;
        if (auto status = document.appearance->stage(gestures, record, images)) return status;
      }
      next.hasSubscriptions = next.hasSubscriptions || !next.gestures.empty();
      if (old.hasSubscriptions || next.hasSubscriptions)
        result.blocks.push_back(std::move(record));
      changes.emplace_back(index, std::move(next));
    }
    return PEACH_OK;
  };
  auto status = present();
  if (gestures) {
    if (!status) status = peach_txn_commit(gestures);
    if (status) peach_txn_abandon(gestures);
  }
  if (status) return status;
  document.appearance->watchImages(core_, images);
  const bool removedSubscriptions = after.blocks < document.presented.size() &&
      std::ranges::any_of(document.presented.begin() + after.blocks, document.presented.end(),
                         [](const auto& block) { return block.hasSubscriptions; });
  if (fade) {
    for (const auto& range : markdown::appendedText(*document.value, before.sealed_blocks, previousLength))
      peach_core_impl::textQueueFade(core_, range.node, range.start);
  }
  document.presented.resize(after.blocks);
  for (auto& [index, presentation] : changes) document.presented[index] = std::move(presentation);
  result.root = peach_markdown_root(document.value);
  result.end = after.blocks;
  result.sealedSource = sealedSourceLength(*document.value);
  result.sceneChanged = firstRow >= 0 || full || !changes.empty() || before.blocks != after.blocks;
  result.changed = firstRow >= 0 || full || !result.blocks.empty() || removedSubscriptions;
  return PEACH_OK;
}

}  // namespace peach::markdown
