#pragma once

#import <Foundation/Foundation.h>
#include "../gpu/gpu_surface.h"
#include "../gpu/pipeline_key_cache.h"
#include <string>
#include <vector>

namespace peach::apple {

inline peach_core_gpu::PipelineKeyCache& cssPipelineKeys() {
  static auto* const cache = new peach_core_gpu::PipelineKeyCache(
      std::string([[NSFileManager.defaultManager URLsForDirectory:NSCachesDirectory inDomains:NSUserDomainMask]
                      .firstObject URLByAppendingPathComponent:@"PeachCssPipelines.keys" isDirectory:NO]
                      .fileSystemRepresentation),
      64, 4096);
  return *cache;
}

// a css effect renderer that precompiles the pipelines earlier launches drew and learns new ones
inline peach_core_gpu::CssEffectRendererPtr makeCachedCssRenderer(WGPUDevice device,
    const peach_core_gpu::CssRendererOptions& options = {}) {
  const auto keys = cssPipelineKeys().keys();
  std::vector<peach_core_gpu::CssPipelineKey> seed;
  seed.reserve(keys.size());
  for (const auto& key : keys) seed.push_back({key.data(), key.size()});
  return peach_core_gpu::makeCssEffectRenderer(device, seed.data(), seed.size(),
      [](peach_core_gpu::CssPipelineKey key) { cssPipelineKeys().learn(key.bytes, key.size); }, options);
}
}  // namespace peach::apple
