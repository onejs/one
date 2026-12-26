#pragma once

// serialized graphite pipeline keys an app has drawn with, kept per app so the
// next launch precompiles them off the frame path before the first draw needs them.
// instances live for the process: the debounced writer holds `this`.

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <system_error>
#include <vector>

#include "include/core/SkData.h"
#include "include/core/SkExecutor.h"
#include "include/gpu/graphite/Context.h"
#include "include/gpu/graphite/ContextOptions.h"
#include "include/gpu/graphite/PrecompileContext.h"

namespace peach_core_gpu {

inline std::unique_ptr<SkExecutor> enablePipelineExecutor(skgpu::graphite::ContextOptions& options) {
  // graphite promotes compiles needed by the current draw ahead of queued warm work.
  auto executor = SkExecutor::MakeMultiListFIFOThreadPool(2, 3, false);
  options.fExecutor = executor.get();
  return executor;
}

class PipelineKeyCache {
 public:
  PipelineKeyCache(std::string file, size_t capacity, size_t maxKeyBytes,
                   uint64_t effectSignature = 0, const char* corpus = nullptr)
      : file_(std::move(file)), capacity_(capacity), maxKeyBytes_(maxKeyBytes),
        effectSignature_(effectSignature) {
    load(file_.c_str());
    if (corpus) load(corpus);
  }

 private:
  void load(const char* file) {
    FILE* in = std::fopen(file, "rb");
    if (!in) return;
    char magic[4];
    uint64_t effectSignatureOnDisk = 0;
    uint32_t count = 0;
    if (std::fread(magic, 1, 4, in) == 4 && std::memcmp(magic, kMagic, 4) == 0 &&
        std::fread(&effectSignatureOnDisk, sizeof effectSignatureOnDisk, 1, in) == 1 &&
        effectSignatureOnDisk == effectSignature_ &&
        std::fread(&count, sizeof count, 1, in) == 1) {
      for (uint32_t i = 0; i < count && keys_.size() < capacity_; i++) {
        uint32_t size = 0;
        if (std::fread(&size, sizeof size, 1, in) != 1 || size == 0 || size > maxKeyBytes_) break;
        std::vector<uint8_t> key(size);
        if (std::fread(key.data(), 1, size, in) != size) break;
        if (std::find(keys_.begin(), keys_.end(), key) == keys_.end())
          keys_.push_back(std::move(key));
      }
    }
    std::fclose(in);
  }

 public:
  std::vector<std::vector<uint8_t>> keys() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return keys_;
  }

  void observe(skgpu::graphite::ContextOptions& options) {
    options.fPipelineCallbackContext = this;
    options.fPipelineCallback = [](void* context, sk_sp<SkData> key) {
      if (key && key->size())
        static_cast<PipelineKeyCache*>(context)->learn(key->data(), key->size());
    };
  }

  void queue(skgpu::graphite::Context& context) const {
    const auto learned = keys();
    if (learned.empty()) return;
    if (auto compiler = context.makePrecompileContext()) {
      for (const auto& key : learned)
        compiler->precompile(SkData::MakeWithCopy(key.data(), key.size()));
    }
  }

  void learn(const void* bytes, size_t size) {
    if (size == 0 || size > maxKeyBytes_) return;
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& key : keys_)
      if (key.size() == size && std::memcmp(key.data(), bytes, size) == 0) return;
    if (keys_.size() == capacity_) keys_.erase(keys_.begin());
    const auto* begin = static_cast<const uint8_t*>(bytes);
    keys_.emplace_back(begin, begin + size);
    dirty_ = true;
    if (writeScheduled_) return;
    writeScheduled_ = true;
    std::thread([this] {
      std::this_thread::sleep_for(std::chrono::seconds(1));
      write(true);
    }).detach();
  }

  void flush() { write(false); }

 private:
  static constexpr char kMagic[4] = {'P', 'P', 'K', '2'};

  void write(bool scheduled) {
    // serialize snapshots through rename without blocking pipeline callbacks on disk.
    std::lock_guard writer(writeMutex_);
    std::vector<std::vector<uint8_t>> keys;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (scheduled) writeScheduled_ = false;
      if (!dirty_) return;
      dirty_ = false;
      keys = keys_;
    }
    std::error_code error;
    std::filesystem::create_directories(std::filesystem::path(file_).parent_path(), error);
    const std::string temp = file_ + ".tmp";
    FILE* out = std::fopen(temp.c_str(), "wb");
    if (!out) return;
    const uint32_t count = static_cast<uint32_t>(keys.size());
    bool ok = std::fwrite(kMagic, 1, 4, out) == 4 &&
              std::fwrite(&effectSignature_, sizeof effectSignature_, 1, out) == 1 &&
              std::fwrite(&count, sizeof count, 1, out) == 1;
    for (const auto& key : keys) {
      const uint32_t size = static_cast<uint32_t>(key.size());
      ok = ok && std::fwrite(&size, sizeof size, 1, out) == 1 &&
           std::fwrite(key.data(), 1, size, out) == size;
    }
    ok = std::fclose(out) == 0 && ok;
    if (ok) std::filesystem::rename(temp, file_, error);
    if (!ok || error) std::remove(temp.c_str());
  }

  const std::string file_;
  const size_t capacity_;
  const size_t maxKeyBytes_;
  const uint64_t effectSignature_;
  mutable std::mutex mutex_;
  std::mutex writeMutex_;
  std::vector<std::vector<uint8_t>> keys_;
  bool dirty_ = false;
  bool writeScheduled_ = false;
};

}  // namespace peach_core_gpu
