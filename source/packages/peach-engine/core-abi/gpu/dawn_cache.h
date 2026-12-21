#pragma once

#include <webgpu/webgpu_cpp.h>

#ifdef __APPLE__
#include <CommonCrypto/CommonDigest.h>
#include <dirent.h>
#include <dispatch/dispatch.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace peach::gpu {

// dawn's blob cache, on disk and content addressed. a device whose shaders hit it loads each
// module's reflection and its metal source instead of parsing wgsl with tint and generating msl
// again. an in-memory layer + background directory index avoids repeated main-thread open/write
// syscalls on probes, misses, and stores; entries unread for two weeks are pruned once per run.
using DawnCacheBlob = std::shared_ptr<const std::vector<std::byte>>;

struct DawnCacheState {
  // shader packs and Dawn pipeline caches easily exceed 256 small (~10 KB) blobs while staying well under 16 MB
  static constexpr size_t kMaxEntries = 4096;
  static constexpr size_t kMaxTotalBytes = 32 * 1024 * 1024;
  static constexpr size_t kMaxPreloadBytes = 16 * 1024 * 1024;
  static constexpr size_t kMaxEntryBytes = 4 * 1024 * 1024;

  std::mutex lock;
  std::unordered_map<std::string, DawnCacheBlob> entries;
  std::deque<std::string> order;
  std::unordered_set<std::string> knownFiles;
  std::unordered_set<std::string> touched;
  size_t totalBytes = 0;
  bool scanned = false;
  dispatch_queue_t ioQueue =
      dispatch_queue_create("peach.dawn.cache", DISPATCH_QUEUE_SERIAL_WITH_AUTORELEASE_POOL);
};

inline DawnCacheState& dawnCacheState() {
  static DawnCacheState& state = *new DawnCacheState();
  return state;
}

inline void dawnCacheInsertMemory(DawnCacheState& state, const std::string& hex,
                                  DawnCacheBlob bytes);

inline const std::string& dawnCacheDir() {
  static const std::string& dir = *new std::string([] {
    const char* home = std::getenv("HOME");
    const std::string base = home && *home ? std::string(home) + "/Library/Caches" : "/tmp";
    const std::string path = base + "/peach-dawn";
    auto& state = dawnCacheState();
    dispatch_async(state.ioQueue, ^{
      ::mkdir(base.c_str(), 0755);
      ::mkdir(path.c_str(), 0755);
      DIR* entries = ::opendir(path.c_str());
      if (!entries) {
        auto& s = dawnCacheState();
        std::lock_guard<std::mutex> guard(s.lock);
        s.scanned = true;
        return;
      }
      const time_t stale = std::time(nullptr) - 14 * 24 * 3600;
      const int dfd = dirfd(entries);
      struct stat st;
      std::unordered_set<std::string> present;
      std::vector<std::pair<std::string, DawnCacheBlob>> preloaded;
      size_t preloadedBytes = 0;
      for (struct dirent* e; (e = ::readdir(entries));) {
        if (e->d_type != DT_REG) continue;
        if (::fstatat(dfd, e->d_name, &st, 0) != 0) continue;
        if (st.st_mtime < stale) {
          ::unlinkat(dfd, e->d_name, 0);
          continue;
        }
        if (std::strlen(e->d_name) != CC_SHA256_DIGEST_LENGTH * 2) continue;
        present.emplace(e->d_name);
        const size_t size = st.st_size > 0 ? static_cast<size_t>(st.st_size) : 0;
        if (size > 0 && size <= DawnCacheState::kMaxEntryBytes &&
            preloaded.size() < DawnCacheState::kMaxEntries &&
            preloadedBytes + size <= DawnCacheState::kMaxPreloadBytes) {
          const int fd = ::openat(dfd, e->d_name, O_RDONLY);
          if (fd >= 0) {
            auto buf = std::make_shared<std::vector<std::byte>>(size);
            const bool ok = ::pread(fd, buf->data(), size, 0) == static_cast<ssize_t>(size);
            ::close(fd);
            if (ok) {
              preloadedBytes += size;
              preloaded.emplace_back(e->d_name, std::move(buf));
            }
          }
        }
      }
      ::closedir(entries);
      auto& s = dawnCacheState();
      std::lock_guard<std::mutex> guard(s.lock);
      s.knownFiles.merge(present);
      for (auto& [hex, bytes] : preloaded) {
        if (!s.entries.contains(hex)) dawnCacheInsertMemory(s, hex, std::move(bytes));
      }
      s.scanned = true;
    });
    return path;
  }());
  return dir;
}

