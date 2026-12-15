#pragma once

#include <JavaScriptCore/JavaScript.h>
#include <webgpu/webgpu.h>
#include <cstdint>
#include <functional>
#include <vector>

using PeachWebGPUTask = std::function<void()>;
using PeachWebGPUPost = std::function<void(PeachWebGPUTask)>;

// given a shared device, every requestDevice resolves to that one host device and instance may be null
JSObjectRef PeachWebGPUInstallHost(JSGlobalContextRef, WGPUInstance, PeachWebGPUPost,
    std::function<void(WGPUDevice)> beforeDeviceDestroy = {}, WGPUDevice shared = nullptr);
JSObjectRef PeachWebGPUMakeHTMLCanvasContext(JSGlobalContextRef,
    std::function<bool(uint32_t*, uint32_t*)> dimensions, PeachWebGPUTask requestFrame,
    std::function<void(WGPUDevice, WGPUTexture, bool)> present, PeachWebGPUTask clear);
void PeachWebGPUResetHTMLCanvasContext(JSContextRef, JSObjectRef);
JSObjectRef PeachWebGPUWrapHostDevice(JSGlobalContextRef, WGPUDevice, PeachWebGPUPost);
// a null device draws on the shared host device
JSObjectRef PeachWebGPUMakeLayerContext(JSGlobalContextRef, JSObjectRef,
    std::function<WGPUTexture(bool)> acquire, std::function<bool()> present,
    std::function<bool(uint32_t*, uint32_t*)> dimensions, PeachWebGPUTask requestFrame);
void PeachWebGPUPresentLayerFrames(JSGlobalContextRef);
void PeachWebGPUClose(JSGlobalContextRef);
bool PeachWebGPUReadHandle(JSContextRef, JSValueRef, WGPUDevice*);
bool PeachWebGPUReadHandle(JSContextRef, JSValueRef, WGPUQueue*);
bool PeachWebGPUReadHandle(JSContextRef, JSValueRef, WGPUBuffer*);
bool PeachWebGPUReadHandle(JSContextRef, JSValueRef, WGPUBindGroup*);
bool PeachWebGPUReadHandle(JSContextRef, JSValueRef, WGPUBindGroupLayout*);
bool PeachWebGPUReadHandle(JSContextRef, JSValueRef, WGPURenderPipeline*);
bool PeachWebGPUReadHandle(JSContextRef, JSValueRef, WGPURenderPassEncoder*);
bool PeachWebGPUReadHandle(JSContextRef, JSValueRef, WGPUComputePipeline*);
bool PeachWebGPUReadHandle(JSContextRef, JSValueRef, WGPUComputePassEncoder*);
bool PeachWebGPUReadHandle(JSContextRef, JSValueRef, WGPUCommandEncoder*);
bool PeachWebGPUReadHandle(JSContextRef, JSValueRef, WGPUCommandBuffer*);
bool PeachWebGPUReadHandle(JSContextRef, JSValueRef, WGPURenderBundleEncoder*);
bool PeachWebGPUReadHandle(JSContextRef, JSValueRef, WGPURenderBundle*);
bool PeachWebGPUReadHandle(JSContextRef, JSValueRef, WGPUQuerySet*);
bool PeachWebGPUReadHandle(JSContextRef, JSValueRef, WGPUSampler*);
bool PeachWebGPUReadHandle(JSContextRef, JSValueRef, WGPUTexture*);
bool PeachWebGPUReadHandle(JSContextRef, JSValueRef, WGPUTextureView*);
#ifndef __APPLE__
// wraps native RGBA8 pixels as an ImageBitmap-shaped object without copying bytes into JS
JSObjectRef PeachWebGPUMakePixelBitmap(JSContextRef ctx, uint32_t width, uint32_t height,
    std::vector<uint8_t> rgba, bool opaque);
#endif
