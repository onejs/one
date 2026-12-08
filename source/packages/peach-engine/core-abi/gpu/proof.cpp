#include "proof.h"
#include "dawn_cache.h"
#include "dawn_init.h"

#include <cstdio>
#include <string>
#include <vector>

namespace peach_gpu_proof {

wgpu::Device makeDevice(const wgpu::Instance& instance, const wgpu::Surface& compatible,
                        std::span<const wgpu::FeatureName> features,
                        std::span<const wgpu::FeatureName> optional) {
  wgpu::RequestAdapterOptions options;
  options.powerPreference = wgpu::PowerPreference::HighPerformance;
  options.compatibleSurface = compatible;
  std::string error;
  wgpu::Adapter adapter = peach::gpu::requestAdapterSync(instance, options, &error);
  if (!adapter) {
    if (!error.empty()) std::fprintf(stderr, "adapter: %s\n", error.c_str());
    return nullptr;
  }
  std::vector<wgpu::FeatureName> required(features.begin(), features.end());
  for (auto feature : optional)
    if (adapter.HasFeature(feature)) required.push_back(feature);
  wgpu::DeviceDescriptor descriptor;
  wgpu::DawnCacheDeviceDescriptor cache{};
  peach::gpu::attachDawnCache(descriptor, cache);
  descriptor.requiredFeatureCount = required.size();
  descriptor.requiredFeatures = required.data();
  descriptor.SetUncapturedErrorCallback([](const wgpu::Device&, wgpu::ErrorType, wgpu::StringView message) {
    std::fprintf(stderr, "webgpu: %.*s\n", int(message.length), message.data);
  });
  error.clear();
  wgpu::Device device = peach::gpu::requestDeviceSync(instance, adapter, descriptor, &error);
  if (!device && !error.empty()) std::fprintf(stderr, "device: %s\n", error.c_str());
  return device;
}

}  // namespace peach_gpu_proof