inline void prewarmDawnCache() { (void)dawnCacheDir(); }

inline std::string dawnCacheHex(std::span<const std::byte> key) {
  static constexpr char kHex[] = "0123456789abcdef";
  uint8_t digest[CC_SHA256_DIGEST_LENGTH];
  CC_SHA256(key.data(), static_cast<CC_LONG>(key.size()), digest);
  std::string hex(CC_SHA256_DIGEST_LENGTH * 2, '\0');
  for (size_t i = 0; i < CC_SHA256_DIGEST_LENGTH; ++i) {
    hex[i * 2] = kHex[digest[i] >> 4];
    hex[i * 2 + 1] = kHex[digest[i] & 0x0f];
  }
  return hex;
}

inline void dawnCacheInsertMemory(DawnCacheState& state, const std::string& hex,
                                  DawnCacheBlob bytes) {
  state.knownFiles.insert(hex);
  if (!bytes || bytes->size() > DawnCacheState::kMaxEntryBytes) return;
  const size_t sz = bytes->size();
  if (const auto existing = state.entries.find(hex); existing != state.entries.end()) {
    state.totalBytes -= existing->second->size();
    state.totalBytes += sz;
    existing->second = std::move(bytes);
    return;
  }
  while (!state.order.empty() &&
         (state.entries.size() >= DawnCacheState::kMaxEntries ||
          state.totalBytes + sz > DawnCacheState::kMaxTotalBytes)) {
    const std::string oldest = std::move(state.order.front());
    state.order.pop_front();
    if (const auto it = state.entries.find(oldest); it != state.entries.end()) {
      state.totalBytes -= it->second->size();
      state.entries.erase(it);
    }
  }
  state.totalBytes += sz;
  state.entries.emplace(hex, std::move(bytes));
  state.order.push_back(hex);
}

inline size_t loadDawnCache(std::span<const std::byte> key, std::span<std::byte> value) {
  // dawn probes size with value.empty() then immediately reads with a buffer of that size;
  // hand off the probed shared_ptr on the same thread to skip a second SHA-256 and mutex lock.
  struct ProbeHandoff {
    std::vector<std::byte> key;
    std::string hex;
    DawnCacheBlob blob;
  };
  static thread_local ProbeHandoff& probe = *new ProbeHandoff();
  if (!value.empty() && probe.blob && probe.key.size() == key.size() &&
      (key.empty() || std::memcmp(probe.key.data(), key.data(), key.size()) == 0)) {
    DawnCacheBlob hit = std::move(probe.blob);
    std::string hitHex = std::move(probe.hex);
    if (value.size() != hit->size()) return 0;
    std::memcpy(value.data(), hit->data(), hit->size());
    auto& state = dawnCacheState();
    bool needTouch = false;
    {
      std::lock_guard<std::mutex> guard(state.lock);
      needTouch = state.touched.insert(hitHex).second;
    }
    if (needTouch) {
      const std::string& dir = dawnCacheDir();
      std::string touchPath;
      touchPath.reserve(dir.size() + 1 + hitHex.size());
      touchPath.append(dir).push_back('/');
      touchPath.append(hitHex);
      dispatch_async(state.ioQueue, ^{ ::utimes(touchPath.c_str(), nullptr); });
    }
    return hit->size();
  }
  const std::string& dir = dawnCacheDir();
  const std::string hex = dawnCacheHex(key);
  auto& state = dawnCacheState();
  {
    bool needTouch = false;
    DawnCacheBlob hit;
    {
      std::lock_guard<std::mutex> guard(state.lock);
      if (const auto found = state.entries.find(hex); found != state.entries.end()) {
        hit = found->second;
        if (!value.empty()) {
          if (value.size() != hit->size()) return 0;
          needTouch = state.touched.insert(hex).second;
        }
      } else if (state.scanned && !state.knownFiles.contains(hex)) {
        return 0;
      }
    }
    if (hit) {
      if (value.empty()) {
        probe.key.assign(key.begin(), key.end());
        probe.hex = hex;
        probe.blob = hit;
      } else {
        std::memcpy(value.data(), hit->data(), hit->size());
        if (needTouch) {
          std::string touchPath;
          touchPath.reserve(dir.size() + 1 + hex.size());
          touchPath.append(dir).push_back('/');
          touchPath.append(hex);
          dispatch_async(state.ioQueue, ^{ ::utimes(touchPath.c_str(), nullptr); });
        }
      }
      return hit->size();
    }
  }
  std::string path;
  path.reserve(dir.size() + 1 + hex.size());
  path.append(dir).push_back('/');
  path.append(hex);
  const int fd = ::open(path.c_str(), O_RDONLY);
  if (fd < 0) return 0;
  struct stat st;
  const size_t n = ::fstat(fd, &st) == 0 && st.st_size > 0 ? static_cast<size_t>(st.st_size) : 0;
  if (n == 0) {
    ::close(fd);
    return 0;
  }
  // read once into memory so the follow-up read needs no disk I/O.
  if (n <= DawnCacheState::kMaxEntryBytes) {
    auto buf = std::make_shared<std::vector<std::byte>>(n);
    const bool ok = ::pread(fd, buf->data(), n, 0) == static_cast<ssize_t>(n);
    ::close(fd);
    if (!ok) return 0;
    if (value.empty()) {
      probe.key.assign(key.begin(), key.end());
      probe.hex = hex;
      probe.blob = buf;
    } else {
      if (value.size() != n) return 0;
      std::memcpy(value.data(), buf->data(), n);
    }
    {
      std::lock_guard<std::mutex> guard(state.lock);
      dawnCacheInsertMemory(state, hex, std::move(buf));
    }
    dispatch_async(state.ioQueue, ^{ ::utimes(path.c_str(), nullptr); });
    return n;
  }
  size_t result = n;
  if (!value.empty())
    result = n == value.size() && ::pread(fd, value.data(), n, 0) == static_cast<ssize_t>(n) ? n : 0;
  ::close(fd);
  if (!value.empty() && result)
    dispatch_async(state.ioQueue, ^{ ::utimes(path.c_str(), nullptr); });
  return result;
}

