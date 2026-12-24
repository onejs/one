#pragma once

#include "sha256.h"
#include <webgpu/webgpu_cpp.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <random>
#include <span>
#include <string>
#include <system_error>
#include <utility>

namespace peach::gpu {

class DawnDiskCache {
 public:
  explicit DawnDiskCache(std::filesystem::path directory) : directory_(std::move(directory)) {
    namespace fs = std::filesystem;
    std::error_code error;
    if (fs::create_directories(directory_, error))
      fs::permissions(directory_, fs::perms::owner_all, error);
    const auto cutoff = fs::file_time_type::clock::now() - std::chrono::hours(14 * 24);
    for (const auto& entry : fs::directory_iterator(directory_, error))
      if (entry.is_regular_file(error) && !entry.is_symlink(error) && entry.last_write_time(error) < cutoff)
        fs::remove(entry.path(), error);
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

  std::filesystem::path path(std::span<const std::byte> key) const {
    return directory_ / sha256Hex(reinterpret_cast<const uint8_t*>(key.data()), key.size());
  }

  size_t load(std::span<const std::byte> key, std::span<std::byte> value) const {
    namespace fs = std::filesystem;
    std::error_code error;
    const auto file = path(key);
    if (!fs::is_regular_file(fs::symlink_status(file, error))) return 0;
    const auto size = fs::file_size(file, error);
    if (error || size > kMaxBlobSize) return 0;
    if (value.empty()) return size;
    if (size != value.size()) return 0;
    std::ifstream input(file, std::ios::binary);
    if (!input.read(reinterpret_cast<char*>(value.data()), std::streamsize(size))) return 0;
    fs::last_write_time(file, fs::file_time_type::clock::now(), error);
    return size;
  }

  void store(std::span<const std::byte> key, std::span<const std::byte> value) const {
    namespace fs = std::filesystem;
    if (value.empty() || value.size() > kMaxBlobSize) return;
    const auto destination = path(key);
    thread_local std::mt19937_64 random{std::random_device{}()};
    auto temporary = destination;
    temporary += "." + std::to_string(random());
    std::error_code error;
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    output.write(reinterpret_cast<const char*>(value.data()), std::streamsize(value.size()));
    output.close();
    if (!output.fail()) fs::rename(temporary, destination, error);
    if (output.fail() || error) fs::remove(temporary, error);
  }

  const std::filesystem::path directory_;
};

}  // namespace peach::gpu
