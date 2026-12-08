#pragma once

#include "sha256.h"
#include <webgpu/webgpu_cpp.h>

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <span>
#include <string>
#include <utility>

namespace peach::gpu {

class DawnDiskCache {
 public:
  explicit DawnDiskCache(std::string directory) : directory_(std::move(directory)) {
    mkdir(directory_.c_str(), 0700);
    if (auto* entries = opendir(directory_.c_str())) {
      const auto cutoff = std::time(nullptr) - 14 * 24 * 60 * 60;
      while (const auto* entry = readdir(entries)) {
        const auto path = directory_ + "/" + entry->d_name;
        struct stat info;
        if (lstat(path.c_str(), &info) == 0 && S_ISREG(info.st_mode) && info.st_mtime < cutoff)
          unlink(path.c_str());
      }
      closedir(entries);
    }
  }

  void connect(wgpu::DawnCacheDeviceDescriptor& cache) {
    cache.SetDawnLoadCacheDataCallback(
        [](std::span<const std::byte> key, std::span<std::byte> value, DawnDiskCache* self) {
          return self->load(key, value);
        }, this);
    cache.SetDawnStoreCacheDataCallback(
        [](std::span<const std::byte> key, std::span<const std::byte> value, DawnDiskCache* self) {
          self->store(key, value);
        }, this);
  }

 private:
  static constexpr size_t kMaxBlobSize = 16 * 1024 * 1024;

  std::string path(std::span<const std::byte> key) const {
    return directory_ + "/" + sha256Hex(reinterpret_cast<const uint8_t*>(key.data()), key.size());
  }

  size_t load(std::span<const std::byte> key, std::span<std::byte> value) const {
    const int file = open(path(key).c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (file < 0) return 0;
    struct stat info;
    size_t size = fstat(file, &info) == 0 && S_ISREG(info.st_mode) ? size_t(info.st_size) : 0;
    if (size > kMaxBlobSize) size = 0;
    if (!value.empty()) {
      if (size == value.size() && pread(file, value.data(), size, 0) == ssize_t(size)) {
        const timespec used[] = {{0, UTIME_OMIT}, {0, UTIME_NOW}};
        futimens(file, used);
      } else size = 0;
    }
    close(file);
    return size;
  }

  void store(std::span<const std::byte> key, std::span<const std::byte> value) const {
    if (value.empty() || value.size() > kMaxBlobSize) return;
    const auto destination = path(key);
    auto temporary = destination + ".XXXXXX";
    const int file = mkstemp(temporary.data());
    if (file < 0) return;
    auto* output = fdopen(file, "wb");
    if (output) {
      const bool complete = std::fwrite(value.data(), 1, value.size(), output) == value.size();
      if (std::fclose(output) == 0 && complete && std::rename(temporary.c_str(), destination.c_str()) == 0)
        return;
    } else close(file);
    unlink(temporary.c_str());
  }

  const std::string directory_;
};

}  // namespace peach::gpu
