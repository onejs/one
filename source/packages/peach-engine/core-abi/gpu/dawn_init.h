#pragma once

// Shared Dawn WebGPU instance, adapter, and device bring-up for native hosts.
#include <dawn/dawn_proc.h>
#include <dawn/native/DawnNative.h>
#include <webgpu/webgpu_cpp.h>

#include <cstdint>
#include <mutex>
#include <string>
#include <utility>

#if defined(__APPLE__)
#include <TargetConditionals.h>
dawn::platform::Platform* PeachDawnPlatform();
#endif

namespace peach::gpu {

// the adapter features skia graphite uses when the adapter has them
inline constexpr wgpu::FeatureName kGraphiteFeatures[] = {
    wgpu::FeatureName::DepthClipControl,
    wgpu::FeatureName::IndirectFirstInstance,
    wgpu::FeatureName::Depth32FloatStencil8,
    wgpu::FeatureName::TextureCompressionBC,
    wgpu::FeatureName::ShaderF16,
    wgpu::FeatureName::RG11B10UfloatRenderable,
    wgpu::FeatureName::BGRA8UnormStorage,
    wgpu::FeatureName::Float32Filterable,
    wgpu::FeatureName::Unorm16TextureFormats,
    wgpu::FeatureName::TransientAttachments,
    wgpu::FeatureName::DualSourceBlending,
    wgpu::FeatureName::DawnLoadResolveTexture,
    wgpu::FeatureName::DawnPartialLoadResolveTexture,
    wgpu::FeatureName::MSAARenderToSingleSampled,
    wgpu::FeatureName::DawnMultiPlanarFormats,
    wgpu::FeatureName::TimestampQuery,
};

inline void ensureDawnProcs() {
  static std::once_flag once;
  std::call_once(once, [] { dawnProcSetProcs(&dawn::native::GetProcs()); });
}

inline wgpu::Instance createTimedWaitInstance(const wgpu::ChainedStruct* nextInChain = nullptr) {
  ensureDawnProcs();
  const auto timedWait = wgpu::InstanceFeatureName::TimedWaitAny;
  wgpu::InstanceDescriptor descriptor;
#if defined(__APPLE__) && TARGET_OS_OSX
  dawn::native::DawnInstanceDescriptor dawnDesc{};
  dawnDesc.platform = PeachDawnPlatform();
  dawnDesc.nextInChain = nextInChain;
  descriptor.nextInChain = &dawnDesc;
#else
  descriptor.nextInChain = nextInChain;
#endif
  descriptor.requiredFeatureCount = 1;
  descriptor.requiredFeatures = &timedWait;
  return wgpu::CreateInstance(&descriptor);
}

inline wgpu::Adapter requestAdapterSync(const wgpu::Instance& instance,
                                        const wgpu::RequestAdapterOptions& options,
                                        std::string* errorOut = nullptr) {
  wgpu::Adapter adapter;
  instance.WaitAny(
      instance.RequestAdapter(
          &options, wgpu::CallbackMode::WaitAnyOnly,
          [&](wgpu::RequestAdapterStatus status, wgpu::Adapter made, wgpu::StringView message) {
            if (status == wgpu::RequestAdapterStatus::Success) {
              adapter = std::move(made);
            } else if (errorOut && message.data && message.length) {
              errorOut->assign(message.data, message.length);
            }
          }),
      UINT64_MAX);
  return adapter;
}

inline wgpu::Device requestDeviceSync(const wgpu::Instance& instance,
                                      const wgpu::Adapter& adapter,
                                      const wgpu::DeviceDescriptor& descriptor,
                                      std::string* errorOut = nullptr) {
  wgpu::Device device;
  instance.WaitAny(
      adapter.RequestDevice(
          &descriptor, wgpu::CallbackMode::WaitAnyOnly,
          [&](wgpu::RequestDeviceStatus status, wgpu::Device made, wgpu::StringView message) {
            if (status == wgpu::RequestDeviceStatus::Success) {
              device = std::move(made);
            } else if (errorOut && message.data && message.length) {
              errorOut->assign(message.data, message.length);
            }
          }),
      UINT64_MAX);
  return device;
}

}  // namespace peach::gpu
