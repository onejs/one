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
#include "src/gpu/graphite/BuiltInCodeSnippetID.h"

namespace peach_core_gpu {

inline std::unique_ptr<SkExecutor> enablePipelineExecutor(skgpu::graphite::ContextOptions& options) {
  // graphite promotes compiles needed by the current draw ahead of queued warm work.
  auto executor = SkExecutor::MakeMultiListFIFOThreadPool(2, 3, false);
  options.fExecutor = executor.get();
  return executor;
}

class PipelineKeyCache {
 public:
  // `shipped` holds keys every install starts with, after the ones this app has drawn
  PipelineKeyCache(std::string file, size_t capacity, size_t maxKeyBytes, const char* shipped = nullptr)
      : file_(std::move(file)), capacity_(capacity), maxKeyBytes_(maxKeyBytes) {
    learned_ = load(file_.c_str());
    if (learned_.size() > capacity_) learned_.resize(capacity_);
    if (!shipped) return;
    shipped_ = load(shipped);
    for (auto& key : shipped_) useStorageGradients(key);
    std::erase_if(shipped_, [this](const auto& key) { return std::ranges::find(learned_, key) != learned_.end(); });
  }

  std::vector<std::vector<uint8_t>> keys() const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto keys = learned_;
    keys.insert(keys.end(), shipped_.begin(), shipped_.end());
    return keys;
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
    const auto* begin = static_cast<const uint8_t*>(bytes);
    std::vector<uint8_t> key(begin, begin + size);
    std::lock_guard<std::mutex> lock(mutex_);
    if (std::ranges::find(learned_, key) != learned_.end() || std::ranges::find(shipped_, key) != shipped_.end())
      return;
    if (learned_.size() == capacity_) learned_.erase(learned_.begin());
    learned_.push_back(std::move(key));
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
  // the list is recorded in a browser, where graphite keeps a long gradient's stops in a texture.
  // native dawn keeps them in a storage buffer. a key is 16 bytes, its id count, then its ids.
  static void useStorageGradients(std::vector<uint8_t>& key) {
    using Snippet = skgpu::graphite::BuiltInCodeSnippetID;
    constexpr auto texture = static_cast<int32_t>(Snippet::kFixedGradientShaderTexture);
    constexpr auto buffer = static_cast<int32_t>(Snippet::kFixedGradientShaderBuffer);
    uint32_t count = 0;
    if (key.size() < 20) return;
    std::memcpy(&count, key.data() + 16, sizeof count);
    for (size_t at = 20; count-- && at + 4 <= key.size(); at += 4)
      if (std::memcmp(key.data() + at, &texture, 4) == 0) std::memcpy(key.data() + at, &buffer, 4);
  }

  // the framing of the website's shipped list: a count, then each key's length and bytes
  std::vector<std::vector<uint8_t>> load(const char* file) const {
    std::vector<std::vector<uint8_t>> keys;
    FILE* in = std::fopen(file, "rb");
    if (!in) return keys;
    uint32_t count = 0, size = 0;
    if (std::fread(&count, sizeof count, 1, in) != 1) count = 0;
    while (count-- && std::fread(&size, sizeof size, 1, in) == 1 && size && size <= maxKeyBytes_) {
      std::vector<uint8_t> key(size);
      if (std::fread(key.data(), 1, size, in) != size) break;
      keys.push_back(std::move(key));
    }
    std::fclose(in);
    return keys;
  }

  void write(bool scheduled) {
    // serialize snapshots through rename without blocking pipeline callbacks on disk.
    std::lock_guard writer(writeMutex_);
    std::vector<std::vector<uint8_t>> keys;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (scheduled) writeScheduled_ = false;
      if (!dirty_) return;
      dirty_ = false;
      keys = learned_;
    }
    std::error_code error;
    std::filesystem::create_directories(std::filesystem::path(file_).parent_path(), error);
    const std::string temp = file_ + ".tmp";
    FILE* out = std::fopen(temp.c_str(), "wb");
    if (!out) return;
    const uint32_t count = static_cast<uint32_t>(keys.size());
    bool ok = std::fwrite(&count, sizeof count, 1, out) == 1;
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
  mutable std::mutex mutex_;
  std::mutex writeMutex_;
  std::vector<std::vector<uint8_t>> learned_;
  std::vector<std::vector<uint8_t>> shipped_;
  bool dirty_ = false;
  bool writeScheduled_ = false;
};

}  // namespace peach_core_gpu
