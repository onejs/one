#include "HybridOneStorage.hpp"
#include "OneStorageDirectory.hpp"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <limits>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <system_error>
#include <sys/mman.h>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <unordered_map>
#include <utility>

namespace margelo::nitro::one {

namespace {

// record layout, little endian: op (1 set, 2 remove), key length (u32), key
// utf8, then for a set the value length (u32) and value utf8. the file past
// the last record is zero, and a record's op byte is stored after its body,
// so a record cut short by a crash still reads as that zero tail.
constexpr uint8_t kSetOp = 1;
constexpr uint8_t kRemoveOp = 2;
constexpr size_t kMinCapacity = 64 * 1024;

[[noreturn]] void fail(const char* code, const std::string& message) {
  throw std::runtime_error(std::string(code) + ": Storage: " + message);
}

std::string lastError() {
  return std::strerror(errno);
}

size_t setSize(size_t keySize, size_t valueSize) {
  return 9 + keySize + valueSize;
}

uint8_t* writeField(uint8_t* at, const char* text, size_t size) {
  uint32_t length = static_cast<uint32_t>(size);
  at[0] = static_cast<uint8_t>(length);
  at[1] = static_cast<uint8_t>(length >> 8);
  at[2] = static_cast<uint8_t>(length >> 16);
  at[3] = static_cast<uint8_t>(length >> 24);
  std::memcpy(at + 4, text, size);
  return at + 4 + size;
}

void checkKey(const std::string& key) {
  if (key.empty()) fail("E_STORAGE_INPUT", "key must be a non-empty string");
  if (key.size() > std::numeric_limits<uint32_t>::max()) fail("E_STORAGE_INPUT", "key is too large");
}

size_t pageAligned(size_t size) {
  static const size_t page = static_cast<size_t>(sysconf(_SC_PAGESIZE));
  return (std::max(size, kMinCapacity) + page - 1) / page * page;
}

// writes zeros over [from, to) so the file's blocks exist before they are
// mapped: storing into a mapped hole on a full disk raises SIGBUS instead of
// returning an error.
bool zeroFill(int fd, size_t from, size_t to) {
  static const uint8_t zeros[16 * 1024] = {};
  while (from < to) {
    size_t chunk = std::min(sizeof(zeros), to - from);
    ssize_t written = pwrite(fd, zeros, chunk, static_cast<off_t>(from));
    if (written <= 0) return false;
    from += static_cast<size_t>(written);
  }
  return true;
}

// where a live value's bytes sit in the mapped log. values are never copied
// into the map: a write lands once, in the log, and a read copies straight
// out of it.
struct Slot {
  size_t offset;
  size_t size;
};

class StorageLog {
 public:
  static StorageLog& shared() {
    static StorageLog log;
    return log;
  }

  std::optional<std::string> get(const std::string& key) {
    checkKey(key);
    std::lock_guard<std::mutex> guard(mutex_);
    open();
    auto found = entries_.find(key);
    if (found == entries_.end()) return std::nullopt;
    return std::string(reinterpret_cast<const char*>(base_ + found->second.offset), found->second.size);
  }

  void set(const std::string& key, const std::string& value) {
    checkKey(key);
    if (value.size() > std::numeric_limits<uint32_t>::max()) fail("E_STORAGE_INPUT", "value is too large");
    std::lock_guard<std::mutex> guard(mutex_);
    open();
    auto found = entries_.find(key);
    size_t replaced = found == entries_.end() ? 0 : setSize(key.size(), found->second.size);
    size_t size = setSize(key.size(), value.size());
    uint8_t* record = reserve(size);
    uint8_t* valueField = writeField(record + 1, key.data(), key.size());
    writeField(valueField, value.data(), value.size());
    Slot slot{static_cast<size_t>(valueField - base_) + 4, value.size()};
    commit(record, kSetOp, size);
    if (found != entries_.end()) {
      found->second = slot;
    } else {
      entries_.emplace(key, slot);
    }
    live_ = live_ - replaced + size;
    requestCompaction();
  }

  void remove(const std::string& key) {
    checkKey(key);
    std::lock_guard<std::mutex> guard(mutex_);
    open();
    auto found = entries_.find(key);
    if (found == entries_.end()) return;
    size_t removed = setSize(key.size(), found->second.size);
    size_t size = 5 + key.size();
    uint8_t* record = reserve(size);
    writeField(record + 1, key.data(), key.size());
    commit(record, kRemoveOp, size);
    entries_.erase(found);
    live_ -= removed;
    requestCompaction();
  }

  std::vector<std::string> keys() {
    std::lock_guard<std::mutex> guard(mutex_);
    open();
    std::vector<std::string> result;
    result.reserve(entries_.size());
    for (const auto& entry : entries_) result.push_back(entry.first);
    return result;
  }