inline void storeDawnCache(std::span<const std::byte> key, std::span<const std::byte> value) {
  const std::string& dir = dawnCacheDir();
  const std::string hex = dawnCacheHex(key);
  auto payload = std::make_shared<const std::vector<std::byte>>(value.begin(), value.end());
  auto& state = dawnCacheState();
  {
    std::lock_guard<std::mutex> guard(state.lock);
    dawnCacheInsertMemory(state, hex, payload);
  }
  std::string path;
  path.reserve(dir.size() + 1 + hex.size());
  path.append(dir).push_back('/');
  path.append(hex);
  dispatch_async(state.ioQueue, ^{
    ::mkdir(dir.c_str(), 0755);
    const std::string tmp =
        path + "." + std::to_string(::getpid()) + "." +
        std::to_string(::pthread_mach_thread_np(::pthread_self()));
    const int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return;
    const bool written =
        ::write(fd, payload->data(), payload->size()) == static_cast<ssize_t>(payload->size());
    ::close(fd);
    if (!written || ::rename(tmp.c_str(), path.c_str()) != 0) ::unlink(tmp.c_str());
  });
}

inline void attachDawnCache(wgpu::DeviceDescriptor& desc, wgpu::DawnCacheDeviceDescriptor& cache) {
  cache.SetDawnLoadCacheDataCallback(loadDawnCache);
  cache.SetDawnStoreCacheDataCallback(storeDawnCache);
  cache.nextInChain = desc.nextInChain;
  desc.nextInChain = &cache;
}

}  // namespace peach::gpu
#else
#include "dawn_disk_cache.h"

#include <cstdlib>

namespace peach::gpu {
inline void attachDawnCache(wgpu::DeviceDescriptor& desc, wgpu::DawnCacheDeviceDescriptor& cache) {
  static auto* const disk = [] {
    std::error_code ignored;
    const auto set = [](const char* name) {
      const char* value = std::getenv(name);
      return value && *value ? value : nullptr;
    };
    const std::filesystem::path base = set("XDG_CACHE_HOME") ? set("XDG_CACHE_HOME")
      : set("LOCALAPPDATA") ? set("LOCALAPPDATA")
      : set("HOME") ? std::filesystem::path(set("HOME")) / ".cache"
      : std::filesystem::temp_directory_path(ignored);
    return new DawnDiskCache(base / "one-dawn");
  }();
  disk->connect(cache);
  cache.nextInChain = desc.nextInChain;
  desc.nextInChain = &cache;
}
inline void prewarmDawnCache() {}
}  // namespace peach::gpu
#endif
