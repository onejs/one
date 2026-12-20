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
JSValueRef PeachWebGPUCallCreateCommandEncoder(JSContextRef, JSValueRef device, JSValueRef desc, JSValueRef* exc);
JSValueRef PeachWebGPUCallBeginRenderPass(JSContextRef, JSValueRef encoder, JSValueRef desc, JSValueRef* exc);
JSValueRef PeachWebGPUCallBeginComputePass(JSContextRef, JSValueRef encoder, JSValueRef desc, JSValueRef* exc);
JSValueRef PeachWebGPUCallEncoderFinish(JSContextRef, JSValueRef encoder, JSValueRef* exc);
JSValueRef PeachWebGPUCallCreateTextureView(JSContextRef, JSValueRef texture, JSValueRef desc, JSValueRef* exc);
JSValueRef PeachWebGPUCallCreateTexture(JSContextRef, JSValueRef device, JSValueRef desc, JSValueRef* exc);
JSValueRef PeachWebGPUCallCreateBuffer(JSContextRef, JSValueRef device, JSValueRef desc, JSValueRef* exc);
JSValueRef PeachWebGPUCallCreateBindGroup(JSContextRef, JSValueRef device, JSValueRef desc, JSValueRef* exc);
JSValueRef PeachWebGPUCallCreateSampler(JSContextRef, JSValueRef device, JSValueRef desc, JSValueRef* exc);
void PeachWebGPUCallDestroyBuffer(JSContextRef, JSValueRef buffer, JSValueRef* exc);
void PeachWebGPUCallDestroyTexture(JSContextRef, JSValueRef texture, JSValueRef* exc);
void PeachWebGPUCallCopyTextureToTexture(JSContextRef, JSValueRef encoder, JSValueRef src, JSValueRef dst, JSValueRef size, JSValueRef* exc);
void PeachWebGPUCallCopyBufferToTexture(JSContextRef, JSValueRef encoder, JSValueRef src, JSValueRef dst, JSValueRef size, JSValueRef* exc);
void PeachWebGPUCallCopyTextureToBuffer(JSContextRef, JSValueRef encoder, JSValueRef src, JSValueRef dst, JSValueRef size, JSValueRef* exc);
void PeachWebGPUCallWriteTexture(JSContextRef, JSValueRef queue, JSValueRef dst, JSValueRef data, JSValueRef layout, JSValueRef size, JSValueRef* exc);
void PeachWebGPUCallExecuteBundles(JSContextRef, JSValueRef pass, JSValueRef bundles, JSValueRef* exc);
void PeachWebGPUCallSetBlendConstant(JSContextRef, JSValueRef pass, JSValueRef color, JSValueRef* exc);
JSValueRef PeachWebGPUCallBundleFinish(JSContextRef, JSValueRef bundleEncoder, JSValueRef desc, JSValueRef* exc);
#ifndef __APPLE__
// wraps native RGBA8 pixels as an ImageBitmap-shaped object without copying bytes into JS
JSObjectRef PeachWebGPUMakePixelBitmap(JSContextRef ctx, uint32_t width, uint32_t height,
    std::vector<uint8_t> rgba, bool opaque);
#endif