 private:
  std::mutex mutex_;
  std::unordered_map<std::string, Slot> entries_;
  std::string path_;
  int fd_ = -1;
  uint8_t* base_ = nullptr;
  size_t capacity_ = 0;
  size_t used_ = 0;
  size_t live_ = 0;
  bool compactRequested_ = false;
  bool compacting_ = false;
  bool stopping_ = false;
  // runs only while a compaction is pending, so an idle store holds no thread.
  std::thread worker_;

  StorageLog() = default;

  ~StorageLog() {
    {
      std::lock_guard<std::mutex> guard(mutex_);
      stopping_ = true;
    }
    if (worker_.joinable()) worker_.join();
    closeLog();
  }

  void compactWhileRequested() {
    std::unique_lock<std::mutex> lock(mutex_);
    while (compactRequested_ && !stopping_) {
      compactRequested_ = false;
      if (base_ == nullptr || !shouldCompact()) continue;
      try {
        compact(lock);
      } catch (const std::bad_alloc&) {
        // the original log remains readable if a snapshot cannot be allocated.
      }
      if (!lock.owns_lock()) lock.lock();
    }
    compacting_ = false;
  }

  void closeLog(int keep = -1) {
    if (base_ != nullptr) munmap(base_, capacity_);
    if (fd_ >= 0 && fd_ != keep) close(fd_);
    base_ = nullptr;
    fd_ = -1;
    capacity_ = 0;
  }

  // the body is stored before the op byte, and the compiler may not reorder
  // the two, so the process dying at any instruction leaves either a whole
  // record or a zero op byte.
  void commit(uint8_t* record, uint8_t op, size_t size) {
    std::atomic_signal_fence(std::memory_order_release);
    record[0] = op;
    used_ += size;
  }

  uint8_t* reserve(size_t size) {
    if (used_ + size > capacity_) {
      remap(fd_, capacity_, pageAligned(std::max(capacity_ * 2, used_ + size)));
    }
    return base_ + used_;
  }

  bool shouldCompact() const {
    return used_ - live_ >= kMinCapacity && live_ <= used_ / 2;
  }

  void requestCompaction() {
    if (compactRequested_ || !shouldCompact()) return;
    compactRequested_ = true;
    if (compacting_) return;
    // a finished pass released the lock before returning, so this join does not wait on it
    if (worker_.joinable()) worker_.join();
    try {
      worker_ = std::thread([this] { compactWhileRequested(); });
      compacting_ = true;
    } catch (const std::system_error&) {
      // the log stays valid uncompacted, and the next write asks again.
      compactRequested_ = false;
    }
  }

