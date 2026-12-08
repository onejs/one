// the device every native gpu-v1 host composes through
#pragma once

#include <webgpu/webgpu_cpp.h>
#include <span>

namespace peach_gpu_proof {

// requires `features` and adds each of `optional` the adapter has
wgpu::Device makeDevice(const wgpu::Instance& instance, const wgpu::Surface& compatible,
                        std::span<const wgpu::FeatureName> features = {},
                        std::span<const wgpu::FeatureName> optional = {});

}  // namespace peach_gpu_proof