  // maps the first `capacity` bytes of `fd`, whose file is `filled` bytes
  // long, zero filling the rest, and makes it the live log. if mapping fails
  // the store closes, so the next call replays whatever the disk holds. a
  // failure closes `fd` unless it is already the live log.
  void remap(int fd, size_t filled, size_t capacity) {
    if (capacity > filled && !zeroFill(fd, filled, capacity)) {
      std::string reason = lastError();
      ftruncate(fd, static_cast<off_t>(filled));
      if (fd != fd_) close(fd);
      fail("E_STORAGE_WRITE", "could not grow the log (" + reason + ")");
    }
    void* mapped = mmap(nullptr, capacity, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (mapped == MAP_FAILED) {
      std::string reason = lastError();
      if (fd != fd_) close(fd);
      closeLog();
      fail("E_STORAGE_WRITE", "could not map the log (" + reason + ")");
    }
    closeLog(fd);
    fd_ = fd;
    base_ = static_cast<uint8_t*>(mapped);
    capacity_ = capacity;
  }

  // replays the log once per process. replay stops at the first zero or
  // malformed op byte, and everything after it is zeroed so a later append
  // never lands in front of a stale record.
  void open() {
    if (base_ != nullptr) return;
    if (path_.empty()) path_ = storageDirectory() + "/storage.log";
    int fd = ::open(path_.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (fd < 0) fail("E_STORAGE_OPEN", "open failed (" + lastError() + ")");
    struct stat info;
    if (fstat(fd, &info) != 0) {
      std::string reason = lastError();
      close(fd);
      fail("E_STORAGE_OPEN", "stat failed (" + reason + ")");
    }
    size_t size = static_cast<size_t>(info.st_size);
    remap(fd, size, pageAligned(size));
    replay(size);
  }

  void replay(size_t size) {
    entries_.clear();
    live_ = 0;
    size_t offset = 0;
    // reads one length-prefixed field at `offset`, returning its start.
    auto field = [&](size_t& start, size_t& length) {
      if (size - offset < 4) return false;
      const uint8_t* at = base_ + offset;
      length = static_cast<size_t>(at[0]) | static_cast<size_t>(at[1]) << 8 | static_cast<size_t>(at[2]) << 16 |
          static_cast<size_t>(at[3]) << 24;
      if (length > size - offset - 4) return false;
      start = offset + 4;
      offset = start + length;
      return true;
    };
    std::string key;
    size_t valid = 0;
    while (offset < size) {
      uint8_t op = base_[offset++];
      size_t keyStart = 0;
      size_t keySize = 0;
      Slot slot{};
      // the whole record parses before it touches the map, so a torn record
      // leaves the entries and their live size exactly as the prior ones left them.
      if ((op != kSetOp && op != kRemoveOp) || !field(keyStart, keySize)) break;
      if (op == kSetOp && !field(slot.offset, slot.size)) break;
      key.assign(reinterpret_cast<const char*>(base_ + keyStart), keySize);
      auto found = entries_.find(key);
      if (found != entries_.end()) live_ -= setSize(keySize, found->second.size);
      if (op == kSetOp) {
        live_ += setSize(keySize, slot.size);
        if (found != entries_.end()) {
          found->second = slot;
        } else {
          entries_.emplace(key, slot);
        }
      } else if (found != entries_.end()) {
        entries_.erase(found);
      }
      valid = offset;
    }
    used_ = valid;
    size_t end = size;
    while (end > valid && base_[end - 1] == 0) end--;
    if (end > valid) std::memset(base_ + valid, 0, end - valid);
  }

  // the append-only prefix stays readable through a separate mapping even
  // if a writer grows the log. publish the synced replacement only if that
  // prefix is still current; overlapping writes request another pass.
  void compact(std::unique_lock<std::mutex>& lock) {
    const size_t used = used_;
    const size_t live = live_;
    auto slots = entries_;
    const int source = dup(fd_);
    lock.unlock();
    if (source < 0) return;
    void* mapping = mmap(nullptr, used, PROT_READ, MAP_SHARED, source, 0);
    close(source);
    if (mapping == MAP_FAILED) return;
    const auto unmap = [used](void* address) { munmap(address, used); };
    std::unique_ptr<void, decltype(unmap)> prefix(mapping, unmap);
    const auto* bytes = static_cast<const uint8_t*>(mapping);
    std::string snapshot(live, '\0');
    uint8_t* start = reinterpret_cast<uint8_t*>(snapshot.data());
    uint8_t* at = start;
    for (auto& [key, slot] : slots) {
      at[0] = kSetOp;
      uint8_t* valueField = writeField(at + 1, key.data(), key.size());
      at = writeField(valueField, reinterpret_cast<const char*>(bytes + slot.offset), slot.size);
      slot.offset = static_cast<size_t>(valueField - start) + 4;
    }
    prefix.reset();
    const size_t capacity = pageAligned(live * 2);
    const std::string staging = path_ + ".tmp";
    int fd = ::open(staging.c_str(), O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    size_t written = 0;
    while (fd >= 0 && written < snapshot.size()) {
      ssize_t chunk = write(fd, snapshot.data() + written, snapshot.size() - written);
      if (chunk <= 0) break;
      written += static_cast<size_t>(chunk);
    }
    bool staged = fd >= 0 && written == snapshot.size() && zeroFill(fd, live, capacity) && fsync(fd) == 0;
    void* replacement = staged ? mmap(nullptr, capacity, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0) : MAP_FAILED;
    size_t mappedCapacity = capacity;
    if (replacement != MAP_FAILED) {
      {
        std::lock_guard<std::mutex> guard(mutex_);
        if (!stopping_ && base_ != nullptr && used_ == used && rename(staging.c_str(), path_.c_str()) == 0) {
          std::swap(fd_, fd);
          replacement = std::exchange(base_, static_cast<uint8_t*>(replacement));
          mappedCapacity = std::exchange(capacity_, capacity);
          entries_.swap(slots);
          used_ = live;
        }
      }
      munmap(replacement, mappedCapacity);
    }
    if (fd >= 0) close(fd);
    unlink(staging.c_str());
  }
};

} // namespace

std::optional<std::string> HybridOneStorage::getItem(const std::string& key) {
  return StorageLog::shared().get(key);
}

void HybridOneStorage::setItem(const std::string& key, const std::string& value) {
  StorageLog::shared().set(key, value);
}

void HybridOneStorage::removeItem(const std::string& key) {
  StorageLog::shared().remove(key);
}

std::vector<std::string> HybridOneStorage::getAllKeys() {
  return StorageLog::shared().keys();
}

} // namespace margelo::nitro::one
